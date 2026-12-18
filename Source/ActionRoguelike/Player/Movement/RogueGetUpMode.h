// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "MovementMode.h"
#include "Engine/EngineTypes.h"
#include "RogueGetUpMode.generated.h"

class UCommonLegacyMovementSettings;

/**
 * URogueGetUpMode: a one-shot Mover movement mode that stands a body lying on walkable ground back up (the get-up rule:
 * URogueCharacterMoverComponent::ShouldBeginGetUp).
 *
 * Like the mantle, the motion comes from an FLayeredMove_AnimRootMotion (the authored root-motion get-up montage, queued by
 * URogueCharacterMoverComponent::BeginGetUp) running with MixMode=OverrideAll; this mode executes its proposed move. On its first
 * tick it puts the capsule where BeginGetUp placed the get-up - the clip's first frame on the ground under the pelvis - and from
 * there the clip's root motion moves and turns it (a clip that lies down by its root stands the capsule up itself); once the body
 * stands on its floor, a slope is eased out to world-vertical (StraightenGetUp). A climb-family mode (its tag
 * is a child of Mover.Climb), so the climb capsule stays and the climb pose stays under the montage while it blends in.
 * URogueGetUpTransition owns entry (from the climb or a corner turn's rest) and the hand-off to Walking when the move ends.
 */
UCLASS(MinimalAPI, Blueprintable, BlueprintType)
class URogueGetUpMode : public UBaseMovementMode
{
	GENERATED_UCLASS_BODY()

public:
	// Registered movement-mode name for the get-up.
	ACTIONROGUELIKE_API static const FName ModeName;

	virtual void GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const override;

	virtual void SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState) override;

	// Relax the capsule's collision for the get-up: it starts turned onto the ground, and the root motion stands it up from there
	// (the walking capsule's fit test, with its push-out, places it as Walking takes over).
	virtual void Activate() override;
	virtual void Deactivate() override;

protected:
	virtual void OnRegistered(const FName ModeName) override;
	virtual void OnUnregistered() override;

	TObjectPtr<const UCommonLegacyMovementSettings> CommonLegacySettings;

	// Capsule collision setting captured on Activate() and restored on Deactivate().
	TEnumAsByte<ECollisionEnabled::Type> PrevCollisionEnabled = ECollisionEnabled::QueryAndPhysics;
};
