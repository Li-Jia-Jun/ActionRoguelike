#include "RogueHangTraverseTransition.h"
#include "RogueCharacterMoverComponent.h"
#include "RogueHangTraverseMode.h"
#include "MoverSimulationTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueHangTraverseTransition)

FTransitionEvalResult URogueHangTraverseTransition::Evaluate_Implementation(const FSimulationTickParams& Params) const
{
	// Pre-sim chooses the owner once. Re-evaluation after a mode change must be idempotent.
	const auto* Mover = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	const FName Mode = Params.StartState.SyncState.MovementMode;
	if (Mover && !Mover->HasForcedHangCatch() && (Mode == URogueClimbMode::ModeName || Mode == URogueHangTraverseMode::ModeName))
	{
		const FName Target = Mover->IsHangControllingMove() ? URogueHangTraverseMode::ModeName : URogueClimbMode::ModeName;
		if (Mode != Target)
		{
			return FTransitionEvalResult(Target);
		}
	}
	return FTransitionEvalResult::NoTransition;
}
