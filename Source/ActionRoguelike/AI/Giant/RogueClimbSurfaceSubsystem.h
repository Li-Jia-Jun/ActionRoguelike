// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RogueClimbSurfaceSubsystem.generated.h"

class URogueClimbSurfaceComponent;
struct FCollisionQueryParams;

/**
 * Keeps track of every climb surface in the world (each URogueClimbSurfaceComponent registers in BeginPlay and leaves
 * in EndPlay), so a climb query can find the creatures near it without asking the physics scene. A plain list: with a
 * handful of creatures, checking each one's bounds is cheaper than any spatial structure.
 */
UCLASS()
class ACTIONROGUELIKE_API URogueClimbSurfaceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:

	void Register(URogueClimbSurfaceComponent* Surface);

	void Unregister(URogueClimbSurfaceComponent* Surface);

	bool HasSurfaces() const { return !Surfaces.IsEmpty(); }

	/** Every registered surface (entries may be stale until the next Unregister). */
	const TArray<TWeakObjectPtr<URogueClimbSurfaceComponent>>& GetSurfaces() const { return Surfaces; }

	/**
	 * The surfaces whose coarse bounds touch QueryBounds, minus those the params ignore (their owner as an ignored
	 * actor, or their animated mesh as an ignored component), as a physics query would skip them.
	 */
	void FindSurfaces(const FBox& QueryBounds, const FCollisionQueryParams& Params, TArray<URogueClimbSurfaceComponent*, TInlineAllocator<4>>& OutSurfaces) const;

private:

	TArray<TWeakObjectPtr<URogueClimbSurfaceComponent>> Surfaces;
};
