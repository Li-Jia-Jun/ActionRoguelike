#include "RogueClimbSwingTestWall.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueRideAnchor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

namespace
{
	constexpr int32 OrbitCase = static_cast<int32>(ERogueSwingTestMove::Orbit) + 1;
	constexpr int32 BackLandingCase = static_cast<int32>(ERogueSwingTestMove::BackLanding) + 1;

	// Sweep the grips around the climber without turning the wall. Two laps
	// build up twist as the rod swings in different planes. Ease the start
	// and stop so the impulse doesn't depend on the frame rate.
	struct FOrbitRide
	{
		static constexpr double Radius = 113.;
		static constexpr double Period = 1.2;
		static constexpr double Ramp = 0.16;
		static constexpr double Omega = 2. * UE_DOUBLE_PI / Period;
		static constexpr double Duration = 2. * Period + Ramp;

		static FVector Offset(double Time)
		{
			if (Time >= Duration) { return FVector::ZeroVector; }
			// Integrate a trapezoidal angular speed. Each ramp covers half
			// the angle it would at full speed, so the two laps end at home.
			const double Travel = Time < Ramp ? FMath::Square(Time) / (2. * Ramp)
				: Time < Duration - Ramp ? Time - Ramp * 0.5
				: 2. * Period - FMath::Square(Duration - Time) / (2. * Ramp);
			double Sin, Cos;
			FMath::SinCos(&Sin, &Cos, Omega * Travel);
			return FVector(1. - Cos, Sin, 0.) * Radius;
		}
	};

	// Share the path parameters between the readout and the actual ride.
	struct FLinearRide
	{
		double Travel, Speed, Ramp;
		explicit FLinearRide(int32 Number)
			: Travel(Number == 3 ? 3600.0 : 1200.0), Speed(Number <= 2 ? 600.0 : 900.0), Ramp(Number == 3 ? 1.6 : 0.28) {}
	};

	struct FTurningRide
	{
		FVector Pivot, Axis;
		double Angle, Duration;
		FTurningRide(int32 Number, const FVector& HalfSize)
			: Pivot(Number == 4 ? FVector(0., HalfSize.Y, 0.) : FVector(0., -HalfSize.Y, -HalfSize.Z)),
			  Axis(Number == 4 ? FVector::UpVector : FVector::ForwardVector),
			  Angle(FMath::DegreesToRadians(Number == 4 ? 90.0 : 45.0)), Duration(Number == 4 ? 1.1 : 0.7)
		{
			// The front face points along local -X. Keep the rear roof clear of
			// the deck when pitching the front upward.
			if (Number == BackLandingCase)
			{
				// The longer radius carries the hips past the hands as the platform brakes.
				Pivot = FVector(850., 0., HalfSize.Z);
				Axis = FVector::RightVector;
				Angle = UE_HALF_PI;
				Duration = 1.9;
			}
			else if (Number == 8 || Number == 9)
			{
				Pivot = FVector(Number == 9 ? 700.0 : 0.0, 0., HalfSize.Z);
				Axis = Number == 8 ? -FVector::RightVector : FVector::RightVector;
				Angle = UE_HALF_PI;
				Duration = Number == 8 ? 1.0 : 1.75;
			}
			else if (Number == 10)
			{
				Pivot = FVector(0., 0., HalfSize.Z);
				Angle = UE_DOUBLE_PI;
				Duration = 2.05;
			}
		}
	};
}

ARogueClimbSwingTestWall::ARogueClimbSwingTestWall()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
	GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	CurvedEntry = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CurvedEntry"));
	Ceiling = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Ceiling"));
	CornerBlock = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CornerBlock"));
	HangingLedge = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HangingLedge"));
	for (UStaticMeshComponent* Part : { CurvedEntry.Get(), Ceiling.Get(), CornerBlock.Get(), HangingLedge.Get() })
	{
		Part->SetupAttachment(GetStaticMeshComponent());
		Part->SetMobility(EComponentMobility::Movable);
		Part->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	}
	Tags.AddUnique(FRogueRideAnchor::RideableMoverTag);
}

double ARogueClimbSwingTestWall::SpeedScale(int32 Number) const
{
	const float Scales[] = { SideSpeedScale, AwaySpeedScale, CruiseSpeedScale, YawSpeedScale, RollSpeedScale, UpSpeedScale, DownSpeedScale,
		CeilingSpeedScale, GroundSpeedScale, InvertSpeedScale, OrbitSpeedScale, BackLandingSpeedScale };
	static_assert(UE_ARRAY_COUNT(Scales) == static_cast<int32>(ERogueSwingTestMove::Count));
	return FMath::Max(0.01f, Scales[Number - 1]);
}

void ARogueClimbSwingTestWall::RefreshMotionPeaks()
{
	const UStaticMesh* Mesh = GetStaticMeshComponent() ? GetStaticMeshComponent()->GetStaticMesh() : nullptr;
	HalfSize = Mesh ? Mesh->GetBounds().BoxExtent * GetActorScale3D().GetAbs() : FVector::ZeroVector;
	for (int32 Number = 1; Number <= UE_ARRAY_COUNT(PeakMotion); ++Number)
	{
		const double Scale = SpeedScale(Number);
		FString& Text = PeakMotion[Number - 1];
		if (Number == OrbitCase)
		{
			// Radial and tangential acceleration are perpendicular at the end of the ramp.
			const double Speed = FOrbitRide::Radius * FOrbitRide::Omega * Scale;
			const double Acceleration = Speed * Scale * FMath::Sqrt(FMath::Square(FOrbitRide::Omega) + FMath::Square(1. / FOrbitRide::Ramp));
			Text = FString::Printf(TEXT("%.0f cm/s   %.0f cm/s²"), Speed, Acceleration);
		}
		else if (Number == 4 || Number == 5 || Number >= 8)
		{
			const FTurningRide Ride(Number, HalfSize);
			const double Frequency = UE_DOUBLE_PI * Scale / Ride.Duration;
			const double Omega = Ride.Angle * 0.5 * Frequency;
			const double Alpha = Omega * Frequency;
			// For this cosine turn the maximum is at an endpoint (tangential)
			// or halfway through the turn (centripetal).
			const double Radius = Ride.Pivot.Size();
			Text = Radius > 0.0 ? FString::Printf(TEXT("%.0f cm/s   %.0f cm/s²   "), Radius * Omega,
				Radius * FMath::Max(Alpha, Omega * Omega)) : FString();
			Text += FString::Printf(TEXT("%.1f°/s   %.1f°/s²"), FMath::RadiansToDegrees(Omega), FMath::RadiansToDegrees(Alpha));
		}
		else
		{
			const FLinearRide Ride(Number);
			Text = FString::Printf(TEXT("%.0f cm/s   %.0f cm/s²"), Ride.Speed * Scale,
				Ride.Speed * UE_DOUBLE_PI * Scale * Scale / (2.0 * Ride.Ramp));
		}
	}
}

void ARogueClimbSwingTestWall::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshMotionPeaks();
}

void ARogueClimbSwingTestWall::PostLoad()
{
	Super::PostLoad();
	RefreshMotionPeaks();
}

#if WITH_EDITOR
void ARogueClimbSwingTestWall::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	RefreshMotionPeaks();
}
#endif

void ARogueClimbSwingTestWall::BeginPlay()
{
	Super::BeginPlay();
	Origin = FTransform(GetActorQuat(), GetActorLocation());
	RefreshMotionPeaks();
}

FTransform ARogueClimbSwingTestWall::MotionAt(double Time, double& OutDuration) const
{
	if (ActiveCase == OrbitCase)
	{
		OutDuration = FOrbitRide::Duration;
		return FTransform(FOrbitRide::Offset(Time));
	}

	const bool bVertical = ActiveCase == 6 || ActiveCase == 7;
	if (ActiveCase <= 3 || bVertical)
	{
		// Cosine velocity ramps isolate the two triggers. 1/2 peak at 600 cm/s and
		// 3366 cm/s². 3 reaches 900 cm/s while acceleration stays below 884 cm/s².
		const auto [Travel, Speed, Ramp] = FLinearRide(ActiveCase);
		OutDuration = Travel / Speed + Ramp;
		auto RampDistance = [Ramp, Speed](double T)
		{
			return 0.5 * Speed * (T - Ramp / UE_DOUBLE_PI * FMath::Sin(UE_DOUBLE_PI * T / Ramp));
		};
		const double Distance = Time < Ramp ? RampDistance(Time)
			: Time < OutDuration - Ramp ? Speed * (Time - Ramp * 0.5)
			: Travel - RampDistance(FMath::Max(0.0, OutDuration - Time));
		if (bVertical)
		{
			const double Height = ActiveCase == 7 ? Travel - Distance : Distance;
			return FTransform(Origin.InverseTransformVectorNoScale(FVector::UpVector * Height));
		}
		return FTransform((ActiveCase == 1 ? FVector::RightVector : FVector::ForwardVector) * Distance);
	}

	// Yaw about the right edge like a door, or roll up around the bottom left corner.
	// The offset pivots give the center of the face a substantial arc in both cases.
	const FTurningRide Ride(ActiveCase, HalfSize);
	OutDuration = Ride.Duration;
	const double Alpha = 0.5 - 0.5 * FMath::Cos(UE_DOUBLE_PI * FMath::Min(Time / OutDuration, 1.0));
	const FQuat Turn(Ride.Axis, Ride.Angle * Alpha);
	return FTransform(Turn, Ride.Pivot - Turn.RotateVector(Ride.Pivot));
}

void ARogueClimbSwingTestWall::TeleportStation(const FTransform& Pose)
{
	MotionVelocity = MotionAcceleration = FVector::ZeroVector;
	PreviousDt = 0.0;
	SetActorLocationAndRotation(Pose.GetLocation(), Pose.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (APawn* Pawn = PC ? PC->GetPawn() : nullptr)
	{
		if (auto* Mover = Pawn->FindComponentByClass<URogueCharacterMoverComponent>())
		{
			Mover->TeleportWithClimbBase(GetStaticMeshComponent());
		}
	}
}

void ARogueClimbSwingTestWall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	// Reset remains available even after the rider drops off or the wall travels out of range.
	if (ActiveCase && PC && PC->WasInputKeyJustPressed(EKeys::Zero))
	{
		TeleportStation(Origin);
		ActiveCase = 0;
		Elapsed = 0.0;
		DelayRemaining = 0.0;
		bAtDestination = false;
		return;
	}
	if (bAtDestination)
	{
		MotionVelocity = MotionAcceleration = FVector::ZeroVector;
		return;
	}

	if (!ActiveCase)
	{
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (!Pawn)
		{
			return;
		}
		const FKey Keys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven,
			EKeys::Eight, EKeys::Nine, EKeys::I, EKeys::O, EKeys::B };
		static_assert(UE_ARRAY_COUNT(Keys) == static_cast<int32>(ERogueSwingTestMove::Count));
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
		{
			if (PC->WasInputKeyJustPressed(Keys[Index])
				&& GetComponentsBoundingBox().ComputeSquaredDistanceToPoint(Pawn->GetActorLocation()) <= FMath::Square(750.0))
			{
				ActiveCase = Index + 1;
				Elapsed = 0.0;
				if (ActiveCase == 7)
				{
					// Carry the rider and clear velocity history exactly as on reset.
					DelayRemaining = FMath::Max(0.f, DownStartDelay);
					double Duration;
					TeleportStation(MotionAt(0.0, Duration) * Origin);
					return;
				}
				break;
			}
		}
		if (!ActiveCase)
		{
			return;
		}
	}
	// Count the pause in game seconds. Only scale the part of the frame after it ends.
	const double Hold = FMath::Min(DelayRemaining, static_cast<double>(DeltaSeconds));
	DelayRemaining -= Hold;
	if (Hold >= DeltaSeconds)
	{
		return;
	}
	Elapsed += (DeltaSeconds - Hold) * SpeedScale(ActiveCase);
	double Duration;
	const FTransform Pose = MotionAt(Elapsed, Duration) * Origin;
	const FVector Before = GetActorLocation();
	SetActorLocationAndRotation(Pose.GetLocation(), Pose.GetRotation());
	const FVector Velocity = (GetActorLocation() - Before) / DeltaSeconds;
	MotionAcceleration = (Velocity - MotionVelocity) / (0.5 * (PreviousDt + DeltaSeconds));
	MotionVelocity = Velocity;
	PreviousDt = DeltaSeconds;
	bAtDestination = Elapsed >= Duration;
}
