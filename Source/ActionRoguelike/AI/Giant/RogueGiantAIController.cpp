// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueGiantAIController.h"
#include "AI/Giant/RogueGiantCharacter.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"


static TAutoConsoleVariable<bool> CVarGiantDebugPatrol(TEXT("game.giant.DebugPatrol"), false,
	TEXT("Draw the giant's patrol: points with their reach radius (green) and passed radius (yellow), and a line to the current target."),
	ECVF_Cheat);

static void ShowGiantTestMessage(const FString& Message)
{
	UE_LOG(LogTemp, Display, TEXT("[GiantTest] %s"), *Message);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(0x4749414E54ULL, 3.0f, FColor::Cyan, Message);
	}
}


ARogueGiantAIController::ARogueGiantAIController()
{
	PrimaryActorTick.bCanEverTick = true;
}


void ARogueGiantAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	Giant = Cast<ARogueGiantCharacter>(InPawn);
	bTestPatrolEnabled = false;
	PatrolState = EPatrolState::Walking;
	PatrolTargetIndex = 0;
	PauseRemainingSeconds = 0.0f;
	bTargetWasAhead = false;
}


void ARogueGiantAIController::OnUnPossess()
{
	StopMotionSampling();
	if (TestPlayer.IsValid())
	{
		DisableInput(TestPlayer.Get());
	}
	TestPlayer.Reset();
	Giant = nullptr;

	Super::OnUnPossess();
}

void ARogueGiantAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopMotionSampling();
	Super::EndPlay(EndPlayReason);
}

void ARogueGiantAIController::BindClimbTestControls(APlayerController* Player)
{
	// Put only the test keys on the local input stack. The player still possesses the climber.
	TestPlayer = Player;
	const bool bNeedsBindings = !InputComponent;
	EnableInput(Player);
	if (bNeedsBindings)
	{
		InputComponent->BindKey(EKeys::Zero, IE_Pressed, this, &ARogueGiantAIController::ToggleTestPatrol);
		const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five,
			EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
		static_assert(UE_ARRAY_COUNT(Keys) == static_cast<int32>(ERogueGiantTestKey::Count));
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
		{
			FInputKeyBinding Binding(FInputChord(Keys[Index]), IE_Pressed);
			Binding.KeyDelegate.GetDelegateForManualSet().BindUObject(this, &ARogueGiantAIController::PlayTestMontage,
				static_cast<ERogueGiantTestKey>(Index));
			InputComponent->KeyBindings.Add(MoveTemp(Binding));
		}
	}
	StartMotionSampling();
	ShowGiantTestMessage(TEXT("Giant   |   0  Toggle patrol    1-9  Play montage"));
}

void ARogueGiantAIController::ToggleTestPatrol()
{
	bTestPatrolEnabled = !bTestPatrolEnabled;
	ShowGiantTestMessage(bTestPatrolEnabled ? TEXT("Giant patrol enabled") : TEXT("Giant patrol stopped"));
}

void ARogueGiantAIController::PlayTestMontage(ERogueGiantTestKey Key)
{
	if (!Giant)
	{
		return;
	}

	const int32 Number = static_cast<int32>(Key) + 1;
	UAnimMontage* Montage = Giant->GetTestMontage(Key);
	if (!Montage)
	{
		ShowGiantTestMessage(FString::Printf(TEXT("Assign key %d on the giant under Climb Test > Test Montages"), Number));
		return;
	}
	if (!Montage->IsValidSlot(TEXT("DefaultSlot")))
	{
		ShowGiantTestMessage(FString::Printf(TEXT("%s needs a DefaultSlot track"), *Montage->GetName()));
		return;
	}

	const bool bPlaying = Giant->PlayAnimMontage(Montage) > 0.0f;
	if (bPlaying)
	{
		BeginMotionReport(Number, Montage->GetName());
	}
	ShowGiantTestMessage(FString::Printf(TEXT("Giant  %d   |   %s%s"), Number,
		bPlaying ? TEXT("") : TEXT("Could not play "), *Montage->GetName()));
}


void ARogueGiantAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	bWalkCommand = false;

	if (!Giant)
	{
		return;
	}

	if (Giant->HasClimbTestControls())
	{
		// A level-placed giant can be possessed before the local player exists.
		if (!TestPlayer.IsValid())
		{
			APlayerController* Player = GetWorld()->GetFirstPlayerController();
			if (Player && Player->IsLocalPlayerController())
			{
				BindClimbTestControls(Player);
			}
		}
		// Keep the current target and any remaining pause. The montage owns the pose and its root motion.
		if (!bTestPatrolEnabled || Giant->GetCurrentMontage())
		{
			return;
		}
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
	bWalkCommand = true;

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
