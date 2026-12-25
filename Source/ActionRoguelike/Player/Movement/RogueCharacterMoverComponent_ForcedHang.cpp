#include "RogueCharacterMoverComponent.h"

#include "RogueClimbDebug.h"
#include "RogueClimbContactMetaData.h"
#include "RogueClimbSwingTestWall.h"
#include "RogueHangTrace.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"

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
	if (!Source || !IsClimbing() || ForcedHang.Source.Get() != Source || ForcedHang.PreviousDt <= 0.0)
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
	const FVector Velocity = (Motion->MovePoint(Center) - Center) / Dt;
	auto& Wall = State.Wall;
	// The mesh still has the last displayed pose. Take its velocity before this tick's
	// jolt, including any climb motion. These values are only used to seed the rig.
	const auto& Limbs = Profile().LimbSetup;
	const FVector Chest = (Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName)
		+ Mesh->GetSocketLocation(Limbs.RightHandRootBoneName)) * 0.5 - GetUpDirection() * 7.5;
	const FVector Hip = Mesh->GetSocketLocation(Profile().GetUp.GetUpPelvisBoneName);
	if (State.PreviousDt > 0.0)
	{
		const FVector Raw = (Velocity - State.Velocity) / (0.5 * (Dt + State.PreviousDt));
		State.Acceleration = Settings.FilterAcceleration(State.Acceleration, Raw, Dt);
		Wall.ChestVelocity = (Chest - Wall.Chest) / State.PreviousDt;
		Wall.HipVelocity = (Hip - Wall.Hip) / State.PreviousDt;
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
				TEXT("capsule=%s capsuleQ=%s chest=%s hip=%s hipQ=%s chestV=%s hipV=%s targetL=%s targetR=%s palmL=%s palmR=%s poseHipCS=%s"),
				Wall.TraceId, Wall.bForced, Wall.bStarting, State.IsWallRecovery(), DeadHangAlpha, State.RestGripProgress,
				*GetMovementModeName().ToString(), State.PhaseName(),
				*Vec(Center), *Quat(GetUpdatedComponent()->GetComponentQuat()), *Vec(Chest), *Vec(Hip),
				*Quat(Mesh->GetSocketQuaternion(Profile().GetUp.GetUpPelvisBoneName)), *Vec(Wall.ChestVelocity), *Vec(Wall.HipVelocity),
				*Vec(LeftHandPin.DisplayedWorld), *Vec(RightHandPin.DisplayedWorld),
				*Vec(Mesh->GetSocketLocation(Limbs.LeftHandSocketName)), *Vec(Mesh->GetSocketLocation(Limbs.RightHandSocketName)),
				*Vec(Mesh->GetComponentTransform().InverseTransformPositionNoScale(Hip)));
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
	Wall.LeftTravel = Wall.RightTravel = FVector::ZeroVector;
	Wall.Chest = Chest;
	Wall.Hip = Hip;
	State.Velocity = Velocity;
	State.PreviousDt = Dt;
}

/**
 * Sample three tangent planes once on the game thread for both ceiling and forced hangs.
 * 1. Only real map coverage blocks the body. Retain the dominant plane for the recovery estimate.
 * 2. Measure the gap from the outside of the pelvis to its plane, accounting for the pelvis radius.
 * 3. Allow probes after the release frame once the ride has stayed quiet long enough and the pelvis is close enough.
 */
void URogueCharacterMoverComponent::UpdateHangContacts()
{
	const auto& Settings = Profile().ForcedHang;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		ForcedHang.bTryFootholds = false;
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
	auto Sample = [this](FRogueHangContact& Contact, const FVector& Center, float Radius)
	{
		Contact.bConstrain = false;
		Contact.Radius = Radius;
		Contact.Point = ClimbDominantSurfaceLocationCache;
		Contact.Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
		FVector2D UV;
		FVector Point, Normal;
		double Coverage = 0.0;
		if (Radius > 0.f && ClimbSurfaceMap.Locate(Center, UV)
			&& UV.X >= ClimbSurfaceMap.Min.X && UV.X <= ClimbSurfaceMap.Max.X
			&& UV.Y >= ClimbSurfaceMap.Min.Y && UV.Y <= ClimbSurfaceMap.Max.Y
			&& ClimbSurfaceMap.Sample(UV, Point, Normal, &Coverage) && Coverage >= 0.5
			&& (Normal | Contact.Normal) > 0.0)
		{
			Contact.bConstrain = true;
			Contact.Point = Point;
			Contact.Normal = Normal.GetSafeNormal();
		}
	};
	auto& Wall = ForcedHang.Wall;
	const FVector Chest = (Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName)
		+ Mesh->GetSocketLocation(Limbs.RightHandRootBoneName)) * 0.5 - GetUpDirection() * 7.5;
	const FVector Hip = Mesh->GetSocketLocation(Profile().GetUp.GetUpPelvisBoneName);
	Wall.Limits = Constraints->Limits;
	Sample(Wall.ChestContact, Chest, Constraints->ChestRadius);
	Sample(Wall.AbdomenContact, (Chest + Hip) * 0.5, Constraints->AbdomenRadius);
	Sample(Wall.HipContact, Hip, Constraints->PelvisRadius);

	if (!Wall.bForced)
	{
		return;
	}
	const double Gap = ((Hip - Wall.HipContact.Point) | Wall.HipContact.Normal) - Constraints->PelvisRadius;
	ForcedHang.bTryFootholds = ForcedHang.QuietTime >= Settings.RecoveryDelay
		&& !Wall.bStarting && Gap <= Settings.RecoveryGap;
}

// The hands have already started spreading back to the brace. Close them from
// their carried positions on a second jolt or lost foothold, keeping both anchors.
void URogueCharacterMoverComponent::InterruptForcedHangRecovery()
{
	if (ForcedHang.IsWallRecovery())
	{
		ForcedHang.Phase = EForcedHangPhase::Swinging;
		LeftHandPin.RegripSwingFrom = LeftHandPin.DisplayedWorld;
		RightHandPin.RegripSwingFrom = RightHandPin.DisplayedWorld;
		ForcedHang.RestGripProgress = 0.f;
	}
}

/**
 * Coordinate the return to braced climbing after RefreshFootProbes checks both feet.
 * 1. Cancel recovery if neither foot has purchase. The first valid hold starts the blend from the current hang pose.
 * 2. Advance one recovery clock and evaluate the shared curve for the torso and legs.
 * 3. When each foot finds a hold, capture its pose and IK weight. Map the remaining curve to that foot's own
 *    progress so a late foot joins smoothly. The leg follows this progress and foot IK uses its square.
 */
void URogueCharacterMoverComponent::UpdateForcedHangRecovery(bool bLeftWasHanging, bool bRightWasHanging)
{
	auto& State = ForcedHang;
	if (bLowerBodyHanging)
	{
		InterruptForcedHangRecovery();
		return;
	}

	// Sample the curve once, before either the leg layers or the torso consume it.
	const auto& Settings = Profile().ForcedHang;
	const bool bStarting = !State.IsWallRecovery();
	if (bStarting)
	{
		State.Phase = EForcedHangPhase::Recovering;
		State.RecoveryStartAlpha = DeadHangAlpha;
		State.RecoveryTime = 0.0;
		State.RecoveryProgress = 0.f;
	}
	const float Previous = State.RecoveryProgress;
	State.RecoveryTime = Settings.RecoveryDuration > 0.f
		? FMath::Min(1.0, State.RecoveryTime + static_cast<double>(LastPreSimDeltaSeconds) / Settings.RecoveryDuration) : 1.0;
	const float Time = static_cast<float>(State.RecoveryTime);
	const FRichCurve* Curve = Settings.RecoveryCurve.GetRichCurveConst();
	const float Progress = Curve->GetNumKeys() > 0
		? FMath::Clamp(Curve->Eval(Time), 0.f, 1.f) : FMath::SmoothStep(0.f, 1.f, Time);
	State.RecoveryProgress = Time >= 1.f ? 1.f : Progress;

	// A foot can regain purchase later than its partner. Use the remaining part of
	// the curve, starting at its actual pose and IK weight on that frame.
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
		Foot.Progress = Foot.JoinedAt < 1.f
			? FMath::Max(0.f, (State.RecoveryProgress - Foot.JoinedAt) / (1.f - Foot.JoinedAt)) : 1.f;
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
		Pin.bApproaching = Pin.bRegripSwing = Pin.bClipSwitchRegripped = false;
		Pin.LeashPlantDistance = -1.f;

		// The old pin can be on a different part of a moving mesh. Use the body ride for
		// this first frame until RefreshClimbLimbAnchors binds the new surface point.
		auto& Wall = ForcedHang.Wall;
		FVector& Travel = Limb == RogueClimbLimb::LeftHand ? Wall.LeftTravel : Wall.RightTravel;
		const FVector Target = Grip.Location + Grip.Normal * Profile().LimbIK.LimbPinSurfaceOffset;
		const FVector Radius = Target - GetUpdatedComponent()->GetComponentLocation();
		Travel = ClimbCarryVelocity * LastPreSimDeltaSeconds + Radius - ClimbCarryRotation.UnrotateVector(Radius);
	}
	return true;
}

// Share the same release and recovery thresholds on a wall and under a moving roof.
// Ignore acceleration that presses the climber into the surface.
double URogueCharacterMoverComponent::HangLoadRatio() const
{
	const auto& Settings = Profile().ForcedHang;
	const FVector Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const FVector Load = ForcedHang.Acceleration - Normal * FMath::Max(0.0, ForcedHang.Acceleration | Normal);
	return FMath::Max(Settings.ReleaseSpeed > 0.f ? ForcedHang.Velocity.Size() / Settings.ReleaseSpeed : 0.0,
		Settings.ReleaseAcceleration > 0.f ? Load.Size() / Settings.ReleaseAcceleration : 0.0);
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
		// A stride can briefly miss both foot probes between plants.
		const bool bStriding = !ClimbLastMoveInput.IsNearlyZero()
			|| GetClimbMoveSpeedFraction() > Profile().FootIK.FootPlantIdleInputDeadzone;
		if (bDeadHangSuspended || (IsLowerBodyHanging() && !bStriding) || !TrySecureWallGrips())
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
	ForcedHang.QuietTime = 0.0;
}

// Both catches share the grip and quiet clocks. The foot probes own the wall
// recovery curve. Ceiling support can transition back to the arms directly.
void URogueCharacterMoverComponent::FForcedHangState::Advance(float Dt, double LoadRatio, const FClimbForcedHangSettings& Settings)
{
	RestGripProgress = Settings.RestGripBlendTime > 0.f ? FMath::Min(1.f, RestGripProgress + Dt / Settings.RestGripBlendTime) : 1.f;
	const bool bQuiet = LoadRatio < 1.0 && LoadRatio <= Settings.RecoveryFraction;
	QuietTime = bQuiet ? QuietTime + Dt : 0.0;
	if (IsWallRecovery())
	{
		return;
	}
	Phase = RestGripProgress < 1.f ? EForcedHangPhase::Catching
		: bQuiet ? EForcedHangPhase::Settling : EForcedHangPhase::Swinging;
	if (!Wall.bCeilingCatch)
	{
		return;
	}

	// A renewed load reverses the current transfer without resetting the pendulum.
	const bool bRelease = bQuiet && QuietTime >= Settings.RecoveryDelay && RestGripProgress >= 1.f;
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
	Phase = EForcedHangPhase::Inactive;
	Wall.bForced = Wall.bCeilingCatch = Wall.bStarting = false;
	Wall.RodWeight = CeilingBlend = 0.f;
	bTryFootholds = false;
	QuietTime = 0.0;
}

const TCHAR* URogueCharacterMoverComponent::FForcedHangState::PhaseName() const
{
	switch (Phase)
	{
	case EForcedHangPhase::Catching: return TEXT("Catching");
	case EForcedHangPhase::Swinging: return TEXT("Swinging");
	case EForcedHangPhase::Settling: return TEXT("Settling");
	case EForcedHangPhase::Recovering: return TEXT("Recovering");
	default: return TEXT("Inactive");
	}
}

/**
 * Prepare the forced-hang mode once per pre-sim tick, before locomotion or IK.
 * 1. End an invalid or completed catch without clearing the surface velocity history.
 * 2. On a jolt, interrupt the current action and secure both grips. A wall starts
 *    the solver from the displayed pose. A ceiling keeps the running solver.
 * 3. Advance one quiet timer. Ceiling recovery returns the load to both arms.
 *    Wall recovery starts in UpdateForcedHangRecovery after the foot probes.
 */
void URogueCharacterMoverComponent::RefreshForcedHang()
{
	auto& State = ForcedHang;
	auto& Wall = State.Wall;
	const auto& Settings = Profile().ForcedHang;
	const FVector Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const bool bWallEligible = State.Source.IsValid() && IsClimbing() && bCanClimb && bClimbPinsArmed
		&& !IsClimbEntryActive() && !bClimbOnCeiling && !bLyingOnGround && !ClimbTurnInPlace.bActive
		&& !Normal.IsZero() && !bHangControlsMove;
	const bool bCeilingEligible = State.Source.IsValid() && bHangControlsMove && bDeadHangSuspended && DeadHangAlpha >= 0.95f;
	const bool bWasForced = HasForcedHangCatch();
	if ((Wall.bForced && (!bWallEligible || !HasForcedHangGrip(LeftHandPin) || !HasForcedHangGrip(RightHandPin)
			|| (State.IsWallRecovery() && State.RecoveryTime >= 1.0)))
		|| (Wall.bCeilingCatch && !bCeilingEligible))
	{
		State.EndCatch();
	}

	const double Ratio = (bWallEligible || bCeilingEligible) ? HangLoadRatio() : 0.0;
	if (Ratio >= 1.0)
	{
		if (HasForcedHangCatch())
		{
			InterruptForcedHangRecovery();
		}
		else
		{
			BeginForcedHang(bCeilingEligible);
		}
	}
	if (HasForcedHangCatch())
	{
		State.Advance(LastPreSimDeltaSeconds, Ratio, Settings);
	}
	if (Wall.bForced || bHangControlsMove)
	{
		UpdateHangContacts();
	}

	if ((bWallEligible || bCeilingEligible) && RogueClimbDebug::IsOn(CVarClimbingDebugRide) && GetWorld())
	{
		const double Speed = State.Velocity.Size();
		const double Acceleration = (State.Acceleration - Normal * FMath::Max(0.0, State.Acceleration | Normal)).Size();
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
