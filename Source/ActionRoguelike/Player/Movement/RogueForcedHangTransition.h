#pragma once

#include "MovementModeTransition.h"
#include "RogueForcedHangTransition.generated.h"

/** Switch ownership of the same climb anchors between locomotion and a forced hang. */
UCLASS(MinimalAPI)
class URogueForcedHangTransition : public UBaseMovementModeTransition
{
	GENERATED_BODY()

public:
	virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;
};
