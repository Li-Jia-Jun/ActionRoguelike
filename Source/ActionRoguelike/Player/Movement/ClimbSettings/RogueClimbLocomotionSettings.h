#pragma once

#include "CoreMinimal.h"
#include "Player/Movement/RogueHangSwing.h"
#include "RogueClimbLocomotionSettings.generated.h"

class UAnimSequence;
class UBlendSpace;

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbEntrySettings
{
	GENERATED_BODY()

	// APPROACH: the body keeps the jump's speed toward the wall into the climb - but at least this (cm/s): a slow or sideways
	// grab is pushed in at this speed, a grab moving away from the wall too. It lands exactly on the standoff, never overshoots.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "cm/s", ClampMin = "1.0"))
	float ClimbEntryMinApproachSpeed = 150.0f;

	// APPROACH: the most of the jump's speed toward the wall that's kept (cm/s) - a sprint-jump slams in otherwise. 0 = no cap.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "cm/s", ClampMin = "0.0"))
	float ClimbEntryMaxApproachSpeed = 0.0f;

	// ARRIVED: the approach is over once the capsule is within this of its standoff from the wall (cm).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "cm", ClampMin = "0.1"))
	float ClimbEntryArriveTolerance = 1.0f;

	// THE GRAB'S TRIGGER - WHEN, not whether. The hand-row probe finds the wall far out (GetClimbEntryProbeReach), every gate
	// judges it (facing, the stick, the frame's lean, the holds), but the grab waits for the BODY: until then the jump flies on
	// its own arc, so the entry's driven approach only closes the last of the gap. The gap: ComputeClimbEntryGap (the capsule's
	// nearest point to the climb frame's plane; 0 = touching, at any lean).
	// TOUCHING: the grab fires once the gap is within this (cm), however slowly the body moves - a jump straight up against
	// the wall, a drift into it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbEntryContactGap = 10.0f;

	// ARRIVING: ... or once the body will close the gap within this (s) at its speed toward the wall (along the frame's normal) -
	// a fast jump starts the brace a moment before it lands. 0 = touching only.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbEntryLeadTime = 0.15f;

	// ... but never from farther than this (cm): a sprint jump doesn't grab from across the room. It also sizes how far the
	// probe looks (GetClimbEntryProbeReach).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbEntryMaxGap = 40.0f;

	// THE POSE, from the AnimBP: a curve that is 1 on what the climb plays while it braces (the climb idle) and absent from
	// everything else - its value in the final pose is then the climb branch's blend weight, whatever blends it in (a Blend
	// Poses by Bool, a state machine). The limb IK arms once it reaches ClimbEntryIKPoseWeight. The idle's own stance curves
	// (baked at a flat 1) qualify; a dedicated curve on every climb clip is sturdier. None, or not on the pose = ClimbEntryIKDelay.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry")
	FName ClimbEntryPoseCurveName = FName("Stance_HandL");

	// The pose curve's value at which the limb IK arms (0..1): 0.67 is 0.2 s into a linear 0.3 s blend. A gate, not a
	// multiplier - the AnimBP's blend already scales what the IK shows.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ClimbEntryIKPoseWeight = 0.67f;

	// THE POSE, by time - the fallback: the limb IK waits this long after the grab (s) when the pose curve isn't on the pose (or
	// none is named). Set it a little under the AnimBP's blend into the climb.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbEntryIKDelay = 0.2f;

	// INPUT DEAD ZONE: the climb ignores the stick for this long after the grab (s) - the body braces even once the limb IK has
	// armed - so a forward key held through the jump (it reads as "up" on the wall) doesn't climb the instant the body lands;
	// the entry settles first. Keep it >= the IK's wait. 0 = the stick counts as soon as the IK arms.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbEntryInputDeadZone = 0.4f;

	// SAFETY: the limb IK arms after this however far the entry got (s) (a bump that stops the approach short of the
	// standoff, an anim state that never blends in); the input dead zone still runs its course.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "s", ClampMin = "0.05"))
	float ClimbEntryMaxDuration = 1.0f;

	// How directly the player must push into the wall to auto-grab: dot(moveIntentDir, -wallNormal) must reach this.
	// 1 = must push dead-on, 0.5 ~= within 60 deg, 0 = any push toward the wall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ClampMin = "-1.0", ClampMax = "1.0"))
	float ClimbEnterIntoWallDot = 0.5f;

	// If true, only auto-grab while airborne (i.e. you jumped/fell at the wall); prevents grabbing while walking on the ground.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry")
	bool bRequireAirborneToGrab = true;

	// After leaving a climb, block contextual re-entry for this long so a jump-off isn't instantly cancelled by a re-grab.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbReentryCooldownSeconds = 0.3f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbBracedClimbingSettings
{
	GENERATED_BODY()

	// STRIDE CHECK: the most the frame may turn between the body now and the stride's destination (degrees; 0 = off, the
	// default). Off because the map already draws the line: a bend it marches across is climbed, one it stops at is a corner.
	// A per-stride turn limit would also block a smooth cylinder - one ~90 cm strike round a 75 cm radius turns ~69 degrees.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbStrideMaxTurnDegrees = 0.0f;

	// STRIDE CHECK: how far the destination lies (cm along the surface) when the clip can't say - no baked holds or no
	// ClimbDistance curve - and how far the body moves before a clip without strike-end markers is checked again.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbStrideFallbackDistance = 40.0f;

	// The climb blendspace asset (the same one dragged into the AnimBP). The component queries it with the blend input it
	// already drives (GetClimbMoveIntent) to find the dominant climb clip, so it can read that clip's baked limb-contact
	// metadata - NO AnimBP plumbing needed. Required for limb IK while moving: null = no destination clip, so the moving
	// limbs stay dormant (IK weight 0, the clip plays as authored).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing")
	TObjectPtr<UBlendSpace> ClimbBlendSpace = nullptr;

	// Optional idle cling clip (your "climb idle" state's pose), BAKED like the move clips (flat 1.0 stance -> the baker's
	// always-planted fallback gives one landing per limb = the authored cling grips). When set, while IDLE the limbs settle
	// to these authored grips (its flat stance drives W=1) instead of holding wherever they last gripped. Null -> idle HOLDS
	// the last pins (the simpler behavior). Must be baked AND must carry the ClimbPhase curve (the baker stamps both).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing")
	TObjectPtr<UAnimSequence> ClimbIdleClip = nullptr;

	// Name of the monotonic 0->1 phase curve the baker stamps on each climb clip. Read live (blended, via the anim instance)
	// to pick which baked plant (strike) a limb is approaching by CLIP POSITION - robust to where in the cycle climb was
	// entered, unlike a rising-edge counter. Must match the baker's PhaseCurveName.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing")
	FName ClimbPhaseCurveName = FName("ClimbPhase");

	// Monotonic 0->stride float curve authored on every climb clip (cumulative along-wall travel in cm; flat = hold/reach,
	// steep = pull - bake it from the root-motion sibling with URogueClimbDistanceBaker). The body advances by that curve's
	// change each tick, so its slope IS the surge and there is NO reference speed (the input magnitude is already in the
	// anim playrate). A clip missing it moves at plain solver speed (push x ClimbMaxSpeed).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing")
	FName ClimbDistanceCurveName = FName("ClimbDistance");

	// A constant 1 curve on every MOVE clip and on nothing else (URogueClimbDistanceBaker stamps it). Its blended value = how
	// much of the pose is move clips (the centre idle sample and the idle state carry none), so the component can undo that
	// dilution: the clean move phase = ClimbPhase / this, and the body speed blends each clip's own advance (speed blending).
	// Requires the idle clip(s) NOT to carry ClimbPhase. Missing = the legacy blended-distance read.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing")
	FName ClimbMoveWeightCurveName = FName("ClimbMoveWeight");

	// DIRECTION blend: how fast the clips turn to a new direction (deg/s, the shorter way). The input walks the edge of the
	// square, so a turn crossfades neighbouring direction clips, 45 degrees apart, one after another: one neighbour takes
	// 45 / this (120 -> 0.375 s). Also sizes the limbs' clip-switch window. 0 = instant.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "deg/s", ClampMin = "0.0"))
	float ClimbDirectionBlendSpeed = 120.0f;

	// IDLE blend: how fast the pose eases between idle (the blendspace centre) and moving - start, stop, re-press, and the dip
	// through the centre on a stop-and-go (1/s, exponential: ~95% in 3 / this, 6 -> 0.5 s). 0 = instant.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ClampMin = "0.0"))
	float ClimbIdleBlendSpeed = 6.0f;

	// STOP AND GO: a direction change bigger than this (deg) doesn't turn through the side clips - the pose eases to idle
	// first (the idle blend), then out in the new direction - so a reversal reads as a stop, then a go.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbStopAndGoAngle = 135.0f;

	// DIRECTION SETTLE: a change to another of the 8 climb directions (45 degrees each) only counts once it has been held this
	// long; until then the last settled input is fed on (ResolveClimbMoveInput). Releasing two keys rarely happens on the same
	// frame - up-right briefly reads as up alone - and that blip would switch the limbs' destination clip and be replayed by
	// the strike commit. A press from idle and a release are immediate; only a real turn waits (the pose takes 45 /
	// ClimbDirectionBlendSpeed per neighbour anyway). 0 = off.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbDirectionSettleSeconds = 0.08f;

	// --- Strike commit (finish the pull on release) ---
	// The climb clips are two-strike: each strike is a reach, then a pull. Author two markers per strike on every climb clip:
	// a commit marker (the point of no return - e.g. once the reaching limbs have planted) and an end marker (the end of the
	// pull: four limbs planted, torso over them). Releasing the stick after a strike's commit marker keeps the climb going
	// to that strike's end marker, so it stops in an authored four-point hold close to idle; releasing before it stops as
	// before (blend to idle + retreat). A clip without the markers never commits. Either SYNC markers or plain NOTIFIES of
	// these names work; sync markers additionally keep the blendspace's samples phase-aligned on diagonal blends.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing")
	bool bCommitClimbStrikes = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (EditCondition = "bCommitClimbStrikes"))
	FName ClimbStrikeCommitMarkerName = FName("StrikeCommit");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (EditCondition = "bCommitClimbStrikes"))
	FName ClimbStrikeEndMarkerName = FName("StrikeEnd");

	// Safety CAP on the along-wall speed. The climb speed itself comes from the anim (the ClimbDistance curve advanced by the
	// playrate - the body follows the anim), so this only catches a spiking blended curve. Keep it above (peak pull speed x max
	// playrate), or it clips real pulls and the planted limbs skate. Also the solver's max speed (only its direction is used
	// while the curve drives) and the plain speed of any clip missing ClimbDistance.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "cm/s"))
	float ClimbMaxSpeed = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "cm/s^2"))
	float ClimbAcceleration = 512.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "cm/s^2"))
	float ClimbDeceleration = 1024.0f;

	// Max speed of the wall-contact correction (the clamp on the standoff controller). The capsule is pulled toward the
	// wall when farther than the climb's standoff (Capsule.ClimbWallStandoff, GetClimbStandoff) and eased to a
	// stop as it arrives (and nudged back out if it has sunk past it) - NOT a constant press, so it can't bulldoze the body
	// into the wall on a hang.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Braced Climbing", meta = (ForceUnits = "cm/s"))
	float ClimbIntoWallSpeed = 40.0f;
};

/** Hand travel, phase timing and gaze are latched when an exchange is planned. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbHangSettings
{
	GENERATED_BODY()

	// Sideways travel per hand exchange (A/D). Diagonals blend the two distances.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (DisplayName = "Side Reach Distance", ForceUnits = "cm", ClampMin = "1.0"))
	float ReachDistance = 33.f;

	// Forward travel per hand exchange (W), including after a turn. Shorter steps keep the reach closer to the shoulders.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ForwardReachDistance = 30.f;

	// Transfer weight to the support hand before the other hand lets go.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float PrepareTime = 0.10f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float ReachTime = 0.30f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float PullTime = 0.20f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float FollowTime = 0.18f;

	// Time to relax onto two hands before another step can start.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float SettleTime = 0.20f;

	// Peak clearance of the leading palm from the ceiling during a reach.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ReachLift = 7.f;

	// Peak clearance during the trailing hand's shorter arc and in-place matching.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FollowLift = 4.f;

	// Time per hand when aligning staggered wall grips on entry.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float MatchTime = 0.16f;

	// Procedural gaze for suspended idle, hand-over-hand travel and turns in place.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hang Climb")
	FClimbHangLookSettings HeadLook;

	// Squared projection of the unit heading gives a 50/50 blend at 45 degrees in either facing.
	double StepDistance(double ForwardComponent) const
	{
		return FMath::Lerp(FMath::Max(1.f, ReachDistance), FMath::Max(1.f, ForwardReachDistance), FMath::Square(ForwardComponent));
	}
};

/** Distances are to the midpoint of the palms measured along the destination face. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbHangTransferSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "cm", ClampMin = "5"))
	float CeilingGripOffset = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "cm", ClampMin = "5"))
	float WallGripOffset = 20.f;

	// Probe from the braced idle hand row on a wall, or the planted palms on a ceiling.
	// The destination grips must still be reachable from the planned brace.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "cm", ClampMin = "5"))
	float JunctionReach = 60.f;

	// Sharp entry only. The gaze can keep rising during the hand reaches.
	// It reaches its target by the time the feet start to release.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float LookUpTime = 0.4f;

	// Target pitch above horizontal during sharp entry. Returns to Head Look's Upward Pitch as the body lowers.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "40"))
	float LookUpPitch = 38.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float HandTime = 0.29f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "s", ClampMin = "0"))
	float FourContactHold = 0.13f;

	// Sharp junction only. Lower into suspension or bring the feet back to the wall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (DisplayName = "Sharp Body Time", ForceUnits = "s", ClampMin = "0.05"))
	float BodyTime = 0.45f;

	// Release the feet and lower into a hang on a continuous overhang.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "s", ClampMin = "0.05"))
	float SmoothEntryTime = 0.8f;

	// Rebuild an upright brace from the last two overhead grips on a continuous surface.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transfer", meta = (ForceUnits = "s", ClampMin = "0.05"))
	float SmoothExitTime = 0.8f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbCeilingSettings
{
	GENERATED_BODY()

	// An attached, surface-aligned climber may follow a continuous overhang all the way around.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ceiling")
	bool bClimbCeilings = true;

	// Requires Dead Hang in Procedural Animation. Release the feet on ceiling entry. Once suspended, all travel uses short hand-over-hand steps.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ceiling", meta = (EditCondition = "bClimbCeilings"))
	bool bClimbSuspendedIdle = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ceiling", meta = (EditCondition = "bClimbCeilings && bClimbSuspendedIdle"))
	FClimbHangSettings HangClimb;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ceiling", meta = (EditCondition = "bClimbCeilings && bClimbSuspendedIdle"))
	FClimbHangTransferSettings SurfaceTransfer;

	// Within this angle of a flat underside the climber keeps its heading. Leave beyond slope + hysteresis.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ceiling", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "89.0"))
	float ClimbCeilingSlopeDegrees = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ceiling", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "30.0"))
	float ClimbCeilingHysteresisDegrees = 5.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbTurnInPlaceSettings
{
	GENERATED_BODY()

	// On move input, turn in place until the remaining roll can settle during movement.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place")
	bool bClimbTurnInPlace = true;

	// Maximum roll from the current reference up that can start a climb move.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbMoveMaxRollDegrees = 45.0f;

	// The largest hand-then-foot step. Re-measure after each step in case the surface is rolling.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place", meta = (ForceUnits = "degrees", ClampMin = "1.0", ClampMax = "90.0"))
	float ClimbTurnInPlaceMaxStepDegrees = 60.0f;

	// How much of a step the spine takes as a bend while the hands re-grip (published with ClimbChestRotation). The capsule turns
	// whatever is past it with the hands; the rest with the feet, while the spine unbends.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "90.0"))
	float ClimbTurnInPlaceMaxBendDegrees = 25.0f;

	// The fastest the body turns, chest and capsule alike (deg/s): its turn follows the limbs' swings, but no faster than this.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place", meta = (ForceUnits = "deg/s", ClampMin = "1.0"))
	float ClimbTurnInPlaceMaxTurnSpeed = 240.0f;

	// Scales arcs, weight-shift leads and gaps in a turn. Ordinary idle retreats keep their timing.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place", meta = (ClampMin = "0.1"))
	float ClimbTurnInPlacePlayRate = 4.0f;

	// The bone the body turns about (the hips). Missing: the capsule's centre.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Turn In Place")
	FName ClimbTurnInPlacePivotBone = TEXT("pelvis");
};
