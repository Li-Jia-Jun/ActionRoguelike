// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueClimbQuery.h"
#include "RogueGameTypes.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "AI/Giant/RogueClimbSurfaceSubsystem.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"


DECLARE_CYCLE_STAT(TEXT("Climb queries: total"), STAT_ClimbQueryTotal, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Climb queries: physics world"), STAT_ClimbQueryWorld, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Climb queries: line traces"), STAT_ClimbQueryLineTraces, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Climb queries: sweeps"), STAT_ClimbQuerySweeps, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Climb queries: overlaps"), STAT_ClimbQueryOverlaps, STATGROUP_RogueClimbSurface);


namespace
{
	using FSurfaceList = TArray<URogueClimbSurfaceComponent*, TInlineAllocator<4>>;

	/** Climb surfaces near the query box, if the world has any. */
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


bool RogueClimbQuery::LineTraceSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End, const FCollisionQueryParams& Params)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbQueryTotal);
	INC_DWORD_STAT(STAT_ClimbQueryLineTraces);

	bool bHit = false;
	{
		SCOPE_CYCLE_COUNTER(STAT_ClimbQueryWorld);
		bHit = World->LineTraceSingleByChannel(OutHit, Start, End, CLIMB_CHANNEL, Params);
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


bool RogueClimbQuery::SweepSingle(const UWorld* World, FHitResult& OutHit, const FVector& Start, const FVector& End, const FQuat& Rotation,
	const FCollisionShape& Shape, const FCollisionQueryParams& Params)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbQueryTotal);
	INC_DWORD_STAT(STAT_ClimbQuerySweeps);

	bool bHit = false;
	{
		SCOPE_CYCLE_COUNTER(STAT_ClimbQueryWorld);
		bHit = World->SweepSingleByChannel(OutHit, Start, End, Rotation, CLIMB_CHANNEL, Shape, Params);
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


bool RogueClimbQuery::OverlapAnyTest(const UWorld* World, const FVector& Position, const FQuat& Rotation, const FCollisionShape& Shape,
	const FCollisionQueryParams& Params)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbQueryTotal);
	INC_DWORD_STAT(STAT_ClimbQueryOverlaps);

	{
		SCOPE_CYCLE_COUNTER(STAT_ClimbQueryWorld);
		if (World->OverlapAnyTestByChannel(Position, Rotation, CLIMB_CHANNEL, Shape, Params))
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
