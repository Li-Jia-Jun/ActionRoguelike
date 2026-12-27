#pragma once

#include "MovementModeTransition.h"
#include "RogueHangTraverseTransition.generated.h"

/** Switch ownership of the same climb anchors between braced climbing and suspended traversal. */
UCLASS(MinimalAPI)
class URogueHangTraverseTransition : public UBaseMovementModeTransition
{
	GENERATED_BODY()

public:
	virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;
};
