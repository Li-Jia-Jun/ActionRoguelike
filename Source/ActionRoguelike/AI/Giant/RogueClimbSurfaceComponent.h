// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RogueClimbSurfaceComponent.generated.h"

class URogueClimbSurfaceData;
class USkeletalMeshComponent;
struct FCollisionShape;

/** `stat RogueClimbSurface`: the climb surfaces' skinning and queries, and the climb queries as a whole (RogueClimbQuery). */
DECLARE_STATS_GROUP(TEXT("RogueClimbSurface"), STATGROUP_RogueClimbSurface, STATCAT_Advanced);

/**
 * Makes a skinned creature climbable. Skins a baked climb mesh (URogueClimbSurfaceData) from the creature's own animated
 * mesh and answers climb queries against it; RogueClimbQuery merges those answers with the physics world's. It is not a
 * physics body: nothing else collides with it, and it costs nothing until a climb query comes near.
 *
 *  - Skinning: linear blend, the same as the render skin, from the animated mesh's final component-space bone
 *    transforms. One surface, every vertex shared by its triangles, so it stays closed across the joints.
 *  - Lazy: a query re-skins first if the mesh has a new pose (this component ticks after it) or has moved.
 *  - Regions: a query tests a region's triangles only when it touches the region's box, rebuilt from the skinned
 *    vertices on every update. Brute force inside a region for now; a per-region BVH can drop in behind the same calls.
 *  - Triangles are one-sided (outside = (B - A) x (C - A), wound at bake time): rays and sweeps skip back faces.
 *  - Shapes: line, sphere, capsule. A query starting inside the body (touching no triangle) finds nothing, as with any
 *    triangle mesh.
 *
 * Debug: `game.climbing.DebugClimbSurface 1` draws the region boxes and every triangle a query hit; 2 adds the whole mesh.
 */
UCLASS(ClassGroup = (Climbing), meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API URogueClimbSurfaceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URogueClimbSurfaceComponent();

	virtual void BeginPlay() override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Baked data set and the animated mesh found. */
	bool IsReady() const;

	/** Cheap first check, no skinning: the animated mesh's bounds plus BoundsMargin. */
	FBox GetCoarseBounds() const;

	USkeletalMeshComponent* GetDrivingMesh() const { return DrivingMesh.Get(); }

	/**
	 * Nearest outside-facing triangle hit with Time < MaxTime (fraction of Start -> End). Fills OutHit like a physics
	 * hit: Component = the animated mesh, BoneName = the region's bone, FaceIndex = the triangle.
	 */
	bool LineTrace(const FVector& Start, const FVector& End, float MaxTime, FHitResult& OutHit);

	/**
	 * Sphere or capsule sweep, nearest hit with Time < MaxTime. Starting overlapped = a start-penetrating hit (Time 0,
	 * PenetrationDepth and Normal from the overlap), as a physics sweep reports it.
	 */
	bool Sweep(const FVector& Start, const FVector& End, const FQuat& Rotation, const FCollisionShape& Shape, float MaxTime, FHitResult& OutHit);

	/** Does a sphere or capsule touch any triangle? */
	bool OverlapAny(const FVector& Position, const FQuat& Rotation, const FCollisionShape& Shape);

	/** A triangle's corners in world space, as of the last update. */
	bool GetTriangle(int32 Triangle, FVector& OutA, FVector& OutB, FVector& OutC) const;

protected:

	/** The baked climb mesh. Its bone names must exist on the animated mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Surface")
	TObjectPtr<URogueClimbSurfaceData> SurfaceData;

	/**
	 * Added around the animated mesh's bounds (cm) for the first "is this creature anywhere near the query?" check.
	 * A warning is logged once if the skinned surface ever pokes out of those bounds: raise it then.
	 */
	UPROPERTY(EditAnywhere, Category = "Climb Surface", meta = (ClampMin = "0.0", ForceUnits = "cm"))
	float BoundsMargin = 200.0f;

private:

	/** The owner's ACharacter mesh, or its first skeletal mesh. */
	void ResolveDrivingMesh();

	/** Re-skins if the mesh has a new pose or moved since the last update. False if not ready. */
	bool EnsureUpdated();

	void UpdateSkin();

	int32 FindRegionOfTriangle(int32 Triangle) const;

	void FillHitCommon(FHitResult& OutHit, int32 Triangle) const;

	template <typename TGeometry>
	bool SweepGeometry(const TGeometry& Geometry, double BoundRadius, const FVector& Start, const FVector& End, const FQuat& Rotation, float MaxTime, FHitResult& OutHit);

	/** First triangle overlapping the shape, or INDEX_NONE. */
	template <typename TGeometry>
	int32 FindOverlap(const TGeometry& Geometry, double BoundRadius, const FVector& Position, const FQuat& Rotation);

	void DrawTriangle(int32 Triangle, const FColor& Color) const;

	void DrawDebug(int32 Level) const;

	TWeakObjectPtr<USkeletalMeshComponent> DrivingMesh;

	/** Per baked bone: its index on the animated mesh. */
	TArray<int32> MeshBoneIndices;

	/** Per baked bone: inverse of its bind pose. */
	TArray<FMatrix> InverseBind;

	/** Per baked bone, scratch: inverse bind * animated component-space pose * component-to-world. */
	TArray<FMatrix> SkinToWorld;

	/** Per baked vertex, world space, as of the last update. */
	TArray<FVector> WorldPositions;

	/** Per region, from the skinned vertices. */
	TArray<FBox> RegionBounds;

	FBox SkinnedBounds = FBox(ForceInit);

	/** Bumped by every tick (which runs after the animated mesh's): the pose may have changed. */
	uint32 PoseSerial = 0;

	uint32 UpdatedPoseSerial = 0;

	FTransform UpdatedComponentToWorld;

	bool bHasUpdate = false;

	bool bWarnedBounds = false;

	bool bWarnedShape = false;
};
