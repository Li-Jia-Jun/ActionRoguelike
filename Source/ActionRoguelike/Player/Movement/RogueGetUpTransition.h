// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "MovementModeTransition.h"
#include "RogueGetUpTransition.generated.h"

/**
 * URogueGetUpTransition: global Mover transition owning entry into the get-up mode and its hand-off back out.
 *
 *  - Enter: the mover component's get-up rule (ShouldBeginGetUp) - the body lies on walkable ground in the climb or at a corner
 *    turn's rest, and this tick's input is a stick push or jump.
 *  - Complete: getting up and the anim-root-motion layered move has ended (montage finished) -> hand off to Walking.
 *
 * Registered globally in URogueCharacterMoverComponent::InitializeComponent, FIRST: lying on the ground, any input gets up -
 * ahead of the mantle and the corner turn (which a stick also starts) and of the climb's jump-off.
 */
UCLASS(MinimalAPI)
class URogueGetUpTransition : public UBaseMovementModeTransition
{
	GENERATED_BODY()

public:
	virtual FTransitionEvalResult Evaluate_Implementation(const FSimulationTickParams& Params) const override;

	// Fires when this transition is taken; starts the get-up (its start pose, montage and layered move) on entry.
	virtual void Trigger_Implementation(const FSimulationTickParams& Params) override;
};
