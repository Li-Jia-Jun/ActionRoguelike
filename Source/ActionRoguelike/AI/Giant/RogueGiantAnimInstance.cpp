// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueGiantAnimInstance.h"
#include "AI/Giant/RogueGiantCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"


URogueGiantAnimInstance::URogueGiantAnimInstance()
{
	// Default for the AnimBP editor preview, where the owner isn't a giant.
	RootMotionMode = ERootMotionMode::RootMotionFromEverything;
}


void URogueGiantAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	const ARogueGiantCharacter* Giant = Cast<ARogueGiantCharacter>(GetOwningActor());
	if (!Giant)
	{
		return;
	}

	MovementComp = Giant->GetCharacterMovement();
	SetRootMotionMode(Giant->UsesRootMotion() ? ERootMotionMode::RootMotionFromEverything : ERootMotionMode::IgnoreRootMotion);
}


void URogueGiantAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!MovementComp)
	{
		return;
	}

	// Acceleration here is the controller's input scaled by MaxAcceleration, which works the same with
	// or without root motion, so it reads intent and not the result.
	bWantsToMove = !MovementComp->GetCurrentAcceleration().IsNearlyZero();
	GroundSpeed = MovementComp->Velocity.Size2D();
}
