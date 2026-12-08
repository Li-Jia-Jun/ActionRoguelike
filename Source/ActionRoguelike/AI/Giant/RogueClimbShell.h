// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "RogueClimbShell.generated.h"

class UAnimSequence;
class USkeletalMesh;
class UStaticMesh;

/** One baked climb piece: a static mesh in its bone's local space at native size, attached to that bone at runtime. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FRogueClimbShellPiece
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Climb Shell")
	FName Bone;

	/** Null until baked (Measure Gaps alone writes no meshes). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Climb Shell")
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell")
	int32 NumTriangles = 0;

	// Gap report, in world cm at the shell's ReportScale: this rigid piece vs. the real skinned skin, over every report frame.

	/** Largest distance along the skin normal, signed: + = piece outside the skin (a hand would float), - = inside (it would sink). */
	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float WorstNormalGap = 0.0f;

	/** 95th percentile of |normal gap| over all of this piece's vertices and frames. */
	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float P95NormalGap = 0.0f;

	/** Largest total offset, including sliding along the skin (a held hand would "swim" over the skin by this much). */
	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float WorstOffset = 0.0f;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	FName WorstInAnimation;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float WorstAtTime = 0.0f;
};

/** A seam between two pieces: the same skin vertices, owned by two bones that move apart when the joint bends. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FRogueClimbShellSeam
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell")
	FName BoneA;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell")
	FName BoneB;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell")
	int32 NumSeamVertices = 0;

	/** Largest distance between a seam vertex's two copies (world cm at ReportScale): the widest the crack opens. */
	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float WorstCrack = 0.0f;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float P95Crack = 0.0f;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	FName WorstInAnimation;

	UPROPERTY(VisibleAnywhere, Category = "Climb Shell|Report")
	float WorstAtTime = 0.0f;
};

/**
 * Climb collision for a skinned creature, baked from its own triangles: one rigid static mesh per climb bone.
 *
 * Each triangle goes to the bone carrying most of its skin weight (after folding minor bones into their
 * nearest listed ancestor), so in the bind pose the pieces rebuild the surface exactly. When a joint bends,
 * each piece follows only its own bone, so seams open and pieces drift from the real skin. "Measure Gaps"
 * reports by how much, per piece and per seam, over the report animations.
 *
 * Bake and Measure run in the editor (ActionRoguelikeEditor module); the giant only reads Pieces at runtime.
 */
UCLASS(BlueprintType)
class ACTIONROGUELIKE_API URogueClimbShell : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:

	// ---- Source ----

	UPROPERTY(EditAnywhere, Category = "Source")
	TObjectPtr<USkeletalMesh> SourceMesh;

	UPROPERTY(EditAnywhere, Category = "Source", meta = (ClampMin = "0"))
	int32 SourceLOD = 0;

	/** Material slots left out (hair, beard, eyes, teeth...). Every bake logs all slots with their triangle counts. */
	UPROPERTY(EditAnywhere, Category = "Source")
	TArray<FName> ExcludedMaterialSlots;

	// ---- Split ----

	/**
	 * Bones that get a piece. Every other bone folds into its nearest ancestor in this list (fingers -> hand).
	 * Empty = the UE5 mannequin default list (see GetDefaultClimbBones). Names the skeleton lacks are skipped and logged.
	 */
	UPROPERTY(EditAnywhere, Category = "Split")
	TArray<FName> ClimbBones;

	/**
	 * A connected patch of triangles on one bone smaller than this is given to the bone around it, so noisy
	 * weights don't leave specks of the wrong piece inside another. 0 = off. Patches with no neighbours (a separate
	 * cloth piece) are always kept.
	 */
	UPROPERTY(EditAnywhere, Category = "Split", meta = (ClampMin = "0"))
	int32 MinIslandTriangles = 30;

	// ---- Report ----

	/** Clips to measure the gaps over (e.g. MM_Walk_Fwd, MM_Idle). Evaluated on SourceMesh's proportions. */
	UPROPERTY(EditAnywhere, Category = "Report")
	TArray<TObjectPtr<UAnimSequence>> ReportAnimations;

	/** Scale the gaps are reported at: the giant's GiantScale. Native-size errors are multiplied by this. */
	UPROPERTY(EditAnywhere, Category = "Report", meta = (ClampMin = "0.01"))
	float ReportScale = 8.0f;

	/** Frames per second sampled from each report clip. */
	UPROPERTY(EditAnywhere, Category = "Report", meta = (ClampMin = "1.0"))
	float ReportSampleRate = 30.0f;

	// ---- Compare (a simplified climb mesh vs. the source skin) ----

	/**
	 * A simplified version of SourceMesh (same bone names, e.g. a reduced duplicate) to check as a deforming climb
	 * mesh. "Compare Meshes" skins both over the report clips and measures how far apart the two surfaces get.
	 * ExcludedMaterialSlots applies to both meshes.
	 */
	UPROPERTY(EditAnywhere, Category = "Compare")
	TObjectPtr<USkeletalMesh> CompareMesh;

	UPROPERTY(EditAnywhere, Category = "Compare", meta = (ClampMin = "0"))
	int32 CompareLOD = 0;

	/** Markdown report from the last Compare Meshes run. */
	UPROPERTY(VisibleAnywhere, Category = "Compare")
	FString CompareReportFile;

	/** Skins SourceMesh and CompareMesh over the report clips (and the ref pose) and reports the surface distance per body region. */
	UFUNCTION(CallInEditor, Category = "Compare")
	void CompareMeshes();

	// ---- Output (written by Bake / Measure Gaps) ----

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Output")
	TArray<FRogueClimbShellPiece> Pieces;

	/** Sorted widest crack first. */
	UPROPERTY(VisibleAnywhere, Category = "Output")
	TArray<FRogueClimbShellSeam> Seams;

	/** Full markdown report (pieces, seams, material slots) from the last run. */
	UPROPERTY(VisibleAnywhere, Category = "Output")
	FString ReportFile;

	/** Writes one static mesh per piece into "<this asset's folder>/<this asset's name>_Pieces", then measures gaps if report clips are set. Save All afterwards. */
	UFUNCTION(CallInEditor, Category = "Climb Shell")
	void Bake();

	/** Splits and measures without writing any meshes: quick iteration on bones, islands and clips. */
	UFUNCTION(CallInEditor, Category = "Climb Shell")
	void MeasureGaps();

	/** ClimbBones in effect: the list above, or the mannequin default when it's empty. */
	TArray<FName> GetEffectiveClimbBones() const;

	static TArray<FName> GetDefaultClimbBones();

#if WITH_EDITOR
	/** Set by the ActionRoguelikeEditor module at startup: the bake/measure code is editor-only. Arg 2 = write meshes. */
	static TFunction<void(URogueClimbShell&, bool)> EditorBakeHandler;

	/** Set by the ActionRoguelikeEditor module at startup: runs Compare Meshes. */
	static TFunction<void(URogueClimbShell&)> EditorCompareHandler;
#endif

private:
	void RunEditorBake(bool bWriteMeshes);
};
