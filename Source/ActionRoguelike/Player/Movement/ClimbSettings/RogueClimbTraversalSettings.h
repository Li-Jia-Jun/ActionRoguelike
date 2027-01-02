#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "RogueClimbTraversalSettings.generated.h"

class UAnimSequence;
class UAnimMontage;

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbMantleUpSettings
{
	GENERATED_BODY()

	// The LIP's height up the wall (along the climb frame's up) from the feet must be within [min, max] to mantle - "the
	// hands have reached the lip", the same reading on a wall and a slab. The lip is a sharp edge, or where a rounded top
	// turns walkable (MantleMaxWalkableSlopeDegrees). Min rejects a lip already passed; max one still out of reach.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm"))
	float MantleMinLedgeHeightFromFeet = 170.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm"))
	float MantleMaxLedgeHeightFromFeet = 220.0f;

	// The lip march's step up the wall (FindMantleLip): (max - min) / step + 2 traces a tick while climbing, plus two
	// bisections. Smaller finds a thin lip more surely; the bisections set the precision either way.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm", ClampMin = "2.0"))
	float MantleLipMarchStep = 10.0f;

	// How far inland of the lip (horizontally) the landing is searched. The lip probes reach this plus the walking capsule
	// radius into the wall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm"))
	float MantleForwardReach = 55.0f;

	// How far below the lip to search for the landing surface (a top that falls away inland).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm"))
	float MantleDownReach = 100.0f;

	// Distance out from the lip along the wall normal for the MantleUp feet target (cyan sphere).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm"))
	float MantleEdgeBackward = 10.0f;

	// Distance up the wall from the lip for the MantleUp feet target (cyan sphere).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm"))
	float MantleEdgeUp = 10.0f;

	// --- Precise lip scan (runs ONCE when the mantle commits, not per-frame) ---
	// Perf<->precision: bisections after each column's lip march. Each halves the remaining error (MantleLipMarchStep / 2^n),
	// at one extra trace per lateral sample. Lower = cheaper/coarser.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ClampMin = "1", ClampMax = "12"))
	int32 MantleLipScanIterations = 6;

	// Perf<->precision: lateral columns across the grab width; the lip is averaged over them (smooths a ragged/slanted
	// lip and rejects a single stray hit). 1 = one centre column (cheapest). Each column = a lip march + Iterations traces.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ClampMin = "1", ClampMax = "9"))
	int32 MantleLipLateralSamples = 3;

	// Half-width of the lateral spread for the lip samples (ignored when MantleLipLateralSamples == 1).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float MantleLipScanHalfWidth = 20.0f;

	// The steepest slope (from horizontal) that counts as WALKABLE - one threshold, shared on purpose: the mantle's landing
	// and resting contact, the lip (where a rounded top turns walkable), and the climb's body rule (a frame this flat hands
	// off to walking, IsClimbableLean). Code compares against its cosine, GetMantleWalkableDot().
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "89.0"))
	float MantleMaxWalkableSlopeDegrees = 40.0f;

	// Fit test: how high above the landing the capsule starts before sweeping straight down to find its rest. Must clear
	// the walk surface's uphill slope rise within the capsule footprint (~CapR*tan(maxSlope)) so the sweep starts in free
	// space; the sweep also travels this far below, so a too-small value can miss a low rest. Bigger = safer, slightly costlier.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float MantleFitSweepClearance = 40.0f;

	// Min wall-up stick intent (X) required to trigger the mantle.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MantleUpIntentThreshold = 0.6f;

	// With a get-up clip (GetUpMontage), a top that meets the climb's face at less than this bend - the angle between the face and
	// the top where the mantle would land - isn't mantled: the climb crawls over the crest, lies on the top and the held stick gets
	// up (the get-up rule). Only a slab leaning back onto a gently sloped top bends this little (a rounded top, a dome, a giant's
	// shoulder): a wall to a flat top is 90 deg, a 45 deg slab to a flat top 45.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "90.0"))
	float MantleGetUpMaxBendDegrees = 30.0f;

	// How fast the mantle eases its capsule from the climb's wall-tilted orientation back to world-vertical (interp
	// speed; higher = snappier). Removes the orientation pop at the climb->mantle handoff on tilted walls. 0 = snap.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up", meta = (ClampMin = "0.0"))
	float MantleUprightBlendSpeed = 8.0f;

	// Gameplay event tag the mantle montage fires to START the upright blend (routed through the action system's
	// GameplayEventReceivedDelegate). Leave UNSET to blend immediately at mantle entry (the pre-notify behavior); set it
	// to the montage's "Send Gameplay Event" notify tag to hold the wall tilt until that authored point in the animation.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up")
	FGameplayTag MantleUprightBlendEventTag;

	// Authored ROOT-MOTION mantle montage. Author TWO Motion Warping (SkewWarp) windows: the "pull up" section
	// targeting MantleUpWarpTargetName, then the "step over" section targeting MantleForwardWarpTargetName.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up")
	TObjectPtr<UAnimMontage> MantleMontage = nullptr;

	// Optional low finish for a crouched landing. Uses the same warp target names and play rate.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up")
	TObjectPtr<UAnimMontage> MantleCrouchMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up")
	float MantleMontagePlayRate = 1.0f;

	// Warp-target names on the montage's two Motion Warping windows. "Up" targets the lip/edge (drives straight up the
	// wall face), "Forward" targets the landing on top (steps over) - the two-phase path avoids clipping the wall corner.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up")
	FName MantleUpWarpTargetName = FName("MantleUp");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Up")
	FName MantleForwardWarpTargetName = FName("MantleForward");
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbMantleDownSettings
{
	GENERATED_BODY()

	// --- Mantle down (climb down from an edge) ---
	// Stage 1 arming gate: a capsule in the lower front of the character. When it is collision-free the ground has
	// ended ahead (an edge / drop), which arms the (heavier) face validation below. Placed forward of the feet so you
	// must actually be at the edge.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownGateRadius = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownGateHalfHeight = 30.0f;

	// Forward offset (from the feet) of the arming-gate capsule centre.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownGateForwardOffset = 45.0f;

	// Downward offset (below the feet) of the arming-gate capsule centre, so it probes for a floor just ahead.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownGateDownOffset = 10.0f;

	// Stage 2: how far forward of the feet (plus capsule radius) to place the BACKWARD-ray origins - out over the drop,
	// beyond the lip, so a ray fired back toward the wall strikes the near face.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownFaceSearchForward = 40.0f;

	// Number of vertical backward-ray samples down the face (topmost hit ~= the lip; needs >= 2 to span a real face).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ClampMin = "2"))
	int32 MantleDownFaceProbeCount = 6;

	// Depth below the feet at which the FIRST (topmost) backward ray sits - just under the top surface so it reads the
	// face, not the top lip.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownFaceProbeTopInset = 15.0f;

	// How far below the feet the backward-ray band extends (the deepest sample). Also bounds the face-height search.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownMaxDepth = 140.0f;

	// Minimum near-vertical face below the lip (measured along the wall's up-slope) for there to be something to hang on;
	// rejects a mere step-down. No maximum: any tall wall is fine to climb down onto.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownMinFaceHeight = 60.0f;

	// How far below the lip (along the wall) the hang capsule centre rests - roughly where the hands grab the lip and
	// the body dangles. Sets the "down" warp target.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownHangDrop = 60.0f;

	// Radius of the clearance test from the hang feet to above the lip. Used directly, independent of
	// Climb Fit Skin and the climb capsule. Keep it below the wall standoff to clear a flat face.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float MantleDownCorridorRadius = 15.0f;

	// How far above the lip (ALONG THE WALL) the clearance corridor's TOP extends. The corridor is one capsule lying
	// parallel to the wall from the hang feet up past the lip to here - it tests the whole swing-over-and-hang volume at
	// once. Keep this modest: on a steep back-tilt the top leans back over the standing area with the wall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownSwingClearanceUp = 30.0f;

	// Max HORIZONTAL angle between the character's facing and the face outward normal to allow the drop (both flattened
	// before the compare, so the window is the same at any wall tilt). Motion warping snaps the remainder; ~25deg lets
	// you approach the edge loosely without lining up dead-on.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "degrees"))
	float MantleDownFacingToleranceDegrees = 25.0f;

	// Backward nudge (toward the top, away from the drop) of the lip/edge warp target so the feet land just inside the
	// edge for the "forward" phase rather than out over it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down", meta = (ForceUnits = "cm"))
	float MantleDownEdgeBackward = 10.0f;

	// Authored ROOT-MOTION mantle-down montage (stand at the edge -> grab lip -> swing down to a hang facing the wall).
	// Author TWO Motion Warping (SkewWarp) windows: the "forward" section targeting MantleDownForwardWarpTargetName
	// (over the lip), then the "down" section targeting MantleDownDownWarpTargetName (onto the face). Enable rotation
	// on both windows. Use a short Warp Rotation Time Multiplier on the second window to follow the wall early.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down")
	TObjectPtr<UAnimMontage> MantleDownMontage = nullptr;

	// Optional crouched start. Leave empty to use MantleDownMontage for either stance.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down")
	TObjectPtr<UAnimMontage> MantleDownCrouchMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down")
	float MantleDownMontagePlayRate = 1.0f;

	// Warp-target names on the montage's two Motion Warping windows. "Forward" targets the lip pivot (over the edge),
	// "Down" targets the hang on the face (the climb hand-off pose) - the two-phase path traces the corner.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down")
	FName MantleDownForwardWarpTargetName = FName("MantleDownForward");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mantle Down")
	FName MantleDownDownWarpTargetName = FName("MantleDownDown");
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbCornerSettings
{
	GENERATED_BODY()

	// INNER arming: the inner corner must lie within (capsule radius + this) of the body, along the surface.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerInnerArmDistance = 20.0f;

	// BLOCKED -> TURN: when the stride check blocks a stride toward this side (the next hold lies past an edge, the capsule
	// would hit a side wall), the corner probe on that side reads the ball for a corner up to this far (cm along the surface),
	// past the arms - however far the stride check stopped the climb from it. The climb stops a stride short of a corner, beyond
	// the arm distances, so without it a turnable corner was never offered. A side with nothing to turn onto (a thin wall, a
	// narrow gap) still finds no valid corner and stays blocked. The farther, the more the corner clip's warp stretches its
	// path. 0 = off.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerBlockedMaxReach = 120.0f;

	// OUTER arming: the outer edge must lie within this of the body, along the surface.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerOuterArmDistance = 30.0f;

	// Accepted turn angle (between the two face normals); the clips are authored for ~90 and the warp absorbs the rest of this
	// window. The effective min is the lower of this and (ClimbSurfaceMapMaxTurnPerCell - CornerTurnMapMargin): any crease the
	// map won't march across (the climb can't stride over it) must be a turn the corner can take - no dead band
	// (GetCornerMinTurnDegrees).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float CornerMinTurnDegrees = 60.0f;

	// THE MARGIN under the map's turn limit: the corner accepts turns down to (ClimbSurfaceMapMaxTurnPerCell - this). The map
	// and the ball read a crease in different places - the map's step from a cell just before it to a hit right at it, the ball
	// from its last rest before it to its first past it - and on convex faces the normals turn away from the crease, so the ball
	// reads a few degrees lower. Without a margin a crease just over the map's limit stopped the map and read just under it as a
	// corner: neither climbed nor turned (two overlapping 3 m cylinders).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "45.0"))
	float CornerTurnMapMargin = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float CornerMaxTurnDegrees = 120.0f;

	// A BODY WIDTH along the ball's path (cm): a corner turns at least the min turn within this - a gentler curve is climbed.
	// Wider = rounder corners count as corners.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "10.0"))
	float CornerBodyWindow = 50.0f;

	// THE ROOM A TURN NEEDS TO LAND (cm off the face you're on): the corner clips land the End pose about this far out along
	// the new face (an inner 90 deg turn needs ~75 cm: CornerInnerEndOffset + the capsule radius + a margin). Past a bend the
	// ball follows the new face until its contacts are this far off your face's plane - rolling past the corner if it must -
	// and if the surface turns back by more than half the bend before that (a pivot round the far edge counts in full: the
	// contacts stay on that edge while the ball turns), it's a STEP, not a corner: a block or a ledge sticking out less than
	// this, or a recess shallower than this - nothing a turn could land on, so no turn is offered (it would stop at Mid with
	// nowhere to go). Up to ClimbStepOverMaxDepth the stride climbs over it; deeper is the known dead band - blocked (verdict
	// 14). A ball that stops short of this offers no turn (it can't tell a corner from a step: 13). Measured straight off
	// your face, not along the surface, so a bevel counts by how far it sticks out.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerLandingDepth = 75.0f;

	// How far along the NEW face, away from the corner line, the End pose sits (capsule centre). Tune per type until the
	// clip's own root travel lands close to it (the warp should correct, not create, the motion). Inner must exceed the
	// capsule radius or the End capsule overlaps the old face.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerInnerEndOffset = 50.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerOuterEndOffset = 50.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbCornerTurnSettings
{
	GENERATED_BODY()

	// Clip per corner type x side. "Left/Right" = the side the corner is on, i.e. the stick direction that enters it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn")
	TObjectPtr<UAnimSequence> CornerInnerLeftAnimation = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn")
	TObjectPtr<UAnimSequence> CornerInnerRightAnimation = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn")
	TObjectPtr<UAnimSequence> CornerOuterLeftAnimation = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn")
	TObjectPtr<UAnimSequence> CornerOuterRightAnimation = nullptr;

	// Name of the notify marking the corner rest frame (between the two strikes) on each corner clip. Its time is the
	// hold pose AND the boundary between the two warps (strike 1 ends on the probe's Mid). Missing -> mid-clip + warning.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn")
	FName CornerTurnRestNotifyName = FName("CornerRest");

	// Sideways stick (raw Y) needed to commit a turn; it must also dominate the up/down axis.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnIntentThreshold = 0.5f;

	// Below this sideways push the stick counts as released and the playhead settles.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnInputDeadzone = 0.15f;

	// Playhead rate at full push (1 = the clip's authored speed). Partial push scales it, like the climb playrate.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn", meta = (ClampMin = "0.0"))
	float CornerTurnPlayRate = 1.0f;

	// Playhead rate while settling to a rest after release.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn", meta = (ClampMin = "0.0"))
	float CornerTurnSettlePlayRate = 1.0f;

	// Per strike, the fraction of the strike after which a release settles FORWARD (finishes the strike); before it, the
	// playhead settles back to the strike's start. Put it just after the hand grabs. 0 = always finish once started.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnStrike1CommitFraction = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnStrike2CommitFraction = 0.4f;

	// Pushing the stick the other way scrubs the clip backward (back toward the start / the corner rest). Off = an
	// opposite push just counts as a release (settle), for clips that look wrong reversed.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Corner Turn")
	bool bCornerTurnAllowReverse = true;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbGetUpSettings
{
	GENERATED_BODY()

	// --- Get up (lying on walkable ground -> standing) ---
	// Authored ROOT-MOTION get-up montage (DefaultSlot): face down at its first frame, lying along the root's forward (the head
	// that way), standing at its end. Its Blend In is the crossfade from the climb pose; the climb's IK and weight shift fade over
	// it. Unset = no lying: a climb frame that turns walkable ends the climb (hands off to walking), as before.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	TObjectPtr<UAnimMontage> GetUpMontage = nullptr;

	// Optional DefaultSlot alternative when a swing settles on the back. Keep both
	// grips until a fresh press starts this montage. Unset keeps the prone recovery.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	TObjectPtr<UAnimMontage> FaceUpGetUpMontage = nullptr;

	// Optional low finishes for the respective start poses. Each falls back to its standing montage.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	TObjectPtr<UAnimMontage> GetUpCrouchMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	TObjectPtr<UAnimMontage> FaceUpGetUpCrouchMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	float GetUpMontagePlayRate = 1.0f;

	// The body lies on the ground once the surface it lies against slopes no more than this (degrees from level), for
	// GetUpLieSettleSeconds; it stops lying once the slope passes MantleMaxWalkableSlopeDegrees. The gap keeps a moving skin
	// hovering near the walkable limit from starting a get-up while you climb along it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "89.0"))
	float GetUpLieSlopeDegrees = 25.0f;

	// How long the slope must stay within GetUpLieSlopeDegrees before the body counts as lying.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float GetUpLieSettleSeconds = 0.2f;

	// How fast the get-up straightens a slope out once the clip has stood the body up on it (interp speed; 0 = it stands
	// perpendicular to the ground and walking stands it upright at the end).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up", meta = (ClampMin = "0.0"))
	float GetUpUprightBlendSpeed = 8.0f;

	// The bone the get-up's start pose is placed by: the montage's first frame puts it where the body's is.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	FName GetUpPelvisBoneName = FName("pelvis");

	// With the pelvis, which way the clip's first frame lies along its floor (pelvis -> head): turned onto the way the body's head points.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up")
	FName GetUpHeadBoneName = FName("head");

	// How fast the clip's floor turns to the surface under its root while the body hasn't stood up yet (interp speed; 0 = it keeps
	// the floor it started on and only its height follows the surface). It starts from the ground under the pelvis; the root can be
	// a metre away, where a curved surface faces another way.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Get Up", meta = (ClampMin = "0.0"))
	float GetUpSurfaceTurnSpeed = 10.0f;
};
