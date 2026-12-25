#pragma once

#include "RogueClimbMode.h"
#include "RogueForcedHangMode.generated.h"

/** Ride the surface without locomotion while the two grips carry the body.
 *  The climb's swept contact, orientation and sync-state update stay in effect. */
UCLASS(MinimalAPI)
class URogueForcedHangMode : public URogueClimbMode
{
	GENERATED_UCLASS_BODY()

public:
	ACTIONROGUELIKE_API static const FName ModeName;

	virtual void GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;
};
