// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "RogueGiantAIController.generated.h"

class ARogueGiantCharacter;
enum class ERogueGiantTestKey : uint8;

/**
 * The giant's brain: walks its patrol points in a loop, optionally idling at each one.
 *
 * Steers with AddMovementInput only. That input is the giant's intent: the anim instance turns it
 * into Idle <-> Walk, root motion turns the walk into speed, and the movement component turns the
 * giant toward the input direction in wide arcs. No NavMesh and no Behaviour Tree; when the giant
 * needs to react to a climber, this logic is what gets swapped for a StateTree.
 *
 * Debug: game.giant.DebugPatrol 1
 */
UCLASS()
class ACTIONROGUELIKE_API ARogueGiantAIController : public AAIController
{
	GENERATED_BODY()

public:
	ARogueGiantAIController();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;

	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	enum class EPatrolState : uint8
	{
		Walking,
		Paused,
	};

	/** Moves the target to the next point; returns true if the giant should now stand idle. */
	bool AdvancePatrolTarget(const ARogueGiantCharacter& Giant);

	void DrawPatrolDebug(const ARogueGiantCharacter& Giant, const FVector& Target) const;

	void BindClimbTestControls(APlayerController* Player);
	void ToggleTestPatrol();
	void PlayTestMontage(ERogueGiantTestKey Key);

	// Test controls only. Sample the completed pose after root motion, bones and rider have all ticked.
	void StartMotionSampling();
	void StopMotionSampling();
	void SampleMotion(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void BeginMotionReport(int32 Number, const FString& Action);
	void FinishMotionReport();

	struct FMotionPeaks
	{
		double Speed = 0.0;
		double RawAcceleration = 0.0;
		double FilteredAcceleration = 0.0;
	};
	struct FMotionPoint
	{
		FName Name;
		int32 Bone = INDEX_NONE; // Capsule when unset.
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector Acceleration = FVector::ZeroVector;
		FMotionPeaks Peaks;
	};
	TArray<FMotionPoint> MotionPoints;
	FDelegateHandle MotionHandle;
	double PreviousMotionDt = 0.0;
	int32 MotionKey = INDEX_NONE;
	FString MotionAction;
	double MotionSeconds = 0.0;
	float MotionSmoothing = 0.f;
	bool bWalkCommand = false;
	bool bSampledRider = false;
	FMotionPeaks RiderPeaks;

	TWeakObjectPtr<APlayerController> TestPlayer;
	bool bTestPatrolEnabled = false;

	UPROPERTY(Transient)
	TObjectPtr<ARogueGiantCharacter> Giant;

	EPatrolState PatrolState = EPatrolState::Walking;

	int32 PatrolTargetIndex = 0;

	float PauseRemainingSeconds = 0.0f;

	/** The current target has been in front of the giant at some point (needed to tell "passed it" from "it starts behind"). */
	bool bTargetWasAhead = false;
};
