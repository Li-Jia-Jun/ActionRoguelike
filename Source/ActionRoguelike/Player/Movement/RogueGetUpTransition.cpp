// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueGetUpTransition.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueGetUpMode.h"
#include "MoverComponent.h"
#include "MoverSimulationTypes.h"
#include "MoverDataModelTypes.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueGetUpTransition)

FTransitionEvalResult URogueGetUpTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	const URogueCharacterMoverComponent* MoverComp = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	if (!MoverComp)
	{
		return FTransitionEvalResult::NoTransition;
	}

	if (Params.StartState.SyncState.MovementMode == URogueGetUpMode::ModeName)
	{
		// Completion: the anim-root-motion layered move has finished (montage ended / never queued) -> stand and walk.
		if (!Params.StartState.SyncState.LayeredMoves.HasMove<FLayeredMove_AnimRootMotion>())
		{
			const UCommonLegacyMovementSettings* Settings = MoverComp->FindSharedSettings<UCommonLegacyMovementSettings>();
			return FTransitionEvalResult(Settings ? Settings->GroundMovementModeName : DefaultModeNames::Walking);
		}
		return FTransitionEvalResult::NoTransition;
	}

	// Entry: the get-up rule (which states it covers, lying, the input) is the component's.
	return MoverComp->ShouldBeginGetUp(Params.StartState.InputCmd)
		? FTransitionEvalResult(URogueGetUpMode::ModeName)
		: FTransitionEvalResult::NoTransition;
}

void URogueGetUpTransition::Trigger_Implementation(const FSimulationTickParams& Params)
{
	// The start mode hasn't advanced yet at Trigger time: only entering starts the get-up.
	URogueCharacterMoverComponent* MoverComp = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	if (MoverComp && Params.StartState.SyncState.MovementMode != URogueGetUpMode::ModeName)
	{
		MoverComp->BeginGetUp();
	}
}
