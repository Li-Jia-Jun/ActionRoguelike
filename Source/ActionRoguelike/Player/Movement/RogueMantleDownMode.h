// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "MovementMode.h"
#include "Engine/EngineTypes.h"
#include "RogueMantleDownMode.generated.h"

/**
 * Drops from a ledge to a wall hang. The montage's first warp window aligns the approach at
 * the lip and the second lands the feet and facing on the wall. Apply the warped root motion
 * unswept so the capsule can clear the lip. URogueMantleDownTransition handles entry and the
 * handoff to Climbing.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType)
class URogueMantleDownMode : public UBaseMovementMode
{
	GENERATED_UCLASS_BODY()

public:
	// Registered movement-mode name for the mantle-down.
	ACTIONROGUELIKE_API static const FName ModeName;

	virtual void GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;

	virtual void SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;

protected:
	// Write the post-move transform and velocities back into the output sync state.
	void CaptureFinalState(USceneComponent* UpdatedComponent, const FMovementRecord& Record, const FVector& AngularVelocityDegrees, FMoverDefaultSyncState& OutputSyncState) const;
};
