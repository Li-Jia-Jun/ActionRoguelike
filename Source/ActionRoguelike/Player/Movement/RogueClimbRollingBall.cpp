// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueClimbRollingBall.h"

namespace
{
	// A direction kept inside the cut plane (perpendicular to PlaneUp), normalized; zero if it points along PlaneUp.
	FVector FlatDirection(const FVector& Direction, const FVector& PlaneUp)
	{
		return FVector::VectorPlaneProject(Direction, PlaneUp).GetSafeNormal();
	}
}

const TCHAR* FClimbRollingBallRow::StopName(EClimbRollingBallStop InStop)
{
	switch (InStop)
	{
	case EClimbRollingBallStop::Length:      return TEXT("full length");
	case EClimbRollingBallStop::LostSurface: return TEXT("lost the surface");
	case EClimbRollingBallStop::Stuck:       return TEXT("stuck");
	case EClimbRollingBallStop::TurnLimit:   return TEXT("wound past its turn limit");
	case EClimbRollingBallStop::StartFailed: return TEXT("couldn't start");
	default:                                 return TEXT("-");
	}
}

void FClimbRollingBallRow::AddSample(double InStepTurn, double InStepLength, bool bInSmooth)
{
	FClimbRollingBallSample& Sample = Samples.AddDefaulted_GetRef();
	Sample.Center = Center;
	Sample.Contact = Hit.ImpactPoint;
	Sample.BallNormal = BallNormal;
	Sample.SurfaceNormal = Hit.ImpactNormal;
	Sample.Distance = Travelled;
	Sample.StepTurn = InStepTurn;
	Sample.Turn = Turn;
	Sample.StepLength = InStepLength;
	Sample.bSmooth = bInSmooth;
}

void FClimbRollingBallRow::March(const FVector& SurfacePoint, const FVector& SurfaceNormal, const FVector& PlaneUp, double Side,
	const FClimbRollingBallSettings& InSettings, FClimbRollingBallSweepFn Sweep)
{
	if (Begin(SurfacePoint, SurfaceNormal, PlaneUp, Side, InSettings, Sweep))
	{
		Extend(InSettings.MaxLength, Sweep);
	}
}

bool FClimbRollingBallRow::Begin(const FVector& SurfacePoint, const FVector& SurfaceNormal, const FVector& PlaneUp, double Side,
	const FClimbRollingBallSettings& InSettings, FClimbRollingBallSweepFn Sweep)
{
	Samples.Reset();
	Stop = EClimbRollingBallStop::None;
	Sweeps = 0;
	Settings = InSettings;
	Travelled = 0.0;
	Turn = 0.0;

	Up = PlaneUp.GetSafeNormal();
	const FVector StartNormal = FlatDirection(SurfaceNormal, Up);
	const double Radius = Settings.Radius;
	if (Up.IsZero() || StartNormal.IsZero() || Radius <= 0.0 || Settings.Step <= 0.0 || Side == 0.0)
	{
		Stop = EClimbRollingBallStop::StartFailed;
		return false;
	}
	SideSign = (Side > 0.0) ? 1.0 : -1.0;
	const double Skin = FMath::Max(Settings.Skin, 0.1);
	MaxStepLength = FMath::Min(Settings.Step, 0.9 * Radius);
	MinStepLength = FMath::Clamp(Settings.MinStep, 1.0, MaxStepLength);
	StepLength = MaxStepLength;

	// THE START: drop the ball onto the surface from DropHeight in front of its resting spot - it rests on whatever it meets
	// first (in a crack narrower than the ball, on the rims). Beside an inner corner (within the ball's radius of the other
	// face) the drop starts touching that face: backed out along its push-out, it's tried once more.
	FVector Shift = FVector::ZeroVector;
	bool bStarted = false;
	for (int32 Attempt = 0; Attempt < 2 && !bStarted; ++Attempt)
	{
		const FVector From = SurfacePoint + StartNormal * (Radius + Skin + Settings.DropHeight) + Shift;
		const FVector To = SurfacePoint + StartNormal * (Radius - 2.0 * Skin) + Shift;
		++Sweeps;
		if (!Sweep(From, To, Hit))
		{
			break;
		}
		if (!Hit.bStartPenetrating)
		{
			bStarted = true;
			break;
		}
		const FVector Out = FlatDirection(Hit.Normal, Up);
		if (Out.IsZero())
		{
			break;
		}
		Shift += Out * (FMath::Max(static_cast<double>(Hit.PenetrationDepth), 0.0) + Skin);
	}
	if (!bStarted)
	{
		Stop = EClimbRollingBallStop::StartFailed;
		return false;
	}
	BallNormal = FlatDirection(Hit.Normal, Up);
	if (BallNormal.IsZero())
	{
		BallNormal = StartNormal;
	}
	PlaneOrigin = Hit.Location + BallNormal * Skin;
	Center = PlaneOrigin;
	AddSample(0.0, 0.0, true);
	return true;
}

void FClimbRollingBallRow::Extend(double MaxLength, FClimbRollingBallSweepFn Sweep)
{
	if (!CanExtend())
	{
		return;
	}
	Stop = EClimbRollingBallStop::None;

	const double Skin = FMath::Max(Settings.Skin, 0.1);
	const double SmoothCos = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Settings.SmoothStepDegrees, 0.1, 179.0)));

	auto DoSweep = [this, &Sweep](const FVector& Start, const FVector& End, FClimbRollingBallHit& OutHit)
	{
		++Sweeps;
		return Sweep(Start, End, OutHit);
	};
	// The way to roll: along the surface (perpendicular to the ball normal, in the cut plane), toward the side.
	auto TangentOf = [this](const FVector& InBallNormal)
	{
		return (FVector::CrossProduct(InBallNormal, Up) * SideSign).GetSafeNormal();
	};
	// Every centre is pulled back into the cut plane (a leaning surface would walk the ball up or down otherwise).
	auto Flatten = [this](const FVector& Point)
	{
		return Point - Up * FVector::DotProduct(Point - PlaneOrigin, Up);
	};

	const int32 MaxSteps = FMath::CeilToInt32(FMath::Max(0.0, MaxLength - Travelled) / MinStepLength) * 2 + 8;
	for (int32 StepIndex = 0; StepIndex < MaxSteps; ++StepIndex)
	{
		// The last step is cut to what's left of MaxLength, so the ball never rolls past it; under a centimetre left counts as
		// there (each step's chord comes out a hair shorter than the step).
		const double LengthLeft = MaxLength - Travelled;
		if (LengthLeft < 1.0)
		{
			Stop = EClimbRollingBallStop::Length;
			return;
		}
		const double ThisStepLength = FMath::Min(StepLength, LengthLeft);
		const FVector StepStartCenter = Center;
		const FVector StepStartNormal = BallNormal;
		const FVector StepStartTangent = TangentOf(BallNormal);
		double Remaining = ThisStepLength;
		bool bLanded = false;
		bool bTouched = false;
		// The step is smooth while the ball normal stays within SmoothStepDegrees of where it started - checked after every
		// contact inside the step, so a bump rolled over and back within one step still counts as a bend.
		bool bSmoothStep = true;
		auto NoteTurn = [this, &bSmoothStep, &StepStartNormal, SmoothCos]()
		{
			if (FVector::DotProduct(StepStartNormal, BallNormal) < SmoothCos)
			{
				bSmoothStep = false;
			}
		};
		for (int32 SubStep = 0; SubStep < 4 && !bLanded; ++SubStep)
		{
			const FVector Tangent = TangentOf(BallNormal);
			if (Tangent.IsZero())
			{
				break;
			}

			// 1. ALONG THE TANGENT. Blocked = something rises into the step (a concave crease, another object, a bump, the far
			// rim of a gap the ball bridges): the ball rolls onto it. Once the step has made headway, that ENDS the step - the
			// ball nestled against what it ran into is a sample (a corner's Mid is read there); right at the step's start
			// (already touching) it carries on along the new face with what's left of the step instead.
			FClimbRollingBallHit StepHit;
			if (DoSweep(Center, Center + Tangent * Remaining, StepHit))
			{
				if (StepHit.bStartPenetrating)
				{
					// Touching or inside already: back out along the hit's push-out direction, then try again.
					const FVector Out = FlatDirection(StepHit.Normal, Up);
					Center = Flatten(Center + (Out.IsZero() ? BallNormal : Out) * (FMath::Max(static_cast<double>(StepHit.PenetrationDepth), 0.0) + Skin));
					continue;
				}
				Remaining -= FVector::Dist(Center, StepHit.Location);
				const FVector NewNormal = FlatDirection(StepHit.Normal, Up);
				if (!NewNormal.IsZero())
				{
					BallNormal = NewNormal;
				}
				Center = Flatten(StepHit.Location + BallNormal * Skin);
				Hit = StepHit;
				bTouched = true;
				NoteTurn();
				const bool bHeadway = FVector::Dist(StepStartCenter, Center) >= 0.2 * ThisStepLength;
				bLanded = Remaining <= 0.5 || bHeadway;
				continue;
			}
			Center = Flatten(Center + Tangent * Remaining);

			// 2. SETTLE back onto the surface along -BallNormal: a convex curve fell away under the step, or the ball passed an
			// edge (the sweep meets the edge itself, so the ball pivots round it).
			if (DoSweep(Center, Center - BallNormal * (Remaining + 2.0 * Skin), StepHit) && !StepHit.bStartPenetrating)
			{
				const FVector NewNormal = FlatDirection(StepHit.Normal, Up);
				if (!NewNormal.IsZero())
				{
					BallNormal = NewNormal;
				}
				Center = Flatten(StepHit.Location + BallNormal * Skin);
				Hit = StepHit;
				bTouched = true;
				NoteTurn();
				bLanded = true;
				continue;
			}
			Stop = EClimbRollingBallStop::LostSurface; // nothing under the ball within reach: the surface ends here
			return;
		}

		const double Moved = FVector::Dist(StepStartCenter, Center);
		if (!bTouched || Moved < 0.2 * ThisStepLength)
		{
			Stop = EClimbRollingBallStop::Stuck;
			return;
		}

		// The turn: + concave (the new normal faces back against the travel - an inner crease), - convex (it tips forward - over
		// an edge, round a curve).
		const double TurnMagnitude = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(StepStartNormal, BallNormal), -1.0, 1.0)));
		const double StepTurn = (FVector::DotProduct(BallNormal, StepStartTangent) < 0.0) ? TurnMagnitude : -TurnMagnitude;
		Travelled += Moved;
		Turn += StepTurn;
		AddSample(StepTurn, StepLength, bSmoothStep);
		if (FMath::Abs(Turn) > Settings.MaxTurnDegrees)
		{
			Stop = EClimbRollingBallStop::TurnLimit;
			return;
		}
		// The next step: short after a bend, doubling back up while the surface stays smooth.
		StepLength = bSmoothStep ? FMath::Min(StepLength * 2.0, MaxStepLength) : MinStepLength;
	}
	Stop = EClimbRollingBallStop::Length;
}
