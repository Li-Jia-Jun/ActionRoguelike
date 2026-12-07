// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "RogueGiantAnimInstance.generated.h"

class UCharacterMovementComponent;

/**
 * C++ parent for the giant's AnimBP (ABP_Giant). The graph is just Idle <-> Walk.
 *
 * Drive the states with bWantsToMove (the AI's intent), NOT with speed. With root motion, speed is
 * the clip's output: choosing the clip from speed loops back on itself. It's also why ABP_Manny
 * doesn't fit: it feeds world speed into a walk/run blend space, and a 20 m giant's world speed
 * would pick the run.
 *
 * Root Motion Mode is set on init from the owning ARogueGiantCharacter:
 *   root motion on  -> RootMotionFromEverything. Looping clips in a state machine only have their
 *                      root motion extracted (and their root locked) in this mode; in the default
 *                      "From Montages Only" a root-motion walk drags the mesh off the capsule and
 *                      snaps back every loop.
 *   root motion off -> IgnoreRootMotion (fallback for in-place clips; the movement component moves the giant).
 * Any value set in the AnimBP's class defaults is overwritten when the owner is a giant.
 */
UCLASS()
class ACTIONROGUELIKE_API URogueGiantAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	URogueGiantAnimInstance();

protected:
	virtual void NativeInitializeAnimation() override;

	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	/** The controller is asking the giant to move (input acceleration is non-zero). Idle <-> Walk transitions read this. */
	UPROPERTY(BlueprintReadOnly, Category = "Giant")
	bool bWantsToMove = false;

	/** Horizontal speed in world units (cm/s). For display and debugging; don't pick states from it. */
	UPROPERTY(BlueprintReadOnly, Category = "Giant")
	float GroundSpeed = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UCharacterMovementComponent> MovementComp;
};
