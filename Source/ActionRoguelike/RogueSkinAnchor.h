// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class URogueClimbSurfaceComponent;
struct FHitResult;

/**
 * How a point of a skin moved over one step, as a rigid motion: the skin's frame there turned by Rotation and its origin went
 * From -> To. Whatever rode that point (a capsule, a hold, a cached plane) moves by it: a point P goes to
 * To + Rotation * (P - From), a direction or an offset turns by Rotation, an orientation Q becomes Rotation * Q.
 * The default is no motion.
 */
struct ACTIONROGUELIKE_API FRogueSkinMotion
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
 * A point of a creature's skin (URogueClimbSurfaceComponent): a triangle, the point's barycentric weights on it, and the
 * skin's frame there as last read (Z = the triangle's outside normal, X = along its edge A -> B).
 *
 * Riding the skin is Advance() once per step, then moving what rides by the motion it returns. The motion is one point's,
 * between two reads, so the point ridden can change between steps with no pop: the next step just measures another point.
 * Any point on the same piece of the body gives the same motion; one that isn't under the rider is off only by how much the
 * skin between them deforms in one step.
 *
 * The frame skins just the triangle's three corners (URogueClimbSurfaceComponent::GetSurfaceFrame, ~50 ns), so riding costs
 * nothing next to the queries. Docs/climb/climb-moving-giant.md.
 */
struct ACTIONROGUELIKE_API FRogueSkinAnchor
{
	TWeakObjectPtr<URogueClimbSurfaceComponent> Surface;
	int32 Triangle = INDEX_NONE;
	FVector Barycentric = FVector::ZeroVector;
	FTransform Frame = FTransform::Identity;

	bool IsSet() const { return Triangle != INDEX_NONE && Surface.IsValid(); }

	void Reset() { *this = FRogueSkinAnchor(); }

	/**
	 * Anchors at a surface query's hit (RogueSurfaceQuery) if it lies on a creature's skin, and reads the frame there for the
	 * current pose. Any other hit (the physics world) resets it and returns false.
	 */
	bool SetFromHit(const FHitResult& Hit);

	/** The point's motion since its frame was last read; the new frame is kept. False, with no motion, if the skin can't be read. */
	bool Advance(FRogueSkinMotion& OutMotion);

	/** The climb surface a hit is on: the hit actor's climb surface that the hit component drives, if any. */
	static URogueClimbSurfaceComponent* FindSurface(const FHitResult& Hit);
};
