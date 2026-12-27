#include "RogueForcedHangTransition.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueForcedHangMode.h"
#include "RogueHangTraverseMode.h"
#include "RogueCornerTurnMode.h"
#include "RogueMantleMode.h"
#include "RogueMantleDownMode.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueForcedHangTransition)

FTransitionEvalResult URogueForcedHangTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	// Pre-sim prepares the grips, phase and pose once. Mover may evaluate again
	// with the full time step after switching, so the decision must be read-only.
	const FName Mode = Params.StartState.SyncState.MovementMode;
	const auto* Mover = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	if (Mover && Mover->HasForcedHangCatch() && (Mode == URogueClimbMode::ModeName || Mode == URogueHangTraverseMode::ModeName
		|| Mode == URogueCornerTurnMode::ModeName
		|| Mode == URogueMantleMode::ModeName || Mode == URogueMantleDownMode::ModeName))
	{
		return FTransitionEvalResult(URogueForcedHangMode::ModeName);
	}
	if (Mover && Mode == URogueForcedHangMode::ModeName && !Mover->HasForcedHangCatch())
	{
		return FTransitionEvalResult(Mover->IsReturningToCorner() ? URogueCornerTurnMode::ModeName
			: Mover->IsHangControllingMove() ? URogueHangTraverseMode::ModeName : URogueClimbMode::ModeName);
	}
	return FTransitionEvalResult::NoTransition;
}
