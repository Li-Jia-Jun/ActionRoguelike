// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RogueClimbSurfaceComponent.generated.h"

class URogueClimbSurfaceData;
class USkeletalMeshComponent;
struct FCollisionShape;
struct FHitResult;

/** `stat RogueClimbSurface`: the climb surfaces' skinning and queries, and the surface queries as a whole (RogueSurfaceQuery). */
DECLARE_STATS_GROUP(TEXT("RogueClimbSurface"), STATGROUP_RogueClimbSurface, STATCAT_Advanced);

/** A tree node's box in world space, rebuilt from the skinned corners (a refit). */
struct FRogueClimbSurfaceNodeBounds
{
	FVector Min;
	FVector Max;
};

/**
 * Makes a skinned creature climbable. Skins a baked climb mesh (URogueClimbSurfaceData) from the creature's own animated
 * mesh and answers climb queries against it; RogueSurfaceQuery merges those answers with the physics world's. It is not a
 * physics body: nothing else collides with it, and it costs nothing until a climb query comes near.
 *
 *  - Skinning: linear blend, the same as the render skin, from the animated mesh's final component-space bone
 *    transforms. One surface, every vertex shared by its triangles, so it stays closed across the joints.
 *  - Lazy, twice: a query first refreshes the bone transforms if the mesh has a new pose (this component ticks after it)
 *    or has moved, and moves each region's loose box with them (the baked bone boxes, see FRogueClimbSurfaceBoneBox).
 *    It skins a region only when it reaches that loose box, once per pose; regions nothing reaches are never skinned.
 *  - Regions: a query enters a region only when it touches the region's exact box, built from its skinned vertices.
 *  - Trees: inside a region, a query walks the region's tree (a BVH baked in the bind pose, see FRogueClimbSurfaceNode)
 *    down to the few leaves it touches, and tests only their triangles. The first query to enter a region after a
 *    re-skin refits that region's tree: every box rebuilt from the skinned corners, bottom up, the shape unchanged.
 *    Regions nothing enters are never refit. `game.climbing.ClimbSurfaceBvh` switches to brute force or compares both.
 *  - Triangles are one-sided (outside = (B - A) x (C - A), wound at bake time): rays and sweeps skip back faces.
 *  - Shapes: line, sphere, capsule. A query starting inside the body (touching no triangle) finds nothing, as with any
 *    triangle mesh.
 *
 * Debug: `game.climbing.DebugClimbSurface 1` draws the region boxes (bold, with query and triangle counts, for the regions
 * the queries entered since the last frame; thin grey for the rest) and every triangle a query hit; 2 adds the whole mesh;
 * 3 adds, instead, the tree's leaf boxes in the regions the queries entered. The grey boxes are the loose ones. Cvars:
 * `game.climbing.ClimbSurfaceBvh` (trees / brute force / compare), `game.climbing.ClimbSurfaceSkinAll` (skin every region).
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

	/** A triangle's corners in world space: current if a query reached its region since the last update (any hit's is). */
	bool GetTriangle(int32 Triangle, FVector& OutA, FVector& OutB, FVector& OutC) const;

	/**
	 * A point of the skin, for the current pose: the point at Barycentric on the triangle (the weights of its corners A, B,
	 * C) and the triangle's frame there (Z = the outside normal, X = along A -> B). Skins just those three corners (~50 ns,
	 * no region), so it is cheap every frame. Whatever keeps its transform in this frame moves and turns exactly as the skin
	 * does at that point: a floor tile (URogueClimbFloorComponent), or anything else that rides the skin.
	 */
	bool GetSurfaceFrame(int32 Triangle, const FVector& Barycentric, FTransform& OutFrame);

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

	/** Refreshes the bone transforms and the regions' loose boxes if the mesh has a new pose or moved. False if not ready. */
	bool EnsureUpdated();

	void UpdatePose();

	/** True if every region has bone boxes (else every region is skinned on each update, as before them). */
	bool ValidateBoneBoxes() const;

	/** Skins the region's vertices and builds its exact box, if not done since the last pose update. */
	void EnsureRegionSkinned(int32 Region)
	{
		if (RegionSkinned[Region] != UpdateSerial)
		{
			SkinRegion(Region);
		}
	}

	void SkinRegion(int32 Region);

	/** Skins every vertex once and builds every region's box (before bone boxes, and the skin-all cvar). */
	void SkinAllRegions();

	void WarnIfOutsideCoarseBounds(const FBox& SkinnedBox);

	/** True if the baked trees are present and consistent (else every query brute-forces its regions). */
	bool ValidateTrees() const;

	/** 0 = brute force, 1 = trees, 2 = both and compare (the cvar, forced to 0 without trees). */
	int32 GetTreeMode() const;

	/** Rebuilds the region tree's boxes from the skinned corners, if the pose changed since its last refit. Region skinned first. */
	void EnsureRegionRefit(int32 Region)
	{
		if (RegionRefitSkin[Region] != UpdateSerial)
		{
			RefitRegion(Region);
		}
	}

	void RefitRegion(int32 Region);

	void ReportTreeMismatch(const TCHAR* Query, int32 TreeTriangle, double TreeValue, int32 BruteTriangle, double BruteValue);

	int32 FindRegionOfTriangle(int32 Triangle) const;

	void FillHitCommon(FHitResult& OutHit, int32 Triangle) const;

	/** Nearest triangle a ray hits before InOutBestTime (a fraction of Delta), which it lowers to the hit. */
	int32 FindRayHit(const FVector& Start, const FVector& Delta, bool bUseTrees, double& InOutBestTime);

	template <typename TGeometry>
	bool SweepGeometry(const TGeometry& Geometry, double BoundRadius, const FVector& Start, const FVector& End, const FQuat& Rotation, float MaxTime, FHitResult& OutHit);

	/**
	 * Nearest triangle the shape hits before InOutBestDistance (cm along the sweep; negative = overlapping at the start,
	 * by that much), which it lowers to the hit. OutPosition / OutNormal: the contact, as GJK reports it.
	 */
	template <typename TGeometry>
	int32 FindSweepHit(const TGeometry& Geometry, double BoundRadius, const FVector& Start, const FVector& End, const FQuat& Rotation, bool bUseTrees,
		double& InOutBestDistance, FVector& OutPosition, FVector& OutNormal);

	/** First triangle overlapping the shape, or INDEX_NONE. */
	template <typename TGeometry>
	int32 FindOverlap(const TGeometry& Geometry, double BoundRadius, const FVector& Position, const FQuat& Rotation, bool bUseTrees);

	/** Debug draw bookkeeping: a query entered this region and was handed its triangles. */
	void NoteRegionEntered(int32 Region, int32 NumTriangles);

	void DrawTriangle(int32 Triangle, const FColor& Color) const;

	void DrawDebug(int32 Level) const;

	TWeakObjectPtr<USkeletalMeshComponent> DrivingMesh;

	/** Per baked bone: its index on the animated mesh. */
	TArray<int32> MeshBoneIndices;

	/** Per baked bone: inverse of its bind pose. */
	TArray<FMatrix> InverseBind;

	/** Per baked bone, scratch: inverse bind * animated component-space pose * component-to-world. */
	TArray<FMatrix> SkinToWorld;

	/** Per baked bone, scratch: animated component-space pose * component-to-world (moves the bone boxes). */
	TArray<FMatrix> BoneToWorld;

	/** Per baked vertex, world space: current only for the regions skinned since the last update (RegionSkinned). */
	TArray<FVector> WorldPositions;

	/** Per region, from its skinned vertices (current only if RegionSkinned says so). */
	TArray<FBox> RegionBounds;

	/** Per region, from its bone boxes on every update: contains the region, without skinning it. */
	TArray<FBox> RegionLooseBounds;

	/** Per region: the UpdateSerial its vertices were last skinned for. */
	TArray<uint32> RegionSkinned;

	/** Per region, since the last tick: the queries that entered it, and the triangles they tested (debug draw). */
	TArray<uint32> RegionQueries;

	TArray<uint32> RegionTriangles;

	/** Per tree node (SurfaceData->Nodes): its box, as of its region's last refit. */
	TArray<FRogueClimbSurfaceNodeBounds> NodeBounds;

	/** Per region: the UpdateSerial its tree was last refit for. */
	TArray<uint32> RegionRefitSkin;

	/** Bumped by every pose update: a region skinned or refit for an older value is stale. */
	uint32 UpdateSerial = 0;

	bool bHasTrees = false;

	bool bHasBoneBoxes = false;

	uint32 TreeMismatches = 0;

	/** Bumped by every tick (which runs after the animated mesh's): the pose may have changed. */
	uint32 PoseSerial = 0;

	uint32 UpdatedPoseSerial = 0;

	FTransform UpdatedComponentToWorld;

	bool bHasUpdate = false;

	bool bWarnedBounds = false;

	bool bWarnedShape = false;
};
