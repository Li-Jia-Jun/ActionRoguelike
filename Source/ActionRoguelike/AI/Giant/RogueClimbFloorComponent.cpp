// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueClimbFloorComponent.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "RogueSharedGameplayTags.h"
#include "MoverComponent.h"
#include "Components/BoxComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Player/Movement/RogueClimbDebug.h"

DEFINE_LOG_CATEGORY_STATIC(LogRogueClimbFloor, Log, All);


DECLARE_CYCLE_STAT(TEXT("Floor tiles: update (probes included)"), STAT_ClimbFloorUpdate, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Floor tiles: riders"), STAT_ClimbFloorRiders, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Floor tiles: placed"), STAT_ClimbFloorPlaced, STATGROUP_RogueClimbSurface);


static TAutoConsoleVariable<int32> CVarClimbFloorDebug(TEXT("game.climbing.DebugClimbFloor"), 0,
	TEXT("Floor tiles on climbable creatures (what a pawn stands on there): 1 = draw the tiles (green = a floor, orange = retiring) ")
	TEXT("with the skin point each rides (white), the probe hits (yellow; the one under the axis bigger) and the plane they fit (cyan normal), ")
	TEXT("and log each re-place with its reason."),
	ECVF_Cheat);


namespace
{
	/** A retiring tile is freed after this long even if its pawn's base still names it (it can't, unless something is stuck). */
	constexpr double RetireTimeout = 1.0;
}


URogueClimbFloorComponent::URogueClimbFloorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// After the climb surface (prerequisite set in BeginPlay), which ticks after the animated mesh: this frame's pose.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}


void URogueClimbFloorComponent::BeginPlay()
{
	Super::BeginPlay();

	URogueClimbSurfaceComponent* SurfaceComp = GetOwner() ? GetOwner()->FindComponentByClass<URogueClimbSurfaceComponent>() : nullptr;
	if (!SurfaceComp)
	{
		UE_LOG(LogRogueClimbFloor, Warning, TEXT("ClimbFloor %s: the owner has no climb surface (URogueClimbSurfaceComponent), so nothing can stand on it."), *GetPathName());
		return;
	}
	Surface = SurfaceComp;
	AddTickPrerequisiteComponent(SurfaceComp);
}


void URogueClimbFloorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UBoxComponent* Box : TileBoxes)
	{
		if (Box)
		{
			Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
	Riders.Reset();
	Super::EndPlay(EndPlayReason);
}


void URogueClimbFloorComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	SCOPE_CYCLE_COUNTER(STAT_ClimbFloorUpdate);

	URogueClimbSurfaceComponent* SurfaceComp = Surface.Get();
	if (!SurfaceComp || !SurfaceComp->IsReady())
	{
		return;
	}

	// Every tile in use onto its skin point for this frame's pose, before anything is compared with it.
	for (int32 Tile = 0; Tile < Tiles.Num(); ++Tile)
	{
		if (Tiles[Tile].bInUse)
		{
			MoveTileWithSkin(Tile);
		}
	}

	FindRiders();
	for (FRider& Rider : Riders)
	{
		Rider.DebugHits.Reset();
		Rider.bDebugFit = false;
		if (Rider.bSeen)
		{
			UpdateRider(Rider);
		}
		else if (Rider.ActiveTile != INDEX_NONE)
		{
			RetireTile(Rider, Rider.ActiveTile);
		}
	}

	// Retiring tiles are freed once their pawn's base is another (or the pawn is gone). Until then they ride the skin: Mover
	// moves a pawn by how its base moves, and a tile parked elsewhere would drag the pawn along.
	const double Now = GetWorld()->GetTimeSeconds();
	for (int32 RiderIndex = Riders.Num() - 1; RiderIndex >= 0; --RiderIndex)
	{
		FRider& Rider = Riders[RiderIndex];
		const UMoverComponent* Mover = Rider.Mover.Get();
		const UPrimitiveComponent* Base = Mover ? Mover->GetMovementBase() : nullptr;
		for (int32 Index = Rider.RetiringTiles.Num() - 1; Index >= 0; --Index)
		{
			const int32 Tile = Rider.RetiringTiles[Index];
			if (!Mover || Base != TileBoxes[Tile] || Now - Tiles[Tile].RetireTime > RetireTimeout)
			{
				FreeTile(Tile);
				Rider.RetiringTiles.RemoveAtSwap(Index);
			}
		}
		if ((!Rider.bSeen || !Mover) && Rider.ActiveTile == INDEX_NONE && Rider.RetiringTiles.IsEmpty())
		{
			Riders.RemoveAtSwap(RiderIndex);
		}
	}

	INC_DWORD_STAT_BY(STAT_ClimbFloorRiders, Riders.Num());

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbFloorDebug))
	{
		DrawDebug();
	}
#endif
}


void URogueClimbFloorComponent::FindRiders()
{
	for (FRider& Rider : Riders)
	{
		Rider.bSeen = false;
	}

	// One broad-phase query: every Pawn-type component near the creature (the creature's own are skipped).
	const FBox Bounds = Surface->GetCoarseBounds().ExpandBy(RiderSearchMargin);
	if (!Bounds.IsValid)
	{
		return;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ClimbFloorRiders), false, GetOwner());
	TArray<FOverlapResult> Overlaps;
	GetWorld()->OverlapMultiByObjectType(Overlaps, Bounds.GetCenter(), FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeBox(Bounds.GetExtent()), Params);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Component = Overlap.GetComponent();
		AActor* Actor = Component ? Component->GetOwner() : nullptr;
		// The body Mover moves is the root (a character's mesh is a Pawn-type component too).
		if (!Actor || Component != Actor->GetRootComponent())
		{
			continue;
		}
		FRider* Rider = Riders.FindByPredicate([Component](const FRider& Entry)
		{
			return Entry.Mover.IsValid() && Entry.Mover->GetUpdatedComponent() == Component;
		});
		if (!Rider)
		{
			UMoverComponent* Mover = Actor->FindComponentByClass<UMoverComponent>();
			if (!Mover || Mover->GetUpdatedComponent() != Component)
			{
				continue;
			}
			Rider = &Riders.AddDefaulted_GetRef();
			Rider->Mover = Mover;
		}
		Rider->bSeen = true;
	}
}


void URogueClimbFloorComponent::UpdateRider(FRider& Rider)
{
	UMoverComponent* Mover = Rider.Mover.Get();
	const UPrimitiveComponent* Body = Mover ? Cast<UPrimitiveComponent>(Mover->GetUpdatedComponent()) : nullptr;

	// Out of the climb modes, or mantling up: then the floor is already there on the tick the mantle hands off to walking (the
	// mantle itself ignores the creature, tiles included). The other climb modes climb the skin: no tile.
	const bool bWantsFloor = Body && (!Mover->HasGameplayTag(RogueSharedGameplayTags::Mover_Climb, /*bExactMatch*/ false)
		|| Mover->HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_MantleUp, /*bExactMatch*/ true));
	if (!bWantsFloor)
	{
		if (Rider.ActiveTile != INDEX_NONE)
		{
			RetireTile(Rider, Rider.ActiveTile);
		}
		return;
	}

	const FCollisionShape Shape = Body->GetCollisionShape();
	double Radius = 0.0;
	double HalfHeight = 0.0;
	if (Shape.IsCapsule())
	{
		Radius = Shape.GetCapsuleRadius();
		HalfHeight = Shape.GetCapsuleHalfHeight();
	}
	else
	{
		const FVector Extent = Body->Bounds.BoxExtent;
		Radius = FMath::Min(Extent.X, Extent.Y);
		HalfHeight = FMath::Max(Extent.Z, Radius);
	}
	const FVector Up = Mover->GetUpDirection();
	const FVector Center = Body->GetComponentLocation();
	FVector Forward = FVector::VectorPlaneProject(Body->GetForwardVector(), Up).GetSafeNormal();
	if (Forward.IsZero())
	{
		Forward = FVector::VectorPlaneProject(Body->GetUpVector(), Up).GetSafeNormal(); // lying down: the head's way
	}
	if (Forward.IsZero())
	{
		return;
	}

	FFloorFit Fit;
	const bool bFound = FitFloor(Center, Up, Forward, Radius, HalfHeight, Fit, Rider.DebugHits);
	Rider.DebugFit = Fit;
	Rider.bDebugFit = bFound;

	// How far the fitted plane cuts into the capsule's bottom sphere (negative = clear of it).
	const FVector SphereCenter = Center - Up * (HalfHeight - Radius);
	const double Cut = Radius - FVector::DotProduct(SphereCenter - Fit.Point, Fit.Normal);

	if (Rider.ActiveTile == INDEX_NONE)
	{
		if (bFound && Cut <= MaxStepUp)
		{
			Rider.ActiveTile = PlaceTile(Fit, Forward);
			if (Rider.ActiveTile != INDEX_NONE && RogueClimbDebug::IsOn(CVarClimbFloorDebug))
			{
				UE_LOG(LogRogueClimbFloor, Log, TEXT("[ClimbFloor] %s: first tile, %.1f cm below the feet, %.1f deg from flat"),
					*GetNameSafe(Mover->GetOwner()), -Cut, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fit.Normal, Up), -1.0, 1.0))));
			}
		}
		return;
	}

	// The floor tile's top, where it rides the skin this frame.
	const UBoxComponent* Box = TileBoxes[Rider.ActiveTile];
	const FVector TileUp = Box->GetUpVector();
	const FVector TileTop = Box->GetComponentLocation() + TileUp * TileHalfThickness;
	if (!bFound)
	{
		// No skin under the axis: keep the tile while the pawn is over it (walking off its edge, Mover drops it on its own);
		// let it go once the pawn is off it, or well above it (jumped or fell away).
		const FVector Feet = Center - Up * HalfHeight;
		const double Off = FVector::VectorPlaneProject(Center - TileTop, TileUp).Size();
		const double Above = FVector::DotProduct(Feet - TileTop, TileUp);
		if (Off > TileHalfSize + Radius || Above > ProbeReach)
		{
			RetireTile(Rider, Rider.ActiveTile);
		}
		return;
	}

	const double Height = FMath::Abs(FVector::DotProduct(Fit.Point - TileTop, TileUp));
	const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fit.Normal, TileUp), -1.0, 1.0)));
	const double Off = FVector::VectorPlaneProject(Fit.Point - TileTop, TileUp).Size();
	const double EdgeDistance = FMath::Max(double(TileHalfSize) - Radius - double(EdgeMargin), 0.0);
	if (Height <= HeightTolerance && Angle <= AngleTolerance && Off <= EdgeDistance)
	{
		return;
	}
	// The skin under the axis rose more than a step (a ridge, a body part): keep walking on the old plane.
	if (Cut > MaxStepUp)
	{
		return;
	}
	const int32 NewTile = PlaceTile(Fit, Forward);
	if (NewTile == INDEX_NONE)
	{
		return;
	}
	if (RogueClimbDebug::IsOn(CVarClimbFloorDebug))
	{
		UE_LOG(LogRogueClimbFloor, Log, TEXT("[ClimbFloor] %s: re-placed (%s%s%s) - off the plane %.1f cm, turned %.1f deg, %.0f cm from the centre"),
			*GetNameSafe(Mover->GetOwner()), Height > HeightTolerance ? TEXT("height ") : TEXT(""), Angle > AngleTolerance ? TEXT("angle ") : TEXT(""),
			Off > EdgeDistance ? TEXT("edge") : TEXT(""), Height, Angle, Off);
	}
	RetireTile(Rider, Rider.ActiveTile);
	Rider.ActiveTile = NewTile;
}


bool URogueClimbFloorComponent::ProbeSkin(const FVector& Start, const FVector& End, const FVector& Up, FHitResult& OutHit) const
{
	// The climb surface alone: the world has its own floors, and Mover finds those itself. Rays skip back faces, so one
	// starting inside the body (a head in the creature's chin) passes out of it and on down.
	URogueClimbSurfaceComponent* SurfaceComp = Surface.Get();
	return SurfaceComp && SurfaceComp->LineTrace(Start, End, 1.0f, OutHit) && FVector::DotProduct(OutHit.ImpactNormal, Up) > 0.0;
}


bool URogueClimbFloorComponent::FitFloor(const FVector& Center, const FVector& Up, const FVector& Forward, double Radius, double HalfHeight, FFloorFit& OutFit,
	TArray<FVector, TInlineAllocator<5>>& OutHits)
{
	URogueClimbSurfaceComponent* SurfaceComp = Surface.Get();
	// Down from the capsule's top to ProbeReach below its bottom.
	const FVector Top = Up * HalfHeight;
	const FVector Bottom = -Up * (HalfHeight + ProbeReach);

	FHitResult Hit;
	if (!ProbeSkin(Center + Top, Center + Bottom, Up, Hit))
	{
		return false;
	}
	FVector A;
	FVector B;
	FVector C;
	if (!SurfaceComp->GetTriangle(Hit.FaceIndex, A, B, C))
	{
		return false;
	}
	OutFit.Point = Hit.ImpactPoint;
	OutFit.Triangle = Hit.FaceIndex;
	OutFit.Barycentric = FMath::ComputeBaryCentric2D(Hit.ImpactPoint, A, B, C);
	const FVector FaceNormal = Hit.ImpactNormal;
	OutHits.Add(Hit.ImpactPoint);

	// Four more round the footprint: one face's normal jumps ~10 degrees to the next on a curve, the plane through these doesn't.
	// A hit more than 45 degrees off the face under the axis is another part of the body (the neck beside a shoulder): skipped.
	const double Spread = ProbeSpread > 0.0f ? double(ProbeSpread) : Radius;
	const FVector Right = FVector::CrossProduct(Up, Forward);
	const FVector Offsets[4] = { Forward * Spread, -Forward * Spread, Right * Spread, -Right * Spread };
	FVector Points[4];
	bool bHits[4];
	for (int32 Index = 0; Index < 4; ++Index)
	{
		bHits[Index] = ProbeSkin(Center + Offsets[Index] + Top, Center + Offsets[Index] + Bottom, Up, Hit)
			&& FMath::Abs(FVector::DotProduct(Hit.ImpactPoint - OutFit.Point, FaceNormal)) <= Spread;
		if (bHits[Index])
		{
			Points[Index] = Hit.ImpactPoint;
			OutHits.Add(Hit.ImpactPoint);
		}
	}

	// Both pairs: the plane through the two diagonals, (front - back) x (right - left). One pair: its line, turned to the face
	// under the axis about it. None: that face.
	const bool bAlong = bHits[0] && bHits[1];
	const bool bAcross = bHits[2] && bHits[3];
	FVector Normal = FVector::ZeroVector;
	if (bAlong && bAcross)
	{
		Normal = FVector::CrossProduct(Points[0] - Points[1], Points[2] - Points[3]).GetSafeNormal();
	}
	else if (bAlong || bAcross)
	{
		const FVector Line = (bAlong ? Points[0] - Points[1] : Points[2] - Points[3]).GetSafeNormal();
		Normal = (FaceNormal - Line * FVector::DotProduct(FaceNormal, Line)).GetSafeNormal();
	}
	if (Normal.IsZero())
	{
		Normal = FaceNormal;
	}
	if (FVector::DotProduct(Normal, Up) < 0.0)
	{
		Normal = -Normal;
	}
	OutFit.Normal = Normal;
	return FVector::DotProduct(Normal, Up) >= FMath::Cos(FMath::DegreesToRadians(double(MaxTileSlopeDegrees)));
}


int32 URogueClimbFloorComponent::PlaceTile(const FFloorFit& Fit, const FVector& Forward)
{
	URogueClimbSurfaceComponent* SurfaceComp = Surface.Get();
	FTransform Frame;
	if (!SurfaceComp || !SurfaceComp->GetSurfaceFrame(Fit.Triangle, Fit.Barycentric, Frame))
	{
		return INDEX_NONE;
	}
	FVector TileForward = FVector::VectorPlaneProject(Forward, Fit.Normal).GetSafeNormal();
	if (TileForward.IsZero())
	{
		TileForward = Frame.GetUnitAxis(EAxis::X);
	}
	// The top face on the fitted plane, through the skin under the axis.
	const FTransform TileWorld(FRotationMatrix::MakeFromZX(Fit.Normal, TileForward).ToQuat(), Fit.Point - Fit.Normal * TileHalfThickness);

	const int32 Index = AcquireTile();
	FTile& Tile = Tiles[Index];
	Tile.Triangle = Fit.Triangle;
	Tile.Barycentric = Fit.Barycentric;
	Tile.TileInFrame = TileWorld.GetRelativeTransform(Frame);
	Tile.bInUse = true;
	Tile.bColliding = true;
	UBoxComponent* Box = TileBoxes[Index];
	Box->SetWorldLocationAndRotation(TileWorld.GetLocation(), TileWorld.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	INC_DWORD_STAT(STAT_ClimbFloorPlaced);
	return Index;
}


void URogueClimbFloorComponent::RetireTile(FRider& Rider, int32 Tile)
{
	if (Tile == INDEX_NONE)
	{
		return;
	}
	// Off now, so the pawn's next floor test finds the new tile (or none); it still rides the skin until then.
	Tiles[Tile].bColliding = false;
	Tiles[Tile].RetireTime = GetWorld()->GetTimeSeconds();
	TileBoxes[Tile]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Rider.RetiringTiles.Add(Tile);
	if (Rider.ActiveTile == Tile)
	{
		Rider.ActiveTile = INDEX_NONE;
	}
}


void URogueClimbFloorComponent::MoveTileWithSkin(int32 Tile)
{
	URogueClimbSurfaceComponent* SurfaceComp = Surface.Get();
	FTransform Frame;
	if (SurfaceComp && SurfaceComp->GetSurfaceFrame(Tiles[Tile].Triangle, Tiles[Tile].Barycentric, Frame))
	{
		const FTransform TileWorld = Tiles[Tile].TileInFrame * Frame;
		TileBoxes[Tile]->SetWorldLocationAndRotation(TileWorld.GetLocation(), TileWorld.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	}
}


int32 URogueClimbFloorComponent::AcquireTile()
{
	for (int32 Index = 0; Index < Tiles.Num(); ++Index)
	{
		if (!Tiles[Index].bInUse && TileBoxes[Index])
		{
			return Index;
		}
	}

	// A new box, owned by the creature (Mover's floor test skips the pawn's own components; the creature's movement skips its own).
	AActor* Owner = GetOwner();
	UBoxComponent* Box = NewObject<UBoxComponent>(Owner, MakeUniqueObjectName(Owner, UBoxComponent::StaticClass(), TEXT("ClimbFloorTile")));
	Box->SetMobility(EComponentMobility::Movable); // Mover rides only a movable base
	Box->SetUsingAbsoluteLocation(true);
	Box->SetUsingAbsoluteRotation(true);
	Box->SetUsingAbsoluteScale(true);
	Box->SetBoxExtent(FVector(TileHalfSize, TileHalfSize, TileHalfThickness), false);
	Box->SetCollisionObjectType(ECC_WorldDynamic);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetGenerateOverlapEvents(false);
	Box->SetCanEverAffectNavigation(false);
	Box->CanCharacterStepUpOn = ECB_Yes;
	Box->SetHiddenInGame(true);
	if (USceneComponent* Root = Owner->GetRootComponent())
	{
		// Listed under the creature, but placed in world space: moving the creature doesn't move it, its skin point does.
		Box->SetupAttachment(Root);
	}
	Box->RegisterComponent();
	TileBoxes.Add(Box);
	return Tiles.AddDefaulted();
}


void URogueClimbFloorComponent::FreeTile(int32 Tile)
{
	Tiles[Tile] = FTile();
	if (UBoxComponent* Box = TileBoxes[Tile])
	{
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}


void URogueClimbFloorComponent::DrawDebug() const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	URogueClimbSurfaceComponent* SurfaceComp = Surface.Get();
	for (int32 Index = 0; Index < Tiles.Num(); ++Index)
	{
		const FTile& Tile = Tiles[Index];
		const UBoxComponent* Box = TileBoxes[Index];
		if (!Tile.bInUse || !Box)
		{
			continue;
		}
		const FColor Color = Tile.bColliding ? FColor::Green : FColor::Orange;
		DrawDebugBox(World, Box->GetComponentLocation(), Box->GetScaledBoxExtent(), Box->GetComponentQuat(), Color, false, -1.0f, SDPG_Foreground, 1.5f);
		FTransform Frame;
		if (SurfaceComp && SurfaceComp->GetSurfaceFrame(Tile.Triangle, Tile.Barycentric, Frame))
		{
			DrawDebugPoint(World, Frame.GetLocation(), 10.0f, FColor::White, false, -1.0f, SDPG_Foreground);
			DrawDebugLine(World, Frame.GetLocation(), Box->GetComponentLocation() + Box->GetUpVector() * TileHalfThickness, FColor::White, false, -1.0f, SDPG_Foreground, 0.5f);
		}
	}
	for (const FRider& Rider : Riders)
	{
		for (int32 Index = 0; Index < Rider.DebugHits.Num(); ++Index)
		{
			DrawDebugPoint(World, Rider.DebugHits[Index], Index == 0 ? 12.0f : 7.0f, FColor::Yellow, false, -1.0f, SDPG_Foreground);
		}
		if (Rider.bDebugFit)
		{
			DrawDebugLine(World, Rider.DebugFit.Point, Rider.DebugFit.Point + Rider.DebugFit.Normal * 40.0, FColor::Cyan, false, -1.0f, SDPG_Foreground, 1.5f);
		}
	}
#endif
}
