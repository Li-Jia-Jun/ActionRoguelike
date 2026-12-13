// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueSurfaceQuery.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "AI/Giant/RogueClimbSurfaceSubsystem.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"


// Named "Climb queries: ..." before the rename (the measurements in the climb docs).
DECLARE_CYCLE_STAT(TEXT("Surface queries: total"), STAT_SurfaceQueryTotal, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface queries: physics world"), STAT_SurfaceQueryWorld, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface queries: line traces"), STAT_SurfaceQueryLineTraces, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface queries: sweeps"), STAT_SurfaceQuerySweeps, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface queries: overlaps"), STAT_SurfaceQueryOverlaps, STATGROUP_RogueClimbSurface);


namespace
{
	using FSurfaceList = TArray<URogueClimbSurfaceComponent*, TInlineAllocator<4>>;

	/** Skinned surfaces near the query box, if the world has any. */
	bool FindSurfaces(const UWorld* World, const FBox& QueryBounds, const FCollisionQueryParams& Params, FSurfaceList& OutSurfaces)
	{
		const URogueClimbSurfaceSubsystem* Subsystem = World ? World->GetSubsystem<URogueClimbSurfaceSubsystem>() : nullptr;
		if (!Subsystem || !Subsystem->HasSurfaces())
		{
			return false;
		}
		Subsystem->FindSurfaces(QueryBounds, Params, OutSurfaces);
		return !OutSurfaces.IsEmpty();
	}

	double ShapeReach(const FCollisionShape& Shape)
	{
		// Largest distance from the centre to the shape's surface (a capsule's half height).
		return Shape.IsLine() ? 0.0 : double(Shape.GetExtent().GetMax());
	}
}


bool RogueSurfaceQuery::LineTraceSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End,
	ECollisionChannel Channel, const FCollisionQueryParams& Params)
{
	SCOPE_CYCLE_COUNTER(STAT_SurfaceQueryTotal);
	INC_DWORD_STAT(STAT_SurfaceQueryLineTraces);

	bool bHit = false;
	{
		SCOPE_CYCLE_COUNTER(STAT_SurfaceQueryWorld);
		bHit = World->LineTraceSingleByChannel(OutHit, Start, End, Channel, Params);
	}

	FBox Bounds(Start, Start);
	Bounds += End;
	FSurfaceList Surfaces;
	if (FindSurfaces(World, Bounds, Params, Surfaces))
	{
		for (URogueClimbSurfaceComponent* Surface : Surfaces)
		{
			// Only a hit nearer than the best so far counts.
			FHitResult SurfaceHit;
			if (Surface->LineTrace(Start, End, bHit ? OutHit.Time : 1.0f, SurfaceHit))
			{
				OutHit = SurfaceHit;
				bHit = true;
			}
		}
	}
	return bHit;
}


bool RogueSurfaceQuery::SweepSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rotation,
	ECollisionChannel Channel, const FCollisionShape& Shape, const FCollisionQueryParams& Params)
{
	SCOPE_CYCLE_COUNTER(STAT_SurfaceQueryTotal);
	INC_DWORD_STAT(STAT_SurfaceQuerySweeps);

	bool bHit = false;
	{
		SCOPE_CYCLE_COUNTER(STAT_SurfaceQueryWorld);
		bHit = World->SweepSingleByChannel(OutHit, Start, End, Rotation, Channel, Shape, Params);
	}

	FBox Bounds(Start, Start);
	Bounds += End;
	FSurfaceList Surfaces;
	if (FindSurfaces(World, Bounds.ExpandBy(ShapeReach(Shape)), Params, Surfaces))
	{
		for (URogueClimbSurfaceComponent* Surface : Surfaces)
		{
			FHitResult SurfaceHit;
			if (Surface->Sweep(Start, End, Rotation, Shape, bHit ? OutHit.Time : 1.0f, SurfaceHit))
			{
				OutHit = SurfaceHit;
				bHit = true;
			}
		}
	}
	return bHit;
}


bool RogueSurfaceQuery::OverlapAnyTest(const UWorld* World, const FVector& Position, const FQuat& Rotation,
	ECollisionChannel Channel, const FCollisionShape& Shape, const FCollisionQueryParams& Params)
{
	SCOPE_CYCLE_COUNTER(STAT_SurfaceQueryTotal);
	INC_DWORD_STAT(STAT_SurfaceQueryOverlaps);

	{
		SCOPE_CYCLE_COUNTER(STAT_SurfaceQueryWorld);
		if (World->OverlapAnyTestByChannel(Position, Rotation, Channel, Shape, Params))
		{
			return true;
		}
	}

	FSurfaceList Surfaces;
	if (FindSurfaces(World, FBox(Position, Position).ExpandBy(ShapeReach(Shape)), Params, Surfaces))
	{
		for (URogueClimbSurfaceComponent* Surface : Surfaces)
		{
			if (Surface->OverlapAny(Position, Rotation, Shape))
			{
				return true;
			}
		}
	}
	return false;
}
