// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueGiantAIController.h"
#include "AI/Giant/RogueGiantCharacter.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"


static TAutoConsoleVariable<bool> CVarGiantDebugPatrol(TEXT("game.giant.DebugPatrol"), false,
	TEXT("Draw the giant's patrol: points with their reach radius (green) and passed radius (yellow), and a line to the current target."),
	ECVF_Cheat);


ARogueGiantAIController::ARogueGiantAIController()
{
	PrimaryActorTick.bCanEverTick = true;
}


void ARogueGiantAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	Giant = Cast<ARogueGiantCharacter>(InPawn);
	PatrolState = EPatrolState::Walking;
	PatrolTargetIndex = 0;
	PauseRemainingSeconds = 0.0f;
	bTargetWasAhead = false;
}


void ARogueGiantAIController::OnUnPossess()
{
	Giant = nullptr;

	Super::OnUnPossess();
}


void ARogueGiantAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!Giant)
	{
		return;
	}

	const TArray<FVector>& Points = Giant->GetPatrolPointsWorld();
	if (Points.IsEmpty())
	{
		return;
	}
	PatrolTargetIndex %= Points.Num();

	if (PatrolState == EPatrolState::Paused)
	{
		// No input while paused: the anim instance sees no intent and blends to idle.
		PauseRemainingSeconds -= DeltaSeconds;
		if (PauseRemainingSeconds > 0.0f)
		{
			DrawPatrolDebug(*Giant, Points[PatrolTargetIndex]);
			return;
		}
		PatrolState = EPatrolState::Walking;
	}

	const FVector GiantLocation = Giant->GetActorLocation();
	FVector ToTarget = (Points[PatrolTargetIndex] - GiantLocation) * FVector(1.0f, 1.0f, 0.0f);
	const float Distance = ToTarget.Size();
	const bool bTargetAhead = FVector::DotProduct(ToTarget, Giant->GetActorForwardVector()) > 0.0f;
	bTargetWasAhead |= bTargetAhead;

	const float AcceptanceRadius = Giant->GetPatrolAcceptanceRadius();
	const bool bReached = Distance <= AcceptanceRadius;
	// Missed it: the point was ahead, is now behind, and is close. The giant turns in arcs wider than
	// the acceptance radius, so without this it could circle a point forever. Requiring "was ahead"
	// stops a freshly picked point that starts behind the giant (the far end of a short back-and-forth)
	// from counting as passed straight away.
	const bool bPassed = bTargetWasAhead && !bTargetAhead
		&& Distance <= AcceptanceRadius * Giant->GetPatrolPassedRadiusScale();

	if (bReached || bPassed)
	{
		if (Points.Num() == 1)
		{
			// A single point is a destination, not a patrol: stand there.
			DrawPatrolDebug(*Giant, Points[PatrolTargetIndex]);
			return;
		}

		if (AdvancePatrolTarget(*Giant))
		{
			DrawPatrolDebug(*Giant, Points[PatrolTargetIndex]);
			return;
		}
		ToTarget = (Points[PatrolTargetIndex] - GiantLocation) * FVector(1.0f, 1.0f, 0.0f);
	}

	// Intent only: root motion supplies the speed, the movement component the turning.
	Giant->AddMovementInput(ToTarget.GetSafeNormal());

	DrawPatrolDebug(*Giant, Points[PatrolTargetIndex]);
}


bool ARogueGiantAIController::AdvancePatrolTarget(const ARogueGiantCharacter& InGiant)
{
	PatrolTargetIndex = (PatrolTargetIndex + 1) % InGiant.GetPatrolPointsWorld().Num();
	bTargetWasAhead = false;

	const float PauseSeconds = InGiant.GetPatrolPauseSeconds();
	if (PauseSeconds > 0.0f)
	{
		PatrolState = EPatrolState::Paused;
		PauseRemainingSeconds = PauseSeconds;
		return true;
	}
	return false;
}


void ARogueGiantAIController::DrawPatrolDebug(const ARogueGiantCharacter& InGiant, const FVector& Target) const
{
#if ENABLE_DRAW_DEBUG
	if (!CVarGiantDebugPatrol.GetValueOnGameThread())
	{
		return;
	}

	const UWorld* World = GetWorld();
	const TArray<FVector>& Points = InGiant.GetPatrolPointsWorld();

	// The points are stored at capsule-centre height (they're local to the actor); draw them on the ground.
	const float FeetZ = InGiant.GetActorLocation().Z - InGiant.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	auto OnGround = [FeetZ](FVector Point) { Point.Z = FeetZ + 20.0f; return Point; };

	const float AcceptanceRadius = InGiant.GetPatrolAcceptanceRadius();
	const float PassedRadius = AcceptanceRadius * InGiant.GetPatrolPassedRadiusScale();
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		const FVector Point = OnGround(Points[Index]);
		const bool bIsTarget = Index == PatrolTargetIndex;
		DrawDebugCircle(World, Point, AcceptanceRadius, 48, bIsTarget ? FColor::Green : FColor(0, 110, 0), false, -1.0f, 0, bIsTarget ? 12.0f : 6.0f,
			FVector::YAxisVector, FVector::XAxisVector, false);
		DrawDebugCircle(World, Point, PassedRadius, 64, FColor(200, 170, 0), false, -1.0f, 0, 4.0f,
			FVector::YAxisVector, FVector::XAxisVector, false);
		DrawDebugLine(World, Point, OnGround(Points[(Index + 1) % Points.Num()]), FColor(90, 90, 90), false, -1.0f, 0, 4.0f);
	}

	const FVector Feet = OnGround(InGiant.GetActorLocation());
	const FColor TargetLineColor = PatrolState == EPatrolState::Paused ? FColor::Orange : FColor::Cyan;
	DrawDebugLine(World, Feet, OnGround(Target), TargetLineColor, false, -1.0f, 0, 10.0f);
	DrawDebugDirectionalArrow(World, Feet, Feet + InGiant.GetActorForwardVector() * AcceptanceRadius, 300.0f, FColor::White, false, -1.0f, 0, 10.0f);
#endif
}
