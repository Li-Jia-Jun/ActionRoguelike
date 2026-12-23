#include "RogueClimbSwingTestWall.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueRideAnchor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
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
	Origin = FTransform(GetActorQuat(), GetActorLocation());
	if (const UStaticMesh* Mesh = GetStaticMeshComponent()->GetStaticMesh())
	{
		HalfSize = Mesh->GetBounds().BoxExtent * GetActorScale3D().GetAbs();
	}
}

FTransform ARogueClimbSwingTestWall::MotionAt(double Time, double& OutDuration) const
{
	if (ActiveCase <= 3)
	{
		// Cosine velocity ramps isolate the two triggers. 1/2 peak at 600 cm/s and
		// 3366 cm/s². 3 reaches 900 cm/s while acceleration stays below 884 cm/s².
		const bool bSpeed = ActiveCase == 3;
		const double Travel = bSpeed ? 3600.0 : 1200.0;
		const double Speed = bSpeed ? 900.0 : 600.0;
		const double Ramp = bSpeed ? 1.6 : 0.28;
		OutDuration = Travel / Speed + Ramp;
		auto RampDistance = [Ramp, Speed](double T)
		{
			return 0.5 * Speed * (T - Ramp / UE_DOUBLE_PI * FMath::Sin(UE_DOUBLE_PI * T / Ramp));
		};
		const double Distance = Time < Ramp ? RampDistance(Time)
			: Time < OutDuration - Ramp ? Speed * (Time - Ramp * 0.5)
			: Travel - RampDistance(FMath::Max(0.0, OutDuration - Time));
		return FTransform((ActiveCase == 1 ? FVector::RightVector : FVector::ForwardVector) * Distance);
	}

	// Yaw about the right edge like a door, or roll up around the bottom left corner.
	// The offset pivots give the center of the face a substantial arc in both cases.
	const bool bYaw = ActiveCase == 4;
	OutDuration = bYaw ? 1.1 : 0.7;
	const FVector Pivot = bYaw ? FVector(0., HalfSize.Y, 0.) : FVector(0., -HalfSize.Y, -HalfSize.Z);
	const double Alpha = 0.5 - 0.5 * FMath::Cos(UE_DOUBLE_PI * FMath::Min(Time / OutDuration, 1.0));
	const FQuat Turn(bYaw ? FVector::UpVector : FVector::ForwardVector, FMath::DegreesToRadians(bYaw ? 90.0 : 45.0) * Alpha);
	return FTransform(Turn, Pivot - Turn.RotateVector(Pivot));
}

void ARogueClimbSwingTestWall::ResetStation()
{
	SetActorLocationAndRotation(Origin.GetLocation(), Origin.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (APawn* Pawn = PC ? PC->GetPawn() : nullptr)
	{
		if (auto* Mover = Pawn->FindComponentByClass<URogueCharacterMoverComponent>())
		{
			Mover->TeleportWithClimbBase(GetStaticMeshComponent());
		}
	}
	ActiveCase = 0;
	Elapsed = 0.0;
}

void ARogueClimbSwingTestWall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!ActiveCase)
	{
		APlayerController* PC = GetWorld()->GetFirstPlayerController();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn || FVector::Dist2D(Pawn->GetActorLocation(), Origin.GetLocation()) > 750.0)
		{
			return;
		}
		const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five };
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
	double Duration;
	const FTransform Pose = MotionAt(Elapsed, Duration) * Origin;
	// Leave time to watch the feet recover before returning the station for another run.
	if (Elapsed >= Duration + 2.5)
	{
		ResetStation();
		return;
	}
	SetActorLocationAndRotation(Pose.GetLocation(), Pose.GetRotation());
}
