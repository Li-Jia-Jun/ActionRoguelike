#pragma once

#include "CoreMinimal.h"
#include "RogueHangConstraintComponent.h"
#include "RogueClimbHangReorientation.h"
#include "RogueHangSwing.generated.h"

/** Gaze relative to the hanging character. Angles are in degrees. */
USTRUCT(BlueprintType)
struct FClimbHangLookSettings
{
	GENERATED_BODY()

	// How far above horizontal to look while hanging, including at rest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "40"))
	float UpwardPitch = 20.f;

	// Maximum angle to either side of the shoulders. Also limits turn lead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "90"))
	float MaxYaw = 70.f;

	// How far the head looks ahead of the shoulders during a turn in place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "90"))
	float TurnLead = 25.f;

	// Response time for looking sideways and returning to center. Zero snaps to the target.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "s", ClampMin = "0", UIMax = "1"))
	float SmoothingTime = 0.14f;
};

/** World-space tangent plane sampled from the carried surface map on the game thread. */
USTRUCT(BlueprintType)
struct FRogueHangContact
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector Point = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector Normal = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float Radius = 0.f;

	// Extrapolated map edges can guide a brace probe but cannot stop the pendulum.
	UPROPERTY()
	bool bConstrain = false;
};

/** The rig receives a copy. Only the first evaluation consumes the pre-release kinematics. */
USTRUCT(BlueprintType)
struct FRogueHangWallDrive
{
	GENERATED_BODY()

	// Assigned on the game thread. The rig can run on a worker and finish before or after other logs.
	UPROPERTY(Transient)
	uint32 TraceId = 0;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bForced = false;
	// A ceiling catch blends the running arm simulation into rod support.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bCeilingCatch = false;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float RodWeight = 0.f;

	UPROPERTY()
	FRogueHangReorientation Turn;

	// World-space grip plane. The original anchors carry the pivot even while the visible hands slide.
	UPROPERTY()
	FVector GripNormal = FVector::ZeroVector;
	UPROPERTY()
	double GripHalfSpacing = 0.;
	UPROPERTY()
	double GripBlend = 0.;
	UPROPERTY()
	float GripPalmInwardDegrees = 0.f;

	// Rig-space wrist pose held until that hand leaves the compact grip.
	UPROPERTY()
	FVector2D RecoveryHold = FVector2D::ZeroVector;
	// Negative uses live knee clearance. Otherwise fade the last hanging correction per leg.
	UPROPERTY()
	FVector2D RecoveryLegHold = FVector2D(-1., -1.);
	// On a walkable landing, the hanging clip's heels can be below its knees.
	UPROPERTY()
	bool bGroundSupport = false;
	// Settled on the back. Carry both masses with the grips through the release.
	UPROPERTY()
	bool bGroundHold = false;
	UPROPERTY()
	FQuat GroundTurn = FQuat::Identity;
	UPROPERTY()
	FQuat LeftRecoveryWrist = FQuat::Identity;
	UPROPERTY()
	FQuat RightRecoveryWrist = FQuat::Identity;

	// Project without renormalizing. The hands meet continuously when the shoulder line is end-on.
	FVector GripHalfOffset(const FVector& ShoulderRight) const
	{
		return FVector::VectorPlaneProject(ShoulderRight, GripNormal) * GripHalfSpacing;
	}

	bool IsCatch() const { return bForced || bCeilingCatch; }
	double SupportWeight() const { return bForced ? 1.0 : RodWeight; }

	UPROPERTY()
	FRogueHangLimits Limits;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bStarting = false;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector Chest = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector Hip = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector ChestVelocity = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector HipVelocity = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector LeftTravel = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector RightTravel = FVector::ZeroVector;
	// Duration of the anchor motion that produced these grip positions.
	UPROPERTY(Transient)
	float TravelSeconds = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FRogueHangContact ChestContact;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FRogueHangContact AbdomenContact;
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FRogueHangContact HipContact;
};

/** Mover's commands for one animation update. Supports() selects the load-bearing arms.
 *  A traveling hand keeps full IK weight while its spring is unloaded. */
USTRUCT(BlueprintType)
struct FRogueHangPhysicsModelDrive
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bEnabled = false;

	// Local pins, normals and offsets must use the transform from the same Mover sample.
	// A standalone rig can still supply its own execution transform.
	UPROPERTY(Transient)
	bool bHasGripFrame = false;
	UPROPERTY(Transient)
	FTransform GripToWorld = FTransform::Identity;

	// Stable, per-climber screen message key. Zero skips the damping readout.
	UPROPERTY(Transient)
	uint32 DampingDebugId = 0;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FRogueHangWallDrive Wall;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	ERogueHangPhase Phase = ERogueHangPhase::Idle;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float Progress = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bRightLeads = false;

	// On a forward step the rear hand lets go as soon as the front hand lands.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bForwardTransfer = false;

	// World-space displacement of the planned lead grip from its starting hold.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector ReachDelta = FVector::ZeroVector;

	// Signed yaw relative to the hanging body's current facing. Positive looks right.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float LookYawDegrees = 0.f;

	// During the mixed wall / roof support phase the grip planner owns weight and gaze.
	UPROPERTY(Transient)
	bool bTransferring = false;
	UPROPERTY(Transient)
	float TransferLook = 0.f;
	UPROPERTY(Transient)
	FVector2D OverheadPalms = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FClimbHangLookSettings HeadLook;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float ChestMass = 31.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float HipMass = 42.f;

	double TotalMass() const { return static_cast<double>(ChestMass) + HipMass; }
	// Keep the same radius of gyration as the original 31 kg chest (kg cm²).
	double ChestInertia() const { return 16500.0 * ChestMass / 31.0; }

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float BodySwingDamping = 0.3f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float SwingSpeedDampingThreshold = 300.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float HighSpeedDampingStrength = 60.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float TorsoAngularStiffness = 0.3f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float SpineStiffness = 0.3f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float ArmStiffness = 1.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float ArmDampingScale = 1.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float ArmContraction = 1.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	int32 Nudge = 0;

	bool IsReaching() const
	{
		return Phase == ERogueHangPhase::Reach || Phase == ERogueHangPhase::TurnReach
			|| Phase == ERogueHangPhase::TurnFollow || Phase == ERogueHangPhase::TurnSeat;
	}

	bool IsFollowing() const
	{
		return Phase == ERogueHangPhase::Follow || (bForwardTransfer && Phase == ERogueHangPhase::Pull);
	}

	bool Supports(int32 Side) const
	{
		if (Wall.IsCatch() && Wall.Turn.Active()) { return Wall.Turn.Supports(Side); }
		const bool bLead = (Side == 1) == bRightLeads;
		if (IsReaching()) { return !bLead; }
		return bLead || !IsFollowing();
	}

	// Use identical weights for the support position and its velocity. A reaching hand carries no load.
	FVector AtSupport(const FVector* Pair) const
	{
		// Anchor velocity comes only from the ride, never from transferring the load.
		if (Wall.IsCatch()) { return (Pair[0] + Pair[1]) * 0.5; }
		return Supports(0) && Supports(1) ? (Pair[0] + Pair[1]) * 0.5 : Pair[Supports(0) ? 0 : 1];
	}
};

/**
 * Control Rig builds this geometry from the incoming pose and palm targets each evaluation.
 * Positions and offsets are in world space, distances in cm. The diagram shows a resting hang from the front.
 *
 * Arms[0].Wrist o                         o Arms[1].Wrist   Up ^
 *                \                       /                     |
 *                 \  arm springs, each  /                      |
 *                  \ limited by Span   /
 *       shoulder L  o-----------------o  shoulder R
 *                    \               /   rigid shoulder offsets
 *                     \______o______/    Chest (mass and rotation)
 *                            |
 *                            | SpineLength (fixed, limited shoulder bend)
 *                            |
 *                            o Hip (second mass)
 *                           / \          both thighs
 *                          /   \         follow LegLean
 *
 * During ceiling travel each wrist pulls on its own shoulder. A loaded ceiling
 * blends toward the midpoint spring and perpendicular shoulders used by a wall catch.
 * The legs follow hip acceleration without applying forces back to either mass.
 */
struct FRogueHangPhysicsModelFrame
{
	FRogueHangPhysicsModelDrive Drive;
	FVector Up;         // Unit vector opposite gravity.
	FVector Forward = FVector::ForwardVector; // Character facing in the gravity plane, including a ceiling turn.
	FVector RestChest;  // Two-hand reference position, 7.5 cm below the raised shoulder midpoint at unit scale.
	double SpineLength; // Chest-to-pelvis distance measured from the rig.

	struct FArm
	{
		FVector ShoulderOffset; // Chest to shoulder before applying the simulated chest rotation.
		FVector Wrist;          // Live wrist target derived from the palm, including the free hand's arc.
		FVector RestWrist;      // Reference target that travels with the pair, independent of the arc.
		double Span;            // Maximum shoulder-to-wrist distance at the rig's elbow angle limit.
	};
	FArm Arms[2]; // 0 = left, 1 = right.
};

/** World-space simulation state retained by each suspended pose node between evaluations.
 *  Never carry these positions with the capsule or feed back the final IK pose. */
USTRUCT()
struct FRogueHangPhysicsState
{
	GENERATED_BODY()

	UPROPERTY()
	bool bActive = false;
	UPROPERTY()
	FVector Chest = FVector::ZeroVector;
	UPROPERTY()
	FVector Hip = FVector::ZeroVector;
	UPROPERTY()
	FVector ChestVelocity = FVector::ZeroVector;
	UPROPERTY()
	FVector HipVelocity = FVector::ZeroVector;
	UPROPERTY()
	FVector ChestAngle = FVector::ZeroVector;
	UPROPERTY()
	FVector Spin = FVector::ZeroVector;

	// A common orientation for wall swings. Transport the twist with the rod
	// through inversion, where a shortest rotation from gravity loses its axis.
	UPROPERTY()
	FQuat RodTilt = FQuat::Identity;

	// Angular speed about the chest-to-pivot axis (rad/s). Damping removes speed, never orientation.
	UPROPERTY()
	double TwistRate = 0.;

	// Axial motion about the spine is independent of the simulated chest-to-hip direction.
	UPROPERTY()
	double PelvisTwist = 0.;
	UPROPERTY()
	double PelvisRate = 0.;
	UPROPERTY()
	FVector PreviousForward = FVector::ZeroVector;

	FQuat WallTilt(const FRogueHangPhysicsModelFrame& Frame, const FVector& Axis) const;

	// Both thighs share one damped angular spring driven by changes in hip velocity.
	// The second pendulum is the hip swinging from the chest along the fixed-length spine.
	UPROPERTY()
	FVector LegLean = FVector::ZeroVector; // World-space rotation vector applied to the thighs (radians).
	UPROPERTY()
	FVector LegRate = FVector::ZeroVector; // Rate of change of LegLean (radians per second).

	UPROPERTY()
	FVector PreviousLeft = FVector::ZeroVector;
	UPROPERTY()
	FVector PreviousRight = FVector::ZeroVector;
	UPROPERTY()
	FRogueHangPhysicsModelDrive PreviousDrive;
	UPROPERTY()
	double CatchLength = 0;

	// Initial difference from the resting midpoint distance, in cm. Relaxes after a wall catch.
	UPROPERTY()
	double RodCatchOffset = 0;

	// Visual correction is never integrated into chest or pelvis momentum.
	UPROPERTY()
	FVector2D ChestClearance = FVector2D::ZeroVector;
	UPROPERTY()
	FVector2D HipClearance = FVector2D::ZeroVector;

	void ApplyWallClearance(const FRogueHangPhysicsModelFrame& Frame, double DeltaTime, FVector& PoseChest, FVector& PoseHip);

	void Advance(const FRogueHangPhysicsModelFrame& Frame, double DeltaTime);
	void GetReachPose(const FRogueHangPhysicsModelFrame& Frame, int32 Lead, const FVector& LandingWrist, double Progress,
		FVector& OutChest, FVector& OutHip) const;
	double LiftForWrist(const FRogueHangPhysicsModelFrame::FArm& Arm, const FVector& Wrist, const FVector& Up) const;
};
