// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueRideAnchor.h"

#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"

const FName FRogueRideAnchor::RideableMoverTag(TEXT("Climb.RidesMover"));


bool FRogueRideMotion::IsIdentity() const
{
	return From.Equals(To, UE_KINDA_SMALL_NUMBER) && Rotation.Equals(FQuat::Identity, UE_KINDA_SMALL_NUMBER);
}


URogueClimbSurfaceComponent* FRogueRideAnchor::FindSurface(const FHitResult& Hit)
{
	const UPrimitiveComponent* HitComponent = Hit.GetComponent();
	AActor* Owner = HitComponent ? HitComponent->GetOwner() : nullptr;
	if (!Owner || Hit.FaceIndex == INDEX_NONE)
	{
		return nullptr;
	}
	// A climb surface reports its hits on the animated mesh it skins (FillHitCommon), with FaceIndex = its own triangle.
	TInlineComponentArray<URogueClimbSurfaceComponent*> Surfaces(Owner);
	for (URogueClimbSurfaceComponent* Candidate : Surfaces)
	{
		if (Candidate && Candidate->GetDrivingMesh() == HitComponent)
		{
			return Candidate;
		}
	}
	return nullptr;
}


bool FRogueRideAnchor::IsRideableMover(const UPrimitiveComponent* Candidate)
{
	// Opted in by its own component tag (just that piece) or its actor's tag (every Movable piece of it); moved by setting its
	// transform - Movable, and not simulating physics (a simulated body's transform comes from the physics step, and the climber
	// would neither push it nor read it in step).
	const AActor* Owner = Candidate ? Candidate->GetOwner() : nullptr;
	return Owner && (Candidate->ComponentHasTag(RideableMoverTag) || Owner->ActorHasTag(RideableMoverTag))
		&& Candidate->Mobility == EComponentMobility::Movable && !Candidate->IsSimulatingPhysics();
}


USceneComponent* FRogueRideAnchor::GetRiddenComponent() const
{
	if (const URogueClimbSurfaceComponent* Skin = Surface.Get())
	{
		return Skin->GetDrivingMesh();
	}
	return Component.Get();
}


FString FRogueRideAnchor::Describe() const
{
	if (const URogueClimbSurfaceComponent* Skin = Surface.Get())
	{
		return FString::Printf(TEXT("%s triangle %d"), *GetNameSafe(Skin->GetOwner()), Triangle);
	}
	if (const USceneComponent* Mover = Component.Get())
	{
		return FString::Printf(TEXT("%s's %s (a mover)"), *GetNameSafe(Mover->GetOwner()), *Mover->GetName());
	}
	return TEXT("nothing");
}


bool FRogueRideAnchor::SetFromHit(const FHitResult& Hit)
{
	Reset();

	// A CREATURE'S SKIN: the hit point's weights on its triangle. The point rebuilt from them must be the hit's: a face index from
	// anything but this skin's own query (a physics hit on the same mesh) names another triangle.
	if (URogueClimbSurfaceComponent* HitSurface = FindSurface(Hit))
	{
		FVector A, B, C;
		if (!HitSurface->GetTriangle(Hit.FaceIndex, A, B, C))
		{
			return false;
		}
		const FVector Weights = FMath::ComputeBaryCentric2D(Hit.ImpactPoint, A, B, C);
		const FVector OnTriangle = A * Weights.X + B * Weights.Y + C * Weights.Z;
		FTransform NewFrame;
		if (!OnTriangle.Equals(Hit.ImpactPoint, 1.0) || !HitSurface->GetSurfaceFrame(Hit.FaceIndex, Weights, NewFrame))
		{
			return false;
		}
		Surface = HitSurface;
		Triangle = Hit.FaceIndex;
		Barycentric = Weights;
		Frame = NewFrame;
		return true;
	}

	// A RIGID MOVER: the hit point in the hit component's own space - the component itself, not its actor's root, which a fan's
	// blade turns relative to. Its frame there: the component's rotation, at the point.
	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	if (IsRideableMover(HitComponent))
	{
		const FTransform ComponentTransform = HitComponent->GetComponentTransform();
		Component = HitComponent;
		LocalPoint = ComponentTransform.InverseTransformPosition(Hit.ImpactPoint);
		Frame = FTransform(ComponentTransform.GetRotation(), Hit.ImpactPoint);
		return true;
	}
	return false;
}


bool FRogueRideAnchor::Advance(FRogueRideMotion& OutMotion)
{
	OutMotion = FRogueRideMotion();
	FTransform NewFrame;
	URogueClimbSurfaceComponent* AnchorSurface = Surface.Get();
	if (Triangle != INDEX_NONE && AnchorSurface)
	{
		if (!AnchorSurface->GetSurfaceFrame(Triangle, Barycentric, NewFrame))
		{
			return false;
		}
	}
	else if (const USceneComponent* Mover = Component.Get())
	{
		const FTransform ComponentTransform = Mover->GetComponentTransform();
		NewFrame = FTransform(ComponentTransform.GetRotation(), ComponentTransform.TransformPosition(LocalPoint));
	}
	else
	{
		return false;
	}

	// Rigid motion of the frame: the new frame times the inverse of the old one, as a turn about the old origin and a move.
	OutMotion.From = Frame.GetLocation();
	OutMotion.To = NewFrame.GetLocation();
	OutMotion.Rotation = (NewFrame.GetRotation() * Frame.GetRotation().Inverse()).GetNormalized();
	// Crossing 180 degrees can flip the quaternion sign. Measure the short per-frame turn
	// so the teleport guard cannot mistake a tiny yaw for a full revolution.
	OutMotion.Rotation.EnforceShortestArcWith(FQuat::Identity);
	Frame = NewFrame;
	return true;
}
