#include "RogueCharacterMoverComponent.h"

#include "RogueClimbDebug.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "RogueGameTypes.h"
#include "RogueSurfaceQuery.h"
#include "RogueClimbOrientation.h"
#include "MoveLibrary/MovementUtils.h"
#include "RogueClimbContactMetaData.h"
#include "RogueClimbSwingTestWall.h"
#include "RogueHangTrace.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"
#include "MoverDataModelTypes.h"

namespace
{
	TAutoConsoleVariable<bool> DebugHangSwing(TEXT("game.climbing.DebugHangSwing"), false,
		TEXT("Log ride motion, simulated momentum, rig corrections and evaluated bones for moving-wall hangs. ")
		TEXT("Use the input id and rig evaluation frame to match samples. Requires game.climbing.DebugDraw."), ECVF_Cheat);

	// Both supports stay loaded while the visible hands move toward the midpoint.
	bool HasForcedHangGrip(const FClimbLimbPin& Pin)
	{
		return Pin.bPinned && !Pin.bApproaching && !Pin.bRegripSwing;
	}
}

// Report only a current sample from this particular ride. The giant's bones can move
// quite differently from the skinned triangle carrying the capsule.
bool URogueCharacterMoverComponent::GetClimbRideMotion(const USceneComponent* Source, FVector& Velocity, FVector& FilteredAcceleration) const
{
	if (!Source || (!IsClimbing() && !IsCornerTurning() && !IsMantling() && !IsMantlingDown())
		|| ForcedHang.Source.Get() != Source || ForcedHang.PreviousDt <= 0.0)
	{
		return false;
	}
	Velocity = ForcedHang.Velocity;
	FilteredAcceleration = ForcedHang.Acceleration;
	return true;
}

// Each tick, SampleClimbRide records motion before the capsule moves. RefreshForcedHang then decides
// whether to release the feet and updates wall contacts. RefreshFootProbes drives recovery from actual holds.

/**
 * Measure the surface motion that can dislodge the feet and preserve the body's momentum for swing entry.
 * 1. Discard motion history if the ride is invalid, the source changes or the time step is unreliable.
 * 2. Measure how far the ride carries the capsule center, then smooth the acceleration derived from velocity.
 *    The anchor can be picked again each tick, so comparing successive hit points could report a false jolt.
 * 3. Cache the chest and pelvis in world space. On the first sample, use ride velocity until we have two poses.
 */
void URogueCharacterMoverComponent::SampleClimbRide(const FRogueRideMotion* Motion)
{
	const auto& Settings = Profile().ForcedHang;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	USceneComponent* Source = Motion ? ClimbBodyAnchor.Ride.GetRiddenComponent() : nullptr;
	const double Dt = LastPreSimDeltaSeconds;
	if (!Settings.bEnableForcedHang || !Profile().DeadHang.bDeadHang || !Source || !Mesh || Dt <= UE_SMALL_NUMBER || Dt >= 0.1)
	{
		ForcedHang = {};
		return;
	}

	auto& State = ForcedHang;
	if (State.Source.Get() != Source)
	{
		State = {};
		State.Source = Source;
	}
	const FVector Center = GetUpdatedComponent()->GetComponentLocation();
	// A mantle moves relative to the edge. Measure the fixed lip and keep its full
	// rotation for the catch, even while the standing capsule only inherits yaw.
	const bool bMantle = IsMantling() || IsMantlingDown();
	if (bMantle)
	{
		MantleCatch.LipMotion = *Motion;
	}
	const FVector Velocity = (bMantle ? Motion->To - Motion->From : Motion->MovePoint(Center) - Center) / Dt;
	auto& Wall = State.Wall;
	// The mesh still has the last displayed pose. Take its velocity before this tick's
	// jolt, including any climb motion. These values are only used to seed the rig.
	const auto& Limbs = Profile().LimbSetup;
	const FVector Left = Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName);
	const FVector Right = Mesh->GetSocketLocation(Limbs.RightHandRootBoneName);
	const FVector Chest = (Left + Right) * 0.5 - GetUpDirection() * 7.5;
	const FVector Hip = Mesh->GetSocketLocation(Profile().GetUp.GetUpPelvisBoneName);
	if (State.PreviousDt > 0.0)
	{
		const FVector Raw = (Velocity - State.Velocity) / (0.5 * (Dt + State.PreviousDt));
		State.Acceleration = Settings.FilterAcceleration(State.Acceleration, Raw, Dt);
		Wall.ChestVelocity = (Chest - Wall.Chest) / State.PreviousDt;
		Wall.HipVelocity = (Hip - Wall.Hip) / State.PreviousDt;
		if (HasForcedHangCatch())
		{
			// The sampled pose and pin travel are both from the previous tick, before today's carry.
			const FVector Pivot = (LeftHandPin.Location + RightHandPin.Location) * 0.5;
			const FVector PivotVelocity = (Wall.LeftTravel + Wall.RightTravel) * (0.5 / State.PreviousDt);
			auto TangentSpeed = [&](const FVector& Point, const FVector& Speed)
			{
				return FVector::VectorPlaneProject(Speed - PivotVelocity, (Point - Pivot).GetSafeNormal()).Size();
			};
			State.SwingSpeed = FMath::Max(TangentSpeed(Chest, Wall.ChestVelocity), TangentSpeed(Hip, Wall.HipVelocity));

			// Compare the last displayed shoulders to a wall-facing pair tilted
			// along the same rod. A sideways swing by itself is not a turn.
			const FVector Up = GetUpDirection();
			const FVector Axis = (Pivot - (Left + Right) * 0.5).GetSafeNormal();
			const FVector Across = FVector::VectorPlaneProject(Right - Left, Axis).GetSafeNormal();
			const FVector WallRight = HangRecoveryRight();
			if (State.Phase != EForcedHangPhase::Recovering && !Across.IsZero() && !WallRight.IsZero() && !Axis.IsZero())
			{
				const FVector Goal = FQuat::FindBetweenNormals(Up, Axis).RotateVector(WallRight);
				const double Error = FMath::Atan2(Axis | (Across ^ Goal), Across | Goal);
				State.FacingRate = State.bHasFacing ? FMath::FindDeltaAngleRadians(Error, State.FacingError) / State.PreviousDt : 0.;
				State.FacingError = Error;
				State.bHasFacing = true;
			}
			else
			{
				State.bHasFacing = false;
			}
		}
	}
	else
	{
		Wall.ChestVelocity = Wall.HipVelocity = Velocity;
	}
	// The wall has moved but the capsule and evaluated bones still belong to the last sample.
	// Pair them with that sample before issuing a new ID for the incoming ride and rig evaluation.
	if (RogueClimbDebug::IsOn(DebugHangSwing))
	{
		using namespace RogueHangTrace;
		if (Wall.TraceId)
		{
			UE_LOG(LogTemp, Log, TEXT("[HangPose] id=%u forced=%d start=%d recovery=%d alpha=%.5f grip=%.5f mode=%s phase=%s ")
				TEXT("capsule=%s capsuleQ=%s chest=%s hip=%s hipQ=%s chestV=%s hipV=%s targetL=%s targetR=%s palmL=%s palmR=%s poseHipCS=%s ")
				TEXT("facingErrorDeg=%.2f effortTime=%.3f support=%.3f"),
				Wall.TraceId, Wall.bForced, Wall.bStarting, State.IsWallRecovery(), DeadHangAlpha, State.RestGripProgress,
				*GetMovementModeName().ToString(), State.PhaseName(),
				*Vec(Center), *Quat(GetUpdatedComponent()->GetComponentQuat()), *Vec(Chest), *Vec(Hip),
				*Quat(Mesh->GetSocketQuaternion(Profile().GetUp.GetUpPelvisBoneName)), *Vec(Wall.ChestVelocity), *Vec(Wall.HipVelocity),
				*Vec(LeftHandPin.DisplayedWorld), *Vec(RightHandPin.DisplayedWorld),
				*Vec(Mesh->GetSocketLocation(Limbs.LeftHandSocketName)), *Vec(Mesh->GetSocketLocation(Limbs.RightHandSocketName)),
				*Vec(Mesh->GetComponentTransform().InverseTransformPositionNoScale(Hip)),
				FMath::RadiansToDegrees(State.FacingError), Wall.Turn.Elapsed, Wall.Turn.RightLoad());
		}
		static uint32 NextId = 0;
		Wall.TraceId = ++NextId;
		const auto* Station = Cast<ARogueClimbSwingTestWall>(Source->GetOwner());
		UE_LOG(LogTemp, Log, TEXT("[HangRide] id=%u actor=%u source=%u frame=%llu key=%d dt=%.7f base=%s baseQ=%s rideV=%s rideA=%s"),
			Wall.TraceId, GetUniqueID(), Source->GetUniqueID(), GFrameCounter, Station ? Station->GetActiveCase() : 0, Dt,
			*Vec(Source->GetComponentLocation()), *Quat(Source->GetComponentQuat()), *Vec(Velocity), *Vec(State.Acceleration));
	}
	else
	{
		Wall.TraceId = 0;
	}
	Wall.bStarting = false;
	Wall.TravelSeconds = Dt;
	Wall.LeftTravel = Wall.RightTravel = FVector::ZeroVector;
	Wall.Chest = Chest;
	Wall.Hip = Hip;
	State.Velocity = Velocity;
	State.PreviousDt = Dt;
}

/**
 * Cover the whole swing around the grips without widening the map that decides holds and recovery.
 * 1. Carry a rigid grid with its base. Rebuild on skin because it can bend away from the hands.
 * 2. March from the grip midpoint across every row, without searching for a lip or a second foothold.
 * 3. If no seed can be found, keep the normal climb map as a fallback for this tick.
 */
const FClimbSurfaceMap& URogueCharacterMoverComponent::RefreshHangContactMap()
{
	if (!HasForcedHangCatch() || ForcedHang.bCornerRest)
	{
		return ClimbSurfaceMap;
	}

	FClimbSurfaceMap& Map = ForcedHang.ContactMap;
	const FVector Pivot = (LeftHandPin.Location + RightHandPin.Location) * 0.5;
	const FVector Normal = (LeftHandPin.Normal + RightHandPin.Normal).GetSafeNormal(UE_SMALL_NUMBER, ClimbDominantSurfaceNormalCache.GetSafeNormal());
	const double Extent = FMath::Max(1.f, Profile().ForcedHang.ContactMapHalfExtent);
	if (ClimbBodyAnchor.Ride.IsMover() && Map.bValid && Map.StartCell != INDEX_NONE
		&& FMath::IsNearlyEqual(Map.Max.X, Extent) && Map.Origin.Equals(Pivot, 0.5) && Map.Normal.Equals(Normal, 0.01))
	{
		return Map;
	}

	const auto& Surface = Profile().SurfaceMap;
	FClimbSurfaceMapBuildSettings Grid;
	Grid.Columns = Grid.Rows = 13; // Odd count puts a sample at the pivot and bounds the trace cost.
	Grid.Min = FVector2D(-Extent, -Extent);
	Grid.Max = FVector2D(Extent, Extent);
	Grid.FrontReach = Surface.ClimbSurfaceMapFrontReach;
	Grid.BackReach = Surface.ClimbSurfaceMapBackReach;
	FClimbSurfaceMapSeedRows Seeds;
	Seeds.HandHeight = Seeds.FeetHeight = 0.0; // Coincident rows disable the separate feet seed.
	Seeds.SideCells = Surface.ClimbSurfaceMapSeedSideCells;
	TraceClimbSurfaceMap(Map, Pivot, Normal, Grid, Seeds);
	return Map.bValid && Map.StartCell != INDEX_NONE ? Map : ClimbSurfaceMap;
}

/**
 * Sample three tangent planes once on the game thread for both ceiling and forced hangs.
 * 1. Only real map coverage blocks the body. Retain the dominant plane for the recovery estimate.
 * 2. Allow for the pelvis radius and the natural clearance of a vertical hang under an overhang.
 * 3. Only a return to a brace requires the hips to be within reach of the wall.
 */
void URogueCharacterMoverComponent::UpdateHangContacts()
{
	const auto& Settings = Profile().ForcedHang;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		ForcedHang.bPelvisNearWall = false;
		ForcedHang.Wall.ChestContact = {};
		ForcedHang.Wall.AbdomenContact = {};
		ForcedHang.Wall.HipContact = {};
		return;
	}
	const auto* Constraints = CacheOwnerCharacter->FindComponentByClass<URogueHangConstraintComponent>();
	if (!Constraints)
	{
		Constraints = GetDefault<URogueHangConstraintComponent>();
	}
	const auto& Limbs = Profile().LimbSetup;
	const FClimbSurfaceMap& Map = RefreshHangContactMap();
	if (HasForcedHangCatch() && !ForcedHang.bCornerRest)
	{
		DrawClimbSurfaceMapDebug(Map, bClimbMapSeedRowsFromIdleClip);
	}
	auto Sample = [this, &Map](FRogueHangContact& Contact, const FVector& Center, float Radius)
	{
		Contact.bConstrain = false;
		Contact.Radius = Radius;
		Contact.Point = ClimbDominantSurfaceLocationCache;
		Contact.Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
		if (ForcedHang.bCornerRest)
		{
			// Use the nearer face of the crease. A single flat map across a corner would block empty space.
			const FVector FromEdge = Center - CornerTurn.CornerPoint;
			const bool bInner = CornerTurn.Type == ERogueClimbCornerType::Inner;
			const bool bOld = (FromEdge | CornerTurn.OldWallNormal) > (FromEdge | CornerTurn.NewWallNormal);
			Contact.Normal = bOld != bInner ? CornerTurn.OldWallNormal : CornerTurn.NewWallNormal;
			Contact.Point = CornerTurn.CornerPoint;
			Contact.bConstrain = Radius > 0.f;
			return;
		}
		FVector2D UV;
		FVector Point, Normal;
		double Coverage = 0.0;
		if (Radius > 0.f && Map.Locate(Center, UV)
			&& UV.X >= Map.Min.X && UV.X <= Map.Max.X
			&& UV.Y >= Map.Min.Y && UV.Y <= Map.Max.Y
			&& Map.Sample(UV, Point, Normal, &Coverage) && Coverage >= 0.5
			&& (Normal | Contact.Normal) > 0.0)
		{
			Contact.bConstrain = true;
			Contact.Point = Point;
			Contact.Normal = Normal.GetSafeNormal();
		}
	};
	auto& Wall = ForcedHang.Wall;
	const FVector Chest = HangVisualBeforeRebase.IsSet() ? Wall.Chest : (Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName)
		+ Mesh->GetSocketLocation(Limbs.RightHandRootBoneName)) * 0.5 - GetUpDirection() * 7.5;
	const FVector Hip = HangVisualBeforeRebase.IsSet() ? Wall.Hip : Mesh->GetSocketLocation(Profile().GetUp.GetUpPelvisBoneName);
	Wall.Limits = Constraints->Limits;
	Sample(Wall.ChestContact, Chest, Constraints->ChestRadius);
	Sample(Wall.AbdomenContact, (Chest + Hip) * 0.5, Constraints->AbdomenRadius);
	Sample(Wall.HipContact, Hip, Constraints->PelvisRadius);

	if (!Wall.bForced)
	{
		return;
	}
	// A roof can stop rotating while the new wall still overhangs. Even at rest
	// the hips are then clear of the wall. Only the extra outward swing should
	// delay the first foothold. On a vertical wall the radius is the full allowance.
	const FVector Pivot = (LeftHandPin.Location + RightHandPin.Location) * 0.5;
	const FVector Up = GetUpDirection();
	const FVector Normal = Wall.HipContact.Normal;
	const double Drop = FMath::Max(0., (Pivot - Hip) | Up);
	const double RestDistance = Drop * FMath::Max(0., -(Normal | Up));
	const double Distance = (Hip - Wall.HipContact.Point) | Normal;
	ForcedHang.bPelvisNearWall = Distance <= FMath::Max(double(Constraints->PelvisRadius), RestDistance) + Settings.RecoveryGap;
}

/**
 * During mantle up, place the hands from the selected rest. During mantle down,
 * reverse that calculation and hang the rest under the two carried lip grips.
 * Check both palms before cancelling root motion, then ease the mesh into the catch.
 */
bool URogueCharacterMoverComponent::CatchMantle()
{
	const bool bDown = IsMantlingDown();
	UAnimInstance* Anim = CacheOwnerCharacter->GetMesh()->GetAnimInstance();
	UAnimMontage* Montage = bDown ? GetMantleDownMontage() : GetMantleMontage();
	const auto& Rest = MantleCatch.Support();
	const FVector N = -Rest.GetUnitAxis(EAxis::X);
	const FVector Up = Rest.GetUnitAxis(EAxis::Z);
	const auto& Hands = Profile().HandIK;
	FVector HalfGrip = FVector::ZeroVector;
	if (bDown)
	{
		// A banked ledge can put one palm above the edge. Trace just inside the lip
		// and space the hands along the intersection of the wall and the top.
		FVector Across = Rest.GetUnitAxis(EAxis::Y);
		const FVector Inside = Rest.GetLocation() - N * 1.0;
		FHitResult Top;
		if (RogueSurfaceQuery::LineTraceSingle(GetWorld(), Top, Inside + Up * Hands.HandProbeBackoff,
			Inside - Up * Hands.HandProbeReach, CLIMB_CHANNEL, ClimbQueryParams) && !Top.bStartPenetrating
			&& Top.GetComponent() == MantleLipHit.GetComponent() && (Top.ImpactNormal | Up) > 0.3)
		{
			Across = FVector::CrossProduct(N, Top.ImpactNormal).GetSafeNormal();
		}
		HalfGrip = Across * (0.5 * FMath::Max(0.f, Profile().ForcedHang.GripSpacing));
	}

	const FTransform Visual = GetBaseVisualComponentTransform();
	FVector Surface = bDown ? FVector::ZeroVector : Rest.GetLocation();
	// Only the mantle-up wall start can have an idle plant above the lip.
	// Keep the lip grips at the edge even when the normal hand row searches much lower.
	const float Search = bDown || MantleCatch.bOnTop ? 0.f : Profile().Detection.ClimbHandRowLipSearch;
	FClimbHandGrip Grips[RogueClimbLimb::Count];
	for (int32 Limb : { RogueClimbLimb::LeftHand, RogueClimbLimb::RightHand })
	{
		const auto* Idle = GetLimbContact(Profile().BracedClimbing.ClimbIdleClip, GetLimbStanceCurveName(Limb));
		if (!Idle || Idle->Plants.IsEmpty())
		{
			return false;
		}
		const FVector Local = Visual.TransformPosition(Idle->Plants[0].Landing.GetLocation());
		const FVector Offset = FVector::VectorPlaneProject(Rest.TransformVector(Local), N);
		const FVector LipOffset = Limb == RogueClimbLimb::LeftHand ? -HalfGrip : HalfGrip;
		const FVector Target = Rest.GetLocation() + (bDown ? LipOffset : Offset);
		auto& Grip = Grips[Limb];
		for (float Drop = 0.f; Drop <= Search; Drop += 5.f)
		{
			const FVector Point = Target - Up * Drop;
			FHitResult Hit;
			if (RogueSurfaceQuery::LineTraceSingle(GetWorld(), Hit, Point + N * Hands.HandProbeBackoff,
				Point - N * Hands.HandProbeReach, CLIMB_CHANNEL, ClimbQueryParams) && !Hit.bStartPenetrating
				&& Hit.GetComponent() == MantleLipHit.GetComponent() && (Hit.ImpactNormal | N) > 0.3)
			{
				Grip = { true, Hit.ImpactPoint, Hit.ImpactNormal };
				break;
			}
		}
		if (!Grip.bFound)
		{
			return false;
		}
		if (bDown)
		{
			// Same idle-hand midpoint as PrepareForcedHangRecovery, even for asymmetric idle poses.
			Surface += (Grip.Location - Offset) * 0.5;
		}
	}

	const FTransform Pose(Rest.GetRotation(), Surface + N * GetClimbStandoff());
	const FTransform Before = GetUpdatedComponent()->GetComponentTransform();
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
	{
		const double Shift = FVector::Dist(Before.GetLocation(), Pose.GetLocation());
		if (bDown)
		{
			UE_LOG(LogTemp, Log, TEXT("[ForcedHang] mantle down %.3fs -> lip %s, capsule shift %.1f cm"),
				Anim->Montage_GetPosition(Montage), *Rest.GetLocation().ToCompactString(), Shift);
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("[ForcedHang] mantle up %.3fs (commit %.3fs) -> %s, capsule shift %.1f cm"),
				Anim->Montage_GetPosition(Montage), MantleCatch.FirstWarpEnd, MantleCatch.bOnTop ? TEXT("top") : TEXT("wall"), Shift);
		}
	}
	// Mover's anim-root-motion move checks Montage_IsPlaying before extracting a delta.
	// Stopping this instance leaves a short visual blend without another warped step.
	SecureForcedHangGrips(Grips);
	Anim->Montage_Stop(Profile().ForcedHang.RestGripBlendTime, Montage);
	ClimbSurfaceMap.bValid = false;
	ClimbSurfaceWarpWeight = 0.f;
	PlaceHangFrame(Pose, Surface);
	bClimbCarriedThisTick = true;
	AddClimbVisualEase(Before.GetRelativeTransform(Pose), Before.GetLocation() - Pose.GetLocation());
	ApplyClimbVisualEase();
	return true;
}

/**
 * Resolve both palms at the committed corner rest before changing the turn.
 * R0 and R2 use a normal idle on their own faces. R1 spans two surfaces, so
 * use the corner clip's planted contacts and keep all three ride anchors live.
 */
bool URogueCharacterMoverComponent::CatchCornerRest(RogueCornerRide::Type Spot)
{
	const bool bMiddle = Spot == RogueCornerRide::Crease;
	const bool bEnd = Spot == RogueCornerRide::NewFace;
	const FTransform& Pose = CornerTurn.RestPose(Spot);
	const FVector N = -Pose.GetRotation().GetForwardVector();
	const FVector Plane = bMiddle ? CornerTurn.CornerPoint : bEnd ? CornerTurn.NewWallLocation : CornerTurn.OldWallLocation;
	const auto& Hands = Profile().HandIK;
	const FTransform Mesh = GetBaseVisualComponentTransform() * Pose;
	FClimbHandGrip Grips[RogueClimbLimb::Count];
	for (int32 Limb : { RogueClimbLimb::LeftHand, RogueClimbLimb::RightHand })
	{
		const FName Curve = GetLimbStanceCurveName(Limb);
		auto& Grip = Grips[Limb];
		if (bMiddle && CornerTurn.bContactFrameValid)
		{
			const auto* Contact = GetLimbContact(CornerTurn.Animation, Curve);
			const auto* Plant = Contact ? FindCornerTurnPlant(*Contact, CornerTurn.RestTimes[1]) : nullptr;
			if (Plant)
			{
				const auto Hold = PredictCornerHold(Limb, *Plant, true, false);
				Grip.bFound = Hold.bFound;
				Grip.Location = Hold.Location;
				Grip.Normal = Hold.Normal;
			}
		}
		if (!Grip.bFound)
		{
			const auto* Idle = GetLimbContact(Profile().BracedClimbing.ClimbIdleClip, Curve);
			if (!Idle || Idle->Plants.IsEmpty())
			{
				return false;
			}
			const FVector Palm = Mesh.TransformPosition(Idle->Plants[0].Landing.GetLocation());
			const bool bNewSide = (Limb == RogueClimbLimb::RightHand) == (CornerTurn.Side > 0.f);
			const FVector Face = bMiddle ? (bNewSide ? CornerTurn.NewWallNormal : CornerTurn.OldWallNormal) : N;
			const FVector Point = FVector::PointPlaneProject(Palm, Plane, Face);
			Grip = ProbeContactToward(Point, Face, Plane, Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff);
		}
		if (!Grip.bFound)
		{
			return false;
		}
	}

	// Capture the displayed palms and rigid carry before relocating the capsule.
	SecureForcedHangGrips(Grips);
	ForcedHang.bCornerRest = bMiddle;
	ClimbSurfaceMap.bValid = false;
	PlaceHangFrame(Pose, bMiddle ? Pose.GetLocation() - N * GetClimbStandoff() : Plane);
	if (bMiddle)
	{
		CornerTurn.Playhead = CornerTurn.RestTimes[1];
		CornerTurn.bHolding = true;
		RefreshForcedCornerFrame();
	}
	else
	{
		FinishCornerTurn(bEnd);
	}
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
	{
		UE_LOG(LogTemp, Log, TEXT("[ForcedHang] corner rest R%d"), static_cast<int32>(Spot));
	}
	return true;
}

// The crease has no continuous hand row on a single face. Follow its carried
// bisector until the corner evaluator can resume ownership of the two contacts.
void URogueCharacterMoverComponent::RefreshForcedCornerFrame()
{
	const FTransform& Rest = CornerTurn.StrikeTarget[0];
	const FVector N = -Rest.GetRotation().GetForwardVector();
	ClimbFrameLocation = ClimbDominantSurfaceLocationCache = Rest.GetLocation() - N * GetClimbStandoff();
	ClimbFrameNormal = ClimbDominantSurfaceNormalCache = N;
	ClimbUp = Rest.GetRotation().GetUpVector();
	bClimbUpValid = bClimbFrameValid = true;
	bCanClimb = ForcedHang.Source.IsValid() || ForcedHang.bReturningToCorner;
	bCanMoveOnWall = bClimbMapHeld = ClimbSurfaceMap.bValid = false;
	ClimbSurfaceWarpWeight = 0.f;
}

// Move the navigation frame only after validating the whole pose. Preserve the simulated
// world positions and the ride's measured velocity across this change of capsule coordinates.
void URogueCharacterMoverComponent::PlaceHangFrame(const FTransform& Pose, const FVector& Surface)
{
	const FTransform Before = GetUpdatedComponent()->GetComponentTransform();
	if ((HasForcedHangCatch() || HangTransfer.Active()) && CacheOwnerCharacter && CacheOwnerCharacter->GetMesh()
		&& !Pose.EqualsNoScale(Before, 0.001) && !HangVisualBeforeRebase.IsSet())
	{
		HangVisualBeforeRebase = CacheOwnerCharacter->GetMesh()->GetComponentTransform();
		FVector BoomLocal = ClimbCameraBoomBaseLocation;
		if (Profile().Capsule.bClimbCameraKeepsWalkingHeight)
		{
			BoomLocal.Z -= ClimbCapsuleShift;
		}
		AddClimbVisualEase(FTransform::Identity, Before.TransformPosition(BoomLocal) - Pose.TransformPosition(BoomLocal));
	}
	FHitResult Hit;
	UMovementUtils::TrySafeMoveUpdatedComponentNoMovementRecord(FMovingComponentSet(this),
		Pose.GetLocation() - GetUpdatedComponent()->GetComponentLocation(), Pose.GetRotation(), false, Hit, ETeleportType::None);
	ClimbFrameNormal = ClimbDominantSurfaceNormalCache = -Pose.GetRotation().GetForwardVector();
	ClimbFrameLocation = ClimbDominantSurfaceLocationCache = Surface;
	ClimbUp = Pose.GetRotation().GetUpVector();
	ClimbReferenceUp = GetUpDirection();
	bClimbUpValid = bClimbFrameValid = true;
	ClimbStepClearance = ClimbUpRollDegrees = ClimbUpGravityRollDegrees = 0.f;
	bClimbMapHeld = bClimbWaitingForTurn = false;
}

/**
 * Find a new rest from the carried grips once the ride and body are quiet.
 * 1. Classify the live surface. Preserve heading on horizontal faces, use gravity on walls.
 * 2. On supported ground, retain both grips until a new input starts the get-up.
 * 3. Return ceiling support to the arms, or let the wall probes choose between bracing and dangling.
 */
bool URogueCharacterMoverComponent::PrepareForcedHangRecovery(bool bGroundHold, bool bGetUpPressed)
{
	if (ForcedHang.bCornerRest)
	{
		if (NeedsHangReorientation())
		{
			return false;
		}
		// Refresh the two faces after deformation. A lost crease can still have a usable face.
		if (CatchCornerRest(RogueCornerRide::Crease))
		{
			for (int32 Limb : { RogueClimbLimb::LeftFoot, RogueClimbLimb::RightFoot })
			{
				const auto* Contact = GetLimbContact(CornerTurn.Animation, GetLimbStanceCurveName(Limb));
				const auto* Plant = Contact ? FindCornerTurnPlant(*Contact, CornerTurn.RestTimes[1]) : nullptr;
				if (CornerTurn.bContactFrameValid && Plant)
				{
					// The turn was paused while its anchors moved. The same clip plant can
					// now be meters from its cached world target. Give IK this exact trace.
					auto& Hold = CornerTurn.Predicted[Limb];
					Hold = PredictCornerHold(Limb, *Plant, false, false);
					Hold.Plant = static_cast<int32>(Plant - Contact->Plants.GetData());
					ForcedHang.bCornerFootHanging[Limb] = !Hold.bFound;
				}
			}
			ForcedHang.Destination = EHangReturn::Corner;
			return true;
		}
		if (!CatchCornerRest(RogueCornerRide::Start)
			&& !(CornerTurn.bEndReady && CatchCornerRest(RogueCornerRide::NewFace)))
		{
			bCanClimb = false;
			return false;
		}
	}
	const auto& Ceiling = Profile().Ceiling;
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	const double UpDot = N | GetUpDirection();
	const bool bRoof = CanClimbCeilings() && Ceiling.bClimbSuspendedIdle && RogueClimbOrientation::IsCeiling(
		UpDot, bClimbOnCeiling, Ceiling.ClimbCeilingSlopeDegrees, Ceiling.ClimbCeilingHysteresisDegrees);
	const bool bWalkable = Profile().GetUp.GetUpMontage && UpDot >= GetMantleWalkableDot();
	// Match the get-up hysteresis. A settled rider can stay put until the floor stops being walkable.
	const bool bGround = bWalkable && (bGroundHold
		|| UpDot >= FMath::Cos(FMath::DegreesToRadians(static_cast<double>(Profile().GetUp.GetUpLieSlopeDegrees))));
	if (N.IsZero() || (!bWalkable && !IsClimbableLean(N, true)))
	{
		return false;
	}
	if (!bGround && NeedsHangReorientation())
	{
		return false;
	}

	// Keep the original hand anchors, rod and swing alive. Recheck support as
	// the base moves, and measure the actual pelvis again on the release tick.
	const auto& Floor = ForcedHang.Wall.HipContact;
	if (bGround && Floor.bConstrain && (Floor.Normal | GetUpDirection()) >= GetMantleWalkableDot())
	{
		// A failed placement leaves the same loaded grips available for another press.
		// Never rebuild a braced idle between a supported landing and its get-up.
		ForcedHang.Phase = EForcedHangPhase::GroundHold;
		if (!bGroundHold || !bGetUpPressed)
		{
			return false;
		}
		FVector Head, Pelvis;
		bool bFaceUp = false;
		return SampleGroundLanding(N, Head, Pelvis, bFaceUp)
			&& TryPlaceHangRest(EHangReturn::Ground, Head, &Pelvis, bFaceUp);
	}
	const FVector Up = bRoof || bGround ? GetClimbWallUp(N) : FVector::VectorPlaneProject(GetUpDirection(), N).GetSafeNormal();
	const EHangReturn Rest = bRoof ? EHangReturn::Ceiling : bGround ? EHangReturn::Ground : EHangReturn::Wall;
	return !Up.IsZero() && TryPlaceHangRest(Rest, Up);
}

// Validate the capsule, map and contacts before changing the carried pose.
bool URogueCharacterMoverComponent::TryPlaceHangRest(EHangReturn Destination, const FVector& Up, const FVector* GroundPelvis, bool bFaceUp)
{
	const bool bGround = Destination == EHangReturn::Ground;
	const bool bRoof = Destination == EHangReturn::Ceiling;
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	const FVector Mid = (LeftHandPin.Location + RightHandPin.Location) * 0.5;
	const FQuat Rotation = FRotationMatrix::MakeFromZX(Up, -N).ToQuat();
	const FTransform Visual = GetBaseVisualComponentTransform();
	auto HandOffset = [&](int32 Limb)
	{
		const auto* Contact = GetLimbContact(Profile().BracedClimbing.ClimbIdleClip, GetLimbStanceCurveName(Limb));
		if (Contact && !Contact->Plants.IsEmpty())
		{
			const FVector Local = Visual.TransformPosition(Contact->Plants[0].Landing.GetLocation());
			return FVector::VectorPlaneProject(Rotation.RotateVector(Local), N);
		}
		return FVector::VectorPlaneProject(GetLimbPin(Limb).Location - GetUpdatedComponent()->GetComponentLocation(), N);
	};
	const FVector Left = GroundPelvis ? FVector::ZeroVector : HandOffset(RogueClimbLimb::LeftHand);
	const FVector Right = GroundPelvis ? FVector::ZeroVector : HandOffset(RogueClimbLimb::RightHand);
	// A grip release keeps the displayed pelvis on its original side of the hands.
	FVector Surface = GroundPelvis ? FVector::PointPlaneProject(*GroundPelvis, Mid, N) : Mid - (Left + Right) * 0.5;
	FVector Center = bRoof ? GetUpdatedComponent()->GetComponentLocation() : Surface + N * GetClimbStandoff();
	if (!FitClimbCapsulePushedOut(Center, Rotation, N))
	{
		return false;
	}

	FClimbSurfaceMap Candidate;
	{
		TGuardValue<FVector> TestUp(ClimbUp, Up);
		TGuardValue<bool> UseFrame(bClimbUpValid, true);
		BuildClimbSurfaceMap(Candidate, Center, N, GroundPelvis ? Surface : Mid, false);
	}
	const auto& Detection = Profile().Detection;
	if (!Candidate.bValid || Candidate.CountHandRowCells(Detection.ClimbHandWindowHalfWidth) < Detection.ClimbHandRowMinCells)
	{
		return false;
	}
	if (bGround)
	{
		FVector2D UV;
		FVector Point, Normal;
		double Coverage = 0.0;
		if (!Candidate.Locate(Center, UV) || !Candidate.Sample(UV, Point, Normal, &Coverage)
			|| Coverage < 0.5 || (Normal | GetUpDirection()) < GetMantleWalkableDot())
		{
			return false;
		}
		if (GroundPelvis)
		{
			Surface = Point;
			if (!BeginGroundGripRelease(FTransform(Rotation, Center, GetUpdatedComponent()->GetComponentScale()), Surface, bFaceUp))
			{
				return false;
			}
		}
	}

	if (!bRoof && !GroundPelvis)
	{
		const auto& Hands = Profile().HandIK;
		FClimbHandGrip Grips[RogueClimbLimb::Count];
		for (int32 Limb : { RogueClimbLimb::LeftHand, RogueClimbLimb::RightHand })
		{
			const FVector Target = Surface + (Limb == RogueClimbLimb::LeftHand ? Left : Right);
			Grips[Limb] = ProbeContactToward(Target, N, Mid, Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff);
			if (!Grips[Limb].bFound)
			{
				return false;
			}
		}
		SecureForcedHangGrips(Grips);
	}

	if (!bRoof) { bHangFacingReversed = false; }
	PlaceHangFrame(FTransform(Rotation, Center), GroundPelvis ? Surface : Mid);
	ClimbSurfaceMap = MoveTemp(Candidate);
	RefreshClimbFrame();
	auto& State = ForcedHang;
	State.Destination = Destination;
	bClimbOnCeiling = bHangControlsMove = State.Wall.bCeilingCatch = bRoof;
	State.Wall.bForced = !bRoof;
	State.Wall.RodWeight = State.CeilingBlend = bRoof ? 1.f : 0.f;
	return true;
}

// Close the hands from their carried positions on a second jolt or lost foothold, keeping both anchors.
void URogueCharacterMoverComponent::InterruptForcedHangRecovery()
{
	CancelGroundGripRelease();
	if (ForcedHang.Phase == EForcedHangPhase::Reorienting || ForcedHang.IsWallRecovery() || ForcedHang.Retreat.bActive)
	{
		// Restore both supports immediately. The visible hands close from their
		// current positions while the rig carries the turn's angular momentum.
		ForcedHang.Wall.Turn = {};
		ForcedHang.Retreat = {};
		ForcedHang.Phase = EForcedHangPhase::Swinging;
		ForcedHang.Destination = EHangReturn::None;
		ForcedHang.SettledTime = 0.0;
		// The suspended rig adds the moving split after Mover publishes the center.
		// Restart from the last evaluated palms so a second jolt never stacks them.
		const USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
		LeftHandPin.RegripSwingFrom = Mesh->GetSocketLocation(GetLimbReachTipName(RogueClimbLimb::LeftHand));
		RightHandPin.RegripSwingFrom = Mesh->GetSocketLocation(GetLimbReachTipName(RogueClimbLimb::RightHand));
		ForcedHang.RestGripProgress = 0.f;
	}
}

/**
 * Coordinate the return to braced climbing after RefreshFootProbes checks both feet.
 * 1. Classify foot purchase at the new pose. Losing the last hold during a brace requires another evaluation.
 * 2. Capture each returning leg's current pose and weight. A late foothold can join independently.
 * 3. Let the limb sequence drive the brace after pin resolution, or use the original timed blend.
 */
void URogueCharacterMoverComponent::UpdateForcedHangRecovery(bool bLeftWasHanging, bool bRightWasHanging)
{
	auto& State = ForcedHang;
	if (State.Destination == EHangReturn::Wall || State.Destination == EHangReturn::LowerBody)
	{
		if (State.IsWallRecovery() && bLowerBodyHanging != (State.Destination == EHangReturn::LowerBody))
		{
			InterruptForcedHangRecovery();
			return;
		}
		State.Destination = bLowerBodyHanging ? EHangReturn::LowerBody : EHangReturn::Wall;
		if (!bLowerBodyHanging && !State.IsWallRecovery() && !State.bPelvisNearWall)
		{
			LeftFootProbe.bHanging = RightFootProbe.bHanging = bLowerBodyHanging = true;
			return;
		}
	}

	const auto& Settings = Profile().ForcedHang;
	const bool bStarting = !State.IsWallRecovery();
	if (bStarting)
	{
		State.Phase = EForcedHangPhase::Recovering;
		State.RecoveryStartAlpha = DeadHangAlpha;
		State.RecoveryTime = 0.0;
		State.RecoveryProgress = 0.f;
		if (Settings.bUseLimbRecovery && State.Destination != EHangReturn::Ground)
		{
			BeginHangRetreat();
		}
	}
	const float Previous = State.RecoveryProgress;
	if (!State.Retreat.bActive)
	{
		// The press has committed the get-up. Release both grips over its own
		// blend-in and start root motion as soon as the clip has full weight.
		const float Duration = GroundReleaseMontage ? GroundReleaseMontage->GetBlendInArgs().BlendTime : Settings.RecoveryDuration;
		State.RecoveryTime = Duration > 0.f
			? FMath::Min(1.0, State.RecoveryTime + static_cast<double>(LastPreSimDeltaSeconds) / Duration) : 1.0;
		// The montage slot blends the loaded pose out. Fading the rig under
		// that blend would turn the torso through an upright pose a second time.
		if (GroundReleaseMontage)
		{
			State.RecoveryProgress = State.RecoveryTime >= 1. ? 1.f : 0.f;
			return;
		}
		const float Time = static_cast<float>(State.RecoveryTime);
		const FRichCurve* Curve = Settings.RecoveryCurve.GetRichCurveConst();
		const float Progress = Curve->GetNumKeys() > 0
			? FMath::Clamp(Curve->Eval(Time), 0.f, 1.f) : FMath::SmoothStep(0.f, 1.f, Time);
		State.RecoveryProgress = Time >= 1.f ? 1.f : Progress;
	}

	// A late foot joins from its current pose. The sequencer gives it a full arc.
	// In the timed blend it uses the remainder of the recovery curve.
	for (int32 Limb : { RogueClimbLimb::LeftFoot, RogueClimbLimb::RightFoot })
	{
		if (IsFootHanging(Limb))
		{
			continue;
		}
		auto& Foot = State.Feet[Limb];
		if (bStarting || (Limb == RogueClimbLimb::LeftFoot ? bLeftWasHanging : bRightWasHanging))
		{
			const auto& Pin = GetLimbPin(Limb);
			Foot.StartHangAlpha = Pin.HangAlpha;
			Foot.StartWeight = Pin.Weight;
			Foot.JoinedAt = Previous;
		}
		if (!State.Retreat.bActive)
		{
			Foot.Progress = Foot.JoinedAt < 1.f
				? FMath::Max(0.f, (State.RecoveryProgress - Foot.JoinedAt) / (1.f - Foot.JoinedAt)) : 1.f;
		}
	}
}

/**
 * Choose the same grip as a release from idle, even halfway through a wide stride.
 * 1. Project the idle clip's baked plant onto the live wall at the current capsule position.
 * 2. If the plant is over a gap or missing, keep a nearby grip or finish a nearby approach.
 * 3. Otherwise search around the palm, then try the last reachable hold.
 */
bool URogueCharacterMoverComponent::FindForcedHangGrip(int32 Limb, FClimbHandGrip& OutGrip) const
{
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
	if (IsLowerBodyHanging() && HasForcedHangGrip(GetLimbPin(Limb)) && ClimbLastMoveInput.IsNearlyZero())
	{
		OutGrip = {};
		return true;
	}
	const auto& Hands = Profile().HandIK;
	const FVector WallNormal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const auto* Contact = GetLimbContact(Profile().BracedClimbing.ClimbIdleClip, GetLimbStanceCurveName(Limb));
	if (Contact && !Contact->Plants.IsEmpty())
	{
		// The idle clip holds one plant per hand for the whole loop. The shoulder is still
		// in the stride pose here, so let the idle plant define where the arm will settle.
		OutGrip = ResolvePlantTarget(Contact->Plants[0], Limb, Mesh->GetComponentTransform(), WallNormal,
			ClimbDominantSurfaceLocationCache, Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff);
		if (OutGrip.bFound)
		{
			return true;
		}
	}

	const float Offset = Profile().LimbIK.LimbPinSurfaceOffset;
	const auto& Pin = GetLimbPin(Limb);
	const FVector Palm = Mesh->GetSocketLocation(GetLimbReachTipName(Limb));
	// A stance marker can lock the next target while the visible hand is still far from it.
	// Leave a planted hand alone. An empty OutGrip means there is no replacement to apply.
	const bool bNear = FVector::DistSquared(Palm, Pin.Location + Pin.Normal * Offset) <= FMath::Square(Hands.HandProbeRadius);
	if (bNear && HasForcedHangGrip(Pin))
	{
		OutGrip = {};
		return true;
	}

	const FVector Shoulder = Mesh->GetBoneLocation(GetLimbRootBoneName(Limb));
	const float Reach = GetLimbReachLength(Mesh, Limb);
	auto TryGrip = [&](const FVector& Point, const FVector& Normal)
	{
		const FClimbHandGrip Grip = ProbeContactToward(Point, Normal, Point,
			Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff);
		if (!Grip.bFound || FVector::DistSquared(Shoulder, Grip.Location + Grip.Normal * Offset) > FMath::Square(Reach))
		{
			return false;
		}
		OutGrip = Grip;
		return true;
	};

	if (bNear && (Pin.bApproaching || Pin.bRegripSwing) && TryGrip(Pin.Location, Pin.Normal))
	{
		return true;
	}

	FVector2D PalmUV, GripUV;
	FVector Point, Normal;
	if (ClimbSurfaceMap.Locate(Palm, PalmUV)
		&& ClimbSurfaceMap.FindNearestInReach(PalmUV, Offset, Shoulder, GetLimbLeashRatioLimit(Mesh, Limb), Reach, GripUV)
		&& ClimbSurfaceMap.Sample(GripUV, Point, Normal) && TryGrip(Point, Normal))
	{
		return true;
	}
	return TryGrip(Palm, WallNormal)
		|| (Pin.bHasLastPin && TryGrip(Pin.LastPinLocation, Pin.LastPinNormal));
}

/**
 * Interrupt a stride on the release frame without moving the capsule to the next plant.
 * 1. Resolve both rest grips before changing either pin.
 * 2. Capture the visible palms as blend origins and lock the physics targets immediately.
 * 3. Reconstruct the new holds' travel from the ride so the solver sees only the wall's jolt.
 */
bool URogueCharacterMoverComponent::TrySecureWallGrips()
{
	FClimbHandGrip Grips[RogueClimbLimb::Count];
	if (!FindForcedHangGrip(RogueClimbLimb::LeftHand, Grips[RogueClimbLimb::LeftHand])
		|| !FindForcedHangGrip(RogueClimbLimb::RightHand, Grips[RogueClimbLimb::RightHand]))
	{
		return false;
	}

	SecureForcedHangGrips(Grips);
	return true;
}

// Install a validated pair together. Only the ride's rigid transform contributes to the launch velocity.
void URogueCharacterMoverComponent::SecureForcedHangGrips(const FClimbHandGrip* Grips)
{
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
	for (int32 Limb : { RogueClimbLimb::LeftHand, RogueClimbLimb::RightHand })
	{
		// CarryClimbLimbsWithSkin moves this start point with the new grip, even on a rotating wall.
		auto& Pin = GetLimbPin(Limb);
		Pin.RegripSwingFrom = Mesh->GetSocketLocation(GetLimbReachTipName(Limb));
		Pin.Weight = 1.f;
		const auto& Grip = Grips[Limb];
		if (!Grip.bFound || (HasForcedHangGrip(Pin) && Pin.Location.Equals(Grip.Location, 0.5)))
		{
			continue; // Keep the existing surface anchor and its measured motion.
		}
		Pin.Location = Pin.LastPinLocation = Grip.Location;
		Pin.Normal = Pin.LastPinNormal = Grip.Normal;
		Pin.bPinned = Pin.bHasLastPin = true;
		Pin.bApproaching = Pin.bRegripSwing = false;
		Pin.LeashPlantDistance = -1.f;

		// The old pin can be on a different part of a moving mesh. Use the body ride for
		// this first frame until RefreshClimbLimbAnchors binds the new surface point.
		auto& Wall = ForcedHang.Wall;
		FVector& Travel = Limb == RogueClimbLimb::LeftHand ? Wall.LeftTravel : Wall.RightTravel;
		const FVector Target = Grip.Location + Grip.Normal * Profile().LimbIK.LimbPinSurfaceOffset;
		if (IsMantling() || IsMantlingDown())
		{
			const FRogueRideMotion& Motion = MantleCatch.LipMotion;
			Travel = Target - (Motion.From + Motion.Rotation.UnrotateVector(Target - Motion.To));
		}
		else
		{
			const FVector Radius = Target - GetUpdatedComponent()->GetComponentLocation();
			Travel = ClimbCarryVelocity * LastPreSimDeltaSeconds + Radius - ClimbCarryRotation.UnrotateVector(Radius);
		}
	}
}

// Share release and recovery thresholds across walls, corners and ceilings.
// Ignore acceleration that presses the climber into the surface.
double URogueCharacterMoverComponent::HangLoadRatio(double& OutAcceleration) const
{
	const auto& Settings = Profile().ForcedHang;
	const FVector Normal = IsCornerTurning() ? -CornerTurn.RestPose(CornerTurn.CommittedRest()).GetRotation().GetForwardVector()
		: (IsMantling() || IsMantlingDown()) ? -MantleCatch.Support().GetUnitAxis(EAxis::X)
		: ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const FVector Load = ForcedHang.Acceleration - Normal * FMath::Max(0.0, ForcedHang.Acceleration | Normal);
	OutAcceleration = Load.Size();
	return FMath::Max(Settings.ReleaseSpeed > 0.f ? ForcedHang.Velocity.Size() / Settings.ReleaseSpeed : 0.0,
		Settings.ReleaseAcceleration > 0.f ? OutAcceleration / Settings.ReleaseAcceleration : 0.0);
}

// Resolve the source-specific hand pair before claiming the capsule. Wall
// entry seeds the two masses, while ceiling entry preserves the running solver.
void URogueCharacterMoverComponent::BeginForcedHang(bool bCeiling)
{
	if (bCeiling)
	{
		SecureCeilingCatch();
	}
	else
	{
		// Traversal pins may already have faded. Rebuild the pair before releasing the feet.
		if (IsCornerTurning() || IsMantling() || IsMantlingDown())
		{
			const bool bCaught = IsCornerTurning() ? CatchCornerRest(CornerTurn.CommittedRest()) : CatchMantle();
			if (!bCaught)
			{
				return;
			}
			if (ForcedHang.bCornerRest)
			{
				ForcedHang.bCornerFootHanging[RogueClimbLimb::LeftFoot] = LeftFootProbe.bHanging;
				ForcedHang.bCornerFootHanging[RogueClimbLimb::RightFoot] = RightFootProbe.bHanging;
			}
			LeftFootProbe.bHanging = RightFootProbe.bHanging = bLowerBodyHanging = true;
			bClimbPinsArmed = bCanClimb = true;
		}
		else if (bDeadHangSuspended || !TrySecureWallGrips())
		{
			return;
		}
		ClimbLastMoveInput = FVector::ZeroVector;
		bClimbStrikeCommitting = false;
		ClimbPendingDirection = INDEX_NONE;
		ResetIdleRetreat();
		bClimbWaitingForTurn = false;
	}

	ForcedHang.Wall.bStarting = ForcedHang.Wall.bForced = !bCeiling;
	ForcedHang.Wall.bCeilingCatch = bCeiling;
	ForcedHang.Phase = EForcedHangPhase::Catching;
	ForcedHang.RestGripProgress = 0.f;
	ForcedHang.QuietTime = ForcedHang.SettledTime = 0.0;
}

// Both catches share the grip and quiet clocks. The foot probes own the wall
// recovery curve. Ceiling support can transition back to the arms directly.
void URogueCharacterMoverComponent::FForcedHangState::Advance(float Dt, double LoadRatio, const FClimbForcedHangSettings& Settings)
{
	RestGripProgress = Settings.RestGripBlendTime > 0.f ? FMath::Min(1.f, RestGripProgress + Dt / Settings.RestGripBlendTime) : 1.f;
	const bool bQuiet = LoadRatio < 1.0 && LoadRatio <= Settings.RecoveryFraction;
	QuietTime = bQuiet ? QuietTime + Dt : 0.0;
	SettledTime = bQuiet && (Settings.RecoverySwingSpeed <= 0.f || SwingSpeed <= Settings.RecoverySwingSpeed)
		? SettledTime + Dt : 0.0;
	if (Phase == EForcedHangPhase::Reorienting)
	{
		// Finish the entire hand exchange, then lower and rest before probing for feet.
		if (Wall.Turn.Elapsed < Wall.Turn.LoweringEnd() + Settings.Reorientation.RelaxTime)
		{
			Wall.Turn.Elapsed += Dt;
			return;
		}
		Wall.Turn = {};
	}
	// Keep the rod loaded until both ceiling hands have arrived. A new jolt
	// interrupts the retreat before Advance, just as it does for a wall brace.
	if (IsWallRecovery() || (Retreat.bActive && RecoveryTime < 1.0))
	{
		return;
	}
	Phase = RestGripProgress < 1.f ? EForcedHangPhase::Catching
		: bQuiet ? EForcedHangPhase::Settling : EForcedHangPhase::Swinging;
	// A renewed load cancels a pending brace or reverses the ceiling support transfer.
	if (!bQuiet && !Retreat.bActive)
	{
		Destination = EHangReturn::None;
	}
	if (!Wall.bCeilingCatch)
	{
		return;
	}
	const bool bRelease = Destination == EHangReturn::Ceiling;
	constexpr float BlendSeconds = 0.15f;
	CeilingBlend = FMath::Clamp(CeilingBlend + (bRelease ? -Dt : Dt) / BlendSeconds, 0.f, 1.f);
	Wall.RodWeight = FMath::SmoothStep(0.f, 1.f, CeilingBlend);
	if (bRelease)
	{
		Phase = EForcedHangPhase::Recovering;
		if (CeilingBlend <= 0.f)
		{
			EndCatch();
		}
	}
}

// A hand-off keeps the ride history. Clearing the whole state here would lose
// the first acceleration sample if another jolt arrived on the next frame.
void URogueCharacterMoverComponent::FForcedHangState::EndCatch()
{
	Wall.Turn = {};
	bHasFacing = false;
	FacingError = FacingRate = 0.;
	Retreat = {};
	Phase = EForcedHangPhase::Inactive;
	ContactMap.bValid = false;
	Wall.bForced = Wall.bCeilingCatch = Wall.bStarting = false;
	Wall.RodWeight = CeilingBlend = 0.f;
	Destination = EHangReturn::None;
	bCornerRest = false;
	bPelvisNearWall = false;
	QuietTime = 0.0;
}

const TCHAR* URogueCharacterMoverComponent::FForcedHangState::PhaseName() const
{
	switch (Phase)
	{
	case EForcedHangPhase::Catching: return TEXT("Catching");
	case EForcedHangPhase::Swinging: return TEXT("Swinging");
	case EForcedHangPhase::Settling: return TEXT("Settling");
	case EForcedHangPhase::GroundHold: return TEXT("GroundHold");
	case EForcedHangPhase::Reorienting: return TEXT("Reorienting");
	case EForcedHangPhase::Recovering: return TEXT("Recovering");
	default: return TEXT("Inactive");
	}
}

/**
 * Prepare the forced-hang mode once per pre-sim tick, before locomotion or IK.
 * 1. End an invalid or completed catch without clearing the surface velocity history.
 * 2. On a jolt, sustained idle inversion or a roof rotating behind the climber, secure both grips. A wall starts
 *    the solver from the displayed pose. A ceiling keeps the running solver.
 * 3. Check ride load and body swing together. Ceiling recovery returns the load to both arms.
 *    Wall recovery starts in UpdateForcedHangRecovery after the foot probes.
 */
void URogueCharacterMoverComponent::RefreshForcedHang(const FMoverInputCmdContext& InputCmd, bool bLeavingCeiling)
{
	auto& State = ForcedHang;
	auto& Wall = State.Wall;
	const auto& Settings = Profile().ForcedHang;
	const FVector Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const bool bWasForced = HasForcedHangCatch();
	const bool bSuspendedOnRide = State.Source.IsValid() && bDeadHangSuspended && DeadHangAlpha >= 0.95f;
	// A slowly rotating roof can become a wall behind us without a release impulse.
	// Compare headings before the smooth exit replaces the ceiling frame and grip order.
	// Keep ceiling support until the usual recovery checks the live face and turns the body.
	const bool bRearExit = bLeavingCeiling && bSuspendedOnRide && !bWasForced
		&& (GetHangRight() | HangRecoveryRight()) < 0.;
	if (bRearExit)
	{
		bClimbOnCeiling = bHangControlsMove = true;
	}
	const bool bCornerEligible = State.Source.IsValid() && IsCornerTurning() && !bLyingOnGround;
	const bool bWallEligible = State.Source.IsValid() && IsClimbing() && bCanClimb && bClimbPinsArmed
		&& !IsClimbEntryActive() && !bClimbOnCeiling && !bLyingOnGround && !ClimbTurnInPlace.bActive
		&& !Normal.IsZero() && !bHangControlsMove;
	// Use uphill even when the turn reference spins with the ride. Only count uninterrupted
	// braced idle. Once caught, the carried climb frame no longer describes the swinging body.
	const auto* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	const bool bInvertedIdle = bWallEligible && !bWasForced && !IsForcedHanging() && !HangTransfer.Active()
		&& !IsLowerBodyHanging() && !bDeadHangSuspended && Settings.InversionReleaseDegrees > 0.f
		&& FMath::Abs(GetClimbUpRollDegrees()) >= Settings.InversionReleaseDegrees
		&& !bClimbWaitingForTurn && !bClimbStrikeCommitting && !(Inputs && Inputs->bIsJumpJustPressed)
		&& GetClimbStickHeading(InputCmd).IsZero() && GetClimbMoveSpeedFraction() <= Profile().FootIK.FootPlantIdleInputDeadzone;
	State.InversionTime = bInvertedIdle ? State.InversionTime + LastPreSimDeltaSeconds : 0.0;
	const bool bInversionRelease = bInvertedIdle && State.InversionTime >= Settings.InversionReleaseDelay;

	const bool bCeilingEligible = bSuspendedOnRide && bHangControlsMove;
	bool bMantleEligible = false;
	if (State.Source.IsValid() && (IsMantling() || IsMantlingDown()))
	{
		const bool bDown = IsMantlingDown();
		UAnimMontage* Montage = bDown ? GetMantleDownMontage() : GetMantleMontage();
		const UAnimInstance* Anim = CacheOwnerCharacter->GetMesh()->GetAnimInstance();
		if (Anim && Montage && Anim->Montage_IsPlaying(Montage))
		{
			MantleCatch.bOnTop = !bDown && Anim->Montage_GetPosition(Montage) >= MantleCatch.FirstWarpEnd;
			bMantleEligible = !MantleCatch.bOnTop || MantleCatch.bTopValid;
		}
	}
	const bool bEligible = bWallEligible || bCeilingEligible || bCornerEligible || bMantleEligible;
	double Acceleration = 0.0;
	const double Ratio = bEligible ? HangLoadRatio(Acceleration) : 0.0;
	const bool bComplete = State.IsWallRecovery() && State.RecoveryTime >= 1.0 && Ratio < 1.0;
	if ((Wall.bForced && (!bWallEligible || !HasForcedHangGrip(LeftHandPin) || !HasForcedHangGrip(RightHandPin)
			|| bComplete))
		|| (Wall.bCeilingCatch && !bCeilingEligible))
	{
		State.bReturningToCorner = bComplete && State.Destination == EHangReturn::Corner;
		if (bComplete && State.Destination == EHangReturn::Ground)
		{
			bLyingOnGround = State.bWaitForGroundRelease = true;
			GetUpGroundNormal = Normal;
			bCanMoveOnWall = false;
		}
		if (bComplete && State.Destination == EHangReturn::LowerBody)
		{
			DeadHangAlpha = 1.f;
			bDeadHangSuspended = false;
		}
		State.EndCatch();
	}

	// Inversion starts a catch once. Only the actual ride load can keep it from settling.
	if (Ratio >= 1.0 || bRearExit || bInversionRelease)
	{
		if (HasForcedHangCatch())
		{
			InterruptForcedHangRecovery();
		}
		else
		{
			BeginForcedHang(bCeilingEligible);
			if (bInversionRelease && HasForcedHangCatch() && RogueClimbDebug::IsOn(CVarClimbingDebugRide))
			{
				UE_LOG(LogTemp, Log, TEXT("[ForcedHang] idle inversion at %+.1f deg after %.3f s (ride load %.2f)"),
					GetClimbUpRollDegrees(), State.InversionTime, Ratio);
			}
		}
	}
	if (HasForcedHangCatch())
	{
		const bool bGroundHold = State.Phase == EForcedHangPhase::GroundHold;
		State.Advance(LastPreSimDeltaSeconds, Ratio, Settings);
		if (State.Destination == EHangReturn::None && State.Phase == EForcedHangPhase::Settling
			&& (bGroundHold || (State.QuietTime >= Settings.RecoveryDelay && (Settings.RecoverySwingSpeed <= 0.f || State.SettledTime >= 0.08))))
		{
			const bool bGetUpPressed = Inputs && (Inputs->bIsJumpJustPressed || !Inputs->GetMoveInput().IsNearlyZero());
			if (PrepareForcedHangRecovery(bGroundHold, bGetUpPressed) && State.Destination == EHangReturn::Ceiling && Settings.bUseLimbRecovery)
			{
				State.Phase = EForcedHangPhase::Recovering;
				State.RecoveryTime = State.RecoveryProgress = 0.f;
				BeginHangRetreat();
			}
		}
	}
	if (Wall.bForced || bHangControlsMove)
	{
		UpdateHangContacts();
	}

	if (bEligible && RogueClimbDebug::IsOn(CVarClimbingDebugRide) && GetWorld())
	{
		const double Speed = State.Velocity.Size();
		const FVector EffectiveGravity = -GetUpDirection() * 980.0 - State.Acceleration;
		const FColor Color = HasForcedHangCatch() ? FColor::Orange : FColor::Green;
		DrawDebugDirectionalArrow(GetWorld(), Wall.Hip, Wall.Hip + EffectiveGravity.GetClampedToMaxSize(4000.) * 0.06,
			12.f, Color, false, -1.f, 0, 2.f);
		DrawDebugString(GetWorld(), Wall.Chest + GetUpDirection() * 75.0,
			FString::Printf(TEXT("%.0f / %.0f cm/s   %.0f / %.0f cm/s^2   %s"), Speed, Settings.ReleaseSpeed,
				Acceleration, Settings.ReleaseAcceleration, HasForcedHangCatch() ? State.PhaseName() : bHangControlsMove ? TEXT("Ceiling") : TEXT("Brace")),
			nullptr, Color, 0.f, true);
		if (bWasForced != HasForcedHangCatch())
		{
			UE_LOG(LogTemp, Log, TEXT("[ForcedHang] %s speed=%.1f acceleration=%.1f"), HasForcedHangCatch() ? TEXT("release") : TEXT("recovered"), Speed, Acceleration);
		}
	}
}
