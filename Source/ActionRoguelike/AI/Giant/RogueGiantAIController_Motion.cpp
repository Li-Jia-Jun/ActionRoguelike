#include "AI/Giant/RogueGiantAIController.h"

#include "AI/Giant/RogueClimbSurfaceData.h"
#include "AI/Giant/RogueGiantCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/Movement/RogueCharacterMoverComponent.h"

// The capsule alone misses in-place attacks. Track the origins of the default climb
// region bones as well, without skinning the giant or changing the AI tick order.
void ARogueGiantAIController::StartMotionSampling()
{
	if (MotionHandle.IsValid())
	{
		return;
	}
	MotionPoints.AddDefaulted_GetRef().Name = TEXT("Capsule");
	for (const FName Bone : URogueClimbSurfaceData::GetDefaultRegionBones())
	{
		const int32 Index = Giant->GetMesh()->GetBoneIndex(Bone);
		if (Index != INDEX_NONE)
		{
			auto& Point = MotionPoints.AddDefaulted_GetRef();
			Point.Name = Bone;
			Point.Bone = Index;
		}
	}
	PreviousMotionDt = -1.0;
	MotionHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &ARogueGiantAIController::SampleMotion);
}

void ARogueGiantAIController::StopMotionSampling()
{
	FinishMotionReport();
	FWorldDelegates::OnWorldPostActorTick.Remove(MotionHandle);
	MotionHandle.Reset();
	MotionPoints.Reset();
}

// Preserve the last pose and velocity across action boundaries to include the
// initial change of speed. Start new maxima even when replaying the same key.
void ARogueGiantAIController::BeginMotionReport(int32 Number, const FString& Action)
{
	FinishMotionReport();
	MotionKey = Number;
	MotionAction = Action;
	MotionSeconds = 0.0;
	RiderPeaks = {};
	bSampledRider = false;
	for (FMotionPoint& Point : MotionPoints)
	{
		Point.Peaks = {};
		Point.Acceleration = FVector::ZeroVector;
	}
}

void ARogueGiantAIController::FinishMotionReport()
{
	if (MotionKey == INDEX_NONE)
	{
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[GiantMotion] key=%d action=%s sampled=%.2fs filter=%.3fs | peak speed cm/s, acceleration cm/s²"),
		MotionKey, *MotionAction, MotionSeconds, MotionSmoothing);
	for (const FMotionPoint& Point : MotionPoints)
	{
		UE_LOG(LogTemp, Display, TEXT("[GiantMotion] key=%d point=%s speed=%.1f rawAccel=%.1f filteredAccel=%.1f"),
			MotionKey, *Point.Name.ToString(), Point.Peaks.Speed, Point.Peaks.RawAcceleration, Point.Peaks.FilteredAcceleration);
	}
	if (bSampledRider)
	{
		UE_LOG(LogTemp, Display, TEXT("[GiantMotion] key=%d point=ClimberRide speed=%.1f filteredAccel=%.1f"),
			MotionKey, RiderPeaks.Speed, RiderPeaks.FilteredAcceleration);
	}
	MotionKey = INDEX_NONE;
}

void ARogueGiantAIController::SampleMotion(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World != GetWorld() || !Giant || TickType != LEVELTICK_All)
	{
		return;
	}
	if (MotionKey > 0 && !Giant->GetCurrentMontage())
	{
		FinishMotionReport();
	}
	if (MotionKey == INDEX_NONE && bWalkCommand)
	{
		BeginMotionReport(0, TEXT("Walk"));
	}
	else if (MotionKey == 0 && !bWalkCommand)
	{
		FinishMotionReport();
	}

	// As in SampleClimbRide, ignore hitches and differentiate consecutive interval
	// velocities at their midpoints. Seed again after a discontinuity.
	if (DeltaSeconds <= UE_SMALL_NUMBER || DeltaSeconds >= 0.1f)
	{
		PreviousMotionDt = -1.0;
		return;
	}
	const APawn* Player = TestPlayer.IsValid() ? TestPlayer->GetPawn() : nullptr;
	const auto* Mover = Player ? Player->FindComponentByClass<URogueCharacterMoverComponent>() : nullptr;
	const auto& Settings = (Mover ? Mover->GetActiveClimbProfile() : GetDefault<URogueClimbProfile>())->ForcedHang;
	MotionSmoothing = Settings.AccelerationSmoothingTime;
	const USkeletalMeshComponent* Mesh = Giant->GetMesh();
	const FMotionPoint* Fastest = &MotionPoints[0];
	const FMotionPoint* HighestAccel = Fastest;
	for (FMotionPoint& Point : MotionPoints)
	{
		const FVector Position = Point.Bone == INDEX_NONE ? Giant->GetActorLocation() : Mesh->GetBoneTransform(Point.Bone).GetLocation();
		const FVector Velocity = PreviousMotionDt >= 0.0 ? (Position - Point.Position) / DeltaSeconds : FVector::ZeroVector;
		const FVector Raw = PreviousMotionDt > 0.0 ? (Velocity - Point.Velocity) / (0.5 * (DeltaSeconds + PreviousMotionDt)) : FVector::ZeroVector;
		Point.Position = Position;
		Point.Velocity = Velocity;
		if (MotionKey == INDEX_NONE || PreviousMotionDt < 0.0)
		{
			Point.Acceleration = FVector::ZeroVector;
			continue;
		}
		Point.Acceleration = Settings.FilterAcceleration(Point.Acceleration, Raw, DeltaSeconds);
		Point.Peaks.Speed = FMath::Max(Point.Peaks.Speed, Velocity.Size());
		Point.Peaks.RawAcceleration = FMath::Max(Point.Peaks.RawAcceleration, Raw.Size());
		Point.Peaks.FilteredAcceleration = FMath::Max(Point.Peaks.FilteredAcceleration, Point.Acceleration.Size());
		if (Point.Peaks.Speed > Fastest->Peaks.Speed) Fastest = &Point;
		if (Point.Peaks.FilteredAcceleration > HighestAccel->Peaks.FilteredAcceleration) HighestAccel = &Point;
	}
	PreviousMotionDt = PreviousMotionDt < 0.0 ? 0.0 : DeltaSeconds;
	if (MotionKey == INDEX_NONE)
	{
		return;
	}
	MotionSeconds += DeltaSeconds;

	// If attached, the mover already knows the motion of the actual skinned ride
	// at the capsule, including rotation and excluding climbing input.
	FVector RideVelocity, RideAcceleration;
	const bool bRiding = Mover && Mover->GetClimbRideMotion(Mesh, RideVelocity, RideAcceleration);
	if (bRiding)
	{
		bSampledRider = true;
		RiderPeaks.Speed = FMath::Max(RiderPeaks.Speed, RideVelocity.Size());
		RiderPeaks.FilteredAcceleration = FMath::Max(RiderPeaks.FilteredAcceleration, RideAcceleration.Size());
	}
	if (GEngine)
	{
		const auto& Capsule = MotionPoints[0];
		FString Text = FString::Printf(TEXT("%d  %s   |   Capsule %.0f cm/s   %.0f cm/s²\nPeaks   %s %.0f cm/s   %s %.0f cm/s²"),
			MotionKey, *MotionAction, Capsule.Velocity.Size(), Capsule.Acceleration.Size(),
			*Fastest->Name.ToString(), Fastest->Peaks.Speed, *HighestAccel->Name.ToString(), HighestAccel->Peaks.FilteredAcceleration);
		if (bRiding)
		{
			Text += FString::Printf(TEXT("\nClimber ride   %.0f cm/s   %.0f cm/s²"), RideVelocity.Size(), RideAcceleration.Size());
		}
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetUniqueID()), 1.f, FColor::Cyan, Text);
	}
}
