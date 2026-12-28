#include "RogueCharacterMoverComponent.h"

#include "RogueClimbContactMetaData.h"
#include "RogueClimbDebug.h"
#include "RogueGameTypes.h"
#include "RogueSurfaceQuery.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "MoverDataModelTypes.h"

namespace RogueHangTransfer
{
	TAutoConsoleVariable<bool> Debug(TEXT("game.climbing.DebugHangTransfer"), false,
		TEXT("Show wall targets (green), ceiling grips (cyan), crease and current pins (white)."), ECVF_Cheat);

	float Ease(float Time, float Start, float Length)
	{
		return FMath::SmoothStep(0.f, 1.f, (Time - Start) / FMath::Max(Length, 0.001f));
	}
}

// Build a gravity-upright brace from the desired hand midpoint. The prior capsule up can
// be horizontal or inverted. All four targets must come from the *new* idle frame.
bool URogueCharacterMoverComponent::PlanHangWallPose(FHangSurfaceTransfer& Plan, const FVector& Mid, const FVector& Normal)
{
	const FVector Up = FVector::VectorPlaneProject(GetUpDirection(), Normal).GetSafeNormal();
	if (Up.IsZero() || !IsClimbableLean(Normal, true))
	{
		return false;
	}
	const FQuat Rotation = FRotationMatrix::MakeFromZX(Up, -Normal).ToQuat();
	const FVector Right = Rotation.GetRightVector();
	const FTransform Visual = GetBaseVisualComponentTransform();
	double HandHeight, FootHeight;
	GetClimbSeedRowHeights(HandHeight, FootHeight);
	FVector Offset[RogueClimbLimb::Count];
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const auto* Contact = GetLimbContact(Profile().BracedClimbing.ClimbIdleClip, GetLimbStanceCurveName(Limb));
		if (Contact && !Contact->Plants.IsEmpty())
		{
			const FVector Local = Visual.TransformPosition(Contact->Plants[0].Landing.GetLocation());
			Offset[Limb] = FVector::VectorPlaneProject(Rotation.RotateVector(Local), Normal);
		}
		else
		{
			const bool bHand = Limb >= RogueClimbLimb::LeftHand;
			const double Width = bHand ? FMath::Clamp((RightHandPin.Location - LeftHandPin.Location).Size() * 0.5, 12., 30.) : 18.;
			Offset[Limb] = Up * (bHand ? HandHeight : FootHeight) + Right * (Limb % 2 ? Width : -Width);
		}
	}
	const FVector Surface = Mid - (Offset[RogueClimbLimb::LeftHand] + Offset[RogueClimbLimb::RightHand]) * 0.5;
	FVector Center = Surface + Normal * GetClimbStandoff();
	if (!FitClimbCapsulePushedOut(Center, Rotation, Normal))
	{
		return false;
	}
	Plan.WallPose = FTransform(Rotation, Center);
	FClimbSurfaceMap Map;
	{
		TGuardValue<FVector> UseUp(ClimbUp, Up);
		BuildClimbSurfaceMap(Map, Center, Normal, Mid, false);
	}
	if (!Map.bValid || Map.CountHandRowCells(Profile().Detection.ClimbHandWindowHalfWidth) < Profile().Detection.ClimbHandRowMinCells)
	{
		return false;
	}

	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const bool bHand = Limb >= RogueClimbLimb::LeftHand;
		FVector Target = Surface + Offset[Limb];
		FVector ProbeNormal = Normal;
		if (!bHand && Plan.Kind == EHangTransfer::SmoothExit)
		{
			// At the far side of a loop the feet can be a whole body length from
			// the old tangent plane. Start on the new map, outside the local surface.
			const FVector2D UV(Offset[Limb] | Right, Offset[Limb] | Up);
			FVector Point, LocalNormal;
			double Coverage = 0.;
			if (Map.Sample(UV, Point, LocalNormal, &Coverage) && Coverage >= 0.5 && (LocalNormal | Normal) > 0.65)
			{
				Target = Point;
				ProbeNormal = LocalNormal;
			}
		}
		const auto& Foot = Profile().FootIK;
		const auto& Hand = Profile().HandIK;
		auto& Grip = Plan.Wall[Limb];
		Grip = ProbeContactToward(Target, ProbeNormal, Mid, bHand ? Hand.HandProbeRadius : Foot.FootProbeRadius,
			bHand ? Hand.HandProbeReach : Foot.FootProbeReach, bHand ? Hand.HandProbeBackoff : Foot.FootProbeBackoff);
		Grip.bFound &= (Grip.Normal | Normal) > 0.65 && (bHand || ((Grip.Location - Mid) | Up) < 0.);
		// On the curve the lower body may have no purchase. A sharp transfer requires both feet.
		if (!Grip.bFound && (bHand || Plan.Kind != EHangTransfer::SmoothExit))
		{
			return false;
		}
	}
	return true;
}

// The idle grid can end before the junction. March a single column from the
// approach row with the same spacing, turn, hole and step rules as the live map.
// An invalid seed says nothing about the junction, so never transfer on that alone.
bool URogueCharacterMoverComponent::IsHangApproachBlocked(const FVector& Mid, const FVector& Ahead,
	const FVector& Crease, const FVector& OtherNormal)
{
	const FVector2D Cell = ClimbSurfaceMap.Spacing();
	const double Distance = (Crease - Mid) | Ahead;
	if (!ClimbSurfaceMap.bValid || ClimbSurfaceMap.StartCell == INDEX_NONE || Cell.GetMin() <= UE_KINDA_SMALL_NUMBER || Distance < 0.)
	{
		return false;
	}
	const auto& Surface = Profile().SurfaceMap;
	FClimbSurfaceMapBuildSettings Strip;
	Strip.Columns = 3;
	Strip.Rows = FMath::CeilToInt(Distance / Cell.Y) + 3; // include the map's one-cell hole allowance
	Strip.Min = FVector2D(-Cell.X, 0.);
	Strip.Max = FVector2D(Cell.X, (Strip.Rows - 1) * Cell.Y);
	Strip.BandMinS = Strip.BandMaxS = 0.;
	Strip.FrontReach = Surface.ClimbSurfaceMapFrontReach;
	Strip.BackReach = Surface.ClimbSurfaceMapBackReach;
	FClimbSurfaceMapSeedRows Seeds;
	Seeds.HandHeight = 0.;
	Seeds.SideCells = 0;
	FClimbSurfaceMap Approach;
	TGuardValue<FVector> UseUp(ClimbUp, Ahead);
	TraceClimbSurfaceMap(Approach, Mid, ClimbFrameNormal, Strip, Seeds);
	if (Approach.StartCell == INDEX_NONE)
	{
		return false;
	}
	for (int32 Row = 1; Row < Approach.Rows; ++Row)
	{
		const auto& Sample = Approach.Cells[Approach.StartCell + Row * Approach.Columns];
		// A bend can become side-on to the original frame before reaching the
		// final plane. Yield once its tangent turns closer to the other face.
		if (Sample.bValid && ((Sample.Normal | OtherNormal) > (Sample.Normal | Approach.Normal)
			|| Row * Cell.Y > Distance + UE_KINDA_SMALL_NUMBER))
		{
			return false;
		}
	}
	return true;
}

// Find a reachable second face, then let the map try to continue before
// accepting a sharp inside crease and planning the mixed-contact pose.
bool URogueCharacterMoverComponent::PlanSharpJunction(FHangSurfaceTransfer& Plan, bool bFromRoof)
{
	const auto& Settings = Profile().Ceiling.SurfaceTransfer;
	const FVector GravityUp = GetUpDirection();
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	const FVector Ahead = bFromRoof ? (GetHangRight() ^ GravityUp).GetSafeNormal() : ClimbUp;
	if (bFromRoof ? (N | GravityUp) > -0.96 : (ClimbUp | GravityUp) < 0.96)
	{
		return false;
	}

	// The trailing palm can be a whole stride behind the shoulders. Use the
	// braced hand row for the approach, and the real supports on a settled roof.
	double HandHeight, FeetHeight;
	GetClimbSeedRowHeights(HandHeight, FeetHeight);
	const FVector Row = bFromRoof ? (Plan.Start[2].Location + Plan.Start[3].Location) * 0.5
		: Plan.EntryCenter + ClimbUp * HandHeight;
	const FVector Mid = FVector::PointPlaneProject(Row, ClimbFrameLocation, N);
	const FVector Origin = Mid + N * (bFromRoof ? Settings.WallGripOffset : Settings.CeilingGripOffset);
	FHitResult Hit;
	if (!RogueSurfaceQuery::LineTraceSingle(GetWorld(), Hit, Origin, Origin + Ahead * Settings.JunctionReach,
		CLIMB_CHANNEL, ClimbQueryParams) || Hit.bStartPenetrating || (Hit.ImpactNormal | Ahead) > -0.96
		|| FMath::Abs(Hit.ImpactNormal | N) > 0.18)
	{
		return false;
	}
	const FVector WallN = bFromRoof ? Hit.ImpactNormal : N;
	const FVector RoofN = bFromRoof ? N : Hit.ImpactNormal;
	const FVector Out = FVector::VectorPlaneProject(WallN, RoofN).GetSafeNormal();
	const FVector Down = FVector::VectorPlaneProject(RoofN, WallN).GetSafeNormal();
	const FVector Across = (WallN ^ -Down).GetSafeNormal();
	const FVector Along = bFromRoof ? Out : Down;
	Plan.Crease = Mid + Along * (((Hit.ImpactPoint - Mid) | Hit.ImpactNormal) / (Along | Hit.ImpactNormal));

	if (!IsHangApproachBlocked(Mid, Ahead, Plan.Crease, Hit.ImpactNormal))
	{
		return false;
	}

	// Reject a nearby disconnected face or a fillet. Only a short step from the
	// intersection must still give the same two normals.
	auto Trace = [&](const FVector& P, const FVector& Axis, FClimbHandGrip& Grip)
	{
		FHitResult Contact;
		if (!RogueSurfaceQuery::LineTraceSingle(GetWorld(), Contact, P + Axis * 6., P - Axis * 6., CLIMB_CHANNEL, ClimbQueryParams)
			|| Contact.bStartPenetrating || (Contact.ImpactNormal | Axis) < 0.96)
		{
			return false;
		}
		Grip = { true, Contact.ImpactPoint, Contact.ImpactNormal };
		return true;
	};
	FClimbHandGrip Edge;
	if (!Trace(Plan.Crease + Down * 3., WallN, Edge) || !Trace(Plan.Crease + Out * 3., RoofN, Edge))
	{
		return false;
	}
	Plan.Kind = bFromRoof ? EHangTransfer::SharpExit : EHangTransfer::SharpEntry;
	const FVector WallMid = Plan.Crease + Down * Settings.WallGripOffset;
	if (!PlanHangWallPose(Plan, WallMid, WallN))
	{
		return false;
	}
	const FVector RoofMid = Plan.Crease + Out * Settings.CeilingGripOffset;
	const double HalfWidth = 0.5 * ((Plan.Wall[3].Location - Plan.Wall[2].Location) | Across);
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 Hand = RogueClimbLimb::LeftHand + Side;
		auto& Roof = Plan.Roof[Side];
		if (!Trace(RoofMid + Across * (Side ? HalfWidth : -HalfWidth), RoofN, Roof))
		{
			return false;
		}
		// Keep the real overhead grips on exit. Never move the two supporting hands
		// to a nominal row while the feet are still reaching for the wall.
		if (bFromRoof)
		{
			Roof = Plan.Start[Hand];
		}
		const float Reach = GetLimbReachLength(Mesh, Hand);
		const float Limit = Reach > 0.f ? Reach : Settings.JunctionReach;
		// The first reach finishes as the body arrives at the brace. Measure
		// from the shoulder there, independent of the old hand's stride phase.
		const FName Shoulder = GetLimbRootBoneName(Hand);
		if (!bFromRoof && Mesh && Mesh->GetBoneIndex(Shoulder) != INDEX_NONE)
		{
			const FVector Rise = Plan.WallPose.GetLocation() - Plan.EntryCenter;
			const FVector Root = Mesh->GetBoneLocation(Shoulder) - LastPublishedBodyShiftWorld + Rise;
			if (FVector::Dist(Root, Roof.Location) > Limit)
			{
				return false;
			}
		}
		if (FVector::Dist(Plan.Wall[Hand].Location, Roof.Location) > Limit)
		{
			return false;
		}
	}
	if (bFromRoof)
	{
		Plan.RoofPose = GetUpdatedComponent()->GetComponentTransform();
		return true;
	}

	// Put the horizontal capsule out in the free space. Its hand row points back
	// toward the wall. Reverse the surface heading to keep the same visible facing.
	const FQuat Rotation = FRotationMatrix::MakeFromZX(-Out, -RoofN).ToQuat();
	FVector Center = RoofMid + Out * HandHeight + RoofN * GetClimbStandoff();
	if (!FitClimbCapsulePushedOut(Center, Rotation, RoofN))
	{
		return false;
	}
	Plan.RoofPose = FTransform(Rotation, Center);
	FClimbSurfaceMap Map;
	TGuardValue<FVector> UseUp(ClimbUp, -Out);
	BuildClimbSurfaceMap(Map, Center, RoofN, RoofMid, false);
	return Map.bValid && Map.CountHandRowCells(Profile().Detection.ClimbHandWindowHalfWidth) >= Profile().Detection.ClimbHandRowMinCells;
}

// Follow the surface frame automatically on a bend. Only probe across a
// junction when pushing up the wall or forward into it from a settled hang.
bool URogueCharacterMoverComponent::TryHangTransfer(const FMoverInputCmdContext& InputCmd, EHangTransfer SmoothRequest)
{
	if (!CanClimbCeilings() || !Profile().Ceiling.bClimbSuspendedIdle || !Profile().DeadHang.bDeadHang
		|| !bClimbPinsArmed || !bClimbFrameValid || IsClimbEntryActive() || bClimbWaitingForTurn
		|| ClimbTurnInPlace.bActive || bLyingOnGround || !GetUpdatedComponent())
	{
		return false;
	}

	const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	const FVector Stick = Inputs ? Inputs->GetMoveInput() : FVector::ZeroVector;
	if (SmoothRequest == EHangTransfer::None && (Stick.X < 0.5 || Stick.X < FMath::Abs(Stick.Y) || !bCanMoveOnWall
		|| (bClimbOnCeiling && (!bHangControlsMove || !bDeadHangSuspended || DeadHangAlpha < 0.95f))))
	{
		return false;
	}
	FHangSurfaceTransfer Plan;
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const auto& Pin = GetLimbPin(Limb);
		Plan.EntryWeight[Limb] = Pin.Weight;
		if ((!Pin.bPinned && !Pin.bHasLastPin) || (Limb < RogueClimbLimb::LeftHand && !Pin.bPinned))
		{
			if (Limb >= RogueClimbLimb::LeftHand)
			{
				return false;
			}
			continue;
		}
		Plan.Start[Limb] = {true, Pin.bPinned ? Pin.Location : Pin.LastPinLocation, Pin.bPinned ? Pin.Normal : Pin.LastPinNormal};
	}
	Plan.EntryCenter = GetUpdatedComponent()->GetComponentLocation();
	Plan.Kind = SmoothRequest;
	if (Plan.Kind == EHangTransfer::SmoothEntry)
	{
		// Keep the current frame and palms. Only the feet that still carry
		// weight need to unload. Staggered grips realign in the usual hang idle.
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Plan.EntryLegHang[Side] = GetLimbPin(Side).HangAlpha;
			Plan.Wall[Side] = Plan.Start[Side];
			Plan.Roof[Side] = Plan.Start[RogueClimbLimb::LeftHand + Side];
		}
	}
	else if (Plan.Kind == EHangTransfer::SmoothExit)
	{
		const FVector Mid = (Plan.Start[2].Location + Plan.Start[3].Location) * 0.5;
		if (!PlanHangWallPose(Plan, Mid, ClimbFrameNormal.GetSafeNormal()))
		{
			// A narrow or interrupted surface cannot yet support the new brace.
			// Keep the old two-hand support and allow another step.
			bClimbOnCeiling = bHangControlsMove = true;
			return false;
		}
	}
	else if (!PlanSharpJunction(Plan, bClimbOnCeiling))
	{
		return false;
	}

	Plan.Lead = LeftHandPin.Weight < RightHandPin.Weight ? 0 : 1;
	if (Plan.Kind == EHangTransfer::SharpEntry && FMath::IsNearlyEqual(LeftHandPin.Weight, RightHandPin.Weight))
	{
		Plan.Lead = ((Plan.Start[2].Location - Plan.Start[3].Location) | ClimbUp) < 0. ? 0 : 1;
	}
	HangTransfer = Plan;
	ResetIdleRetreat();
	HangStep = {};
	bHangBackHeld = bHangTurnQueued = false;
	PendingHangHeading = FVector2D::ZeroVector;
	HangConsumedInput = Stick.GetSafeNormal();
	if (Plan.Kind == EHangTransfer::SmoothEntry)
	{
		return true;
	}
	bHangControlsMove = bClimbOnCeiling = bHangFacingReversed = false;
	if (!Plan.IsEntry())
	{
		// With full suspension the rig already solves in world space from the palms.
		// Change the navigation frame now, before any foot probe can see the old up.
		const FVector Mid = (Plan.Wall[2].Location + Plan.Wall[3].Location) * 0.5;
		PlaceHangFrame(Plan.WallPose, Mid);
		BuildClimbSurfaceMap(ClimbSurfaceMap, Plan.WallPose.GetLocation(), ClimbFrameNormal, Mid, false);
	}
	return true;
}

// Sample one clock for hands, legs, IK and torso. Only sharp transfers
// exchange individual hands via the four-contact pose across two planes.
void URogueCharacterMoverComponent::AdvanceHangTransfer()
{
	using namespace RogueHangTransfer;
	auto& T = HangTransfer;
	if (T.bFinished)
	{
		HangTransfer = {};
		return;
	}
	const auto& Settings = Profile().Ceiling.SurfaceTransfer;
	const bool bEnter = T.IsEntry();
	const float Time = T.Time;
	constexpr float Prepare = 0.2f;
	float Duration;
	if (!T.IsSharp())
	{
		// A continuous surface already has support. Ease the body and legs
		// directly, without any of the four-contact pose's wait times.
		Duration = FMath::Max(bEnter ? Settings.SmoothEntryTime : Settings.SmoothExitTime, 0.05f);
		T.PrepareAlpha = Ease(Time, 0.f, FMath::Min(Prepare, Duration));
		const float Progress = Ease(Time, 0.f, Duration);
		T.Suspension = bEnter ? Progress : 1.f - Progress;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (bEnter)
			{
				// A foot in mid-stride has no IK target, but its leg can still
				// be fully braced. Ease the pose independently of the contact.
				T.Feet[Side] = (1.f - T.EntryLegHang[Side]) * (1.f - Progress);
			}
			else
			{
				const bool bLead = T.Lead == Side;
				T.Hands[Side] = Ease(Time, bLead ? 0.f : Duration * 0.4f, Duration * 0.4f);
				T.Feet[Side] = T.Wall[Side].bFound ? Ease(Time, bLead ? 0.f : Duration * 0.28f, Duration * 0.72f) : 0.f;
			}
		}
	}
	else
	{
		const float Reach = FMath::Max(Settings.HandTime, 0.01f);
		const float Body = FMath::Max(Settings.BodyTime, 0.05f);
		const float Hold = FMath::Max(Settings.FourContactHold, 0.f);
		Duration = Prepare + 2.f * Reach + Hold + Body;
		T.PrepareAlpha = Ease(Time, 0.f, Prepare);
		const float HandStart = bEnter ? Prepare : Body + Hold;
		const float ReleaseStart = Prepare + 2.f * Reach + Hold;
		const float Load = bEnter ? Ease(Time, ReleaseStart, Body) : 1.f - Ease(Time, 0.f, Body);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const bool bLead = T.Lead == Side;
			T.Hands[Side] = Ease(Time, HandStart + (bLead ? 0.f : Reach), Reach);
			T.Feet[Side] = bEnter ? 1.f - Ease(Time, ReleaseStart, Body * 0.65f)
				: Ease(Time, bLead ? 0.f : Body * 0.28f, Body * 0.72f);
		}
		// Raise the shoulders with each overhead palm, then lower the body
		// under gravity once both hands have landed and the feet unload.
		const float Overhead = (T.Hands[0] + T.Hands[1]) * 0.5f;
		T.Suspension = FMath::Lerp(0.32f * (bEnter ? Overhead : 1.f - Overhead), 1.f, Load);
		if (bEnter)
		{
			// Look through the first reach without delaying the palms or the body.
			const float LookTime = FMath::Clamp(Settings.LookUpTime, 0.01f, ReleaseStart);
			T.Look = Ease(Time, 0.f, LookTime) * (1.f - Load);
			const FVector WallN = -T.WallPose.GetRotation().GetForwardVector();
			// Come up under the supporting hand before the reaching hand passes
			// the shoulder. Waiting for touchdown can lock the support elbow.
			const FVector Goal = FMath::Lerp(T.EntryCenter, T.WallPose.GetLocation(), Ease(Time, 0.f, Prepare + Reach * 0.5f));
			HangMoveDelta = FVector::VectorPlaneProject(Goal - GetUpdatedComponent()->GetComponentLocation(), WallN);
		}
	}
	DrawHangTransfer();
	T.bFinished = Time >= Duration;
	T.Time = FMath::Min(Duration, Time + LastPreSimDeltaSeconds);
	if (T.bFinished && T.Kind == EHangTransfer::SharpEntry)
	{
		const FVector Mid = (T.Roof[0].Location + T.Roof[1].Location) * 0.5;
		PlaceHangFrame(T.RoofPose, Mid);
		HangMoveDelta = FVector::ZeroVector;
		bClimbOnCeiling = bHangControlsMove = bHangFacingReversed = true;
		BuildClimbSurfaceMap(ClimbSurfaceMap, T.RoofPose.GetLocation(), ClimbFrameNormal, Mid, false);
	}
}

void URogueCharacterMoverComponent::ApplyHangTransferPins()
{
	const auto& T = HangTransfer;
	const bool bEnter = T.IsEntry();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 Limb = RogueClimbLimb::LeftHand + Side;
		auto& Hand = GetLimbPin(Limb);
		const auto& From = T.Start[Limb];
		const auto& To = bEnter ? T.Roof[Side] : T.Wall[Limb];
		const float U = T.Hands[Side];
		// The diagonal to the roof already clears both faces. Arc out past
		// the shoulder instead of folding the reaching wrist into the chest.
		const FVector Peel = T.Kind == EHangTransfer::SharpEntry
			? T.WallPose.GetRotation().GetRightVector() * (Side ? 1. : -1.)
			: (From.Normal + To.Normal).GetSafeNormal();
		const double Lift = T.IsSharp() ? Profile().Ceiling.HangClimb.ReachLift : 0.;
		Hand.Location = FMath::Lerp(From.Location, To.Location, U) + Peel * (4. * U * (1. - U) * Lift);
		Hand.Normal = FMath::Lerp(From.Normal, To.Normal, U).GetSafeNormal();
		Hand.Weight = bEnter ? FMath::Lerp(T.EntryWeight[Limb], 1.f, T.PrepareAlpha) : 1.f;
		Hand.bPinned = U <= 0.f || U >= 1.f;
		Hand.bRegripSwing = Hand.bApproaching = Hand.bFollowValid = false;
		Hand.LeashPlantDistance = -1.f;
		if (Hand.bPinned)
		{
			Hand.bHasLastPin = true;
			Hand.LastPinLocation = Hand.Location;
			Hand.LastPinNormal = Hand.Normal;
		}

		auto& Foot = GetLimbPin(Side);
		const auto& Target = bEnter && T.Start[Side].bFound ? T.Start[Side] : T.Wall[Side];
		Foot.bApproaching = Foot.bRegripSwing = Foot.bFollowValid = false;
		Foot.Weight = Target.bFound ? FMath::SmoothStep(0.15f, 1.f, T.Feet[Side]) : 0.f;
		if (bEnter)
		{
			// A braced stride may still have one unloaded foot. Bring that foot
			// in from the live pose, without reattaching it to its last distant pin.
			Foot.Weight *= T.IsSharp() ? FMath::Lerp(T.EntryWeight[Side], 1.f, T.PrepareAlpha) : T.EntryWeight[Side];
		}
		Foot.bPinned = Foot.Weight >= 0.99f;
		if (Target.bFound)
		{
			Foot.Location = Target.Location;
			Foot.Normal = Target.Normal;
			if (Foot.bPinned)
			{
				Foot.bHasLastPin = true;
				Foot.LastPinLocation = Target.Location;
				Foot.LastPinNormal = Target.Normal;
				Foot.LeashPlantDistance = -1.f;
			}
		}
	}
}

// Carry the entire authored exchange with a rigid junction, including the arc endpoints.
void URogueCharacterMoverComponent::CarryHangTransfer(const FRogueRideMotion& Motion)
{
	auto& T = HangTransfer;
	if (!T.Active())
	{
		return;
	}
	for (FTransform* Pose : { &T.WallPose, &T.RoofPose })
	{
		Pose->SetLocation(Motion.MovePoint(Pose->GetLocation()));
		Pose->SetRotation(Motion.MoveRotation(Pose->GetRotation()));
	}
	T.Crease = Motion.MovePoint(T.Crease);
	T.EntryCenter = Motion.MovePoint(T.EntryCenter);
	auto Carry = [&](FClimbHandGrip& Grip)
	{
		if (Grip.bFound)
		{
			Grip.Location = Motion.MovePoint(Grip.Location);
			Grip.Normal = Motion.Rotation.RotateVector(Grip.Normal);
		}
	};
	for (auto& Grip : T.Wall) { Carry(Grip); }
	for (auto& Grip : T.Start) { Carry(Grip); }
	for (auto& Grip : T.Roof) { Carry(Grip); }
}

void URogueCharacterMoverComponent::DrawHangTransfer() const
{
#if ENABLE_DRAW_DEBUG
	if (!RogueClimbDebug::IsOn(RogueHangTransfer::Debug))
	{
		return;
	}
	const auto& T = HangTransfer;
	auto Mark = [&](const FClimbHandGrip& Grip, FColor Color)
	{
		if (Grip.bFound)
		{
			DrawDebugSphere(GetWorld(), Grip.Location, 4.f, 10, Color, false, -1.f, 0, 1.f);
			DrawDebugLine(GetWorld(), Grip.Location, Grip.Location + Grip.Normal * 12., Color);
		}
	};
	for (const auto& Grip : T.Wall) { Mark(Grip, FColor::Green); }
	if (T.IsSharp())
	{
		const FVector Side = T.WallPose.GetRotation().GetRightVector() * 55.;
		DrawDebugLine(GetWorld(), T.Crease - Side, T.Crease + Side, FColor::White);
		for (const auto& Grip : T.Roof) { Mark(Grip, FColor::Cyan); }
	}
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const auto& Pin = GetLimbPin(Limb);
		if (Pin.Weight > 0.f)
		{
			DrawDebugSphere(GetWorld(), Pin.Location, 2.f, 8, FColor::White);
		}
	}
#endif
}
