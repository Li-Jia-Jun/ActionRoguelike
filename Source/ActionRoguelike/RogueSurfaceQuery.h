// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class UWorld;
struct FCollisionQueryParams;
struct FCollisionShape;
struct FHitResult;
enum ECollisionChannel : int;

/**
 * Queries against every solid surface: the physics world on the given channel, plus the skinned surfaces of creatures
 * near the query (URogueClimbSurfaceComponent: a giant's deforming skin, which isn't a physics body). The nearest hit
 * wins, so a caller can't tell a wall from a giant's arm except by the hit's Component (and BoneName / FaceIndex = the
 * surface's region and triangle).
 *
 * The channel picks only the physics world's answer. A skin answers every channel: it's the creature's real surface,
 * so its owner's own collision (capsule, physics asset) must ignore the channels that should reach the skin.
 * - Climbing asks on CLIMB_CHANNEL ("can a hand or foot hold here?"). The giant ignores it in ApplyClimbCollisionRules.
 * - Ground foot IK asks on Visibility ("where is the visible ground?"). The engine's Pawn, CharacterMesh and
 *   InvisibleWall presets ignore it, so the feet pass capsules, character meshes and invisible ramps.
 *
 * A surface whose owner the params ignore is skipped. Same arguments and results as the UWorld ...ByChannel calls.
 */
namespace RogueSurfaceQuery
{
	ACTIONROGUELIKE_API bool LineTraceSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End,
		ECollisionChannel Channel, const FCollisionQueryParams& Params);

	/** Skinned surfaces answer spheres and capsules only. */
	ACTIONROGUELIKE_API bool SweepSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rotation,
		ECollisionChannel Channel, const FCollisionShape& Shape, const FCollisionQueryParams& Params);

	/** Skinned surfaces answer spheres and capsules only. */
	ACTIONROGUELIKE_API bool OverlapAnyTest(const UWorld* World, const FVector& Position, const FQuat& Rotation,
		ECollisionChannel Channel, const FCollisionShape& Shape, const FCollisionQueryParams& Params);
}
