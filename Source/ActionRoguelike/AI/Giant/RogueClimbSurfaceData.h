// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RogueClimbSurfaceData.generated.h"

class UAnimSequence;
class USkeletalMesh;

/** A bone the climb surface is skinned with: matched by name on the driving mesh at runtime. */
USTRUCT()
struct ACTIONROGUELIKE_API FRogueClimbSurfaceBone
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Climb Surface")
	FName Name;

	/** The bone's bind pose in the source mesh's component space (the skin's inverse bind comes from this). */
	UPROPERTY()
	FTransform BindPose;
};

/**
 * One body region: a group of triangles that queries cull together. A region is named by ONE bone (its "root"), but
 * covers that bone's whole subtree, down to (not including) the next region root:
 *  - Fold: every bone that isn't a region root belongs to its nearest ancestor that is. E.g. with the default list,
 *    finger bones -> hand_l, lowerarm_twist_01_l -> lowerarm_l, spine_04/05, neck, clavicles -> spine_03.
 *  - Triangle -> region: sum the three corners' skin weights per region (after the fold); the largest wins. An elbow
 *    triangle weighted 60% forearm / 40% upper arm goes to lowerarm_l. Small stray patches then join the region
 *    around them (MinIslandTriangles).
 *  - Regions are for culling and naming only (the hit's BoneName). Skinning ignores them: every vertex still blends
 *    its own real bones and weights (fingers, twist bones and all), so the elbow triangle follows both arm bones.
 *  - Culling: a query tests a region's triangles only if it touches the region's box. The box is rebuilt from the
 *    skinned vertices on every update, so it always contains them, joint-blend triangles included (a box fixed to the
 *    region bone wouldn't: those triangles would slip out when the joint bends, and a probe would fall through).
 * Why roots + fold rather than listing every bone per region: no bone can be forgotten or land in two regions, extra
 * or added bones (helpers, IK, correctives) find a region by themselves, and 15 names cover a ~170-bone skeleton.
 */
USTRUCT()
struct ACTIONROGUELIKE_API FRogueClimbSurfaceRegion
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Climb Surface")
	FName Bone;

	UPROPERTY(VisibleAnywhere, Category = "Climb Surface")
	int32 NumTriangles = 0;

	/** Unique vertices of this region's triangles (a vertex on a region border is in both regions' lists). */
	UPROPERTY(VisibleAnywhere, Category = "Climb Surface")
	int32 NumVertices = 0;

	/** Into Triangles: this region's triangles are [FirstTriangle, FirstTriangle + NumTriangles). */
	UPROPERTY()
	int32 FirstTriangle = 0;

	/** Into RegionVertices. */
	UPROPERTY()
	int32 FirstVertex = 0;

	/** This region's tree: Nodes[FirstNode, FirstNode + NumNodes), the root first. 0 = baked before trees (brute force). */
	UPROPERTY(VisibleAnywhere, Category = "Climb Surface")
	int32 NumNodes = 0;

	/** Levels from the root to the deepest leaf (a lone leaf = 1). */
	UPROPERTY(VisibleAnywhere, Category = "Climb Surface")
	int32 TreeDepth = 0;

	UPROPERTY()
	int32 FirstNode = 0;

	/** Into BoneBoxes: this region's [FirstBoneBox, FirstBoneBox + NumBoneBoxes). 0 = baked before them (skin every region). */
	UPROPERTY()
	int32 FirstBoneBox = 0;

	UPROPERTY()
	int32 NumBoneBoxes = 0;
};

/**
 * Per region and per bone weighted to any of its vertices: the box around those vertices in that bone's bind space.
 * It bounds the region without skinning it. A skinned vertex is a weighted average (weights summing to 1) of where
 * each of its bones alone would put it, so it lies inside the hull of those positions; each of them lies inside its
 * bone's box moved by the bone's current pose. So the union of a region's bone boxes, each moved by its bone, contains
 * every skinned vertex of the region: looser than the skinned box, but a handful of box transforms instead of hundreds
 * of vertices. Queries test it first and skin the region only if they reach it.
 */
USTRUCT()
struct ACTIONROGUELIKE_API FRogueClimbSurfaceBoneBox
{
	GENERATED_BODY()

	/** Into Bones. */
	UPROPERTY()
	int32 Bone = 0;

	/** In the bone's bind space, native size. */
	UPROPERTY()
	FVector3f Min = FVector3f::ZeroVector;

	UPROPERTY()
	FVector3f Max = FVector3f::ZeroVector;
};

/**
 * One node of a region's tree (a bounding volume hierarchy over the region's triangles). The tree is built once, at
 * bake time, in the bind pose; only its boxes change at runtime, rebuilt from the skinned corners (a refit), so they
 * aren't stored here.
 *  - Flat, parents before children (depth first): an inner node's first child is the next node, its second child is
 *    at Index. Walking a region's nodes backwards therefore finishes both children before their parent (the refit).
 *  - A leaf (NumTriangles > 0) holds Triangles[Index, Index + NumTriangles): the bake reorders each region's
 *    triangles so every leaf's are contiguous.
 */
USTRUCT()
struct ACTIONROGUELIKE_API FRogueClimbSurfaceNode
{
	GENERATED_BODY()

	/** Inner node: its second child (into Nodes). Leaf: its first triangle (into Triangles). */
	UPROPERTY()
	int32 Index = 0;

	/** 0 = inner node. */
	UPROPERTY()
	int32 NumTriangles = 0;

	bool IsLeaf() const { return NumTriangles > 0; }
};

/**
 * A deforming climb surface, baked from a simplified skeletal mesh (e.g. a reduced copy of the creature's body):
 * welded bind-pose vertices with their skin weights, triangles, and body regions. URogueClimbSurfaceComponent skins
 * it every frame from the creature's own animated mesh, so it follows the skin across the joints (no rigid cracks).
 *
 * Bake runs in the editor (ActionRoguelikeEditor module). Re-bake after changing the mesh, the slots or the regions.
 */
UCLASS(BlueprintType)
class ACTIONROGUELIKE_API URogueClimbSurfaceData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:

	// ---- Source ----

	/** The climb mesh: a simplified body on the same skeleton (bone names) as the creature's animated mesh. */
	UPROPERTY(EditAnywhere, Category = "Source")
	TObjectPtr<USkeletalMesh> SourceMesh;

	UPROPERTY(EditAnywhere, Category = "Source", meta = (ClampMin = "0"))
	int32 SourceLOD = 0;

	/** Material slots left out (eyes, teeth, hair...). The bake logs every slot with its triangle count. */
	UPROPERTY(EditAnywhere, Category = "Source")
	TArray<FName> ExcludedMaterialSlots;

	// ---- Regions ----

	/**
	 * Region roots: one region per bone listed here (see FRogueClimbSurfaceRegion for the fold rule).
	 * Every other bone folds into its nearest listed ancestor (fingers -> hand, twist bones -> their limb bone), so
	 * list only where a region STARTS, top-down; each region ends where a listed descendant begins. To move a part
	 * into its own region (e.g. the clavicles out of the upper torso), list that bone. Bones above every root (root,
	 * IK bones) go to the top-most root. Empty = the UE5 mannequin default (GetDefaultRegionBones, 15 regions).
	 * The bake log prints each region's triangle and vertex counts.
	 */
	UPROPERTY(EditAnywhere, Category = "Regions")
	TArray<FName> RegionBones;

	/** A connected patch of triangles smaller than this joins the region around it (noisy weights). 0 = off. */
	UPROPERTY(EditAnywhere, Category = "Regions", meta = (ClampMin = "0"))
	int32 MinIslandTriangles = 30;

	// ---- Trees ----

	/**
	 * Most triangles in one leaf of a region's tree. The bake halves a region at the median until a part holds this many
	 * or fewer, so leaves end up ~60% full (2-4 triangles at 4).
	 * Why 4: a ray-triangle test costs 2-3x a ray-box test, so a deeper tree that trades triangle tests for box tests is
	 * slightly cheaper, and 4 matches a later 4-wide SIMD triangle test. The curve is flat: 8 or 16 cost only
	 * hundredths of a millisecond more over a frame's ~230 traces; 32-64 start to show. Refit time barely changes
	 * (it reads every corner whatever the leaf size).
	 */
	UPROPERTY(EditAnywhere, Category = "Trees", meta = (ClampMin = "1", ClampMax = "64"))
	int32 MaxLeafTriangles = 4;

	/** Reads SourceMesh and writes the baked arrays below. Save the asset afterwards. */
	UFUNCTION(CallInEditor, Category = "Climb Surface")
	void Bake();

	// ---- Stretch (how much the skin deforms under the creature's clips: editor only) ----

#if WITH_EDITORONLY_DATA
	/** The creature's clips to measure (idle, walk, attacks...). Each is sampled whole, its last frame included. */
	UPROPERTY(EditAnywhere, Category = "Stretch")
	TArray<TObjectPtr<UAnimSequence>> StretchAnimations;

	/**
	 * The mesh the clips are evaluated on: the creature's ANIMATED mesh, whose bones drive this surface in the game (the
	 * surface is skinned from its component-space pose, with the climb mesh's own bind). Empty = SourceMesh.
	 */
	UPROPERTY(EditAnywhere, Category = "Stretch")
	TObjectPtr<USkeletalMesh> StretchPoseMesh;

	/** The creature's scale in the level (its GiantScale): every distance is reported in world cm at this scale. */
	UPROPERTY(EditAnywhere, Category = "Stretch", meta = (ClampMin = "0.01"))
	float StretchScale = 15.0f;

	/** Frames per second sampled from each clip. */
	UPROPERTY(EditAnywhere, Category = "Stretch", meta = (ClampMin = "1.0"))
	float StretchSampleRate = 30.0f;

	/**
	 * Changes are measured between two frames at most this far apart (seconds): how much the skin moves during one move (a
	 * corner turn, a mantle) that holds an anchor that long. 0 = anywhere in a clip (a climber hanging on for the whole clip).
	 */
	UPROPERTY(EditAnywhere, Category = "Stretch", meta = (ClampMin = "0.0", ForceUnits = "s"))
	float StretchWindowSeconds = 0.0f;

	/**
	 * The distance bands pairs of skin points are drawn in (world cm, the bind pose, ascending): {25, 50, 100, 200} gives
	 * 25-50 (hand to hand), 50-100 (body to a hold), 100-200 (a corner turn's start to its end).
	 */
	UPROPERTY(EditAnywhere, Category = "Stretch")
	TArray<float> StretchBandEdges = { 25.0f, 50.0f, 100.0f, 200.0f };

	/** Pairs drawn per band. */
	UPROPERTY(EditAnywhere, Category = "Stretch", meta = (ClampMin = "10"))
	int32 StretchPairsPerBand = 4000;

	/** Pairs whose normals are this far apart in the bind pose (degrees) are reported apart: two faces, as across a corner. */
	UPROPERTY(EditAnywhere, Category = "Stretch", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float StretchTurnedPairDegrees = 30.0f;

	/** The markdown report from the last Measure Stretch (a CSV of every pair sits next to it). */
	UPROPERTY(VisibleAnywhere, Category = "Stretch")
	FString StretchReportFile;
#endif

	/**
	 * Skins this surface over every Stretch Animations frame, as the game does, and measures pairs of skin points drawn along
	 * the skin: how much their distance changes, how far one drifts in the other's frame (the error if it rode the other's
	 * anchor) and how much their normals turn. Writes a report under Saved/ClimbSurface. Docs/climb/climb-skin-stretch.md.
	 */
	UFUNCTION(CallInEditor, Category = "Stretch")
	void MeasureStretch();

	// ---- Baked (summary) ----

	UPROPERTY(VisibleAnywhere, Category = "Baked")
	int32 NumVertices = 0;

	UPROPERTY(VisibleAnywhere, Category = "Baked")
	int32 NumTriangles = 0;

	/** Most bone influences on one vertex. */
	UPROPERTY(VisibleAnywhere, Category = "Baked")
	int32 MaxInfluences = 0;

	/** Triangles whose winding was flipped so their face normal points out of the body (agrees with the vertex normals). */
	UPROPERTY(VisibleAnywhere, Category = "Baked")
	int32 FlippedTriangles = 0;

	/** Tree nodes over all regions (0 = baked before trees: queries test every triangle of a region). */
	UPROPERTY(VisibleAnywhere, Category = "Baked")
	int32 NumNodes = 0;

	UPROPERTY(VisibleAnywhere, Category = "Baked")
	FString BakedFrom;

	UPROPERTY(VisibleAnywhere, Category = "Baked")
	TArray<FRogueClimbSurfaceRegion> Regions;

	UPROPERTY(VisibleAnywhere, Category = "Baked")
	TArray<FRogueClimbSurfaceBone> Bones;

	// ---- Baked (bulk; hidden from the details panel, which would choke on tens of thousands of rows) ----

	/** Welded vertices, bind pose, source component space, native size. */
	UPROPERTY()
	TArray<FVector3f> Positions;

	/** Per vertex: its influences are [InfluenceStart[V], InfluenceStart[V + 1]). NumVertices + 1 entries. */
	UPROPERTY()
	TArray<int32> InfluenceStart;

	/** Into Bones. */
	UPROPERTY()
	TArray<uint16> InfluenceBones;

	/** Sum to 1 per vertex. */
	UPROPERTY()
	TArray<float> InfluenceWeights;

	/** Vertex indices, wound so (B - A) x (C - A) points out of the body. Sorted by region, then by tree leaf. */
	UPROPERTY()
	TArray<FIntVector> Triangles;

	/** Every region's tree, one after another (see FRogueClimbSurfaceRegion::FirstNode). */
	UPROPERTY()
	TArray<FRogueClimbSurfaceNode> Nodes;

	/** Every region's bone boxes, one after another (see FRogueClimbSurfaceRegion::FirstBoneBox). */
	UPROPERTY()
	TArray<FRogueClimbSurfaceBoneBox> BoneBoxes;

	/** Per region (see FRogueClimbSurfaceRegion::FirstVertex): the vertices its box is built from. */
	UPROPERTY()
	TArray<int32> RegionVertices;

	bool IsBaked() const { return NumTriangles > 0 && Triangles.Num() == NumTriangles && Positions.Num() == NumVertices; }

	/** RegionBones in effect: the list above, or the mannequin default when it's empty. */
	TArray<FName> GetEffectiveRegionBones() const;

	static TArray<FName> GetDefaultRegionBones();

#if WITH_EDITOR
	/** Set by the ActionRoguelikeEditor module at startup: the bake reads editor-only mesh data. */
	static TFunction<void(URogueClimbSurfaceData&)> EditorBakeHandler;

	/** Set by the ActionRoguelikeEditor module at startup: runs Measure Stretch. */
	static TFunction<void(URogueClimbSurfaceData&)> EditorMeasureStretchHandler;
#endif
};
