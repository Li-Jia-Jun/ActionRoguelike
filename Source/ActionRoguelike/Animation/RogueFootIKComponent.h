// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "RogueFootIKComponent.generated.h"

class USkeletalMeshComponent;
class UMoverComponent;

/**
 * GROUND FOOT IK: where the ground is under each foot, as offsets the AnimBP adds to its IK bones before its Leg IK node.
 *
 * Why: the AnimBP's Leg IK node bends each leg to reach the `ik_foot_l/r` bones of the incoming pose. The clips key those
 * bones on the flat plane through the root, so on a slope or a step the target is where the animated foot already is,
 * and nothing happens. Something has to move the IK bones onto the ground first. That's this component.
 *
 * Per foot, every frame:
 * - one line trace straight down at the foot's horizontal position, from TraceAbove above the root plane to TraceBelow
 *   under it, through RogueSurfaceQuery (the physics world on TraceChannel, plus the giants' skinned surfaces);
 * - the foot's offset = the hit's height above the root plane (on flat ground ~0: the clip's own foot height is kept);
 * - the foot's tilt = the rotation from up to the ground's normal, at most MaxFootTiltDegrees.
 * The pelvis drops by the lower foot's offset (never rises), or the downhill leg, nearly straight in the clip, couldn't
 * reach its target. Everything eases (FootInterpSpeed, PelvisInterpSpeed) and fades to zero off the ground.
 *
 * The trace's height doesn't depend on where the foot is vertically, only on where it is horizontally, so the IK can't
 * feed back into its own input. The foot's position is last frame's pose (all the game thread has), which is fine:
 * on an even slope the ground under a foot keeps its height relative to the root as the body moves.
 *
 * In the AnimBP, before Leg IK, in component space, added to the existing transform:
 *   Transform (Modify) Bone `pelvis`     translation = PelvisOffset
 *   Transform (Modify) Bone `ik_foot_l`  translation = LeftFootOffset,  rotation = LeftFootRotation
 *   Transform (Modify) Bone `ik_foot_r`  translation = RightFootOffset, rotation = RightFootRotation
 * Leg IK copies the IK bone's rotation onto the foot, so the tilt reaches the foot. Docs/anim/ground-foot-ik.md.
 *
 * Active while the Mover reports Mover.IsOnGround (or, without a Mover, the character movement is on the ground).
 * Ticks before the mesh, so the AnimBP reads this frame's values. Debug: game.anim.DebugFootIK 1.
 */
UCLASS(ClassGroup=(Animation), meta=(BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API URogueFootIKComponent : public UActorComponent
{
	GENERATED_BODY()

public:

	URogueFootIKComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// --- Outputs, in the mesh's component space: add them to the bones with Transform (Modify) Bone nodes ---

	// Add to `ik_foot_l`'s translation (component space).
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Foot IK|Output")
	FVector LeftFootOffset = FVector::ZeroVector;

	// Add to `ik_foot_l`'s rotation (component space): tilts the foot onto the ground.
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Foot IK|Output")
	FRotator LeftFootRotation = FRotator::ZeroRotator;

	// Add to `ik_foot_r`'s translation (component space).
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Foot IK|Output")
	FVector RightFootOffset = FVector::ZeroVector;

	// Add to `ik_foot_r`'s rotation (component space).
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Foot IK|Output")
	FRotator RightFootRotation = FRotator::ZeroRotator;

	// Add to `pelvis`'s translation (component space). Only ever down.
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Foot IK|Output")
	FVector PelvisOffset = FVector::ZeroVector;

	// True while on the ground (the outputs ease to zero otherwise).
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Foot IK|Output")
	bool bGrounded = false;

	// --- Settings ---

	// Bones whose horizontal position says where to look for the ground (the FK feet).
	UPROPERTY(EditAnywhere, Category = "Foot IK")
	FName LeftFootBone = FName("foot_l");

	UPROPERTY(EditAnywhere, Category = "Foot IK")
	FName RightFootBone = FName("foot_r");

	// Visibility: the engine's Pawn, CharacterMesh and InvisibleWall presets ignore it, so the feet pass capsules,
	// character meshes (a giant's inset physics asset) and invisible ramps, and land on the visible ground. The giants'
	// skinned surfaces answer every channel; their floor tiles block Pawn only, so feet pass those too.
	UPROPERTY(EditAnywhere, Category = "Foot IK")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	// How far above the root plane the trace starts = the highest a foot is raised (a step up).
	UPROPERTY(EditAnywhere, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float TraceAbove = 50.0f;

	// How far below the root plane the trace ends = the lowest a foot is lowered (a step down, the downhill foot).
	UPROPERTY(EditAnywhere, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float TraceBelow = 60.0f;

	// The most the pelvis drops. Past it the lower leg stays short of its target rather than the body sinking further.
	UPROPERTY(EditAnywhere, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float MaxPelvisDrop = 50.0f;

	// The most a foot tilts to the ground (a step's edge or a steep slope would roll the ankle further).
	UPROPERTY(EditAnywhere, Category = "Foot IK", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "89.0"))
	float MaxFootTiltDegrees = 35.0f;

	// How fast the feet follow the ground (1/s, exponential: ~95% in 3/speed s).
	UPROPERTY(EditAnywhere, Category = "Foot IK", meta = (ClampMin = "0.0"))
	float FootInterpSpeed = 15.0f;

	// How fast the pelvis follows (1/s). Slower than the feet, so a foot stepping off an edge doesn't jolt the body.
	UPROPERTY(EditAnywhere, Category = "Foot IK", meta = (ClampMin = "0.0"))
	float PelvisInterpSpeed = 10.0f;

protected:

	virtual void BeginPlay() override;

private:

	/** One foot's eased state, in world terms (heights along the up axis, a world rotation), so a turn doesn't swing it. */
	struct FFootState
	{
		float Height = 0.0f;
		FQuat Tilt = FQuat::Identity;

		// Last frame's trace, for the debug draw.
		FVector TraceStart = FVector::ZeroVector;
		FVector TraceEnd = FVector::ZeroVector;
		FVector HitPoint = FVector::ZeroVector;
		FVector HitNormal = FVector::UpVector;
		bool bHit = false;
	};

	bool IsGrounded() const;

	/** Trace under one foot: its target height above the root plane and tilt (zero and identity when nothing is there). */
	void TraceFoot(FName Bone, const FVector& Root, const FVector& Up, float& OutHeight, FQuat& OutTilt, FFootState& Debug) const;

	void DrawDebug(const FVector& Root, const FVector& Up) const;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(Transient)
	TObjectPtr<UMoverComponent> Mover;

	FFootState Left;
	FFootState Right;
	float PelvisHeight = 0.0f;
};
