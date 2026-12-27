#pragma once

#include "RogueClimbMode.h"
#include "RogueHangTraverseMode.generated.h"

/** Hands drive travel. Share climb attachment, swept collision and the sustained climb tag. */
UCLASS(MinimalAPI)
class URogueHangTraverseMode : public URogueClimbMode
{
	GENERATED_BODY()

public:
	ACTIONROGUELIKE_API static const FName ModeName;

	virtual void GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;
};
