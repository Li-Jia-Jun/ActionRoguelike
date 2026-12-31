#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "RogueClimbMovingSurfaceSettings.generated.h"

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbAnchoringSettings
{
	GENERATED_BODY()

	// Letting go of a moving skin into the air (a drop, a jump off) keeps the skin's velocity at the body, so a climber flung off
	// a swinging arm flies with it. Off = the air starts from the climb's own velocity only, as off a static wall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anchoring")
	bool bClimbLetGoKeepsSkinVelocity = true;

	// How far each way along its normal a point is looked for on the skin to anchor it (cm): the climb frame's point (a blend of
	// the surface round the body: off the skin by a little on a curve), and a limb's hold (on the skin, the contact sweep's point).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anchoring", meta = (ClampMin = "1.0", ForceUnits = "cm"))
	float ClimbBodyAnchorReach = 40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anchoring", meta = (ClampMin = "1.0", ForceUnits = "cm"))
	float ClimbLimbAnchorReach = 15.0f;

	// THE TELEPORT GUARD (AdvanceRideAnchor): a ridden point that moves faster than this, or turns faster than RideMaxTurnSpeed, over
	// a tick has jumped (teleported, snapped), not moved: its anchor is dropped. Above any real ride - a 5 m fan blade at 180 deg/s
	// moves its tip about 16 m/s.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anchoring", meta = (ForceUnits = "cm/s", ClampMin = "0.0"))
	float RideMaxSpeed = 3000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Anchoring", meta = (ForceUnits = "deg/s", ClampMin = "0.0"))
	float RideMaxTurnSpeed = 720.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbOrientationSettings
{
	GENERATED_BODY()

	// How fast the climber's up turns back toward gravity's while the stick moves the body (deg/s). The strides re-grip as it turns.
	// 0 = it never settles: the climber keeps whatever roll the skin gave it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orientation", meta = (ForceUnits = "deg/s", ClampMin = "0.0"))
	float ClimbUpSettleSpeed = 60.0f;

	// The corner turn and the mantle up start only with the climber rolled no more than this from gravity's up (IsClimbUpUpright).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orientation", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbUpTraversalMaxRollDegrees = 20.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbRigidMoverSettings
{
	GENERATED_BODY()

	// THE MOVER'S FRAME: on a rigid mover spinning about the climb frame's normal faster than ClimbUpSettleSpeed (the settle couldn't
	// turn the climber back) for this long, the climber rides the spin as its world - the settle and the turn in place work toward the
	// mover's own up, carried with it - and back below that speed for as long, toward gravity's again (eased in at the settle speed).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rigid Mover", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbUpMoverFrameTime = 0.5f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbAnimatedMeshSettings
{
	GENERATED_BODY()

	// Rebuild the resting surface map when the skin at a planted hand or foot has
	// moved this far relative to the body anchor.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animated Mesh", meta = (ForceUnits = "cm", ClampMin = "0"))
	float MaxHoldDrift = 2.f;

	// Rebuild when a planted contact on the animated mesh rotates this far relative to the body.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animated Mesh", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "180"))
	float MaxHoldTurnDegrees = 3.f;
};

/** One pull, push away from the wall and twist, including the time to coast between efforts. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbHangReorientationSettings
{
	GENERATED_BODY()

	// Start limb recovery once the remaining turn about the support rod is within this angle.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reorientation", meta = (ForceUnits = "deg", ClampMin = "5", ClampMax = "90"))
	float FacingTolerance = 25.f;

	// Time for a single hand exchange, including pull, turn and lowering.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reorientation", meta = (ForceUnits = "s", ClampMin = "0.25", ClampMax = "1.5"))
	float EffortDuration = 1.1f;

	// Rest after the hands have landed and the arms have lowered, before limb recovery.
	// The ride can interrupt this pause. Zero checks facing as soon as the spring releases.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reorientation", meta = (ForceUnits = "s", ClampMin = "0", UIMax = "1.5"))
	float RelaxTime = 0.5f;

	// Outward impulse per unit body mass, tangent to the swing. Zero disables the push.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reorientation", meta = (ForceUnits = "cm/s", ClampMin = "0", ClampMax = "150"))
	float PushSpeed = 45.f;

	// Shorten the arm spring by this much during a full effort. Actual lift depends on the load and damping.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reorientation", meta = (ForceUnits = "cm", ClampMin = "0", UIMax = "30"))
	float PullDistance = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reorientation", meta = (ClampMin = "1", ClampMax = "3"))
	float ArmStiffnessScale = 1.4f;
};

/** A violent ride can shake both feet loose even when the wall still has footholds. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbForcedHangSettings
{
	GENERATED_BODY()

	FClimbForcedHangSettings()
	{
		RecoveryCurve.EditorCurveData.SetKeys({
			FRichCurveKey(0.f, 0.f, 0.f, 0.f, RCIM_Cubic),
			FRichCurveKey(1.f, 1.f, 0.f, 0.f, RCIM_Cubic)
		});
	}

	// Requires Dead Hang. A jolt can interrupt a stride if both hands can secure holds on the surface.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang")
	bool bEnableForcedHang = true;

	// World speed due to the ride alone. Models loss of footing in high wind. Zero disables this trigger.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm/s", ClampMin = "0"))
	float ReleaseSpeed = 800.f;

	// Filtered acceleration at the body. A jolt pressing the climber into the wall does not peel the feet off.
	// Zero disables this trigger.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm/s^2", ClampMin = "0"))
	float ReleaseAcceleration = 1450.f;

	// Release the feet when a ride rolls an idle braced climber this far from uphill on the wall.
	// 90 degrees is sideways, 180 is upside down. Zero disables this trigger.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (Units = "Degrees", ClampMin = "0", ClampMax = "180"))
	float InversionReleaseDegrees = 105.f;

	// Continuous time past the roll threshold before releasing. Zero releases immediately.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "s", ClampMin = "0"))
	float InversionReleaseDelay = 0.15f;

	// Time constant for suppressing per-frame noise on animated surfaces.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "s", ClampMin = "0"))
	float AccelerationSmoothingTime = 0.055f;

	// The giant test report uses the same filter as the ride that triggers a catch.
	FVector FilterAcceleration(const FVector& Previous, const FVector& Raw, double Dt) const
	{
		const double Alpha = AccelerationSmoothingTime > 0.f ? 1.0 - FMath::Exp(-Dt / AccelerationSmoothingTime) : 1.0;
		return FMath::Lerp(Previous, Raw, Alpha);
	}

	// Maximum separation along the swinging shoulders. The pair narrows when the shoulders turn into the surface.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm", ClampMin = "0", UIMax = "48"))
	float GripSpacing = 8.f;

	// Palm direction relative to the swinging chest. At 0 both face forward, at 90 they face each other.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (Units = "Degrees", ClampMin = "0", ClampMax = "90"))
	float GripPalmInwardDegrees = 65.f;

	// How far the outside of the posed hand sinks into the grip plane, replacing the usual pin offset.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm", ClampMin = "0", ClampMax = "10"))
	float GripPenetrationDepth = 2.f;

	// Distance along the surface from the grip midpoint to each edge of the square used for body contacts.
	// The grid has 13 samples per axis. Increasing the extent also increases the space between samples.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm", ClampMin = "1", UIMin = "75", UIMax = "250"))
	float ContactMapHalfExtent = 150.f;

	// Seconds for both visible palms to move from the interrupted stride to the catch.
	// The swing loads the holds immediately. Zero snaps the hands into place.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "s", ClampMin = "0"))
	float RestGripBlendTime = 0.12f;

	// Both loads must fall below this fraction of their release thresholds before replanting.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ClampMin = "0", ClampMax = "1"))
	float RecoveryFraction = 0.55f;

	// Continuous quiet time before trying the braced foot probes again.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "s", ClampMin = "0"))
	float RecoveryDelay = 0.55f;

	// Limit tangential chest and hip speed relative to the grips before recovery. Zero skips this check.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm/s", ClampMin = "0"))
	float RecoverySwingSpeed = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang")
	FClimbHangReorientationSettings Reorientation;

	// Return one support at a time using Idle Retreat, Regrip and Weight Shift. Disable for the simultaneous blend.
	// Ground returns always use the timed blend.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang")
	bool bUseLimbRecovery = true;

	// Seconds for the simultaneous blend, including a return to lying on the ground. Zero snaps to the destination.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "s", ClampMin = "0"))
	float RecoveryDuration = 1.f;

	// X is normalized time. Y is progress from the current hang (0) to the braced pose (1).
	// The torso and legs follow the curve. Foot IK eases in later using squared progress.
	// Keep the endpoints at (0, 0) and (1, 1). An empty curve uses smooth ease-in-out.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang")
	FRuntimeFloatCurve RecoveryCurve;

	// Wait for the pelvis to swing back near the surface before reaching for a foothold.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Forced Hang", meta = (ForceUnits = "cm", ClampMin = "0"))
	float RecoveryGap = 30.f;
};
