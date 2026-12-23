#include "RogueCharacterMoverComponent.h"

#include "RogueClimbDebug.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"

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
	Wall.bStarting = false;
	Wall.LeftTravel = Wall.RightTravel = FVector::ZeroVector;
	// The mesh still has the last displayed pose. Take its velocity before this tick's
	// jolt, including any climb motion. These values are only used to seed the rig.
	const auto& Limbs = Profile().LimbSetup;
	const FVector Chest = (Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName)
		+ Mesh->GetSocketLocation(Limbs.RightHandRootBoneName)) * 0.5 - GetUpDirection() * 7.5;
	const FVector Hip = Mesh->GetSocketLocation(Profile().GetUp.GetUpPelvisBoneName);
	if (State.PreviousDt > 0.0)
	{
		const FVector Raw = (Velocity - State.Velocity) / (0.5 * (Dt + State.PreviousDt));
		const double Tau = Settings.AccelerationSmoothingTime;
		State.Acceleration = FMath::Lerp(State.Acceleration, Raw, Tau > 0.0 ? 1.0 - FMath::Exp(-Dt / Tau) : 1.0);
		Wall.ChestVelocity = (Chest - Wall.Chest) / State.PreviousDt;
		Wall.HipVelocity = (Hip - Wall.Hip) / State.PreviousDt;
	}
	else
	{
		Wall.ChestVelocity = Wall.HipVelocity = Velocity;
	}
	Wall.Chest = Chest;
	Wall.Hip = Hip;
	State.Velocity = Velocity;
	State.PreviousDt = Dt;
}

/**
 * Give the swing solver local wall planes for clearance and decide when the feet can search for holds.
 * 1. Sample the surface map at the chest and pelvis. Fall back to the dominant plane for a miss or opposing face.
 * 2. Measure the gap from the outside of the pelvis to its plane, accounting for the pelvis radius.
 * 3. Allow probes after the release frame once the ride has stayed quiet long enough and the pelvis is close enough.
 */
void URogueCharacterMoverComponent::UpdateForcedHangContacts()
{
	const auto& Settings = Profile().ForcedHang;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
	const auto& Limbs = Profile().LimbSetup;
	auto Sample = [this](FRogueHangContact& Contact, const FVector& Center, float Radius)
	{
		Contact.Radius = Radius;
		Contact.Point = ClimbDominantSurfaceLocationCache;
		Contact.Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
		FVector2D UV;
		FVector Point, Normal;
		if (ClimbSurfaceMap.bValid && ClimbSurfaceMap.Locate(Center, UV) && ClimbSurfaceMap.Sample(UV, Point, Normal)
			&& (Normal | Contact.Normal) > 0.0)
		{
			Contact.Point = Point;
			Contact.Normal = Normal.GetSafeNormal();
		}
	};
	auto& Wall = ForcedHang.Wall;
	Sample(Wall.ChestContact, (Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName)
		+ Mesh->GetSocketLocation(Limbs.RightHandRootBoneName)) * 0.5 - GetUpDirection() * 7.5, Settings.ChestRadius);
	const FVector Hip = Mesh->GetSocketLocation(Profile().GetUp.GetUpPelvisBoneName);
	Sample(Wall.HipContact, Hip, Settings.PelvisRadius);

	const double Gap = ((Hip - Wall.HipContact.Point) | Wall.HipContact.Normal) - Settings.PelvisRadius;
	ForcedHang.bTryFootholds = ForcedHang.QuietTime >= Settings.RecoveryDelay
		&& !Wall.bStarting && Gap <= Settings.RecoveryGap;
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
		State.bRecovering = false;
		return;
	}

	// Sample the curve once, before either the leg layers or the torso consume it.
	const auto& Settings = Profile().ForcedHang;
	const bool bStarting = !State.bRecovering;
	if (bStarting)
	{
		State.bRecovering = true;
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
 * Decide whether the climber stays braced, hangs from both hands or regains control before processing climb input.
 * 1. Clear the forced hang if the climb is no longer eligible, either grip is lost or the recovery timer finishes.
 * 2. Compare speed and acceleration against their release thresholds, ignoring acceleration that presses the
 *    climber into the wall. Either threshold can trigger a release from a brace or interrupt recovery.
 * 3. While hanging, track how long the ride stays below the recovery thresholds and update wall contacts.
 *    The foot probes decide whether a foothold actually exists.
 */
void URogueCharacterMoverComponent::RefreshForcedHang()
{
	auto& State = ForcedHang;
	auto& Wall = State.Wall;
	const auto& Settings = Profile().ForcedHang;
	const FVector Normal = ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const bool bEligible = State.Source.IsValid() && IsClimbing() && bCanClimb && bClimbPinsArmed
		&& !IsClimbEntryActive() && !bClimbOnCeiling && !bLyingOnGround && !ClimbTurnInPlace.bActive
		&& !Normal.IsZero() && !bHangControlsMove;
	if (!bEligible)
	{
		Wall.bForced = false;
		State.bRecovering = State.bTryFootholds = false;
		State.QuietTime = 0.0;
		return;
	}

	// Outward wall acceleration presses the body against the surface. Retain lateral
	// acceleration and the component that would separate the body from the wall.
	const FVector Load = State.Acceleration - Normal * FMath::Max(0.0, State.Acceleration | Normal);
	const double Speed = State.Velocity.Size();
	const double Acceleration = Load.Size();
	const double Ratio = FMath::Max(Settings.ReleaseSpeed > 0.f ? Speed / Settings.ReleaseSpeed : 0.0,
		Settings.ReleaseAcceleration > 0.f ? Acceleration / Settings.ReleaseAcceleration : 0.0);
	auto Holding = [](const FClimbLimbPin& Pin)
	{
		return Pin.bPinned && !Pin.bApproaching && !Pin.bRegripSwing && Pin.Weight >= 0.9f;
	};
	const bool bGripped = Holding(LeftHandPin) && Holding(RightHandPin);
	const bool bWasForced = Wall.bForced;
	// A curve can reach the braced pose early. Keep input locked for the authored duration.
	if (!bGripped || (State.bRecovering && State.RecoveryTime >= 1.0))
	{
		Wall.bForced = false;
		State.bRecovering = State.bTryFootholds = false;
		State.QuietTime = 0.0;
	}
	if (Ratio >= 1.0 && bGripped && (Wall.bForced || (!IsLowerBodyHanging() && !bDeadHangSuspended)))
	{
		if (!Wall.bForced)
		{
			Wall.bStarting = true;
			Wall.bForced = true;
			ResetIdleRetreat();
			bClimbWaitingForTurn = false;
		}
		State.bRecovering = false;
	}
	if (Wall.bForced)
	{
		State.QuietTime = Ratio <= Settings.RecoveryFraction ? State.QuietTime + LastPreSimDeltaSeconds : 0.0;
		UpdateForcedHangContacts();
	}

	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide) && GetWorld())
	{
		const FVector EffectiveGravity = -GetUpDirection() * 980.0 - State.Acceleration;
		const FColor Color = Wall.bForced ? FColor::Orange : FColor::Green;
		DrawDebugDirectionalArrow(GetWorld(), Wall.Hip, Wall.Hip + EffectiveGravity.GetClampedToMaxSize(4000.) * 0.06,
			12.f, Color, false, -1.f, 0, 2.f);
		DrawDebugString(GetWorld(), Wall.Chest + GetUpDirection() * 75.0,
			FString::Printf(TEXT("%.0f / %.0f cm/s   %.0f / %.0f cm/s^2   %s"), Speed, Settings.ReleaseSpeed,
				Acceleration, Settings.ReleaseAcceleration, State.bRecovering ? TEXT("Recover") : Wall.bForced ? TEXT("Hang") : TEXT("Brace")),
			nullptr, Color, 0.f, true);
		if (bWasForced != Wall.bForced)
		{
			UE_LOG(LogTemp, Log, TEXT("[ForcedHang] %s speed=%.1f acceleration=%.1f"), Wall.bForced ? TEXT("release") : TEXT("braced"), Speed, Acceleration);
		}
	}
}
