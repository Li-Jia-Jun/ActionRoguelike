#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ClimbSettings/RogueClimbSurfaceSettings.h"
#include "ClimbSettings/RogueClimbLocomotionSettings.h"
#include "ClimbSettings/RogueClimbProceduralAnimationSettings.h"
#include "ClimbSettings/RogueClimbTraversalSettings.h"
#include "ClimbSettings/RogueClimbMovingSurfaceSettings.h"
#include "RogueClimbProfile.generated.h"

/**
 * Shared, authored climbing defaults. Runtime state belongs to the owning Mover.
 * Duplicate the asset to tune another character or movement style independently.
 */
UCLASS(BlueprintType)
class ACTIONROGUELIKE_API URogueClimbProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	FClimbDetectionSettings Detection;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	FClimbSamplingSettings SurfaceMap;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	FClimbFrameSettings ClimbFrame;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	FClimbCapsuleSettings Capsule;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
	FClimbRollingBallTuning RollingBall;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion")
	FClimbEntrySettings Entry;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion")
	FClimbBracedClimbingSettings BracedClimbing;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion")
	FClimbCeilingSettings Ceiling;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Locomotion")
	FClimbTurnInPlaceSettings TurnInPlace;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbLimbSetupSettings LimbSetup;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbFootIKSettings FootIK;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbHandIKSettings HandIK;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbLimbIKSettings LimbIK;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbReachSettings Reach;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbIdleRetreatSettings IdleRetreat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbRegripSettings Regrip;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbWeightShiftSettings WeightShift;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbDeadHangSettings DeadHang;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Procedural Animation")
	FClimbBodySwingSettings BodySwing;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal")
	FClimbMantleUpSettings MantleUp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal")
	FClimbMantleDownSettings MantleDown;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal")
	FClimbCornerSettings Corner;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal")
	FClimbCornerTurnSettings CornerTurn;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Traversal")
	FClimbGetUpSettings GetUp;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moving Surface")
	FClimbAnchoringSettings Anchoring;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moving Surface")
	FClimbOrientationSettings Orientation;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moving Surface")
	FClimbRigidMoverSettings RigidMover;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moving Surface")
	FClimbAnimatedMeshSettings AnimatedMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moving Surface")
	FClimbForcedHangSettings ForcedHang;
};
