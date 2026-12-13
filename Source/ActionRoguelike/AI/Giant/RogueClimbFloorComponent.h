// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RogueClimbFloorComponent.generated.h"

class UBoxComponent;
class UMoverComponent;
class URogueClimbSurfaceComponent;

/**
 * Lets pawns stand on a climbable creature. Under each pawn on it lies a floor tile: an invisible box whose top is the skin
 * under its feet, which the pawn's movement stands on and rides like any moving platform.
 *
 * Why a box: Mover's floor test (UFloorQueryUtils::FindFloor, a static function the walking, step-up and landing code all
 * call) only sees the physics world, and the climb surface isn't in it. A collider where the climb surface says the skin is
 * gives Mover its floor, slope limit, step-up, landing and moving base, all unchanged.
 *
 *  - Tied to the skin, not a bone: a tile keeps its transform in the frame of one point of the skin (a triangle and a spot
 *    on it, URogueClimbSurfaceComponent::GetSurfaceFrame), so it moves and turns as the skin does there, joint blends
 *    included. It never slides along to follow the pawn: Mover carries a pawn by how its floor moves the contact point, so a
 *    sliding tile would drag the pawn with it.
 *  - Two tiles take turns: every frame, five probes down through the climb surface (under the capsule's axis and round its
 *    footprint) fit the skin's plane under the feet. Once the skin under the axis is more than HeightTolerance off the tile's
 *    plane, or turned more than AngleTolerance from it, or the axis nears the tile's edge, a second tile goes down on the new
 *    plane and the first stops colliding. The first keeps following its point of the skin until the pawn's movement has taken
 *    the new tile as its base (a new base starts with no move), then it's free.
 *  - Who gets one: pawns moved by a UMoverComponent, near the creature, out of the climb modes (walking; falling, so a jump
 *    or a drop onto the creature lands) or mantling up (so the floor is there on the tick the mantle hands off to walking).
 *    The climb modes ignore the whole creature, tiles included (URogueCharacterMoverComponent::UpdateClimbCreatureIgnore).
 *  - What it blocks: Pawn only, as a WorldDynamic object. Camera, Climb, projectiles and visibility pass through it, and it
 *    never affects navigation.
 *  - Order: ticks after the climb surface (itself after the animated mesh). Mover's based-movement tick waits for every
 *    ticking component of its base's owner (UBasedMovementUtils::AddTickDependency), this one included, so a pawn rides this
 *    frame's pose.
 *
 * Debug: `game.climbing.DebugClimbFloor 1` draws the tiles (green = a floor, orange = retiring) with the skin point each
 * rides, and the probe hits with the plane they fit; it also logs each re-place and why.
 */
UCLASS(ClassGroup = (Climbing), meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API URogueClimbFloorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URogueClimbFloorComponent();

	virtual void BeginPlay() override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:

	/**
	 * Half the tile's width and length (cm). Wider = fewer re-places on a flat back, but on a curve a flat tile stands off
	 * the skin by d^2 / 2R at a distance d (19 cm at its edge on a 1.5 m shoulder with the default).
	 */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "20.0", ForceUnits = "cm"))
	float TileHalfSize = 75.0f;

	/** Half the tile's thickness (cm), below its top, which is the floor. */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "1.0", ForceUnits = "cm"))
	float TileHalfThickness = 10.0f;

	/** Re-place once the skin under the capsule's axis is this far off the tile's plane (cm): the most the feet float or sink. */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.1", ForceUnits = "cm"))
	float HeightTolerance = 2.0f;

	/** Re-place once the skin's plane under the feet turns this far from the tile's (degrees). */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.5", ClampMax = "45.0", ForceUnits = "deg"))
	float AngleTolerance = 5.0f;

	/** Re-place once the capsule's axis is within its radius plus this of the tile's edge (cm). */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float EdgeMargin = 10.0f;

	/** How far below the capsule's bottom the probes look for the skin (cm): a falling pawn gets its tile this far before it lands. */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "10.0", ForceUnits = "cm"))
	float ProbeReach = 150.0f;

	/** The four outer probes' distance from the capsule's axis (cm). 0 = the capsule's radius. */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float ProbeSpread = 0.0f;

	/**
	 * No tile on skin steeper than this (degrees from flat): a wall is no floor. Steeper than walkable still gets one,
	 * which Mover slides the pawn off.
	 */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.0", ClampMax = "89.0", ForceUnits = "deg"))
	float MaxTileSlopeDegrees = 75.0f;

	/**
	 * A tile never goes down cutting more than this far into the capsule (cm), so the most it lifts a pawn is a step up.
	 * Deeper means the pawn is inside the body (standing on its physics asset): no tile until it is out.
	 */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float MaxStepUp = 25.0f;

	/** Pawns within the creature's bounds plus this (cm) are looked at each frame. */
	UPROPERTY(EditAnywhere, Category = "Climb Floor", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float RiderSearchMargin = 200.0f;

private:

	/** A tile's state; its box is TileBoxes at the same index. */
	struct FTile
	{
		/** The point of the skin it rides: a triangle, and the weights of its corners. */
		int32 Triangle = INDEX_NONE;
		FVector Barycentric = FVector::ZeroVector;
		/** The box's transform in that point's frame, from its placement. */
		FTransform TileInFrame;
		bool bInUse = false;
		/** In use and colliding: a pawn's floor. In use and not colliding: retiring, until its pawn's base moves off it. */
		bool bColliding = false;
		double RetireTime = 0.0;
	};

	/** The skin's plane under a capsule, from the probes. */
	struct FFloorFit
	{
		/** The skin under the capsule's axis, and its triangle and weights there (the new tile's anchor). */
		FVector Point = FVector::ZeroVector;
		int32 Triangle = INDEX_NONE;
		FVector Barycentric = FVector::ZeroVector;
		/** The plane's normal: from the outer probes where they hit, else the face under the axis. */
		FVector Normal = FVector::UpVector;
	};

	/** A pawn near the creature. */
	struct FRider
	{
		TWeakObjectPtr<UMoverComponent> Mover;
		/** Its floor, or INDEX_NONE. */
		int32 ActiveTile = INDEX_NONE;
		/** Tiles it may still stand on (collision off), freed once its base is another. */
		TArray<int32, TInlineAllocator<2>> RetiringTiles;
		/** Found near the creature this frame. */
		bool bSeen = false;
		/** Debug: this frame's probe hits (axis first) and fit. */
		TArray<FVector, TInlineAllocator<5>> DebugHits;
		FFloorFit DebugFit;
		bool bDebugFit = false;
	};

	/** Marks the pawns near the creature (adding new ones) as seen. */
	void FindRiders();

	void UpdateRider(FRider& Rider);

	/** The skin's plane under a capsule. False if no up-facing skin is under its axis within reach, or the plane is too steep. */
	bool FitFloor(const FVector& Center, const FVector& Up, const FVector& Forward, double Radius, double HalfHeight, FFloorFit& OutFit,
		TArray<FVector, TInlineAllocator<5>>& OutHits);

	/** One probe through the climb surface: the nearest outside face it crosses, if that faces up at all. */
	bool ProbeSkin(const FVector& Start, const FVector& End, const FVector& Up, FHitResult& OutHit) const;

	/** A tile on the fitted plane, tied to its skin point. INDEX_NONE if that point's frame can't be made. */
	int32 PlaceTile(const FFloorFit& Fit, const FVector& Forward);

	/** Collision off; the tile keeps riding its skin point until the rider's base is another. */
	void RetireTile(FRider& Rider, int32 Tile);

	/** The box onto its skin point, for this frame's pose. */
	void MoveTileWithSkin(int32 Tile);

	int32 AcquireTile();

	void FreeTile(int32 Tile);

	void DrawDebug() const;

	TWeakObjectPtr<URogueClimbSurfaceComponent> Surface;

	/** The tile pool: created on demand, kept for reuse. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBoxComponent>> TileBoxes;

	TArray<FTile> Tiles;

	TArray<FRider> Riders;
};
