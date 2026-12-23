#include "RogueClimbSwingTestWall.h"

#include "RogueRideAnchor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

ARogueClimbSwingTestWall::ARogueClimbSwingTestWall()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	Tags.AddUnique(FRogueRideAnchor::RideableMoverTag);
}

void ARogueClimbSwingTestWall::BeginPlay()
{
	Super::BeginPlay();
	Origin = GetActorLocation();
}

FVector ARogueClimbSwingTestWall::OffsetAt(int32 Case, double Time)
{
	auto Ease = [](double T) { return 0.5 - 0.5 * FMath::Cos(UE_DOUBLE_PI * FMath::Clamp(T, 0.0, 1.0)); };
	if (Case == 3)
	{
		// Accelerate gently to 900 cm/s, cruise and brake. Peak acceleration is
		// 1178 cm/s^2, so only the default speed threshold should release the feet.
		constexpr double Ramp = 1.2, Cruise = 0.6, Speed = 900.0;
		constexpr double Duration = Ramp * 2 + Cruise;
		constexpr double Travel = Speed * (Ramp + Cruise);
		auto RampDistance = [](double T)
		{
			return 0.5 * Speed * (T - Ramp / UE_DOUBLE_PI * FMath::Sin(UE_DOUBLE_PI * T / Ramp));
		};
		const double X = Time < Ramp ? RampDistance(Time)
			: Time < Ramp + Cruise ? Speed * (Time - Ramp * 0.5)
			: Time < Duration ? Travel - RampDistance(Duration - Time)
			: Travel * (1.0 - Ease((Time - Duration - 2.0) / 5.0));
		return FVector::ForwardVector * X;
	}

	// Same distance at two rates for a direct comparison. A fast stroke peaks
	// at about 486 cm/s and 2773 cm/s^2. The slow stroke stays below both limits.
	const double Duration = Case == 4 ? 1.6 : 0.55;
	const double Distance = 170.0 * (Ease(Time / Duration) - Ease((Time - Duration - 2.0) / 1.6));
	return (Case == 2 ? FVector::ForwardVector : FVector::RightVector) * Distance;
}

void ARogueClimbSwingTestWall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!ActiveCase)
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn || FVector::Dist2D(Pawn->GetActorLocation(), Origin) > 750.0)
		{
			return;
		}
		const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
		{
			if (PC->WasInputKeyJustPressed(Keys[Index]))
			{
				ActiveCase = Index + 1;
				Elapsed = 0.0;
				break;
			}
		}
		if (!ActiveCase)
		{
			return;
		}
	}
	Elapsed += DeltaSeconds;
	const FVector Offset = OffsetAt(ActiveCase, Elapsed);
	SetActorLocation(Origin + Offset);
	if (Elapsed > 0.1 && Offset.IsNearlyZero())
	{
		ActiveCase = 0;
	}
}
