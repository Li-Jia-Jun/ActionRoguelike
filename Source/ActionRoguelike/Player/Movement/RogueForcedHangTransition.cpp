#include "RogueForcedHangTransition.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueForcedHangMode.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueForcedHangTransition)

FTransitionEvalResult URogueForcedHangTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	// Pre-sim prepares the grips, phase and pose once. Mover may evaluate again
	// with the full time step after switching, so the decision must be read-only.
	const FName Mode = Params.StartState.SyncState.MovementMode;
	const auto* Mover = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	if (Mover && Mode == URogueClimbMode::ModeName && Mover->HasForcedHangCatch())
	{
		return FTransitionEvalResult(URogueForcedHangMode::ModeName);
	}
	if (Mover && Mode == URogueForcedHangMode::ModeName && !Mover->HasForcedHangCatch())
	{
		return FTransitionEvalResult(URogueClimbMode::ModeName);
	}
	return FTransitionEvalResult::NoTransition;
}
