#include "RogueCharacterMoverComponent.h"

#include "RogueClimbDebug.h"
#include "RogueGameTypes.h"
#include "RogueSurfaceQuery.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "MoverDataModelTypes.h"

namespace RogueHang
{
	constexpr double RowToleranceCm = 1.5; // ignore surface sampling noise at rest
	constexpr float TurnPrepareTime = 0.15f;
	constexpr float TurnHandTime = 0.35f;
	constexpr float TurnTransferTime = 0.10f;
	constexpr float TurnSeatTime = 0.15f;
	static TAutoConsoleVariable<int32> Nudge(TEXT("game.climbing.HangNudge"), 0,
		TEXT("Change to a new positive or negative integer to nudge the hanging chest right or left once."));
	static TAutoConsoleVariable<bool> DebugDamping(TEXT("game.climbing.DebugHangDamping"), false,
		TEXT("Show grip-relative speed, swing speed, extra damping and spring damping during a hang. Requires game.climbing.DebugDraw."), ECVF_Cheat);

	// Heading is already expressed in surface map coordinates.
	FVector StepDirection(const FVector& Normal, const FVector& Forward, const FVector2D& Heading)
	{
		return Forward * Heading.Y + (Normal ^ Forward).GetSafeNormal() * Heading.X;
	}

	void Land(FClimbLimbPin& Pin)
	{
		Pin.bRegripSwing = false;
		Pin.bPinned = Pin.bHasLastPin = true;
		Pin.LastPinLocation = Pin.Location;
		Pin.LastPinNormal = Pin.Normal;
		Pin.LeashPlantDistance = -1.f;
		Pin.bLeashDragged = false;
		Pin.bFollowValid = false; // show the exact end of the arc even if this tick crossed its end
	}
}

FVector URogueCharacterMoverComponent::GetHangRight() const
{
	return (ClimbFrameNormal ^ ClimbUp).GetSafeNormal() * (bHangFacingReversed ? -1.0 : 1.0);
}

bool URogueCharacterMoverComponent::PlanHangStep(const FVector2D& Heading)
{
	using namespace RogueHang;
	const USceneComponent* Updated = GetUpdatedComponent();
	const UWorld* World = GetWorld();
	if (!bCanMoveOnWall || !Updated || !World || !ClimbSurfaceMap.bValid)
	{
		return false;
	}

	const FVector Across = RightHandPin.Location - LeftHandPin.Location;
	const double Stagger = Across | ClimbUp;
	if (Heading.IsZero() && FMath::Abs(Stagger) <= RowToleranceCm)
	{
		return false;
	}

	const FVector Right = GetHangRight();
	FVector2D LeftUV, RightUV;
	if ((Across | Right) <= 0.0 || !ClimbSurfaceMap.Locate(LeftHandPin.Location, LeftUV)
		|| !ClimbSurfaceMap.Locate(RightHandPin.Location, RightUV))
	{
		return false;
	}
	// Wall strides leave the hands staggered. Keep the width and centre of the pair, but
	// aim both palms at the same forward coordinate on the roof. Match a large split in
	// place before travelling so neither reach has to cover the entire gap plus a stride.
	const double HalfGap = (RightUV.Y - LeftUV.Y) * 0.5;
	FHangStep Plan;
	Plan.Settings = Profile().Ceiling.HangClimb;
	Plan.BodySwing = Profile().BodySwing;
	const double StepCm = Plan.Settings.StepDistance(Heading.Y);
	Plan.bAligning = Heading.IsZero() || FMath::Abs(HalfGap) > StepCm * 0.25;
	if (Plan.bAligning && FMath::Abs(HalfGap) * 2.0 <= RowToleranceCm)
	{
		return false;
	}
	const double Correction = FMath::Clamp<double>(HalfGap, -StepCm, StepCm);
	LeftUV.Y += Correction;
	RightUV.Y -= Correction;
	Plan.Direction = Plan.bAligning ? FVector2D::ZeroVector : Heading;
	if (Plan.bAligning)
	{
		Plan.bRightLeads = HalfGap < 0.0; // bring the trailing hand forward first
	}
	else
	{
		const bool bLateral = FMath::Abs(Heading.X) >= FMath::Sin(FMath::DegreesToRadians(22.5));
		const FVector2D Local = bHangFacingReversed ? -Heading : Heading;
		Plan.bRightLeads = bLateral ? Local.X > 0.0 : Local.Y < 0.0; // W leads right
		Plan.bForwardTransfer = !bLateral && Local.Y < 0.0;
	}

	// Trace both destinations before letting go. Each palm keeps its own surface normal.
	const FVector2D Offset = Plan.Direction * StepCm;
	const FVector Direction = StepDirection(ClimbFrameNormal, ClimbUp, Plan.Direction);
	auto FindGrip = [&](const FClimbLimbPin& Pin, const FVector2D& UV, FHangReach& Reach)
	{
		FVector Point, Normal;
		double Coverage = 0.0;
		FHitResult Hit;
		if (!ClimbSurfaceMap.Sample(UV + Offset, Point, Normal, &Coverage)
			|| Coverage < 0.5 || (Normal | Pin.Normal) < 0.94
			|| !RogueSurfaceQuery::LineTraceSingle(World, Hit, Point + Normal * 8.0, Point - Normal * 8.0, CLIMB_CHANNEL, ClimbQueryParams)
			|| Hit.bStartPenetrating || (Hit.ImpactNormal | Normal) < 0.94 || (Hit.ImpactNormal | Pin.Normal) < 0.90)
		{
			return false;
		}
		Reach.Delta = Hit.ImpactPoint - Pin.Location;
		Reach.FromNormal = Pin.Normal;
		Reach.ToNormal = Hit.ImpactNormal;
		return Reach.Delta.Size() < StepCm * 1.3 && (Plan.bAligning || (Reach.Delta | Direction) > StepCm * 0.7);
	};
	if (!FindGrip(LeftHandPin, LeftUV, Plan.Left) || !FindGrip(RightHandPin, RightUV, Plan.Right))
	{
		return false;
	}

	// Check hand order and available arm span both at the exchange and at the new rest.
	const FVector Split = Across + (Plan.bRightLeads ? Plan.Right.Delta : -Plan.Left.Delta);
	const FVector Matched = Across + Plan.Right.Delta - Plan.Left.Delta;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	const float LeftSpan = GetLimbReachLength(Mesh, RogueClimbLimb::LeftHand);
	const float RightSpan = GetLimbReachLength(Mesh, RogueClimbLimb::RightHand);
	if ((Split | Right) <= 0.0 || (Matched | Right) <= 0.0
		|| (LeftSpan > 0.f && RightSpan > 0.f
			&& FMath::Max(Split.SizeSquared(), Matched.SizeSquared()) > FMath::Square(LeftSpan + RightSpan)))
	{
		return false;
	}

	if (Plan.bAligning)
	{
		// A clamped or irregular patch must improve the pair or it would cause endless re-grips.
		if (FMath::Abs(Matched | ClimbUp) >= FMath::Abs(Stagger) - 0.5)
		{
			return false;
		}
		HangStep = Plan;
		return true;
	}

	// The capsule follows a shorter arc than the hands on the inside of a bend. Account
	// for the change in standoff direction, leaving the normal correction to the climb mode.
	FVector DestNormal, DestPoint;
	FVector2D MeanUV;
	if (!SampleClimbStrip(Offset, DestNormal, DestPoint, MeanUV) || (ClimbFrameNormal | DestNormal) < 0.94)
	{
		return false;
	}
	Plan.PullDistance = FMath::Clamp(StepCm + GetClimbBodyStandoff() * ((DestNormal - ClimbFrameNormal) | Direction),
		StepCm * 0.75, StepCm * 1.25);
	const FVector Start = Updated->GetComponentLocation();
	const FVector End = Start + Direction * Plan.PullDistance;
	if (!DoesClimbCapsuleFit(End, DestNormal))
	{
		return false;
	}
	float Radius, HalfHeight;
	GetClimbCapsuleSize(Radius, HalfHeight);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
	FHitResult Hit;
	if (RogueSurfaceQuery::SweepSingle(World, Hit, Start, End, Updated->GetComponentQuat(), CLIMB_CHANNEL, Shape, ClimbQueryParams))
	{
		return false;
	}
	// A prop can block the pawn while ignoring the climb channel. Use the capsule's own
	// collision responses and move ignores, including any moving base it rides.
	const UPrimitiveComponent* Capsule = Cast<UPrimitiveComponent>(Updated);
	if (Capsule && World->SweepTestByChannel(Start, End, Capsule->GetComponentQuat(),
		Capsule->GetCollisionObjectType(), Shape, MakeCapsuleQueryParams(),
		FCollisionResponseParams(Capsule->GetCollisionResponseToChannels())))
	{
		return false;
	}
	HangStep = Plan;
	return true;
}

bool URogueCharacterMoverComponent::PlanHangTurn()
{
	const FVector Across = RightHandPin.Location - LeftHandPin.Location;
	const FVector Right = GetHangRight();
	if (!bCanMoveOnWall || !GetWorld() || (Across | Right) <= 0.0)
	{
		return false;
	}

	// The old holds are already known. Check the one extra contact beside the left
	// palm before letting go. The right hand will seat on the exact old hold last.
	const FVector Normal = LeftHandPin.Normal;
	FHitResult Hit;
	auto FindTransfer = [&](const FVector& Direction)
	{
		const FVector Tangent = FVector::VectorPlaneProject(Direction, Normal).GetSafeNormal();
		const FVector Beside = LeftHandPin.Location + Tangent * 11.0;
		return !Tangent.IsZero() && RogueSurfaceQuery::LineTraceSingle(GetWorld(), Hit, Beside + Normal * 8.0,
			Beside - Normal * 8.0, CLIMB_CHANNEL, ClimbQueryParams) && !Hit.bStartPenetrating && (Hit.ImpactNormal | Normal) >= 0.9;
	};
	// At the edge, try just inside the original pair before declining the turn.
	if (!FindTransfer(Right ^ GetUpDirection()) && !FindTransfer(Across))
	{
		return false;
	}

	HangStep = FHangStep();
	HangStep.Settings = Profile().Ceiling.HangClimb;
	HangStep.BodySwing = Profile().BodySwing;
	HangStep.bTurning = true;
	HangStep.bRightLeads = true;
	HangStep.Left = { Across, Normal, RightHandPin.Normal };
	HangStep.Right = { Hit.ImpactPoint - RightHandPin.Location, RightHandPin.Normal, Hit.ImpactNormal };
	return true;
}

// Lock both real grips before a ceiling catch. RefreshForcedHang owns the
// support transfer and recovery, while the sequencer knows the exchange in flight.
void URogueCharacterMoverComponent::SecureCeilingCatch()
{
	// The extra hold beside the left palm is temporary. Restore the original
	// pair through the first half of a turn, or finish the swap in the second.
	if (HangStep.Phase == EHangPhase::TurnTransfer)
	{
		RightHandPin.Location = LeftHandPin.Location + HangStep.Left.Delta;
		RightHandPin.Normal = HangStep.Left.ToNormal;
	}
	else if (HangStep.Phase == EHangPhase::TurnFollow || HangStep.Phase == EHangPhase::TurnSeat)
	{
		if (HangStep.Phase == EHangPhase::TurnFollow)
		{
			RightHandPin.Location = LeftHandPin.LastPinLocation;
			RightHandPin.Normal = LeftHandPin.LastPinNormal;
		}
		bHangFacingReversed = !bHangFacingReversed;
	}
	for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
	{
		// During a reach the capsule is still over the old pair. During
		// follow the landing already belongs to the new row.
		if (!Pin->bPinned && (HangStep.Phase == EHangPhase::Reach || HangStep.Phase == EHangPhase::TurnReach
			|| (HangStep.Phase == EHangPhase::Pull && HangStep.Progress < 0.5f)))
		{
			Pin->Location = Pin->LastPinLocation;
			Pin->Normal = Pin->LastPinNormal;
		}
		// CarryClimbLimbsWithSkin already advanced the displayed palm.
		Pin->RegripSwingFrom = Pin->DisplayedWorld;
		Pin->Weight = 1.f;
		Pin->bApproaching = false;
		RogueHang::Land(*Pin);
	}
	HangStep = FHangStep();
	PendingHangHeading = FVector2D::ZeroVector;
	bHangTurnQueued = false;
}

void URogueCharacterMoverComponent::RefreshHangTraverse(const FMoverInputCmdContext& InputCmd)
{
	using namespace RogueHang;
	HangMoveDelta = FVector::ZeroVector;
	const bool bWasHanging = bHangControlsMove;
	const bool bStepping = HangStep.Phase != EHangPhase::Idle;
	// The ceiling owns the pose regardless of stick direction. On entry, a hand between
	// braced strides can return to its last real grip before the first suspended step.
	auto HasGrip = [](const FClimbLimbPin& Pin) { return Pin.bPinned || Pin.bHasLastPin; };
	bHangControlsMove = IsClimbing() && bClimbOnCeiling && bCanClimb && bClimbPinsArmed && Profile().Ceiling.bClimbSuspendedIdle
		&& Profile().DeadHang.bDeadHang && HasGrip(LeftHandPin) && HasGrip(RightHandPin);
	// A continuous transfer starts when the surface frame changes support and
	// both hands are available. A sharp junction needs a separate reach probe.
	const double UpDot = ClimbFrameNormal | GetUpDirection();
	EHangTransfer SmoothRequest = EHangTransfer::None;
	if (!bWasHanging && bHangControlsMove && !bDeadHangSuspended)
	{
		SmoothRequest = EHangTransfer::SmoothEntry;
	}
	else if (bWasHanging && !bClimbOnCeiling && bDeadHangSuspended && UpDot < 0. && UpDot > -1. + UE_KINDA_SMALL_NUMBER)
	{
		SmoothRequest = EHangTransfer::SmoothExit;
	}
	// Decide once with this tick's ceiling eligibility. A catch owns both hands
	// before a new step can consume input or the feet can begin to plant.
	RefreshForcedHang();
	if (HasForcedHangCatch() || !IsClimbing() || !bCanClimb)
	{
		HangTransfer = {};
	}
	else if (HangTransfer.Active() || (!bStepping && TryHangTransfer(InputCmd, SmoothRequest)))
	{
		AdvanceHangTransfer();
		return;
	}
	if (!bHangControlsMove)
	{
		if (bStepping)
		{
			for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
			{
				if (!Pin->bPinned)
				{
					Pin->Location = Pin->LastPinLocation;
					Pin->Normal = Pin->LastPinNormal;
					Land(*Pin);
				}
			}
			HangStep = FHangStep();
		}
		bHangBackHeld = bHangTurnQueued = bHangFacingReversed = false;
		PendingHangHeading = FVector2D::ZeroVector;
		return;
	}

	if (HasForcedHangCatch())
	{
		return;
	}
	FVector2D Heading = GetClimbStickHeading(InputCmd);
	// Only the straight back sector requests a turn. Remember a tap while a stride
	// finishes and consume a held S until released, even after the facing flips.
	const double Back = bHangFacingReversed ? -Heading.Y : Heading.Y;
	constexpr double BackSector = 0.9238795325; // cos(22.5 degrees)
	if (Back <= 0.0)
	{
		bHangBackHeld = false;
	}
	if (Back >= BackSector)
	{
		if (!bHangBackHeld && !HangStep.bTurning)
		{
			bHangTurnQueued = true;
			PendingHangHeading = FVector2D::ZeroVector;
		}
		bHangBackHeld = true;
		Heading = FVector2D::ZeroVector;
	}
	else if (HangStep.bTurning && Back <= -BackSector)
	{
		PendingHangHeading = -Heading; // resolve the tap in the facing at the end of the turn
	}
	if (!bStepping)
	{
		if (!bDeadHangSuspended || DeadHangAlpha < 0.95f || !LeftHandPin.bPinned || !RightHandPin.bPinned
			|| LeftHandPin.bRegripSwing || RightHandPin.bRegripSwing)
		{
			return;
		}
		if (bHangTurnQueued && FMath::Abs((RightHandPin.Location - LeftHandPin.Location) | ClimbUp) <= RowToleranceCm)
		{
			bHangTurnQueued = false;
			PendingHangHeading = FVector2D::ZeroVector;
			if (!PlanHangTurn())
			{
				return;
			}
		}
		else
		{
			// Finish a stagger correction before turning. A failed alignment must never
			// keep eating subsequent movement requests.
			const FVector2D Move = Heading.IsZero() ? PendingHangHeading : Heading;
			const FVector2D Request = bHangTurnQueued ? FVector2D::ZeroVector : Move;
			PendingHangHeading = FVector2D::ZeroVector;
			if (!PlanHangStep(Request))
			{
				bHangTurnQueued = false;
				return;
			}
			if (HangStep.bAligning)
			{
				PendingHangHeading = Request;
			}
		}
	}
	else if (HangStep.bAligning && !Heading.IsZero())
	{
		PendingHangHeading = Heading;
	}

	FClimbLimbPin& Lead = HangStep.bRightLeads ? RightHandPin : LeftHandPin;
	FClimbLimbPin& Follow = HangStep.bRightLeads ? LeftHandPin : RightHandPin;
	auto Enter = [&](EHangPhase Phase)
	{
		HangStep.Phase = Phase;
		HangStep.StartedMs = LastPreSimTimeMs;
		HangStep.Progress = 0.f;
	};
	auto Advance = [&](float Duration)
	{
		const double T = Duration > 0.f ? (LastPreSimTimeMs - HangStep.StartedMs) * 0.001 / Duration : 1.0;
		HangStep.Progress = FMath::SmoothStep(0.0, 1.0, T);
		return T >= 1.0 - UE_KINDA_SMALL_NUMBER;
	};
	auto Swing = [&](FClimbLimbPin& Pin, float Duration, float Lift)
	{
		const FHangReach& Reach = &Pin == &RightHandPin ? HangStep.Right : HangStep.Left;
		BeginRegripSwing(Pin);
		Pin.Location += Reach.Delta;
		Pin.Normal = Reach.ToNormal;
		Pin.RegripSwingDuration = Duration;
		Pin.RegripSwingLift = FMath::Max(0.f, Lift);
		Pin.RegripSwingPeelDir = FVector::ZeroVector;
	};

	// In-place matching uses the same one-hand support transfer, with shorter, lower arcs.
	const FClimbHangSettings& Settings = HangStep.Settings;
	const float LeadTime = FMath::Max(0.01f, HangStep.bAligning ? Settings.MatchTime : Settings.ReachTime);
	const float PullTime = HangStep.bAligning ? Settings.PullTime * 0.5f : Settings.PullTime;
	const float FollowTime = FMath::Max(0.01f, HangStep.bAligning ? Settings.MatchTime : Settings.FollowTime);
	switch (HangStep.Phase)
	{
	case EHangPhase::Idle:
		Lead.Weight = Follow.Weight = 1.f;
		Enter(EHangPhase::Prepare);
		break;
	case EHangPhase::Prepare:
		if (HangStep.bTurning)
		{
			if (Advance(TurnPrepareTime))
			{
				Swing(Lead, TurnHandTime, Settings.ReachLift);
				Enter(EHangPhase::TurnReach);
			}
		}
		else if (Advance(HangStep.bAligning ? Settings.PrepareTime * 0.5f : Settings.PrepareTime))
		{
			Swing(Lead, LeadTime, HangStep.bAligning ? Settings.FollowLift : Settings.ReachLift);
			Enter(EHangPhase::Reach);
		}
		break;
	case EHangPhase::TurnReach:
		if (Advance(TurnHandTime))
		{
			// Preserve the old right grip for the left hand before replacing its anchor.
			HangStep.Left = { Lead.LastPinLocation - Follow.Location, Follow.Normal, Lead.LastPinNormal };
			Land(Lead);
			Enter(EHangPhase::TurnTransfer);
		}
		break;
	case EHangPhase::TurnTransfer:
		if (Advance(TurnTransferTime))
		{
			Swing(Follow, TurnHandTime, Settings.FollowLift);
			Enter(EHangPhase::TurnFollow);
		}
		break;
	case EHangPhase::TurnFollow:
		if (Advance(TurnHandTime))
		{
			HangStep.Right = { Follow.LastPinLocation - Lead.Location, Lead.Normal, Follow.LastPinNormal };
			Land(Follow);
			Swing(Lead, TurnSeatTime, FMath::Min(2.f, Settings.FollowLift));
			Enter(EHangPhase::TurnSeat);
		}
		break;
	case EHangPhase::TurnSeat:
		if (Advance(TurnSeatTime))
		{
			Land(Lead);
			bHangFacingReversed = !bHangFacingReversed;
			HangStep = FHangStep();
		}
		break;
	case EHangPhase::Reach:
		if (Advance(LeadTime))
		{
			Land(Lead);
			if (HangStep.bForwardTransfer)
			{
				// The new grip takes the load first. One continuous rear-hand arc spans
				// the pull and follow, with the capsule still moving only during the pull.
				Swing(Follow, PullTime + FollowTime, Settings.FollowLift);
			}
			Enter(EHangPhase::Pull);
		}
		break;
	case EHangPhase::Pull:
	{
		// Sideways travel and alignment keep both grips through the last swept move.
		if (HangStep.Progress >= 1.f)
		{
			Swing(Follow, FollowTime, Settings.FollowLift);
			Enter(EHangPhase::Follow);
		}
		else
		{
			const float Previous = HangStep.Progress;
			if (Advance(PullTime))
			{
				HangStep.Progress = 1.f;
			}
			if (!HangStep.bAligning)
			{
				HangMoveDelta = StepDirection(ClimbFrameNormal, ClimbUp, HangStep.Direction)
					* (HangStep.PullDistance * (HangStep.Progress - Previous));
			}
			if (HangStep.bForwardTransfer && HangStep.Progress >= 1.f)
			{
				// Keep phase timing on the same clock as the hand even on an uneven frame.
				Enter(EHangPhase::Follow);
				HangStep.StartedMs = Follow.RegripSwingStartMs + PullTime * 1000.0;
			}
		}
		break;
	}
	case EHangPhase::Follow:
		if (Advance(FollowTime))
		{
			Land(Follow);
			Enter(EHangPhase::Settle);
		}
		break;
	case EHangPhase::Settle:
		if (Advance(HangStep.bAligning ? FMath::Min(0.08f, Settings.SettleTime) : Settings.SettleTime))
		{
			HangStep = FHangStep();
		}
		break;
	}
}

void URogueCharacterMoverComponent::PublishHangPose(const FTransform& MeshTransform)
{
	const auto& LimbIKSettings = Profile().LimbIK;
	const auto& Settings = HangStep.Phase == EHangPhase::Idle ? Profile().Ceiling.HangClimb : HangStep.Settings;
	const auto& Swing = HangStep.Phase == EHangPhase::Idle ? Profile().BodySwing : HangStep.BodySwing;
	const FVector Up = GetUpDirection();
	FVector Facing = ForcedHang.Wall.bForced ? FVector::VectorPlaneProject(-ClimbDominantSurfaceNormalCache, Up).GetSafeNormal()
		: (GetHangRight() ^ Up).GetSafeNormal();
	if (Facing.IsZero())
	{
		Facing = (GetHangRight() ^ Up).GetSafeNormal();
	}
	float LookYaw = 0.f;
	if (HangStep.bTurning)
	{
		// Explicit negative yaw keeps the leftward path continuous through 180 degrees.
		double QuarterTurns = 0;
		switch (HangStep.Phase)
		{
		case EHangPhase::TurnReach: QuarterTurns = HangStep.Progress; break;
		case EHangPhase::TurnTransfer: QuarterTurns = 1.0; break;
		case EHangPhase::TurnFollow: QuarterTurns = 1.0 + HangStep.Progress; break;
		case EHangPhase::TurnSeat: QuarterTurns = 2.0; break;
		default: break;
		}
		Facing = FQuat(Up, -UE_HALF_PI * QuarterTurns).RotateVector(Facing);
		// Look into the turn before the first release, then let the shoulders catch up.
		LookYaw = -FMath::Clamp(Settings.HeadLook.TurnLead, 0.f, 90.f) * FMath::Min(1.0, 2.0 - QuarterTurns);
	}
	else if (!HangStep.Direction.IsZero())
	{
		// Follow the committed stride from preparation through landing. A free palm
		// can swing across the body, and a moving roof can carry us in any direction.
		const FVector Travel = RogueHang::StepDirection(ClimbFrameNormal, ClimbUp, HangStep.Direction);
		LookYaw = FMath::RadiansToDegrees(FMath::Atan2(Travel | (Up ^ Facing), Travel | Facing));
	}
	const FVector Forward = IsHangControllingMove() ? MeshTransform.InverseTransformVectorNoScale(Facing) : FVector::ZeroVector;
	if (IsHangControllingMove())
	{
		for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
		{
			Pin->LocalLocation = MeshTransform.InverseTransformPosition(Pin->DisplayedWorld);
			Pin->LocalNormal = MeshTransform.InverseTransformVectorNoScale(Pin->Normal);
			Pin->LocalGravityUp = MeshTransform.InverseTransformVectorNoScale(Up);
		}
	}
	LeftHandPin.LocalHangForward = RightHandPin.LocalHangForward = Forward;
	LeftHandPin.LocalHangOffset = RightHandPin.LocalHangOffset = FVector::ZeroVector;
	// Publish only. This runs both before and after the swept move. The rig advances once, in world space.
	FRogueHangPhysicsModelDrive& Drive = LeftHandPin.HangDrive;
	Drive.bEnabled = IsHangControllingMove();
	Drive.bTransferring = HangTransfer.Active();
	Drive.TransferLook = HangTransfer.Look;
	Drive.OverheadPalms = FVector2D(HangTransfer.Hands[0], HangTransfer.Hands[1]);
	if (HangTransfer.Kind == EHangTransfer::SharpExit)
	{
		Drive.OverheadPalms = FVector2D(1., 1.) - Drive.OverheadPalms;
	}
	else if (HangTransfer.Active() && !HangTransfer.IsSharp())
	{
		Drive.OverheadPalms = FVector2D(DeadHangAlpha, DeadHangAlpha);
	}
	Drive.bHasGripFrame = Drive.bEnabled;
	Drive.GripToWorld = MeshTransform;
	Drive.DampingDebugId = Drive.bEnabled && RogueClimbDebug::IsOn(RogueHang::DebugDamping) ? GetUniqueID() : 0;
	Drive.Wall = Drive.bEnabled ? ForcedHang.Wall : FRogueHangWallDrive();
	const auto& Retreat = ForcedHang.Retreat;
	if (Retreat.bActive)
	{
		const FQuat ToMesh = MeshTransform.GetRotation().Inverse();
		Drive.Wall.LeftRecoveryWrist = ToMesh * Retreat.Wrist[0];
		Drive.Wall.RightRecoveryWrist = ToMesh * Retreat.Wrist[1];
		Drive.Wall.RecoveryHold = FVector2D(1. - Retreat.Progress[RogueClimbLimb::LeftHand],
			1. - Retreat.Progress[RogueClimbLimb::RightHand]);
		for (int32 Foot : { RogueClimbLimb::LeftFoot, RogueClimbLimb::RightFoot })
		{
			Drive.Wall.RecoveryLegHold[Foot] = 1. - FMath::Max(ForcedHang.RecoveryProgress, Retreat.Progress[Foot]);
		}
	}
	Drive.Phase = HangStep.Phase;
	Drive.Progress = HangStep.Progress;
	Drive.bRightLeads = HangStep.bRightLeads && HangStep.Phase != EHangPhase::TurnFollow;
	Drive.bForwardTransfer = HangStep.bForwardTransfer;
	Drive.LookYawDegrees = LookYaw;
	Drive.HeadLook = Settings.HeadLook;
	if (HangTransfer.Kind == EHangTransfer::SharpEntry)
	{
		Drive.HeadLook.UpwardPitch = FMath::Lerp(Settings.HeadLook.UpwardPitch,
			Profile().Ceiling.SurfaceTransfer.LookUpPitch, Drive.TransferLook);
	}
	Drive.ReachDelta = FVector::ZeroVector;
	// Use the same blend as the support forces. A wall release starts at full
	// forced weight, while a ceiling catch keeps the running simulation intact.
	const auto& Forced = Profile().ForcedHangBodySwing;
	const float Weight = static_cast<float>(Drive.Wall.SupportWeight());
	Drive.ChestMass = FMath::Max(10.f, FMath::Lerp(Swing.ChestMass, Forced.ChestMass, Weight));
	Drive.HipMass = FMath::Max(10.f, FMath::Lerp(Swing.HipMass, Forced.HipMass, Weight));
	Drive.BodySwingDamping = FMath::Clamp(FMath::Lerp(Swing.BodySwingDamping, Forced.BodySwingDamping, Weight), 0.f, 1.f);
	Drive.SwingSpeedDampingThreshold = FMath::Max(1.f, FMath::Lerp(Swing.SwingSpeedDampingThreshold, Forced.SwingSpeedDampingThreshold, Weight));
	Drive.HighSpeedDampingStrength = FMath::Clamp(FMath::Lerp(Swing.HighSpeedDampingStrength, Forced.HighSpeedDampingStrength, Weight), 0.f, 60.f);
	Drive.TorsoAngularStiffness = FMath::Clamp(FMath::Lerp(Swing.TorsoAngularStiffness, Forced.TorsoAngularStiffness, Weight), 0.f, 1.f);
	Drive.SpineStiffness = FMath::Clamp(FMath::Lerp(Swing.SpineStiffness, Forced.SpineStiffness, Weight), 0.f, 1.f);
	Drive.ArmStiffness = FMath::Clamp(FMath::Lerp(Swing.ArmStiffness, Forced.ArmStiffness, Weight), 0.25f, 2.f);
	Drive.ArmDampingScale = FMath::Clamp(FMath::Lerp(Swing.ArmDampingScale, Forced.ArmDampingScale, Weight), 0.f, 2.f);
	Drive.ArmContraction = FMath::Clamp(FMath::Lerp(Swing.ArmContraction, Forced.ArmContraction, Weight), 0.f, 2.f);
	Drive.Nudge = RogueHang::Nudge.GetValueOnGameThread();
	if (Drive.Wall.bForced || Drive.Wall.bCeilingCatch)
	{
		// Reconstruct the original anchors throughout the catch. Closing or opening
		// the hands must never count as surface velocity or a new arm impulse.
		for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
		{
			const FVector Rest = Pin->Location + Pin->Normal * LimbIKSettings.LimbPinSurfaceOffset;
			Pin->LocalHangOffset = MeshTransform.InverseTransformVector(Rest - Pin->DisplayedWorld);
		}
	}
	if (HangStep.Phase == EHangPhase::Idle)
	{
		return;
	}
	if (HangStep.bTurning)
	{
		// Rotate a neutral pair with the chest. Keep the real palm pins in world space
		// and anticipate the actual landing, independent of the moving wrist's arc.
		const FVector Mid = (LeftHandPin.LastPinLocation + RightHandPin.LastPinLocation) * 0.5;
		const FVector Half = (Up ^ Facing) * (0.5 * HangStep.Left.Delta.Size());
		for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
		{
			const FVector Rest = Mid + (Pin == &RightHandPin ? Half : -Half);
			Pin->LocalHangOffset = MeshTransform.InverseTransformVector(Rest - Pin->DisplayedWorld);
			if (Drive.IsReaching() && (Pin == &RightHandPin) == Drive.bRightLeads)
			{
				Drive.ReachDelta = Pin->Location + Pin->Normal * LimbIKSettings.LimbPinSurfaceOffset - Rest;
			}
		}
		return;
	}

	// The pelvis solve needs a reference pair of palms that move together. Reconstruct them from
	// the last landed holds, so the free hand's arc contributes nothing to the weight transfer.
	const float Progress = HangStep.Progress;
	const bool bPull = HangStep.Phase == EHangPhase::Pull;
	const bool bFollow = HangStep.Phase == EHangPhase::Follow;
	const bool bSettle = HangStep.Phase == EHangPhase::Settle;
	const float Travel = bPull ? Progress : ((bFollow || bSettle) ? 1.f : 0.f);
	for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
	{
		const FHangReach& Reach = Pin == &RightHandPin ? HangStep.Right : HangStep.Left;
		const FVector Delta = Reach.Delta + (Reach.ToNormal - Reach.FromNormal) * LimbIKSettings.LimbPinSurfaceOffset;
		const bool bLead = (Pin == &RightHandPin) == HangStep.bRightLeads;
		if (bLead && HangStep.Phase == EHangPhase::Reach)
		{
			Drive.ReachDelta = Delta;
		}
		const bool bAdvanced = bSettle || (bLead && (bPull || bFollow));
		const FVector Rest = Pin->LastPinLocation + Pin->LastPinNormal * LimbIKSettings.LimbPinSurfaceOffset
			+ Delta * (Travel - (bAdvanced ? 1.f : 0.f));
		Pin->LocalHangOffset = MeshTransform.InverseTransformVector(Rest - Pin->DisplayedWorld);
	}
}
