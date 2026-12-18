// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class URogueClimbSurfaceComponent;
class UPrimitiveComponent;
class USceneComponent;
struct FHitResult;

/**
 * How a ridden point moved over one step, as a rigid motion: the frame there turned by Rotation and its origin went From -> To.
 * Whatever rode that point (a capsule, a hold, a cached plane) moves by it: a point P goes to To + Rotation * (P - From), a
 * direction or an offset turns by Rotation, an orientation Q becomes Rotation * Q. The default is no motion.
 */
struct ACTIONROGUELIKE_API FRogueRideMotion
{
	FVector From = FVector::ZeroVector;
	FVector To = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;

	bool IsIdentity() const;

	FVector MovePoint(const FVector& Point) const { return To + Rotation.RotateVector(Point - From); }
	FVector MoveVector(const FVector& Vector) const { return Rotation.RotateVector(Vector); }
	FQuat MoveRotation(const FQuat& Quat) const { return (Rotation * Quat).GetNormalized(); }
};

/**
 * A point the climb rides, from one of two sources:
 *  - a creature's SKIN (URogueClimbSurfaceComponent): a triangle and the point's barycentric weights on it. The frame there is the
 *    skin's (Z = the triangle's outside normal, X = along its edge A -> B), skinned from the triangle's three corners
 *    (GetSurfaceFrame, ~50 ns), so it follows the skin's stretch;
 *  - a RIGID MOVER: a component moved by setting its transform (Mobility Movable, not simulating physics) that opts in with the
 *    RideableMoverTag, as a component tag (just that piece) or an actor tag (every Movable piece of the actor) - a spinning fan, a
 *    moving platform. The point is kept in that component's local space; the frame there is the component's own.
 *
 * Riding is Advance() once per step, then moving what rides by the motion it returns - the same motion from either source, so
 * nothing that rides needs to know which. The motion is one point's, between two reads, so the point ridden can change between
 * steps with no pop: the next step just measures another point. Docs/climb/climb-moving-giant.md, Docs/climb/climb-rigid-movers.md.
 */
struct ACTIONROGUELIKE_API FRogueRideAnchor
{
	// A creature's skin.
	TWeakObjectPtr<URogueClimbSurfaceComponent> Surface;
	int32 Triangle = INDEX_NONE;
	FVector Barycentric = FVector::ZeroVector;
	// A rigid mover.
	TWeakObjectPtr<USceneComponent> Component;
	FVector LocalPoint = FVector::ZeroVector;
	// The frame at the point, as last read.
	FTransform Frame = FTransform::Identity;

	bool IsSkin() const { return Triangle != INDEX_NONE && Surface.IsValid(); }
	bool IsMover() const { return Component.IsValid(); }
	bool IsSet() const { return IsSkin() || IsMover(); }

	void Reset() { *this = FRogueRideAnchor(); }

	/** What is ridden: the skin's animated mesh, or the mover's component (null when unset). */
	USceneComponent* GetRiddenComponent() const;

	/** For logs and debug labels: "<creature> triangle N", "<actor>'s <component> (a mover)", or "nothing". */
	FString Describe() const;

	/**
	 * Anchors at a surface query's hit (RogueSurfaceQuery): on a creature's skin, or on a rigid mover; the frame there is read now.
	 * Any other hit (static ground, a body simulating physics, an actor that hasn't opted in) resets it and returns false.
	 */
	bool SetFromHit(const FHitResult& Hit);

	/** The point's motion since its frame was last read; the new frame is kept. False, with no motion, if it can't be read. */
	bool Advance(FRogueRideMotion& OutMotion);

	/** The climb surface a hit is on: the hit actor's climb surface that the hit component drives, if any. */
	static URogueClimbSurfaceComponent* FindSurface(const FHitResult& Hit);

	/** A rigid mover the climb rides: Movable, not simulating physics, it or its actor tagged RideableMoverTag. */
	static bool IsRideableMover(const UPrimitiveComponent* Component);

	/** The component or actor tag that opts a moving piece in: "Climb.RidesMover". */
	static const FName RideableMoverTag;
};
