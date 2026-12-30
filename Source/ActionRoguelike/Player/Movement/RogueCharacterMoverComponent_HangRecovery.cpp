#include "RogueCharacterMoverComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "RogueClimbDebug.h"

// The pin targets already describe the destination. Start the visual retreat at
// the evaluated palms instead: the rig separated them around the moving pivot.
// A capsule rebase may already have changed the mesh transform under that pose.
void URogueCharacterMoverComponent::BeginHangRetreat()
{
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
	const FTransform& Visual = HangVisualBeforeRebase.IsSet() ? HangVisualBeforeRebase.GetValue() : Mesh->GetComponentTransform();
	auto& Retreat = ForcedHang.Retreat;
	Retreat = {};
	Retreat.bActive = true;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 Limb = RogueClimbLimb::LeftHand + Side;
		FClimbLimbPin& Pin = GetLimbPin(Limb);
		Pin.RegripSwingFrom = Visual.TransformPosition(Mesh->GetSocketTransform(GetLimbReachTipName(Limb), RTS_Component).GetLocation());
		Pin.RegripSwingFromNormal = (LeftHandPin.Normal + RightHandPin.Normal).GetSafeNormal(UE_SMALL_NUMBER, Pin.Normal);
		const FName Wrist = Side == 0 ? TEXT("hand_l") : TEXT("hand_r");
		Retreat.Wrist[Side] = Visual.GetRotation() * Mesh->GetSocketTransform(Wrist, RTS_Component).GetRotation();
	}
}

/**
 * After the current wall or corner plants resolve, build just the next step.
 * 1. Land the nearest foot. Its opposite hand keeps supporting the climber.
 * 2. Move the free diagonal with the ordinary retreat stagger, then the last hand.
 * 3. Drive the brace from the completed travel. A missing leg stays suspended.
 * A ceiling or a full lower-body hang needs only the two single-hand steps.
 */
void URogueCharacterMoverComponent::AdvanceHangRetreat(const USkeletalMeshComponent& Mesh)
{
	using namespace RogueClimbLimb;
	auto& State = ForcedHang;
	auto& Retreat = State.Retreat;
	const auto& Timing = Profile().IdleRetreat;
	const auto& Shift = Profile().WeightShift;
	auto& Step = Retreat.Step;
	auto& Progress = Retreat.Progress;
	const FTransform& Visual = HangVisualBeforeRebase.IsSet() ? HangVisualBeforeRebase.GetValue() : Mesh.GetComponentTransform();
	auto Target = [&](int32 Limb)
	{
		const auto& Pin = GetLimbPin(Limb);
		return Pin.Location + Pin.Normal * Profile().LimbIK.LimbPinSurfaceOffset;
	};
	auto Toe = [&](int32 Limb)
	{
		return Visual.TransformPosition(Mesh.GetSocketTransform(GetLimbReachTipName(Limb), RTS_Component).GetLocation());
	};
	auto Distance = [&](int32 Limb) { return FVector::DistSquared(GetLimbPin(Limb).RegripSwingFrom, Target(Limb)); };

	// A foot that lost purchase contributes neither a delay nor an imaginary support.
	// If it finds a new plant, the next scheduling pass can pick it up again.
	int32 Planted = INDEX_NONE;
	int32 FreeFoot = INDEX_NONE;
	float Remaining = (1.f - Progress[LeftHand]) + (1.f - Progress[RightHand]);
	for (int32 Foot : { LeftFoot, RightFoot })
	{
		if (IsFootHanging(Foot))
		{
			Progress[Foot] = 0.f;
			continue;
		}
		Remaining += 1.f - Progress[Foot];
		// The waiting toe still follows the hanging pose until its own step starts.
		if (Progress[Foot] == 0.f)
		{
			GetLimbPin(Foot).RegripSwingFrom = Toe(Foot);
		}
		if (Progress[Foot] >= 1.f)
		{
			Planted = Foot;
		}
		else if (FreeFoot == INDEX_NONE || Distance(Foot) < Distance(FreeFoot))
		{
			FreeFoot = Foot;
		}
	}

	Retreat.Elapsed += LastPreSimDeltaSeconds;
	if (Step.Lead == INDEX_NONE && Retreat.Elapsed >= 0.f && Remaining > 0.f)
	{
		if (FreeFoot != INDEX_NONE && Planted == INDEX_NONE)
		{
			Step.Lead = FreeFoot;
		}
		else if (Progress[LeftHand] < 1.f && Progress[RightHand] < 1.f)
		{
			// With no foothold keep one hand fixed and move the more displaced hand first.
			Step.Lead = Planted != INDEX_NONE ? LeftHand + Planted
				: (Distance(LeftHand) >= Distance(RightHand) ? LeftHand : RightHand);
			Step.Follow = FreeFoot;
			if (FreeFoot != INDEX_NONE && !Timing.bIdleRetreatPairHandLeads && Distance(FreeFoot) > Distance(Step.Lead))
			{
				Swap(Step.Lead, Step.Follow);
			}
		}
		else
		{
			Step.Lead = FreeFoot != INDEX_NONE ? FreeFoot : (Progress[LeftHand] < 1.f ? LeftHand : RightHand);
		}
		for (int32 Limb : { Step.Lead, Step.Follow })
		{
			if (Limb != INDEX_NONE)
			{
				GetLimbPin(Limb).RegripSwingDuration = 0.f;
			}
		}
		if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
		{
			UE_LOG(LogTemp, Log, TEXT("[HangRetreat] lead=%d follow=%d brace=%.2f"), Step.Lead, Step.Follow, State.RecoveryProgress);
		}
	}

	float Advanced = 0.f;
	if (Step.Lead != INDEX_NONE)
	{
		const float Lead = Shift.bIdleWeightShift && !IsLowerBodyHanging() ? Shift.WeightShiftLead : 0.f;
		bool bDone = true;
		for (int32 Limb : { Step.Lead, Step.Follow })
		{
			if (Limb == INDEX_NONE || IsFootHanging(Limb) || Progress[Limb] >= 1.f)
			{
				continue;
			}
			const float Stagger = Limb == Step.Follow ? Timing.IdleRetreatPairStagger : 0.f;
			const float Travel = Retreat.Elapsed - Lead - Stagger;
			if (Travel < 0.f)
			{
				bDone = false;
				continue;
			}
			auto& Pin = GetLimbPin(Limb);
			if (Pin.RegripSwingDuration <= 0.f)
			{
				if (Limb < LeftHand)
				{
					// There is no previous plant. Tuck the dangling foot upward before
					// approaching the destination along its own face normal.
					Pin.RegripSwingFromNormal = GetUpDirection();
				}
				SizeRegripSwing(Pin, Target(Limb));
				// A long toe reach can exceed the usual step timeout. Fit the full arc
				// into the remaining window so it never snaps to the wall at timeout.
				Pin.RegripSwingDuration = FMath::Min(Pin.RegripSwingDuration,
					FMath::Max(Profile().Regrip.RegripSwingMinDuration, Timing.IdleRetreatStepTimeout - Stagger));
			}
			const float T = Travel / FMath::Max(Pin.RegripSwingDuration, UE_SMALL_NUMBER);
			const float Previous = Progress[Limb];
			Progress[Limb] = T >= 1.f ? 1.f : FMath::Max(Previous, RegripSwingProgress(T));
			Advanced += Progress[Limb] - Previous;
			bDone &= Progress[Limb] >= 1.f;
		}
		if (bDone)
		{
			Step = {};
			Retreat.Elapsed = -Timing.IdleRetreatStepGap;
		}
	}

	// Consume only this tick's share of the remaining travel. Losing or regaining
	// a foothold changes future timing without jumping the torso to a new fraction.
	for (int32 Foot : { LeftFoot, RightFoot })
	{
		State.Feet[Foot].Progress = Progress[Foot];
	}
	State.RecoveryProgress = Advanced >= Remaining ? 1.f : FMath::Lerp(State.RecoveryProgress, 1.f, Advanced / Remaining);
	State.RecoveryTime = State.RecoveryProgress;
}
