// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "RogueGiantCharacter.generated.h"

class URogueClimbSurfaceComponent;
class URogueClimbFloorComponent;
class UAnimMontage;

/** Labels the fixed montage array with the matching number-row keys in Details. */
UENUM()
enum class ERogueGiantTestKey : uint8
{
	Key1, Key2, Key3, Key4, Key5, Key6, Key7, Key8, Key9,
	Count UMETA(Hidden)
};

/**
 * A climbable giant: a normal-sized character mesh scaled up, walking a patrol driven by
 * ARogueGiantAIController (the brain) and URogueGiantAnimInstance (Idle <-> Walk).
 *
 * Movement is root motion by default, so the feet stay planted and the speed falls out of the
 * clip on its own: the engine scales root motion by the mesh's transform (GiantScale) and by
 * animation time (AnimRate), so speed = clip speed x GiantScale x AnimRate, with nothing to tune.
 *
 * Climbing-readiness choices made here (see Docs/climb for the climb side):
 *  - Only the MESH is scaled; the actor stays at scale 1. Movement settings such as step height are
 *    world units, and Mover's moving-base maths ignores scale.
 *  - The mesh never skips an animation frame (no URO) and refreshes bones even off-screen, so
 *    the climb surface skinned from its pose (ClimbSurface) moves every frame.
 *  - The capsule ignores Pawn, Camera and Climb: it only exists to stand the giant on the ground, and must
 *    not shove the player, pop their camera, or be grabbed. The render mesh's physics bodies ignore Camera
 *    and Climb too (see ApplyClimbCollisionRules); Pawn is the Blueprint's to set (blocking it, with the
 *    physics asset's bodies inside the skin, keeps walkers out of the body; climbers ignore the whole giant).
 *  - Climbed on ClimbSurface (a skinned climb mesh), stood on through ClimbFloor (a floor tile under each
 *    pawn on it, riding the skin).
 *
 * Not derived from ARogueAICharacter on purpose: that class turns URO on through the significance
 * manager, which would make the bones (and a climber on them) step at a reduced rate.
 */
UCLASS()
class ACTIONROGUELIKE_API ARogueGiantCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ARogueGiantCharacter();

	virtual void OnConstruction(const FTransform& Transform) override;

	virtual void PostInitializeComponents() override;

	virtual void BeginPlay() override;

	/** Playback rate for the whole AnimBP: AnimRateOverride if set, else 1/sqrt(GiantScale). */
	UFUNCTION(BlueprintPure, Category = "Giant")
	float GetAnimRate() const;

	UFUNCTION(BlueprintPure, Category = "Giant")
	float GetGiantScale() const { return GiantScale; }

	/** True = speed comes from the walk clip's root motion; false = from MaxWalkSpeed (see InPlaceWalkSpeed). */
	bool UsesRootMotion() const { return bUseRootMotion; }

	/** Patrol points in world space, captured at BeginPlay (the local points would otherwise move with the giant). */
	const TArray<FVector>& GetPatrolPointsWorld() const { return PatrolPointsWorld; }

	float GetPatrolAcceptanceRadius() const { return PatrolAcceptanceRadius; }

	float GetPatrolPassedRadiusScale() const { return PatrolPassedRadiusScale; }

	float GetPatrolPauseSeconds() const { return PatrolPauseSeconds; }

	bool HasClimbTestControls() const { return bEnableClimbTestControls; }

	UAnimMontage* GetTestMontage(ERogueGiantTestKey Key) const { return TestMontages[static_cast<uint8>(Key)]; }

protected:

	/** Mesh scale. The troll is ~2.5 m at scale 1, so 8 makes it ~20 m. The capsule and step height follow. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant", meta = (ClampMin = "0.1", UIMin = "1.0", UIMax = "20.0"))
	float GiantScale = 8.0f;

	/**
	 * Playback rate for the whole AnimBP (written to the mesh's GlobalAnimRateScale).
	 * <= 0 = automatic: 1/sqrt(GiantScale), the rate at which animals of different sizes move alike
	 * (constant Froude number: stride grows with size, speed with sqrt(size)). Scale 8 -> ~0.35.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant")
	float AnimRateOverride = 0.0f;

	/** Capsule radius at scale 1. Multiplied by GiantScale. Only stands the giant on the ground. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant", meta = (ClampMin = "1.0"))
	float BaseCapsuleRadius = 45.0f;

	/** Capsule half height at scale 1. Multiplied by GiantScale. The mesh sits with its origin (feet) at the capsule bottom. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant", meta = (ClampMin = "1.0"))
	float BaseCapsuleHalfHeight = 120.0f;

	/** Step height at scale 1. Multiplied by GiantScale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant", meta = (ClampMin = "0.0"))
	float BaseMaxStepHeight = 45.0f;

	/** Turn rate in degrees per second. Low on purpose: the giant turns while walking, in wide arcs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant", meta = (ClampMin = "1.0"))
	float TurnRateDegrees = 25.0f;

	/**
	 * True: the walk clip's root motion moves the giant (needs a clip with real root translation).
	 * False: fallback for in-place clips; CMC moves it at InPlaceWalkSpeed x GiantScale x AnimRate.
	 * Feet then slip during starts and stops.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant|Movement")
	bool bUseRootMotion = true;

	/** Fallback only (bUseRootMotion off): the walk clip's own ground speed at scale 1 and rate 1, in cm/s. Tune until the planted foot stops sliding. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant|Movement", meta = (ClampMin = "1.0", EditCondition = "!bUseRootMotion"))
	float InPlaceWalkSpeed = 150.0f;

	/**
	 * Patrol points, local to the giant as placed (drag the diamonds in the level).
	 * Walked in order and looped. Two points = back and forth with a U-turn arc at each end.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant|Patrol", meta = (MakeEditWidget))
	TArray<FVector> PatrolPoints;

	/** A point counts as reached within this horizontal distance (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant|Patrol", meta = (ClampMin = "10.0"))
	float PatrolAcceptanceRadius = 600.0f;

	/**
	 * A point also counts as reached once it is BEHIND the giant within AcceptanceRadius x this.
	 * The giant turns in arcs (radius = speed / turn rate), so it can miss a point and would
	 * otherwise circle it forever.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant|Patrol", meta = (ClampMin = "1.0"))
	float PatrolPassedRadiusScale = 3.0f;

	/** Seconds to stand idle at each point. 0 = walk straight on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Giant|Patrol", meta = (ClampMin = "0.0"))
	float PatrolPauseSeconds = 0.0f;

	/** Start idle. The local player can toggle the patrol with 0 and play test montages with 1-9. */
	UPROPERTY(EditInstanceOnly, Category = "Giant|Climb Test")
	bool bEnableClimbTestControls = false;

	/** Full-body DefaultSlot montages, one per number key. The mesh's animation rate applies to these too. */
	UPROPERTY(EditAnywhere, Category = "Giant|Climb Test")
	TObjectPtr<UAnimMontage> TestMontages[(uint8)ERogueGiantTestKey::Count];

	/** Level fixtures the giant's capsule can pass through, such as the player's shoulder jump platforms. */
	UPROPERTY(EditInstanceOnly, Category = "Giant|Climb Test")
	TArray<TObjectPtr<AActor>> TestPlatformsToIgnore;

	/**
	 * Applies GiantScale and AnimRate to the mesh, capsule and movement settings.
	 * The mesh's relative location and scale are driven from here; set them through these properties, not on the mesh.
	 */
	void ApplyGiantScale(bool bFromConstructor = false);

	/**
	 * The capsule and the render mesh's physics bodies ignore Camera and Climb (the capsule also ignores Pawn).
	 * Run in the constructor and again at BeginPlay, so a collision preset set in the Blueprint can't undo it.
	 * The climb mesh is what climbers grab, and what should keep the camera out of the body.
	 */
	void ApplyClimbCollisionRules();

	/** What climbers grab: a baked climb mesh skinned from this mesh's pose. Set its Surface Data in the Blueprint. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Giant")
	TObjectPtr<URogueClimbSurfaceComponent> ClimbSurface;

	/** What a pawn on the giant stands on: a floor tile under its feet, riding the climb surface's skin. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Giant")
	TObjectPtr<URogueClimbFloorComponent> ClimbFloor;

	UPROPERTY(Transient)
	TArray<FVector> PatrolPointsWorld;
};
