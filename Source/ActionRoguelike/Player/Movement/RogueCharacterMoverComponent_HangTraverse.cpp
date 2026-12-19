#include "RogueCharacterMoverComponent.h"

#include "RogueGameTypes.h"
#include "RogueSurfaceQuery.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "MoverDataModelTypes.h"

namespace RogueHang
{
	static TAutoConsoleVariable<bool> ReachOnly(
		TEXT("game.climbing.HangReachOnly"), false,
		TEXT("While suspended, reach once in the input direction and return the same hand. Release to repeat."));

	constexpr float StepCm = 22.f;
	constexpr double RowToleranceCm = 1.5; // ignore surface sampling noise at rest
	constexpr float MatchSeconds = 0.16f;
	constexpr float PrepareSeconds = 0.10f;
	constexpr float ReachSeconds = 0.30f;
	constexpr float PullSeconds = 0.20f;
	constexpr float FollowSeconds = 0.18f;
	constexpr float SettleSeconds = 0.08f;

	// On a flat ceiling the body's right is gravity-up cross heading. Keep the actual step tangent
	// to the surface on a slight incline, opposite the braced climber's right.
	FVector StepDirection(const FVector& Normal, const FVector& Forward, const FVector2D& Heading)
	{
		return Forward * Heading.Y + (Forward ^ Normal).GetSafeNormal() * Heading.X;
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

void URogueCharacterMoverComponent::SwapHangGrips()
{
	// Exchange whole holds, including the world-space follow and the moving skin they ride.
	// Bone-specific reach/contact caches stay on their anatomical side.
	const int32 L = RogueClimbLimb::LeftHand;
	const int32 R = RogueClimbLimb::RightHand;
	Swap(LeftHandPin, RightHandPin);
	Swap(LeftHandPin.Reach, RightHandPin.Reach);
	Swap(ClimbLimbAnchors[L], ClimbLimbAnchors[R]);
	Swap(ClimbMapLimbDrift[L], ClimbMapLimbDrift[R]);
	Swap(ClimbMapLimbTurn[L], ClimbMapLimbTurn[R]);
	bHangFacingForward = !bHangFacingForward;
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

	const FVector Right = (ClimbUp ^ ClimbFrameNormal).GetSafeNormal();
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
		Plan.bRightLeads = bLateral ? Heading.X > 0.0 : Heading.Y > 0.0;
	}

	// Trace both destinations before letting go. Each palm keeps its own surface normal.
	const FVector2D Offset = FVector2D(-Plan.Direction.X, Plan.Direction.Y) * StepCm;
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

void URogueCharacterMoverComponent::RefreshHangTraverse(const FMoverInputCmdContext& InputCmd)
{
	using namespace RogueHang;
	HangMoveDelta = FVector::ZeroVector;
	const FVector2D Heading = GetClimbStickHeading(InputCmd);
	const bool bStepping = HangStep.Phase != EHangPhase::Idle;
	// The ceiling owns the pose regardless of stick direction. On entry, a hand between
	// braced strides can return to its last real grip before the first suspended step.
	auto HasGrip = [](const FClimbLimbPin& Pin) { return Pin.bPinned || Pin.bHasLastPin; };
	bHangControlsMove = IsClimbing() && bClimbOnCeiling && bCanClimb && bClimbPinsArmed && bClimbSuspendedIdle
		&& bDeadHang && HasGrip(LeftHandPin) && HasGrip(RightHandPin);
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
		if (bHangFacingForward)
		{
			SwapHangGrips();
		}
		bHangAwaitRelease = false;
		PendingHangHeading = FVector2D::ZeroVector;
		return;
	}

	if (Heading.IsZero())
	{
		bHangAwaitRelease = false;
	}
	if (!bStepping)
	{
		if (!bDeadHangSuspended || DeadHangAlpha < 0.95f || !LeftHandPin.bPinned || !RightHandPin.bPinned
			|| LeftHandPin.bRegripSwing || RightHandPin.bRegripSwing)
		{
			return;
		}
		if (!bHangFacingForward)
		{
			SwapHangGrips();
		}
		const FVector2D Request = Heading.IsZero() ? PendingHangHeading : Heading;
		PendingHangHeading = FVector2D::ZeroVector;
		if (bHangAwaitRelease || !PlanHangStep(Request))
		{
			return;
		}
		if (HangStep.bAligning)
		{
			PendingHangHeading = Request;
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
		const double T = (LastPreSimTimeMs - HangStep.StartedMs) * 0.001 / Duration;
		HangStep.Progress = FMath::SmoothStep(0.0, 1.0, T);
		return T >= 1.0 - UE_KINDA_SMALL_NUMBER;
	};
	auto Swing = [&](FClimbLimbPin& Pin, float Duration, float Lift, bool bBack = false)
	{
		const FHangReach& Reach = &Pin == &RightHandPin ? HangStep.Right : HangStep.Left;
		BeginRegripSwing(Pin);
		Pin.Location += bBack ? -Reach.Delta : Reach.Delta;
		Pin.Normal = bBack ? Reach.FromNormal : Reach.ToNormal;
		Pin.RegripSwingDuration = Duration;
		Pin.RegripSwingLift = Lift;
		Pin.RegripSwingPeelDir = FVector::ZeroVector;
	};

	// In-place matching uses the same one-hand support transfer, with shorter, lower arcs.
	const float LeadTime = HangStep.bAligning ? MatchSeconds : ReachSeconds;
	const float FollowTime = HangStep.bAligning ? MatchSeconds : FollowSeconds;
	switch (HangStep.Phase)
	{
	case EHangPhase::Idle:
		HangStep.bReturn = !HangStep.bAligning && ReachOnly.GetValueOnGameThread();
		bHangAwaitRelease = HangStep.bReturn;
		Lead.Weight = Follow.Weight = 1.f;
		Enter(EHangPhase::Prepare);
		break;
	case EHangPhase::Prepare:
		if (Advance(HangStep.bAligning ? PrepareSeconds * 0.5f : PrepareSeconds))
		{
			Swing(Lead, LeadTime, HangStep.bAligning ? 4.f : 7.f);
			Enter(EHangPhase::Reach);
		}
		break;
	case EHangPhase::Reach:
		if (Advance(LeadTime))
		{
			Land(Lead);
			Enter(EHangPhase::Pull);
		}
		break;
	case EHangPhase::Pull:
	{
		// Keep both hands planted through the last swept move. Release on the next tick.
		if (HangStep.Progress >= 1.f)
		{
			if (HangStep.bReturn)
			{
				Swing(Lead, ReachSeconds, 7.f, true);
			}
			else
			{
				Swing(Follow, FollowTime, 4.f);
			}
			Enter(EHangPhase::Follow);
		}
		else
		{
			const float Previous = HangStep.Progress;
			if (Advance(HangStep.bAligning ? PullSeconds * 0.5f : PullSeconds))
			{
				HangStep.Progress = 1.f;
			}
			if (!HangStep.bReturn && !HangStep.bAligning)
			{
				HangMoveDelta = StepDirection(ClimbFrameNormal, ClimbUp, HangStep.Direction)
					* (HangStep.PullDistance * (HangStep.Progress - Previous));
			}
		}
		break;
	}
	case EHangPhase::Follow:
		if (Advance(HangStep.bReturn ? ReachSeconds : FollowTime))
		{
			Land(HangStep.bReturn ? Lead : Follow);
			Enter(EHangPhase::Settle);
		}
		break;
	case EHangPhase::Settle:
		if (Advance(SettleSeconds))
		{
			HangStep = FHangStep();
		}
		break;
	}
}

void URogueCharacterMoverComponent::PublishHangPose(const FTransform& MeshTransform)
{
	const FVector Forward = bHangFacingForward
		? MeshTransform.InverseTransformVectorNoScale(ClimbUp) : FVector::ZeroVector;
	if (bHangFacingForward)
	{
		for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
		{
			Pin->LocalLocation = MeshTransform.InverseTransformPosition(Pin->DisplayedWorld);
			Pin->LocalNormal = MeshTransform.InverseTransformVectorNoScale(Pin->Normal);
			Pin->LocalGravityUp = MeshTransform.InverseTransformVectorNoScale(GetUpDirection());
		}
	}
	LeftHandPin.LocalHangForward = RightHandPin.LocalHangForward = Forward;
	LeftHandPin.LocalHangOffset = RightHandPin.LocalHangOffset = FVector::ZeroVector;
	if (HangStep.Phase == EHangPhase::Idle)
	{
		return;
	}

	// The pelvis solve needs a reference pair of palms that move together. Reconstruct them from
	// the last landed holds, so the free hand's arc contributes nothing to the weight transfer.
	const FVector ToLeadSide = (ClimbUp ^ ClimbFrameNormal).GetSafeNormal() * (HangStep.bRightLeads ? 1.0 : -1.0);
	const float Progress = HangStep.Progress;
	const bool bPull = HangStep.Phase == EHangPhase::Pull;
	const bool bFollow = HangStep.Phase == EHangPhase::Follow;
	const bool bSettle = HangStep.Phase == EHangPhase::Settle;
	const float Load = HangStep.Phase == EHangPhase::Prepare ? Progress : (bSettle ? 1.f - Progress : 1.f);
	const float PullFraction = bPull ? Progress : ((bFollow || bSettle) ? 1.f : 0.f);
	const float Travel = HangStep.bReturn ? 0.f : PullFraction;
	const FVector Bias = (GetUpDirection() * 5.0 + ToLeadSide * (3.0 * (2.0 * Travel - 1.0))) * Load;
	for (FClimbLimbPin* Pin : { &LeftHandPin, &RightHandPin })
	{
		const FHangReach& Reach = Pin == &RightHandPin ? HangStep.Right : HangStep.Left;
		const FVector Delta = Reach.Delta + (Reach.ToNormal - Reach.FromNormal) * LimbPinSurfaceOffset;
		const bool bLead = (Pin == &RightHandPin) == HangStep.bRightLeads;
		const bool bAdvanced = bSettle ? !HangStep.bReturn : bLead && (bPull || bFollow);
		const FVector Rest = Pin->LastPinLocation + Pin->LastPinNormal * LimbPinSurfaceOffset
			+ Delta * (Travel - (bAdvanced ? 1.f : 0.f)) + Bias;
		Pin->LocalHangOffset = MeshTransform.InverseTransformVector(Rest - Pin->DisplayedWorld);
	}
}
