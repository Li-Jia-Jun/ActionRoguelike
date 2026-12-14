// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueSkinAnchor.h"

#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"


bool FRogueSkinMotion::IsIdentity() const
{
	return From.Equals(To, UE_KINDA_SMALL_NUMBER) && Rotation.Equals(FQuat::Identity, UE_KINDA_SMALL_NUMBER);
}


URogueClimbSurfaceComponent* FRogueSkinAnchor::FindSurface(const FHitResult& Hit)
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


bool FRogueSkinAnchor::SetFromHit(const FHitResult& Hit)
{
	Reset();
	URogueClimbSurfaceComponent* HitSurface = FindSurface(Hit);
	FVector A, B, C;
	if (!HitSurface || !HitSurface->GetTriangle(Hit.FaceIndex, A, B, C))
	{
		return false;
	}
	// The weights of the hit point on its triangle. The point rebuilt from them must be the hit's: a face index from anything
	// but this skin's own query (a physics hit on the same mesh) names another triangle.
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


bool FRogueSkinAnchor::Advance(FRogueSkinMotion& OutMotion)
{
	OutMotion = FRogueSkinMotion();
	URogueClimbSurfaceComponent* AnchorSurface = Surface.Get();
	FTransform NewFrame;
	if (Triangle == INDEX_NONE || !AnchorSurface || !AnchorSurface->GetSurfaceFrame(Triangle, Barycentric, NewFrame))
	{
		return false;
	}
	// Rigid motion of the frame: the new frame times the inverse of the old one, as a turn about the old origin and a move.
	OutMotion.From = Frame.GetLocation();
	OutMotion.To = NewFrame.GetLocation();
	OutMotion.Rotation = (NewFrame.GetRotation() * Frame.GetRotation().Inverse()).GetNormalized();
	Frame = NewFrame;
	return true;
}
