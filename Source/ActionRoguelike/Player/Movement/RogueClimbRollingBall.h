// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

/*
 * The ROLLING BALL: a sphere rolled along the surface inside one cut plane (the hand row's), to see the wall the way a body-sized
 * ball does - its radius is the climb capsule's, so where the ball can't go, the body can't either. Its sweeps hit whatever comes
 * first, so it follows the OUTER surface of whatever objects are there - the crease between two overlapping meshes, a step,
 * clutter in a junction - without caring which object it touches:
 *  - a gap narrower than the ball is bridged (the ball can't drop in);
 *  - at a concave crease the ball runs into the other surface (that ends the step: the ball nestled in the crease is a sample)
 *    and carries on along it (the inside of the crease is never touched);
 *  - over a convex edge it pivots round the edge (the contact stays on the edge while the ball's normal turns).
 *
 * Each step records the ball's centre, where it touches, the contact -> centre direction (the BALL NORMAL: the body's view of the
 * surface) and the touched surface's own normal, plus the ball normal's signed turn (+ concave / inner, - convex / outer).
 *
 * The climb reads it for corners (URogueCharacterMoverComponent::ReadCornerFromBall): a turn that happens within a body width
 * and lasts is a corner; one that turns back is a step.
 *
 * The geometry only - the owner supplies the sweep (FClimbRollingBallSweepFn), so this stays free of world queries.
 */

/** What the owner's sphere sweep reports. */
struct FClimbRollingBallHit
{
	FVector Location = FVector::ZeroVector;     // the ball's centre at the impact
	FVector ImpactPoint = FVector::ZeroVector;  // where it touches
	FVector Normal = FVector::ZeroVector;       // contact -> centre (a sphere sweep's Normal)
	FVector ImpactNormal = FVector::ZeroVector; // the touched surface's own normal
	bool bStartPenetrating = false;
	float PenetrationDepth = 0.0f;
};

/** The owner's sphere sweep (the ball's radius is the owner's): true = a blocking hit. */
using FClimbRollingBallSweepFn = TFunctionRef<bool(const FVector& Start, const FVector& End, FClimbRollingBallHit& OutHit)>;

struct FClimbRollingBallSettings
{
	// The ball's radius (cm) - the owner's sweep must use the same. Gaps narrower than twice this are bridged.
	double Radius = 25.0;
	// ADAPTIVE STEPS (cm of the centre's path). Step = the long step on a smooth stretch, capped at 0.9 x Radius: past a convex
	// edge the settle sweep then always meets the edge (the ball overshoots it by less than its radius), so the ball pivots round
	// it instead of losing the surface. After a step that isn't smooth (the ball normal turned SmoothStepDegrees or more at any
	// point of it) the next is MinStep; each smooth step after that doubles it back up to Step. Where the surface stops changing
	// the samples spread out; through a crease or over an edge they bunch up. (Detection doesn't need short steps - each sweep
	// covers its whole stretch, and a crease is found where the sweep stops - only the shape's sampling does.)
	double Step = 20.0;
	double MinStep = 8.0;
	double SmoothStepDegrees = 8.0;
	// The ball hovers this far off the surface between sweeps, so the next sweep doesn't start touching.
	double Skin = 1.0;
	// How far the centre rolls (cm of its path) - March only; Extend takes its own.
	double MaxLength = 150.0;
	// Safety: stop once the ball normal has wound this far (round a thin post).
	double MaxTurnDegrees = 270.0;
	// The start: the ball is dropped onto the surface from this far in front of its resting spot.
	double DropHeight = 40.0;
};

struct FClimbRollingBallSample
{
	FVector Center = FVector::ZeroVector;
	FVector Contact = FVector::ZeroVector;
	FVector BallNormal = FVector::ZeroVector;    // contact -> centre, in the cut plane
	FVector SurfaceNormal = FVector::ZeroVector; // the touched surface's own normal (3D - keeps the wall's lean)
	double Distance = 0.0; // the centre's path length from the start (cm)
	double StepLength = 0.0; // the adaptive step this sample ended (cm; 0 for the start) - the last may have been cut short by MaxLength
	bool bSmooth = true;   // the step turned less than SmoothStepDegrees throughout (the next one may be longer)
	double StepTurn = 0.0; // this step's turn of the ball normal (degrees; + concave, - convex)
	double Turn = 0.0;     // the turn since the start (degrees; + concave, - convex)
};

enum class EClimbRollingBallStop : uint8
{
	None,
	Length,      // rolled its full length (Extend may roll it on)
	LostSurface, // nothing under the ball within a step (a void)
	Stuck,       // wedged: a step moved it almost nowhere
	TurnLimit,   // wound past MaxTurnDegrees
	StartFailed, // no surface to drop the ball onto
};

struct FClimbRollingBallRow
{
	TArray<FClimbRollingBallSample> Samples;
	EClimbRollingBallStop Stop = EClimbRollingBallStop::None;
	int32 Sweeps = 0;

	// Drops the ball onto the surface at SurfacePoint (facing SurfaceNormal) - the start sample - ready to roll toward Side (+1 =
	// the climber's right: cross(normal, up), -1 = left), staying in the plane through the start ball perpendicular to PlaneUp.
	// False (Stop = StartFailed) when there's nothing to drop it onto.
	bool Begin(const FVector& SurfacePoint, const FVector& SurfaceNormal, const FVector& PlaneUp, double Side,
		const FClimbRollingBallSettings& InSettings, FClimbRollingBallSweepFn Sweep);

	// Rolls on from where it stopped until the centre's path is MaxLength long (from the start), or it stops for another reason.
	// Only a row that just began or stopped for Length rolls on - so a reader can roll just as far as it needs, then farther.
	void Extend(double MaxLength, FClimbRollingBallSweepFn Sweep);

	// Begin, then Extend to InSettings.MaxLength.
	void March(const FVector& SurfacePoint, const FVector& SurfaceNormal, const FVector& PlaneUp, double Side,
		const FClimbRollingBallSettings& InSettings, FClimbRollingBallSweepFn Sweep);

	bool CanExtend() const { return Samples.Num() > 0 && (Stop == EClimbRollingBallStop::None || Stop == EClimbRollingBallStop::Length); }
	double GetLength() const { return Samples.Num() > 0 ? Samples.Last().Distance : 0.0; }
	double GetRadius() const { return Settings.Radius; }

	static const TCHAR* StopName(EClimbRollingBallStop InStop);

private:
	void AddSample(double StepTurn, double StepLength, bool bSmooth);

	// The march state, kept between Begin and Extend.
	FClimbRollingBallSettings Settings;
	FVector Up = FVector::ZeroVector;
	FVector PlaneOrigin = FVector::ZeroVector;
	FVector Center = FVector::ZeroVector;
	FVector BallNormal = FVector::ZeroVector;
	FClimbRollingBallHit Hit;
	double SideSign = 1.0;
	double Travelled = 0.0;
	double Turn = 0.0;
	double StepLength = 0.0;    // the next step (adaptive)
	double MaxStepLength = 0.0;
	double MinStepLength = 0.0;
};
