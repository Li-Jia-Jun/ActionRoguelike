// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueClimbSurfaceSubsystem.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "CollisionQueryParams.h"


void URogueClimbSurfaceSubsystem::Register(URogueClimbSurfaceComponent* Surface)
{
	if (Surface)
	{
		Surfaces.AddUnique(Surface);
	}
}


void URogueClimbSurfaceSubsystem::Unregister(URogueClimbSurfaceComponent* Surface)
{
	Surfaces.RemoveAll([Surface](const TWeakObjectPtr<URogueClimbSurfaceComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == Surface;
	});
}


void URogueClimbSurfaceSubsystem::FindSurfaces(const FBox& QueryBounds, const FCollisionQueryParams& Params, TArray<URogueClimbSurfaceComponent*, TInlineAllocator<4>>& OutSurfaces) const
{
	OutSurfaces.Reset();
	for (const TWeakObjectPtr<URogueClimbSurfaceComponent>& Entry : Surfaces)
	{
		URogueClimbSurfaceComponent* Surface = Entry.Get();
		if (!Surface || !Surface->IsReady())
		{
			continue;
		}
		const AActor* Owner = Surface->GetOwner();
		const USkeletalMeshComponent* Mesh = Surface->GetDrivingMesh();
		if ((Owner && Params.GetIgnoredSourceObjects().Contains(Owner->GetUniqueID()))
			|| (Mesh && Params.GetIgnoredComponents().Contains(Mesh->GetUniqueID())))
		{
			continue;
		}
		if (Surface->GetCoarseBounds().Intersect(QueryBounds))
		{
			OutSurfaces.Add(Surface);
		}
	}
}
