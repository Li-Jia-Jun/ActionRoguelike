// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class UWorld;
struct FCollisionQueryParams;
struct FCollisionShape;
struct FHitResult;

/**
 * Every climb probe goes through here: the physics world on the Climb channel, plus the climb surfaces of creatures
 * near the query (URogueClimbSurfaceComponent: skinned climb meshes, which aren't physics bodies). The nearest hit wins,
 * so a caller can't tell a wall from a giant's arm except by the hit's Component (and BoneName / FaceIndex = the
 * climb surface's region and triangle).
 *
 * Same arguments and results as the UWorld calls they replace, minus the channel (always CLIMB_CHANNEL).
 */
namespace RogueClimbQuery
{
	ACTIONROGUELIKE_API bool LineTraceSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionQueryParams& Params);

	/** Climb surfaces answer spheres and capsules only. */
	ACTIONROGUELIKE_API bool SweepSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rotation,
		const FCollisionShape& Shape, const FCollisionQueryParams& Params);

	/** Climb surfaces answer spheres and capsules only. */
	ACTIONROGUELIKE_API bool OverlapAnyTest(const UWorld* World, const FVector& Position, const FQuat& Rotation, const FCollisionShape& Shape,
		const FCollisionQueryParams& Params);
}
