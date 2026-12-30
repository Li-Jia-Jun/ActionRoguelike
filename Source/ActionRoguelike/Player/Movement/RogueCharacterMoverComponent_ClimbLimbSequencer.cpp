// Fill out your copyright notice in the Description page of Project Settings.

// URogueCharacterMoverComponent, the climb's LIMB SEQUENCER: limbs that re-grip one at a time, and the body answering each one.
// Runs at idle, at a corner rest, and on move input when the body must turn before it can take a stride.
//
//   RefreshClimbLimbSequencer - which plan runs, stepped from RefreshLimbPins at idle, before the resolvers
//   RefreshCornerRestSequencer- the same at a corner turn's rest, the turn's idle (BuildCornerRestRetreatPlan)
//   the idle retreat          - BuildIdleRetreatPlan / BuildRetreatPlanSteps / AdvanceIdleRetreat / ResetIdleRetreat /
//                               DropLimbFromRetreatPlan: the limbs back to the idle clip's holds, one support at a time
//   the turn in place         - RefreshClimbTurnInPlace and its helpers: a climber a moving skin left rolled turns back upright by
//                               re-gripping, hands first (the "lizard turn"), as idle-retreat steps
//   the re-grip swing         - BeginRegripSwing / EvaluateRegripSwing: a limb's lift-travel-place arc to its new hold
//   the weight shift          - IsLimbUnloaded / RefreshClimbWeightShift: the body over the holds bearing weight, the chest with it
//
// The rest of the climb (the pins and their resolvers, the leash, the dead hang) is in RogueCharacterMoverComponent.cpp.

#include "RogueCharacterMoverComponent.h"

#include "Player/Movement/RogueClimbContactMetaData.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "MoveLibrary/MovementUtils.h"
#include "RogueClimbDebug.h"
#include "RogueClimbOrientation.h"

TAutoConsoleVariable<bool> CVarClimbTurnInPlace(TEXT("game.climbing.ClimbTurnInPlace"), true,
	TEXT("Turn by re-gripping on climb input above ClimbMoveMaxRollDegrees. 0 = moving settle only, 1 = on."),
	ECVF_Cheat);

namespace RogueClimbTurnInPlace
{
	const TCHAR* LimbName(int32 Limb)
	{
		static const TCHAR* Names[RogueClimbLimb::Count] = { TEXT("LF"), TEXT("RF"), TEXT("LH"), TEXT("RH") };
		return (Limb >= 0 && Limb < RogueClimbLimb::Count) ? Names[Limb] : TEXT("?");
	}

	// game.climbing.DebugDraw: the limbs the leash dragged (a bit per RogueClimbLimb) as a plan takes them in.
	void LogDraggedJoinQueue(uint8 Dragged, const TCHAR* Where)
	{
		if (Dragged == 0 || !RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
		{
			return;
		}
		FString Names;
		for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
		{
			if (Dragged & (1 << Limb))
			{
				Names += FString(TEXT(" ")) + LimbName(Limb);
			}
		}
		UE_LOG(LogTemp, Log, TEXT("[ClimbRetreat] dragged by the leash %s:%s - joins the re-grip queue"), Where, *Names);
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------
// THE LIMB SEQUENCER: which plan runs
// ---------------------------------------------------------------------------------------------------------------------------------

void URogueCharacterMoverComponent::RefreshClimbLimbSequencer(const FTransform& MeshXform, const FVector& WallNormal, const FVector& PlanePoint)
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	// Staged idle retreat: the move->idle edge releases nothing - gripping limbs HOLD their move grips (a quick resume is
	// seamless), while a limb caught mid-swing is already unpinned, so it approaches its idle grip at once. Once idle is
	// COMMITTED (IdleRetreatDelaySeconds with no move input), the still-gripping limbs retreat to the authored idle pose
	// as a SEQUENCE - never both hands or both feet at once - stepped each tick BEFORE the resolvers so a limb released
	// this tick re-locks at its idle grip in the same tick. Needs the idle clip (it holds the grips).
	// Not in a FULL HANG (with the dead hang on): there the hands hold where they are and the body sinks from them - the
	// dead hang is that stance's own "retreat". Any plan in progress is dropped (limbs it already released keep landing).
	if (HasForcedHangCatch() || (Profile().DeadHang.bDeadHang && IsLowerBodyHanging()))
	{
		ResetIdleRetreat();
		return;
	}
	if (!BracedClimbingSettings.ClimbIdleClip)
	{
		return;
	}

	// A move request takes priority over an idle retreat, including its initial delay. Let any airborne limb
	// land before lifting the next one. The move gate closes before this tick's stride is evaluated.
	if (bClimbWaitingForTurn)
	{
		if (!ClimbTurnInPlace.bActive)
		{
			ResetIdleRetreat();
			for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
			{
				if (GetLimbPin(Limb).bRegripSwing)
				{
					return;
				}
			}
			BeginClimbTurnInPlaceStep();
		}
		else if (!RetreatPlan.IsValidIndex(RetreatStepIndex) && IsClimbTurnInPlaceStepDone())
		{
			if (ShouldBeginClimbTurnInPlace(ClimbUpRollDegrees))
			{
				BeginClimbTurnInPlaceStep();
			}
			else
			{
				EndClimbTurnInPlace(TEXT("ready to move"));
			}
		}
		AdvanceIdleRetreat();
		return;
	}

	const bool bCommitted = LastPreSimTimeMs - IdleRetreatArmSimTimeMs >= Profile().IdleRetreat.IdleRetreatDelaySeconds * 1000.0;
	if (bCommitted && !RetreatPlan.IsValidIndex(RetreatStepIndex))
	{
		const uint8 Dragged = GetLimbsLeashedAtRest();
		if (!bIdleRetreatPlanned || Dragged != 0)
		{
			RogueClimbTurnInPlace::LogDraggedJoinQueue(Dragged, TEXT("at rest"));
			BuildIdleRetreatPlan(BracedClimbingSettings.ClimbIdleClip.Get(), MeshXform, WallNormal, PlanePoint, Dragged);
			bIdleRetreatPlanned = true;
			ClearLimbLeashDragged();
		}
	}
	AdvanceIdleRetreat();
}

void URogueCharacterMoverComponent::RefreshCornerRestSequencer()
{
	// THE CORNER REST IS THE CORNER TURN'S IDLE. While a strike plays, the corner clip owns the limbs (its stance curves swing them;
	// the leash only drags): the plan is dropped and the timer re-armed, as moving does in the climb - so a turn that settles back
	// onto a face also commits to idle only IdleRetreatDelaySeconds after it ends. Held at the rest (or pushed against a new face
	// that can't take the turn yet) the clip can't swing a limb, so the sequencer owns them by the climb's own rule: once the rest
	// is committed, a plan for every held limb off its rest hold, then again once it ends if the leash dragged one meanwhile. Not
	// in a full hang (with the dead hang on), as at idle.
	if (!IsCornerTurnHolding() || (Profile().DeadHang.bDeadHang && IsLowerBodyHanging()))
	{
		ResetIdleRetreat();
		return;
	}

	const bool bCommitted = LastPreSimTimeMs - IdleRetreatArmSimTimeMs >= Profile().IdleRetreat.IdleRetreatDelaySeconds * 1000.0;
	if (bCommitted && !RetreatPlan.IsValidIndex(RetreatStepIndex))
	{
		const uint8 Dragged = GetLimbsLeashedAtRest();
		if (!bIdleRetreatPlanned || Dragged != 0)
		{
			RogueClimbTurnInPlace::LogDraggedJoinQueue(Dragged, TEXT("at the corner rest"));
			BuildCornerRestRetreatPlan(Dragged);
			bIdleRetreatPlanned = true;
			// The plan has taken stock of every hold as it is now: a limb the leash drags from here joins the next one.
			ClearLimbLeashDragged();
		}
	}
	AdvanceIdleRetreat();
}

uint8 URogueCharacterMoverComponent::GetLimbsLeashedAtRest() const
{
	// Held limbs only: a limb on a re-grip arc is already on its way to a new hold (its flag clears on the new hold).
	uint8 Leashed = 0;
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const FClimbLimbPin& Pin = GetLimbPin(Limb);
		if (Pin.bLeashDragged && Pin.bPinned && !Pin.bRegripSwing)
		{
			Leashed |= static_cast<uint8>(1 << Limb);
		}
	}
	return Leashed;
}

void URogueCharacterMoverComponent::ClearLimbLeashDragged()
{
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		GetLimbPin(Limb).bLeashDragged = false;
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------
// THE IDLE RETREAT
// ---------------------------------------------------------------------------------------------------------------------------------


void URogueCharacterMoverComponent::ResetIdleRetreat()
{
	// Moving, a corner turn, a full hang or off the climb: a turn in place stops here too (limbs in flight land on the
	// turned frame's holds; the settle takes the rest of the roll while the body moves).
	EndClimbTurnInPlace(TEXT("stopped"));

	// Limbs already released keep easing to wherever their pin now is (bRegripSwing clears itself on arrival); only the
	// plan is dropped, so limbs it hadn't reached yet keep their grips.
	RetreatPlan.Reset();
	RetreatStepIndex = INDEX_NONE;
	bIdleRetreatPlanned = false;
	bRetreatLeadReleased = false;
	bRetreatFollowReleased = false;
	IdleRetreatArmSimTimeMs = LastPreSimTimeMs;
	// A drag while moving is the clip's to answer (it swings its limbs on schedule): only a drag at idle joins the re-grip queue.
	ClearLimbLeashDragged();
}

void URogueCharacterMoverComponent::BuildIdleRetreatPlan(const UAnimSequence* IdleClip, const FTransform& MeshXform,
	const FVector& WallNormal, const FVector& PlanePoint, uint8 DraggedLimbs)
{
	const auto& FootIKSettings = Profile().FootIK;
	const auto& HandIKSettings = Profile().HandIK;
	RetreatPlan.Reset();
	RetreatStepIndex = INDEX_NONE;
	bRetreatLeadReleased = false;
	bRetreatFollowReleased = false;
	if (!IdleClip)
	{
		return;
	}

	// Use the same stationary grip as the predictive resolver.
	const float ClipLength = static_cast<float>(IdleClip->GetPlayLength());
	const float PhaseTime = 0.f;

	// 1) Which limbs need to move, and how far. Only a GRIPPING limb (still pinned at its move grip) is a candidate - a limb
	//    caught mid-swing already retreated on the idle edge, so by now it's pinned at its idle grip (displacement ~0).
	//    Farther than LimbRegripMinDistance from its idle grip - or dragged by the leash, however close (an idle pose that
	//    itself sits at the limit would otherwise ask again after every plan and never move).
	float Displacement[RogueClimbLimb::Count] = {};
	FVector IdleGripLocation[RogueClimbLimb::Count] = {};
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const FClimbLimbPin& Pin = GetLimbPin(Limb);
		const FRogueClimbLimbContact* Contact = GetLimbContact(IdleClip, GetLimbStanceCurveName(Limb));
		const FRogueClimbLimbPlant* Plant = Contact ? Contact->FindNearestPlant(PhaseTime, ClipLength) : nullptr;
		// A hanging foot has no grip to retreat from (its pin is released anyway): never a step.
		if (!Pin.bPinned || !Plant || IsFootHanging(Limb))
		{
			continue;
		}

		const bool bFoot = Limb == RogueClimbLimb::LeftFoot || Limb == RogueClimbLimb::RightFoot;
		const FClimbHandGrip IdleGrip = ResolvePlantTarget(*Plant, Limb, MeshXform, WallNormal, PlanePoint,
			bFoot ? FootIKSettings.FootProbeRadius : HandIKSettings.HandProbeRadius, bFoot ? FootIKSettings.FootProbeReach : HandIKSettings.HandProbeReach, bFoot ? FootIKSettings.FootProbeBackoff : HandIKSettings.HandProbeBackoff);
		IdleGripLocation[Limb] = IdleGrip.Location;

		const float Distance = FVector::Dist(Pin.Location, IdleGrip.Location);
		if (Distance > Profile().LimbIK.LimbRegripMinDistance || (DraggedLimbs & (1 << Limb)))
		{
			Displacement[Limb] = FMath::Max(Distance, KINDA_SMALL_NUMBER);
		}
	}

	BuildRetreatPlanSteps(Displacement, IdleGripLocation, TEXT("plan"));
}

void URogueCharacterMoverComponent::BuildCornerRestRetreatPlan(uint8 DraggedLimbs)
{
	// Each held limb's home: the corner clip's plant it holds at the rest, mapped through the corner frame and traced onto its face -
	// exactly what the corner resolver re-locks a released limb on (ResolveCornerPinPredicted), so the spot measured to here is where
	// it lands. On a moving skin the frame rides the crease, with the body, while each hold rides its own skin: a stretch shows up as
	// the distance between them. Only a clip with baked holds has homes; the reactive pins keep the holds they have.
	float Displacement[RogueClimbLimb::Count] = {};
	FVector Home[RogueClimbLimb::Count] = {};
	const FRogueCornerTurnState& State = CornerTurn;
	if (State.bContactFrameValid && State.Animation)
	{
		for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
		{
			const FClimbLimbPin& Pin = GetLimbPin(Limb);
			const FRogueClimbLimbContact* Contact = GetLimbContact(State.Animation, GetLimbStanceCurveName(Limb));
			const FRogueClimbLimbPlant* Plant = Contact ? FindCornerTurnPlant(*Contact, State.RestTimes[1]) : nullptr;
			// As at idle: a held limb only, never a hanging foot (the sequencer doesn't lift one).
			if (!Pin.bPinned || !Plant || IsFootHanging(Limb))
			{
				continue;
			}
			const bool bArm = Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand;
			const FRogueCornerTurnState::FPredictedHold Hold = PredictCornerHold(Limb, *Plant, bArm, /*bReport*/ false);
			if (!Hold.bFound)
			{
				continue; // nothing of its face there: it keeps the hold it has
			}
			Home[Limb] = Hold.Location;
			const float Distance = FVector::Dist(Pin.Location, Hold.Location);
			if (Distance > Profile().LimbIK.LimbRegripMinDistance || (DraggedLimbs & (1 << Limb)))
			{
				Displacement[Limb] = FMath::Max(Distance, KINDA_SMALL_NUMBER);
			}
		}
	}
	BuildRetreatPlanSteps(Displacement, Home, TEXT("corner rest plan"));
}

void URogueCharacterMoverComponent::BuildRetreatPlanSteps(const float (&Displacement)[RogueClimbLimb::Count],
	const FVector (&Home)[RogueClimbLimb::Count], const TCHAR* Label)
{
	RetreatPlan.Reset();
	RetreatStepIndex = INDEX_NONE;
	bRetreatLeadReleased = false;
	bRetreatFollowReleased = false;

	// 2) Group into steps. A CONTRALATERAL pair (a hand + the opposite foot) when BOTH of that diagonal need to move - the
	//    other diagonal stays planted, a stable support. The pairing is forced by contralaterality, never chosen; any leftover
	//    limb (its diagonal partner doesn't need to move) is a single, so two hands or two feet are always separate steps.
	static constexpr int32 Diagonals[2][2] = {
		{ RogueClimbLimb::LeftHand,  RogueClimbLimb::RightFoot },
		{ RogueClimbLimb::RightHand, RogueClimbLimb::LeftFoot } };
	bool bGrouped[RogueClimbLimb::Count] = {};
	for (const auto& Diagonal : Diagonals)
	{
		const int32 Hand = Diagonal[0];
		const int32 Foot = Diagonal[1];
		if (Displacement[Hand] > 0.0f && Displacement[Foot] > 0.0f)
		{
			// Lead = the hand (default) or the more-displaced limb; either way the follower trails by only IdleRetreatPairStagger.
			const bool bHandLeads = Profile().IdleRetreat.bIdleRetreatPairHandLeads || Displacement[Hand] >= Displacement[Foot];
			FClimbRetreatStep& Step = RetreatPlan.AddDefaulted_GetRef();
			Step.Lead = bHandLeads ? Hand : Foot;
			Step.Follow = bHandLeads ? Foot : Hand;
			Step.Displacement = Displacement[Hand] + Displacement[Foot];
			bGrouped[Hand] = bGrouped[Foot] = true;
		}
	}
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		if (!bGrouped[Limb] && Displacement[Limb] > 0.0f)
		{
			FClimbRetreatStep& Step = RetreatPlan.AddDefaulted_GetRef();
			Step.Lead = Limb;
			Step.Displacement = Displacement[Limb];
		}
	}

	// 3) Rank: most-displaced step first (the body fixes the worst thing first). The order can never strand the body - every
	//    step is a single or a contralateral pair, so whichever runs first, a planted diagonal remains.
	RetreatPlan.StableSort([](const FClimbRetreatStep& A, const FClimbRetreatStep& B) { return A.Displacement > B.Displacement; });

	if (RetreatPlan.Num() > 0)
	{
		// A plan right after the last one (a limb the leash dragged meanwhile) keeps the last step's gap, like any next step.
		RetreatStepIndex = 0;
		RetreatStepStartMs = FMath::Max(LastPreSimTimeMs, RetreatStepStartMs);
	}

	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
	{
		static const TCHAR* LimbNames[RogueClimbLimb::Count] = { TEXT("LF"), TEXT("RF"), TEXT("LH"), TEXT("RH") };
		FString PlanText;
		for (int32 Index = 0; Index < RetreatPlan.Num(); ++Index)
		{
			const FClimbRetreatStep& Step = RetreatPlan[Index];
			PlanText += (Step.Follow == INDEX_NONE)
				? FString::Printf(TEXT("  %d) %s %.0fcm"), Index + 1, LimbNames[Step.Lead], Step.Displacement)
				: FString::Printf(TEXT("  %d) %s+%s %.0fcm"), Index + 1, LimbNames[Step.Lead], LimbNames[Step.Follow], Step.Displacement);

#if ENABLE_DRAW_DEBUG
			// Each moving limb: a line from its hold to its home (the idle grip, or the corner rest's), labelled with its step number.
			for (const int32 Limb : { Step.Lead, Step.Follow })
			{
				if (Limb != INDEX_NONE && GetWorld())
				{
					const FVector From = GetLimbPin(Limb).Location;
					DrawDebugLine(GetWorld(), From, Home[Limb], FColor::Orange, false, 3.0f, 0, 1.0f);
					DrawDebugString(GetWorld(), From, FString::Printf(TEXT("%d %s"), Index + 1, LimbNames[Limb]), nullptr, FColor::Orange, 3.0f);
				}
			}
#endif
		}
		UE_LOG(LogTemp, Log, TEXT("[ClimbRetreat] %s:%s"), Label, PlanText.IsEmpty() ? TEXT(" nothing to move") : *PlanText);
	}
}

void URogueCharacterMoverComponent::AdvanceIdleRetreat()
{
	const auto& WeightShiftSettings = Profile().WeightShift;
	const auto& IdleRetreatSettings = Profile().IdleRetreat;
	if (!RetreatPlan.IsValidIndex(RetreatStepIndex))
	{
		return;
	}

	const FClimbRetreatStep& Step = RetreatPlan[RetreatStepIndex];
	const double Elapsed = (LastPreSimTimeMs - RetreatStepStartMs) * 0.001;
	if (Elapsed < 0.0)
	{
		return; // still in the gap before this step
	}

	// The follower trails the lead by the stagger - overlapping, never simultaneous (BeginRegripSwing: unpin + swing).
	// The weight shift leads the lift: the step's limbs UNLOAD at its start (IsLimbUnloaded - the body starts moving onto the
	// others) and only lift WeightShiftLead later. 0, or the shift off, = lift at once - as at a corner turn's rest, where the
	// shift doesn't run (the body straddles two faces: no one wall to shift along).
	// A foot that started hanging after the plan was built has nothing to swing to: it counts as released and arrived.
	const float Rate = ClimbTurnInPlace.bActive ? Profile().TurnInPlace.ClimbTurnInPlacePlayRate : 1.0f;
	const double LiftDelay = (WeightShiftSettings.bIdleWeightShift && IsClimbing()) ? WeightShiftSettings.WeightShiftLead / Rate : 0.0;
	if (!bRetreatLeadReleased && Elapsed >= LiftDelay)
	{
		if (!IsFootHanging(Step.Lead))
		{
			BeginRegripSwing(GetLimbPin(Step.Lead));
		}
		bRetreatLeadReleased = true;
	}
	const bool bPair = Step.Follow != INDEX_NONE;
	if (bPair && !bRetreatFollowReleased && Elapsed >= LiftDelay + IdleRetreatSettings.IdleRetreatPairStagger)
	{
		if (!IsFootHanging(Step.Follow))
		{
			BeginRegripSwing(GetLimbPin(Step.Follow));
		}
		bRetreatFollowReleased = true;
	}

	// The step is done once all its limbs are released AND have arrived (or it timed out); the next starts after the gap.
	const bool bAllReleased = bRetreatLeadReleased && (!bPair || bRetreatFollowReleased);
	const bool bArrived = !GetLimbPin(Step.Lead).bRegripSwing && (!bPair || !GetLimbPin(Step.Follow).bRegripSwing);
	if (bAllReleased && (bArrived || Elapsed >= LiftDelay + IdleRetreatSettings.IdleRetreatStepTimeout))
	{
		++RetreatStepIndex;
		RetreatStepStartMs = LastPreSimTimeMs + (IdleRetreatSettings.IdleRetreatStepGap / Rate) * 1000.0;
		bRetreatLeadReleased = false;
		bRetreatFollowReleased = false;
	}
}

void URogueCharacterMoverComponent::DropLimbFromRetreatPlan(int32 Limb)
{
	// A limb that left out of turn (the reach leash's last-resort re-grip). The current step: mark it released so the
	// sequencer doesn't lift it again (it waits for its landing as usual).
	if (RetreatPlan.IsValidIndex(RetreatStepIndex))
	{
		const FClimbRetreatStep& Current = RetreatPlan[RetreatStepIndex];
		bRetreatLeadReleased |= Current.Lead == Limb;
		bRetreatFollowReleased |= Current.Follow == Limb;
	}

	// Later steps: take the limb out - a pair keeps its other limb as a single; a single becomes empty and is removed.
	for (int32 Index = RetreatPlan.Num() - 1; Index > RetreatStepIndex; --Index)
	{
		FClimbRetreatStep& Step = RetreatPlan[Index];
		if (Step.Follow == Limb)
		{
			Step.Follow = INDEX_NONE;
		}
		else if (Step.Lead == Limb)
		{
			if (Step.Follow != INDEX_NONE)
			{
				Step.Lead = Step.Follow;
				Step.Follow = INDEX_NONE;
			}
			else
			{
				RetreatPlan.RemoveAt(Index);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------
// THE TURN IN PLACE (the "lizard turn")
// ---------------------------------------------------------------------------------------------------------------------------------

void URogueCharacterMoverComponent::RefreshClimbTurnInPlace(const FMoverInputCmdContext& InputCmd)
{
	const float Dt = LastPreSimDeltaSeconds;
	USceneComponent* Updated = GetUpdatedComponent();
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	if (ClimbTurnInPlace.bActive)
	{
		const bool bOnCeiling = CanClimbCeilings() && RogueClimbOrientation::IsCeiling(FVector::DotProduct(N, GetUpDirection()),
			bClimbOnCeiling, Profile().Ceiling.ClimbCeilingSlopeDegrees, Profile().Ceiling.ClimbCeilingHysteresisDegrees);
		const bool bReleased = GetClimbStickHeading(InputCmd).IsZero() || bClimbStrikeCommitting;
		const bool bInFlight = RetreatPlan.IsValidIndex(RetreatStepIndex) && bRetreatLeadReleased
			&& GetLimbPin(RetreatPlan[RetreatStepIndex].Lead).bRegripSwing;
		// Upon release finish just the airborne limb, never start another one. The remaining bend eases out.
		if (!IsClimbing() || !Updated || !bClimbFrameValid || N.IsZero() || bOnCeiling || (bReleased && !bInFlight))
		{
			ResetIdleRetreat();
		}
	}

	const float MaxTurnSpeed = FMath::DegreesToRadians(Profile().TurnInPlace.ClimbTurnInPlaceMaxTurnSpeed);
	if (!ClimbTurnInPlace.bActive)
	{
		ClimbTurnInPlaceBend = (Dt > 0.0f) ? FMath::FInterpConstantTo(ClimbTurnInPlaceBend, 0.0f, Dt, MaxTurnSpeed) : 0.0f;
		return;
	}

	// How far the step's limbs have got: the hands' swings drive the first half of the turn, the feet's the second. The body
	// follows them - so it moves only while a limb is in flight - but no faster than the turn speed, and never back.
	FClimbTurnInPlaceState& R = ClimbTurnInPlace;
	const float StepSize = FMath::Abs(R.StepAngle);
	const float MaxProgress = (StepSize > KINDA_SMALL_NUMBER) ? MaxTurnSpeed * Dt / StepSize : 1.0f;
	auto Follow = [MaxProgress](float Current, float Target) { return FMath::Clamp(Target, Current, FMath::Min(1.0f, Current + MaxProgress)); };
	R.HandProgress = Follow(R.HandProgress, GetClimbTurnInPlacePhaseProgress(/*bHands*/ true));
	R.FootProgress = FMath::Min(R.HandProgress, Follow(R.FootProgress, GetClimbTurnInPlacePhaseProgress(/*bHands*/ false)));

	// The step's turn A split over the hands' progress h and the feet's f, with the spine's share B:
	//   chest   = capsule + bend = A h        the chest follows the hands all the way
	//   capsule = (A - B) h + B f             what the bend can't take goes with the hands, the rest with the feet
	//   bend    = B (h - f)                   taken with the hands, given back with the feet
	const float Capsule = (R.StepAngle - R.BendShare) * R.HandProgress + R.BendShare * R.FootProgress;
	ClimbTurnInPlaceBend = R.BendShare * (R.HandProgress - R.FootProgress);
	const float Turn = Capsule - R.Applied;
	const FVector Pivot = Updated->GetComponentTransform().TransformPosition(R.PivotLocal);
	if (!FMath::IsNearlyZero(Turn, 1.0e-5f))
	{
		// The capsule turns about the hips, swept like the carry, and the climber's up turns with it - the climb mode faces the
		// capsule along that up, so it keeps the turn. Held limbs stay on their holds; CheckForExternalMovement hands the turned
		// capsule to the sim as its start.
		const FQuat Q(N, Turn);
		const FVector OldLocation = Updated->GetComponentLocation();
		const FVector NewLocation = Pivot + Q.RotateVector(OldLocation - Pivot);
		FHitResult Hit(1.0f);
		UMovementUtils::TrySafeMoveUpdatedComponentNoMovementRecord(FMovingComponentSet(this), NewLocation - OldLocation,
			Q * Updated->GetComponentQuat(), /*bSweep*/ true, Hit, ETeleportType::None);
		ClimbUp = Q.RotateVector(ClimbUp);
		ClimbCarryRotation = Q * ClimbCarryRotation;
		bClimbCarriedThisTick = true;
		R.Applied = Capsule;
	}

#if ENABLE_DRAW_DEBUG
	// YELLOW = the hips the body turns about; GREEN = the up this step ends on, with the step's progress.
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide) && GetWorld())
	{
		const FVector From = Pivot + N * 4.0;
		const FVector Up = FVector::VectorPlaneProject(ClimbUp, N).GetSafeNormal();
		const FVector EndUp = FQuat(N, R.StepAngle - R.Applied).RotateVector(Up);
		DrawDebugSphere(GetWorld(), From, 5.0f, 8, FColor::Yellow, false, -1.0f, 0, 1.0f);
		DrawDebugDirectionalArrow(GetWorld(), From, From + EndUp * 60.0, 6.0f, FColor::Green, false, -1.0f, 0, 1.5f);
		DrawDebugString(GetWorld(), From - Up * 15.0, FString::Printf(TEXT("turn in place %d: %+.0f deg - hands %.0f%%, feet %.0f%%, spine %+.0f"),
			R.Step, FMath::RadiansToDegrees(R.StepAngle), R.HandProgress * 100.0f, R.FootProgress * 100.0f,
			FMath::RadiansToDegrees(ClimbTurnInPlaceBend)), nullptr, FColor::Green, 0.0f, false, 1.0f);
	}
#endif
}

bool URogueCharacterMoverComponent::ShouldBeginClimbTurnInPlace(float RollDegrees) const
{
	const auto& TurnInPlaceSettings = Profile().TurnInPlace;
	return TurnInPlaceSettings.bClimbTurnInPlace && CVarClimbTurnInPlace.GetValueOnGameThread() && Profile().Detection.bAlignToClimbSurface
		&& !bClimbOnCeiling && Profile().BracedClimbing.ClimbIdleClip && !(Profile().DeadHang.bDeadHang && IsLowerBodyHanging())
		&& FMath::Abs(RollDegrees) > TurnInPlaceSettings.ClimbMoveMaxRollDegrees;
}

void URogueCharacterMoverComponent::BeginClimbTurnInPlaceStep()
{
	const auto& TurnInPlaceSettings = Profile().TurnInPlace;
	const USceneComponent* Updated = GetUpdatedComponent();
	if (!Updated)
	{
		return;
	}

	const float Roll = ClimbUpRollDegrees;
	const float StepAngle = FMath::DegreesToRadians(RogueClimbOrientation::TurnStepDegrees(Roll, TurnInPlaceSettings.ClimbMoveMaxRollDegrees,
		TurnInPlaceSettings.ClimbTurnInPlaceMaxStepDegrees));

	if (!ClimbTurnInPlace.bActive)
	{
		// The pivot: the hips as the turn starts, kept in the capsule's frame - the capsule turns about them, so they stay put.
		const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
		const FVector Hips = (Mesh && Mesh->GetBoneIndex(TurnInPlaceSettings.ClimbTurnInPlacePivotBone) != INDEX_NONE)
			? Mesh->GetBoneLocation(TurnInPlaceSettings.ClimbTurnInPlacePivotBone)
			: Updated->GetComponentLocation();
		ClimbTurnInPlace = FClimbTurnInPlaceState();
		ClimbTurnInPlace.bActive = true;
		ClimbTurnInPlace.PivotLocal = Updated->GetComponentTransform().InverseTransformPosition(Hips);
	}
	FClimbTurnInPlaceState& R = ClimbTurnInPlace;
	++R.Step;
	R.StepAngle = StepAngle;
	R.BendShare = FMath::Sign(StepAngle) * FMath::Min(FMath::Abs(StepAngle), FMath::DegreesToRadians(TurnInPlaceSettings.ClimbTurnInPlaceMaxBendDegrees));
	R.Applied = 0.0f;
	R.HandProgress = 0.0f;
	R.FootProgress = 0.0f;

	// The limbs, one at a time, hands first. The turn swings the hands (above the hips) one way and the feet the other; each pair
	// is led by the limb on the side it travels toward, so nothing crosses: a turn to the right (+, the head toward the right
	// hand) goes RH, LH, LF, RF, a turn to the left LH, RH, RF, LF. Each is a single of the idle-retreat plan: AdvanceIdleRetreat
	// lifts it (the weight shift leading it, as for any retreat step) and the resolver re-locks it at its idle hold in the turned
	// frame (GetClimbTurnInPlaceTargetMeshXform). A hanging foot has nothing to move from; a limb not gripping (still landing a
	// swing) lands in the turned frame anyway.
	static constexpr int32 TurnRight[RogueClimbLimb::Count] = { RogueClimbLimb::RightHand, RogueClimbLimb::LeftHand, RogueClimbLimb::LeftFoot, RogueClimbLimb::RightFoot };
	static constexpr int32 TurnLeft[RogueClimbLimb::Count] = { RogueClimbLimb::LeftHand, RogueClimbLimb::RightHand, RogueClimbLimb::RightFoot, RogueClimbLimb::LeftFoot };
	const int32* Order = (StepAngle > 0.0f) ? TurnRight : TurnLeft;
	RetreatPlan.Reset();
	FString PlanText;
	for (int32 Index = 0; Index < RogueClimbLimb::Count; ++Index)
	{
		const int32 Limb = Order[Index];
		if (GetLimbPin(Limb).bPinned && !IsFootHanging(Limb))
		{
			RetreatPlan.AddDefaulted_GetRef().Lead = Limb;
			PlanText += FString(TEXT(" ")) + RogueClimbTurnInPlace::LimbName(Limb);
		}
	}
	RetreatStepIndex = RetreatPlan.Num() > 0 ? 0 : INDEX_NONE;
	RetreatStepStartMs = LastPreSimTimeMs;
	bRetreatLeadReleased = false;
	bRetreatFollowReleased = false;
	bIdleRetreatPlanned = true;

	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbTurnInPlace] step %d: roll %+.0f deg -> turn %+.0f (spine %+.0f + capsule %+.0f with the hands, capsule %+.0f with the feet); limbs:%s"),
			R.Step, Roll, FMath::RadiansToDegrees(StepAngle), FMath::RadiansToDegrees(R.BendShare),
			FMath::RadiansToDegrees(StepAngle - R.BendShare), FMath::RadiansToDegrees(R.BendShare),
			PlanText.IsEmpty() ? TEXT(" none gripping (the body turns alone)") : *PlanText);
	}
}

void URogueCharacterMoverComponent::EndClimbTurnInPlace(const TCHAR* Why)
{
	if (!ClimbTurnInPlace.bActive)
	{
		return;
	}
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbTurnInPlace] %s at step %d: roll %+.0f deg"), Why, ClimbTurnInPlace.Step, ClimbUpRollDegrees);
	}
	ClimbTurnInPlace.bActive = false;
	bIdleRetreatPlanned = false; // the usual retreat tidies the limbs up (a stopped one: once idle is committed again)
}

bool URogueCharacterMoverComponent::IsClimbTurnInPlaceStepDone() const
{
	// Both halves done: the capsule has turned the whole step (it lands exactly on it) and the spine is straight again.
	return ClimbTurnInPlace.bActive && ClimbTurnInPlace.HandProgress >= 1.0f && ClimbTurnInPlace.FootProgress >= 1.0f;
}

FTransform URogueCharacterMoverComponent::GetClimbTurnInPlaceTargetMeshXform(const FTransform& MeshXform) const
{
	const USceneComponent* Updated = GetUpdatedComponent();
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	if (!ClimbTurnInPlace.bActive || !Updated || N.IsZero())
	{
		return MeshXform;
	}
	// The mesh turned about the hips by what is left of the step: a turn Q about P maps x to P + Q (x - P), i.e. (Q, P - Q P).
	const FQuat Q(N, ClimbTurnInPlace.StepAngle - ClimbTurnInPlace.Applied);
	const FVector Pivot = Updated->GetComponentTransform().TransformPosition(ClimbTurnInPlace.PivotLocal);
	return MeshXform * FTransform(Q, Pivot - Q.RotateVector(Pivot));
}

float URogueCharacterMoverComponent::GetClimbTurnInPlacePhaseProgress(bool bHands) const
{
	float Sum = 0.0f;
	int32 Limbs = 0;
	for (int32 Index = 0; Index < RetreatPlan.Num(); ++Index)
	{
		const int32 Limb = RetreatPlan[Index].Lead;
		const bool bHand = Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand;
		if (bHand != bHands)
		{
			continue;
		}
		++Limbs;
		if (Index < RetreatStepIndex)
		{
			Sum += 1.0f; // its step is done
			continue;
		}
		if (Index > RetreatStepIndex || !bRetreatLeadReleased)
		{
			continue; // not lifted yet (a later step, or the weight shift's lead-in)
		}
		const FClimbLimbPin& Pin = GetLimbPin(Limb);
		if (!Pin.bRegripSwing)
		{
			Sum += 1.0f; // landed (or nothing to swing: a foot left hanging)
			continue;
		}
		// In flight: through its arc, eased like it. The arc's length is set on its first tick; until then it hasn't moved.
		if (Pin.RegripSwingDuration > 0.0f)
		{
			const float Time01 = FMath::Clamp(static_cast<float>((LastPreSimTimeMs - Pin.RegripSwingStartMs) * 0.001 / Pin.RegripSwingDuration), 0.0f, 1.0f);
			Sum += FMath::SmoothStep(0.0f, 1.0f, Time01);
		}
	}
	if (Limbs == 0)
	{
		// None of this kind to move (no gripping hands, both feet hanging): this half follows the other.
		return bHands ? 1.0f : GetClimbTurnInPlacePhaseProgress(/*bHands*/ true);
	}
	return Sum / static_cast<float>(Limbs);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// THE RE-GRIP SWING
// ---------------------------------------------------------------------------------------------------------------------------------

void URogueCharacterMoverComponent::BeginRegripSwing(FClimbLimbPin& Pin) const
{
	const auto& LimbSetupSettings = Profile().LimbSetup;
	// Release = unpin. The predictive resolver (run right after this) re-locks the limb in this same tick - at its idle grip
	// at idle (the idle clip's flat stance gives W = 1), on the current clip's plant while moving; bRegripSwing marks it in
	// flight until it lands.
	Pin.bPinned = false;
	Pin.bRegripSwing = true;

	// Start of the swing arc: the IK target as last SHOWN (after the reach cap - so a limb released because it was out of
	// reach starts from where it really was, not from the unreachable grip) and that grip's normal (the lift-off direction).
	// The end, duration and lift are sized on the swing's first tick, once the resolver has re-locked the target this tick.
	// A limb the IK wasn't driving last tick (weight 0) wasn't SHOWN there - its last shown target is a frozen grip from an
	// earlier climb, or nothing - so it starts where the animation has it: its contact bone.
	Pin.RegripSwingFrom = Pin.DisplayedWorld.IsZero() ? Pin.FollowWorld : Pin.DisplayedWorld;
	if (!Pin.bFollowValid)
	{
		const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
		const FName Socket = (&Pin == &LeftHandPin) ? LimbSetupSettings.LeftHandSocketName : (&Pin == &RightHandPin) ? LimbSetupSettings.RightHandSocketName
			: (&Pin == &LeftFootPin) ? LimbSetupSettings.LeftFootSocketName : LimbSetupSettings.RightFootSocketName;
		if (Mesh && Mesh->DoesSocketExist(Socket))
		{
			Pin.RegripSwingFrom = Mesh->GetSocketLocation(Socket);
		}
	}
	Pin.RegripSwingFromNormal = Pin.Normal;
	Pin.RegripSwingStartMs = LastPreSimTimeMs;
	Pin.RegripSwingDuration = 0.0f;
}

void URogueCharacterMoverComponent::SizeRegripSwing(FClimbLimbPin& Pin, const FVector& To) const
{
	const auto& RegripSettings = Profile().Regrip;
	const FVector From = Pin.RegripSwingFrom;
	const float Distance = FVector::Dist(From, To);
	const float Rate = ClimbTurnInPlace.bActive ? Profile().TurnInPlace.ClimbTurnInPlacePlayRate : 1.0f;
	Pin.RegripSwingDuration = FMath::Max(RegripSettings.RegripSwingMinDuration, Distance / RegripSettings.RegripSwingSpeed) / Rate;
	Pin.RegripSwingLift = FMath::Min(Distance * RegripSettings.RegripSwingLiftRatio, RegripSettings.RegripSwingMaxLift);
	const USceneComponent* Updated = GetUpdatedComponent();
	const FVector Away = Updated ? 0.5f * (From + To) - Updated->GetComponentLocation() : FVector::ZeroVector;
	Pin.RegripSwingPeelDir = FVector::VectorPlaneProject(Away, Pin.Normal).GetSafeNormal();
}

float URogueCharacterMoverComponent::RegripSwingProgress(float Time01) const
{
	const auto& RegripSettings = Profile().Regrip;
	return RegripSettings.RegripSwingProfile
		? FMath::Clamp(RegripSettings.RegripSwingProfile->GetFloatValue(Time01), 0.0f, 1.0f)
		: FMath::SmoothStep(0.0f, 1.0f, Time01);
}

FVector URogueCharacterMoverComponent::EvaluateRegripSwing(FClimbLimbPin& Pin, const FVector& To, FVector& OutNormal) const
{
	if (Pin.RegripSwingDuration <= 0.f)
	{
		SizeRegripSwing(Pin, To);
	}
	const float Time01 = FMath::Clamp(static_cast<float>((LastPreSimTimeMs - Pin.RegripSwingStartMs) * 0.001 / Pin.RegripSwingDuration), 0.f, 1.f);
	if (Time01 >= 1.f)
	{
		Pin.bRegripSwing = false;
	}
	return SampleRegripSwing(Pin, To, OutNormal, RegripSwingProgress(Time01));
}

FVector URogueCharacterMoverComponent::SampleRegripSwing(const FClimbLimbPin& Pin, const FVector& To, FVector& OutNormal, float U) const
{
	const auto& RegripSettings = Profile().Regrip;
	const FVector From = Pin.RegripSwingFrom;
	// Cubic Bezier with both handles straight out along the surface normals: the limb peels straight OFF the start grip,
	// travels across, and comes straight DOWN onto the target. A cubic's midpoint only reaches 3/4 of its handle height, so
	// the handles are scaled to make RegripSwingLift the arc's PEAK. P3 is the live target, so the arc tracks it if it moves.
	const float Handle = Pin.RegripSwingLift / 0.75f;
	FVector Bend = FVector::ZeroVector;
	if ((HangStep.Phase == EHangPhase::TurnReach && &Pin == &RightHandPin)
		|| (HangStep.Phase == EHangPhase::TurnFollow && &Pin == &LeftHandPin))
	{
		// Sweep the hands around opposite sides of the head as the shoulders turn.
		const FVector Forward = (GetHangRight() ^ GetUpDirection()).GetSafeNormal();
		Bend = Forward * (&Pin == &RightHandPin ? 20.0 : -20.0);
	}
	const FVector P1 = From + Pin.RegripSwingFromNormal * Handle + Bend;
	const FVector P2 = To + Pin.Normal * Handle + Bend;
	const float V = 1.0f - U;
	const FVector Point = From * (V * V * V) + P1 * (3.0f * V * V * U) + P2 * (3.0f * V * U * U) + To * (U * U * U);
	OutNormal = FMath::Lerp(Pin.RegripSwingFromNormal, Pin.Normal, U).GetSafeNormal();

	// Peel: lean the normal toward the peel direction by an angle that follows the lift (the arc's height is 3UV of the
	// handle, so 4UV is the lift normalised to 1 at its peak) - flush on both grips, most tilted at the top of the arc.
	const bool bIsHand = &Pin == &LeftHandPin || &Pin == &RightHandPin;
	const float PeelRad = FMath::DegreesToRadians(bIsHand ? RegripSettings.RegripHandPeelAngle : RegripSettings.RegripFootPeelAngle) * 4.0f * U * V;
	const FVector PeelDir = FVector::VectorPlaneProject(Pin.RegripSwingPeelDir, OutNormal).GetSafeNormal();
	if (!PeelDir.IsZero() && !FMath::IsNearlyZero(PeelRad))
	{
		OutNormal = OutNormal * FMath::Cos(PeelRad) + PeelDir * FMath::Sin(PeelRad);
	}

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
	{
		DrawDebugSphere(GetWorld(), Point, 4.0f, 8, FColor::Orange, false, -1.0f, 0, 0.5f);
		DrawDebugLine(GetWorld(), Point, Point + OutNormal * 15.0f, FColor::Orange, false, -1.0f, 0, 0.5f);
	}
#endif

	return Point;
}

// ---------------------------------------------------------------------------------------------------------------------------------
// THE WEIGHT SHIFT
// ---------------------------------------------------------------------------------------------------------------------------------

bool URogueCharacterMoverComponent::IsLimbUnloaded(int32 Limb) const
{
	if (ForcedHang.Retreat.bActive)
	{
		// Both feet start free. A hand unloads on the lead-in and supports again on landing.
		return Limb < RogueClimbLimb::LeftHand ? ForcedHang.Retreat.Progress[Limb] < 1.f : ForcedHang.Retreat.IsMoving(Limb);
	}
	// Unloaded = in the current step (once it has started, not during the gap before it), from the step's start until the
	// limb lands: not yet released (the lead-in, when only the body moves), or released and still swinging.
	if (!RetreatPlan.IsValidIndex(RetreatStepIndex) || LastPreSimTimeMs < RetreatStepStartMs)
	{
		return false;
	}
	const FClimbRetreatStep& Step = RetreatPlan[RetreatStepIndex];
	if (Limb != Step.Lead && Limb != Step.Follow)
	{
		return false;
	}
	const bool bReleased = (Limb == Step.Lead) ? bRetreatLeadReleased : bRetreatFollowReleased;
	return !bReleased || GetLimbPin(Limb).bRegripSwing;
}

void URogueCharacterMoverComponent::RefreshClimbWeightShift(const USkeletalMeshComponent* Mesh)
{
	const auto& WeightShiftSettings = Profile().WeightShift;
	const auto& LimbSetupSettings = Profile().LimbSetup;
	// Off the wall (falling, mantles): no shift. Into a mantle up the PUBLISHED shift and chest rotation (the dead hang's drop
	// included) fade with the montage's blend-in like the limb IK; any other exit drops them at once.
	if (!IsClimbing() && !IsCornerTurning())
	{
		BodyShiftWorld = FVector::ZeroVector;
		BodyShiftRate = FVector::ZeroVector;
		LastPublishedBodyShiftWorld = FVector::ZeroVector;
		const float ExitFadeSpeed = GetClimbExitFadeSpeed();
		const float Dt = LastPreSimDeltaSeconds;
		if (ExitFadeSpeed > 0.0f && Dt > 0.0f)
		{
			ClimbBodyShift = FMath::VInterpTo(ClimbBodyShift, FVector::ZeroVector, Dt, ExitFadeSpeed);
			ClimbChestRotation = FMath::QInterpTo(ClimbChestRotation.Quaternion(), FQuat::Identity, Dt, ExitFadeSpeed).Rotator();
		}
		else
		{
			ClimbBodyShift = FVector::ZeroVector;
			ClimbChestRotation = FRotator::ZeroRotator;
		}
		return;
	}

	// Wall frame: WallUp = the climber's own up on the wall (gravity's, unless a moving skin rolled the climber - GetClimbWallUp),
	// WallRight = across it (sign irrelevant - the shift projects onto it and back, and the chest tilt is built from the same axis).
	// Gravity's up still fades the hip-in on a slab.
	const FVector N = ClimbDominantSurfaceNormalCache.GetSafeNormal();
	const FVector Up = GetUpDirection();
	const FVector WallUp = N.IsZero() ? FVector::ZeroVector : GetClimbWallUp(N);
	const FVector WallRight = FVector::CrossProduct(N, WallUp).GetSafeNormal();

	// Target: zero unless a limb is unloaded - the idle-retreat sequencer's step, or a foot hanging at idle (counted as
	// swinging) - so moving, corner turns and rest all ease back to 0. Not in a full lower-body hang (both feet): the hang pose
	// owns the body there, and shifting it toward the hands would read as a pull-up.
	FVector Target = FVector::ZeroVector;
	FVector LoadCentroid = FVector::ZeroVector;
	FVector FullCentroid = FVector::ZeroVector;
	bool bAnyUnloaded = false;
	if (WeightShiftSettings.bIdleWeightShift && IsClimbing() && !WallUp.IsZero() && !IsLowerBodyHanging())
	{
		const bool bIdle = GetClimbMoveSpeedFraction() <= Profile().FootIK.FootPlantIdleInputDeadzone;
		FVector LoadSum = FVector::ZeroVector;
		int32 LoadCount = 0;
		bool bHandUnloaded = false;
		for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
		{
			const FClimbLimbPin& Pin = GetLimbPin(Limb);
			const bool bHangingFoot = bIdle && IsFootHanging(Limb);
			const bool bUnloaded = IsLimbUnloaded(Limb) || bHangingFoot;

			// The grip the limb bears (or bore) weight on. A released retreating limb's pin is already re-locked at its idle
			// grip, so it counts from where it left (only the along-wall part matters, so the swing's standoff is harmless). A
			// hanging foot counts from its last hold, or - never held - from where the foot is.
			FVector Grip = (bUnloaded && Pin.bRegripSwing) ? Pin.RegripSwingFrom : Pin.Location;
			if (ForcedHang.Retreat.bActive && Limb >= RogueClimbLimb::LeftHand && ForcedHang.Retreat.Progress[Limb] < 1.f)
			{
				Grip = Pin.RegripSwingFrom;
			}
			if (bHangingFoot && !Pin.bHasLastPin && Mesh)
			{
				Grip = Mesh->GetSocketLocation(Limb == RogueClimbLimb::LeftFoot ? LimbSetupSettings.LeftFootSocketName : LimbSetupSettings.RightFootSocketName);
			}
			FullCentroid += Grip;
			if (bUnloaded)
			{
				bAnyUnloaded = true;
				bHandUnloaded |= Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand;
			}
			else
			{
				LoadSum += Grip;
				++LoadCount;
			}
		}
		FullCentroid /= static_cast<double>(RogueClimbLimb::Count);

		if (bAnyUnloaded && LoadCount > 0)
		{
			// Sit over the holds still bearing weight: shift by how far their centroid sits from the all-four centroid, split
			// along the wall (sideways / up-down get their own gains), capped so a planted limb stays within reach.
			LoadCentroid = LoadSum / LoadCount;
			const FVector Delta = LoadCentroid - FullCentroid;
			const FVector AlongWall = WallRight * (FVector::DotProduct(Delta, WallRight) * WeightShiftSettings.WeightShiftLateralGain)
				+ WallUp * (FVector::DotProduct(Delta, WallUp) * WeightShiftSettings.WeightShiftVerticalGain);
			Target = AlongWall.GetClampedToMaxSize(WeightShiftSettings.WeightShiftMaxDistance);

			// Hip-in while a hand is off: hips toward the wall, faded out as the wall leans back into a slab (N . Up > 0).
			if (bHandUnloaded)
			{
				const float SlabFade = 1.0f - FMath::SmoothStep(0.0f,
					FMath::Sin(FMath::DegreesToRadians(WeightShiftSettings.WeightShiftHipInSlabFadeAngle)), static_cast<float>(FVector::DotProduct(N, Up)));
				Target -= N * (WeightShiftSettings.WeightShiftHipInDepth * SlabFade);
			}
		}
	}

	// Critically damped: eases onto the holds and back without overshoot (the target steps as limbs unload / land). Then the
	// speed cap: limit this tick's move, and the smoother's own rate with it, so it can't build up speed it isn't allowed
	// to use (a big target jump then plays out as an even glide that still eases into the end).
	const FVector PrevShift = BodyShiftWorld;
	FMath::CriticallyDampedSmoothing(BodyShiftWorld, BodyShiftRate, Target, FVector::ZeroVector,
		LastPreSimDeltaSeconds, WeightShiftSettings.WeightShiftSmoothingTime);
	if (WeightShiftSettings.WeightShiftMaxSpeed > 0.0f && LastPreSimDeltaSeconds > 0.0f)
	{
		BodyShiftWorld = PrevShift + (BodyShiftWorld - PrevShift).GetClampedToMaxSize(WeightShiftSettings.WeightShiftMaxSpeed * LastPreSimDeltaSeconds);
		BodyShiftRate = BodyShiftRate.GetClampedToMaxSize(WeightShiftSettings.WeightShiftMaxSpeed);
	}

	// Chest, read back off the SMOOTHED shift so it moves exactly with the body. Rotating WallUp about (WallUp x Dir) by a
	// positive angle swings it toward Dir:
	//   (a) tilt - the chest's top toward the sideways shift (axis WallUp x WallRight = the wall normal);
	//   (b) lean - the chest's top back off the wall by the angle that keeps the shoulders put as the hips press in.
	FQuat ChestWorld = FQuat::Identity;
	if (!WallUp.IsZero())
	{
		const float Sideways = static_cast<float>(FVector::DotProduct(BodyShiftWorld, WallRight));
		const float HipIn = FMath::Max(0.0f, -static_cast<float>(FVector::DotProduct(BodyShiftWorld, N)));
		const FQuat Tilt(FVector::CrossProduct(WallUp, WallRight), FMath::DegreesToRadians(WeightShiftSettings.WeightShiftChestTiltPerCm * Sideways));
		const FQuat Lean(FVector::CrossProduct(WallUp, N), WeightShiftSettings.WeightShiftChestLeanScale * FMath::Atan2(HipIn, WeightShiftSettings.WeightShiftShoulderHeight));
		ChestWorld = Lean * Tilt;

		// (c) the turn in place's bend (RefreshClimbTurnInPlace): the chest turned about the wall's normal after the re-gripping hands -
		// a turn toward the climber's right swings its top right, like the tilt.
		ChestWorld = FQuat(N, ClimbTurnInPlaceBend) * ChestWorld;
	}

	// Publish in mesh space for the Control Rig (a world rotation R is M^-1 * R * M in the component's frame).
	if (Mesh)
	{
		const FTransform MeshXform = Mesh->GetComponentTransform();
		const FQuat MeshQuat = MeshXform.GetRotation();
		// The dead hang's drop rides the same pelvis offset (RefreshDeadHang, just before this); the chest reads only the weight
		// shift.
		const FVector TotalShiftWorld = BodyShiftWorld + DeadHangDropWorld;
		ClimbBodyShift = MeshXform.InverseTransformVector(TotalShiftWorld);
		ClimbChestRotation = (MeshQuat.Inverse() * ChestWorld * MeshQuat).Rotator();
		LastPublishedBodyShiftWorld = TotalShiftWorld;
	}

#if ENABLE_DRAW_DEBUG
	// Load-bearing centroid (amber) vs all-four centroid (white) on the wall, and the shift from the capsule centre.
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld() && GetUpdatedComponent())
	{
		if (bAnyUnloaded)
		{
			DrawDebugPoint(GetWorld(), LoadCentroid, 10.0f, FColor::Orange, false, -1.0f);
			DrawDebugPoint(GetWorld(), FullCentroid, 10.0f, FColor::White, false, -1.0f);
		}
		if (!BodyShiftWorld.IsNearlyZero(0.1f))
		{
			const FVector Center = GetUpdatedComponent()->GetComponentLocation();
			DrawDebugLine(GetWorld(), Center, Center + BodyShiftWorld, FColor::Orange, false, -1.0f, 0, 1.0f);
			DrawDebugSphere(GetWorld(), Center + BodyShiftWorld, 3.0f, 8, FColor::Orange, false, -1.0f, 0, 0.5f);
		}
	}
#endif
}
