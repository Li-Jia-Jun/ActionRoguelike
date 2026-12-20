// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "DefaultMovementSet/CharacterMoverComponent.h"
#include "GameplayTagContainer.h"
#include "ActionSystem/GameplayEvent/FRogueGameplayEventData.h"
#include "RogueLimbSwivelSolver.h"
#include "RogueClimbSurfaceMap.h"
#include "RogueClimbRollingBall.h"
#include "RogueRideAnchor.h"
#include "RogueHangSwing.h"
#include "RogueCharacterMoverComponent.generated.h"

class UAnimMontage;
class UAnimSequence;
class UMotionWarpingComponent;
class UBlendSpace;
class UCurveFloat;
class URogueClimbSurfaceComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
struct FRogueClimbLimbContact;
struct FRogueClimbLimbPlant;

/** Hand-over-hand travel on a ceiling. A stride takes a copy when both grip targets are planned. */
USTRUCT(BlueprintType)
struct FClimbHangSettings
{
	GENERATED_BODY()

	// Sideways travel per hand exchange (A/D). Diagonals blend the two distances.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (DisplayName = "Side Reach Distance", ForceUnits = "cm", ClampMin = "1.0"))
	float ReachDistance = 33.f;

	// Forward travel per hand exchange (W), including after a turn. Shorter steps keep the reach closer to the shoulders.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ForwardReachDistance = 30.f;

	// Resistance to horizontal motion relative to the loaded grips. Leaves vertical damping unchanged.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ClampMin = "0", ClampMax = "1"))
	float BodySwingDamping = 0.30f;

	// Resistance to tilting the shoulder line. Lower values let one shoulder rise into a reach.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ClampMin = "0", ClampMax = "1"))
	float TorsoAngularStiffness = 0.30f;

	// Resistance to bending between the chest and pelvis. Higher values reduce hip lag.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ClampMin = "0", ClampMax = "1"))
	float SpineStiffness = 0.30f;

	// Multiplier on the grip-to-shoulder spring. Higher values make the shoulder follow the loaded hand more tightly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ClampMin = "0.25", ClampMax = "2"))
	float ArmStiffness = 1.f;

	// Multiplier on active shortening of the arms. Zero removes the voluntary pull-up but still respects wrist reach.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ClampMin = "0", ClampMax = "2"))
	float ArmContraction = 1.f;

	// Transfer weight to the support hand before the other hand lets go.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float PrepareTime = 0.10f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float ReachTime = 0.30f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float PullTime = 0.20f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float FollowTime = 0.18f;

	// Time to relax onto two hands before another step can start.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float SettleTime = 0.20f;

	// Peak clearance of the leading palm from the ceiling during a reach.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ReachLift = 7.f;

	// Peak clearance during the trailing hand's shorter arc and in-place matching.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FollowLift = 4.f;

	// Time per hand when aligning staggered wall grips on entry.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb", meta = (ForceUnits = "s", ClampMin = "0.01"))
	float MatchTime = 0.16f;

	// Procedural gaze for suspended idle, hand-over-hand travel and turns in place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hang Climb")
	FClimbHangLookSettings HeadLook;

	// Squared projection of the unit heading gives a 50/50 blend at 45 degrees in either facing.
	double StepDistance(double ForwardComponent) const
	{
		return FMath::Lerp(FMath::Max(1.f, ReachDistance), FMath::Max(1.f, ForwardReachDistance), FMath::Square(ForwardComponent));
	}
};

/**
 * Per-foot climb IK probe result. A sphere sweep follows the animated foot bone toward the dominant climb plane; this
 * is what decides whether a single foot plants or hangs (independent of the coverage grid's leg rows). Drives the
 * per-foot procedural tuck now and the Control Rig two-bone plant IK later.
 */
USTRUCT(BlueprintType)
struct FClimbFootProbeResult
{
	GENERATED_BODY()

	// True when this foot found NO reachable climbable foothold -> it should tuck/hang (per-foot tuck, or IK weight -> 0).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing")
	bool bHanging = false;

	// True when a foothold was found. TargetLocation/Normal are meaningful only then.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing")
	bool bHasTarget = false;

	// World foothold to plant the foot on (sweep contact point) and its surface normal. Valid when bHasTarget.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing")
	FVector TargetLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing")
	FVector TargetNormal = FVector::ZeroVector;
};

/**
 * Transient result of one limb-contact sweep toward a climb face (ProbeContactToward): the predictive plant target sweeps
 * from the baked landing's anchor, the corner turn from each LIVE limb bone, and the arm edge-search reuses it too.
 * Not stored frame-to-frame - it feeds RefreshLimbPins, which owns the persistent world-locked pin (FClimbLimbPin).
 */
struct FClimbHandGrip
{
	// True when a climbable grip was found by the sweep.
	bool bFound = false;

	// World grip point (sweep contact on the wall) + its surface normal. When !bFound, a sensible nearby point: the anchor
	// projected onto the plane - so a consumer never reads world origin.
	FVector Location = FVector::ZeroVector;
	FVector Normal = FVector::ZeroVector;
};

/**
 * Per-limb contact pin for the Control Rig plant/grip IK. Driven by an authored per-clip STANCE curve (0..1, 1 = fully
 * in a holding section): while a limb is in its stance window and a surface is reachable, the mode pins the limb to a
 * WORLD spot on the wall and holds it there while the body climbs (so the hand/foot doesn't slide); during swing the pin
 * releases and the limb follows the clip. The pin is a ONE-WAY ratchet within a stance - acquire once, then hold until the
 * stance ends or the body outreaches it - so it can't flicker. Weight/Location/Normal are what the Control Rig consumes;
 * the trailing fields are latch bookkeeping and persist across ticks (so these structs are NOT reset each refresh).
 */
USTRUCT(BlueprintType)
struct FClimbLimbPin
{
	GENERATED_BODY()

	// Control Rig: IK blend weight 0..1 - the authored stance alpha while pinned, 0 while swinging/unpinned. This is the
	// single on/off AND strength signal: Weight > 0 == this limb is pinned. The stance curve's own edge ramps ease it
	// in/out, so no extra C++ smoothing is needed.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	float Weight = 0.0f;

	// The WORLD pin target + its surface normal. Frozen to the LAST pin when unpinned (never zeroed), so a pin blending
	// out never drags the effector toward world origin. For debug / world-space consumers - the Control Rig uses the
	// component-space pair below.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector Normal = FVector::ZeroVector;

	// Control Rig: the same pin target + normal in the MESH COMPONENT's space (the world pair converted by the skeletal
	// mesh transform each tick). Feed THESE to the IK effectors - CR works in component space, so a world position flings
	// the rig. Recomputed every tick, so while a held pin stays world-fixed its component-space value tracks the moving mesh.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector LocalLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector LocalNormal = FVector::ZeroVector;

	// Control Rig (the Climb Surface Warp node's Reach pin): this limb's reach limit + contact point - the component's one
	// definition, so the warp's reach rule matches the leash and the pins exactly. Refreshed every tick.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FClimbLimbReach Reach;

	// Gravity up in component space for the suspended pose. Only used on the hands.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector LocalGravityUp = FVector::UpVector;

	// Suspended only. Forward is the hanging torso's facing, independent of travel. The offset takes the
	// swinging palm back to the reference used to solve the pelvis, leaving its actual IK target free.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector LocalHangForward = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FVector LocalHangOffset = FVector::ZeroVector;

	// Shared ceiling stride state, read once from the left grip by the suspended pose node.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FRogueHangDrive HangDrive;

	// Feet fade out of plant IK with this alpha. Hands stay pinned and use it for the suspended ceiling pose.
	// Ordinary wall hangs keep the hand alpha at zero and use ClimbBodyShift.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	float HangAlpha = 0.0f;

	// Fade the surface warp off dangling feet and the suspended arms. The hand IK still runs.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	float WarpWeight = 0.0f;

	// --- internal latch (persists across ticks; NOT exposed - Weight > 0 is the public "is pinned") ---
	bool bPinned = false;                             // currently holding a world-locked pin (the one-way ratchet)
	bool bHasLastPin = false;                         // a pin has been established at least once (arm fallback grace-holds it)
	FVector LastPinLocation = FVector::ZeroVector;
	FVector LastPinNormal = FVector::ZeroVector;
	float LeashPlantDistance = -1.0f;                 // root -> IK target when this hold was first held (the reach leash's own limit for it, see LeashLimbTargetsWithinReach); < 0 = not measured yet - every lock resets it
	bool bLeashDragged = false;                       // the reach leash had to drag this hold back to its limit and no idle retreat has taken stock of it yet: set by each drag; cleared when the hold is new (the leash's first measure), while moving, and when a retreat plan is built - at idle the limb joins the re-grip queue (RefreshClimbLimbSequencer)

	// --- IK-target FOLLOW (persists across ticks; LimbIKFollowSpeed): the target handed to the rig chases the raw target, so
	// an acquire / relocation eases in instead of popping. Followed in the body's frame while approaching, in world while held. ---
	FVector FollowWorld = FVector::ZeroVector; // last followed Control-Rig target (world, incl. the surface offset)
	bool bFollowValid = false;                 // shown last tick (weight > 0); false = the next shown tick starts AT its target

	// --- predictive-IK latch (persists across ticks; used only by the predictive path) ---
	int32 PredictSelectedPlant = 0;    // the baked plant index currently approached/locked (phase-picked; for debug/clarity)
	bool bApproaching = false;         // unpinned and aiming at a plant the resolver re-resolves every tick (the reach leash leaves it alone)
	FVector DisplayedWorld = FVector::ZeroVector; // the world IK target actually handed to the rig last tick (after the reach cap) - a re-grip swing starts here
	bool bClipSwitchRegripped = false; // already re-gripped on a clip switch this plant - cleared when the clip next swings it (stops a flickering switch hopping it)
	bool bRegripSwing = false;         // on a re-grip swing (an idle-retreat step, a clip-switch re-grip, the leash's last resort), travelling to its new grip (cleared on arrival)

	// --- re-grip swing (the lift-travel-place arc; see EvaluateRegripSwing) ---
	FVector RegripSwingFrom = FVector::ZeroVector;        // the world IK target at release - where the arc starts
	FVector RegripSwingFromNormal = FVector::ZeroVector;  // surface normal at the start grip - the lift-off direction
	double RegripSwingStartMs = 0.0;                      // sim time of the release
	float RegripSwingDuration = 0.0f;                     // sized on the swing's first tick, once the target is known (0 = not yet)
	float RegripSwingLift = 0.0f;                         // peak lift off the wall (cm), sized with the duration
	FVector RegripSwingPeelDir = FVector::ZeroVector;     // in-plane "away from the body" at the swing - the peel leans the normal toward it
};

/** Limb ids for the idle-retreat sequencer - the order of RefreshLimbPins' pin array (LF, RF, LH, RH). */
namespace RogueClimbLimb
{
	enum Type : int32 { LeftFoot = 0, RightFoot, LeftHand, RightHand, Count };
}

/** The spots of a corner turn that ride a moving skin (RogueCharacterMoverComponent_TraversalRide.cpp): where it started, the crease, the new face. */
namespace RogueCornerRide
{
	enum Type : int32 { Start = 0, Crease, NewFace, Count };
}

/**
 * One step of the idle-retreat sequence (BuildIdleRetreatPlan): a single limb, or a CONTRALATERAL pair (a hand + the
 * opposite foot) whose follower releases IdleRetreatPairStagger after the lead. Steps run strictly one after another.
 */
struct FClimbRetreatStep
{
	int32 Lead = INDEX_NONE;     // RogueClimbLimb id, released when the step starts
	int32 Follow = INDEX_NONE;   // the pair's second limb (INDEX_NONE for a single)
	float Displacement = 0.0f;   // ranking key: the limb's distance to its idle grip, or the pair's SUM
};

/** Which kind of corner a side probe found. Inner = concave (the new wall faces back at you), outer = convex (the face wraps away). */
UENUM(BlueprintType)
enum class ERogueClimbCornerType : uint8
{
	None,
	Inner,
	Outer
};

/**
 * Per-side corner-turn probe result (refreshed each pre-sim tick while climbing), read from that side's rolling ball. The
 * CORNER FRAME: the corner line is the exact intersection of the two faces the ball rests on either side of the bend, and
 * Mid = where the ball rounds it (facing the bisector; the clip's first strike) - a capsule-centre transform. The second
 * strike's End, on the new face, is found as the turn reaches the corner (URogueCharacterMoverComponent::FindCornerTurnEnd).
 */
USTRUCT(BlueprintType)
struct FClimbCornerProbeResult
{
	GENERATED_BODY()

	// True when a corner of a supported angle was found on this side (not a step) AND the Mid pose fits. The new face's End -
	// its room, its fit and its hand purchase - is found as the turn reaches the corner (FindCornerTurnEnd): a new face that
	// can't take the turn holds it at the corner rest, and pulling back returns to the old face.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	bool bAvailable = false;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	ERogueClimbCornerType Type = ERogueClimbCornerType::None;

	// Angle between the current wall normal and the new face normal (90 = a square corner).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	float TurnDegrees = 0.0f;

	// A point on the corner line at the character's height, and the line direction (oriented upward).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FVector CornerPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FVector CornerDirection = FVector::ZeroVector;

	// The new face's plane (where the rolling ball first rests on it past the bend).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FVector NewWallNormal = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FVector NewWallLocation = FVector::ZeroVector;

	// The current face AT THE CORNER: where the rolling ball last rests on it before the bend. The turn and the corner line are
	// measured from it, and the turn's predicted pins rebuild the start face's holds on it.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FVector OldWallNormalAtCorner = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FVector OldWallLocationAtCorner = FVector::ZeroVector;

	// Strike 1: at the corner, facing into the bisector of the two faces.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner")
	FTransform MidTransform = FTransform::Identity;

	// Why the probe accepted or rejected this corner (debug: logged per side when it changes). 0 = not probed (the stick isn't
	// heading this way), 1 = available, 2 = the new face can't be climbed, 3 = a step to climb over (not a corner; up to
	// ClimbStepOverMaxDepth deep), 4 = the ball stopped before any corner, 5 = beyond the arm, 6 = turn out of range, 7 = Mid
	// doesn't fit, 10 = no corner within reach, 12 = no ball, 13 = the ball couldn't see far enough past the bend to tell a
	// corner from a step, 14 = a step too deep to climb over and too shallow to turn round (the dead band between
	// ClimbStepOverMaxDepth and CornerLandingDepth: blocked). (At the corner,
	// FindCornerTurnEnd's: 8 = End doesn't fit, 9 = no hand purchase on the new face, 11 = the new face ends before the End
	// pose.)
	uint8 VerdictCode = 0;
	FString Verdict;
};

/**
 * What one side's rolling ball says about a corner (URogueCharacterMoverComponent::ReadCornerFromBall): the bend's samples, or
 * why there's no corner. Indices are into that side's ball row (ClimbBallRows).
 */
struct FClimbBallCornerReading
{
	bool bCorner = false;
	ERogueClimbCornerType Type = ERogueClimbCornerType::None;
	int32 BendStart = INDEX_NONE; // b0: the ball's last sample on face 1, before the bend
	int32 BendEnd = INDEX_NONE;   // b1: where the bend's turn completes
	// The samples the two faces are read from (contact + surface normal): b0 and the first sample past the bend, unless that
	// one's contact sits on the edge and its sweep reported the OTHER face's normal (an edge touches both faces; the sweep
	// names one). Then the nearest sample that rests on the face it reports - its normal within half the bend of the ball's
	// own - back toward the body for face 1, on past the bend for face 2.
	int32 Face1 = INDEX_NONE;
	int32 Face2 = INDEX_NONE;
	// No sample within a body window rests on its face: that face's normal is the ball's own (flat - it loses the wall's lean,
	// but it's never the wrong face).
	bool bFace1FromBall = false;
	bool bFace2FromBall = false;
	int32 Mid = INDEX_NONE;       // the bend sample where half its turn is reached
	double BendTurn = 0.0;        // the ball's turn across the bend (degrees; + inner, - outer)
	double StartDistance = 0.0;   // along the surface (the ball's contacts), body -> face 1's sample (cm)
	double LookedPast = 0.0;      // how far off face 1's plane the step check followed the surface past the bend (cm) - a step's depth
	double MostBack = 0.0;        // the most the surface turned back within that (degrees)
	double TurnFromBody = 0.0;    // the new face's turn from the climb frame's face, the bend's way (degrees)
	double NeedLength = 0.0;      // > 0: the ball must roll on to this length (cm of its path) before this side can be read
	uint8 VerdictCode = 0;        // no corner: why (FClimbCornerProbeResult::VerdictCode)
	FString Verdict;
};

/** Outcome of the mantle's lip march up the wall (URogueCharacterMoverComponent::FindMantleLip). */
enum class ERogueMantleLip : uint8
{
	Found,        // the face ends inside the march: the lip (a sharp edge or where a rounded top turns walkable)
	FaceGoesOn,   // still the face at the top of the band: the lip is higher
	PastLip       // no face anywhere in the march: the lip is below it (or there's no wall)
};

/** Outcome of one corner-turn tick (URogueCharacterMoverComponent::AdvanceCornerTurn). */
enum class ERogueCornerTurnStep : uint8
{
	InProgress,
	FinishedOnNewFace,   // playhead reached the clip end -> climb the new face
	FinishedOnOldFace    // settled/reversed back to the clip start -> climb the original face
};

/**
 * Live state of an in-progress corner turn (set by BeginCornerTurn, advanced by AdvanceCornerTurn). The playhead is the
 * single driver of BOTH the capsule (the clip's root path, warped) and the pose (the AnimBP evaluates the clip at it).
 * Two strikes: [Rest0 -> Rest1] warps onto the probe's Mid, [Rest1 -> Rest2] onto its End.
 */
struct FRogueCornerTurnState
{
	TObjectPtr<UAnimSequence> Animation = nullptr;
	ERogueClimbCornerType Type = ERogueClimbCornerType::None;
	float Side = 1.0f;                           // +1 right / -1 left (stick Y sign that drives forward)

	double Playhead = 0.0;
	double RestTimes[3] = { 0.0, 0.0, 0.0 };     // clip start / the 4-limb corner rest / clip end
	double CommitTimes[2] = { 0.0, 0.0 };        // per strike: released before -> settle back, after -> settle forward
	bool bHolding = false;                       // stopped at the corner rest (Rest1) with no input - drives the breathing additive

	// Per strike: capsule pose at the strike start, the warp target, and where the UNWARPED clip would end (cached at commit).
	FTransform StrikeStart[2];
	FTransform StrikeTarget[2];
	FTransform StrikeClipEnd[2];
	float StrikeClipAngle[2] = { 0.0f, 0.0f };   // the clip's own rotation over the strike (radians) - rotation-warp progress
	FTransform MeshRelative;                     // mesh-in-capsule transform (root motion lives in mesh space)

	// Both faces' planes, to seed the climb plane on whichever face we finish on. The new one is where the probe's ball first
	// rested on it - where strike 2's End is searched from (FindCornerTurnEnd).
	FVector OldWallNormal = FVector::ZeroVector;
	FVector OldWallLocation = FVector::ZeroVector;
	FVector NewWallNormal = FVector::ZeroVector;
	FVector NewWallLocation = FVector::ZeroVector;

	// The corner as the probe read it - what strike 2's End is found from as the turn reaches the corner (FindCornerTurnEnd):
	// the corner line (at the body's height, up), the old face's normal there and the turn.
	FVector CornerPoint = FVector::ZeroVector;
	FVector CornerDirection = FVector::UpVector;
	FVector OldFaceNormalAtCorner = FVector::ZeroVector;
	float TurnDegrees = 0.0f;
	// The turn's own up: the corner line, pointing up (CornerDirection as the turn began) - the up its poses are built in, Mid's
	// and End's, so a leaning edge leans the body with it. Carried with the crease as the corner line is. Strike 2's End is built in
	// it (FindCornerTurnEnd), and in the turn it's the climber's frame on a face (GetClimbWallUp): a mover that rolls the climber
	// at the corner rest rolls the turn's second half with it.
	FVector TurnUp = FVector::UpVector;
	// Strike 2's target (StrikeTarget[1]) is found and valid. Until then the turn can't go past the corner rest.
	bool bEndReady = false;
	uint8 EndVerdictCode = 0; // the last End verdict logged (FClimbCornerProbeResult::VerdictCode's)

	// --- PREDICTED PINS (URogueCharacterMoverComponent::SetupCornerTurnContactFrame) ---
	// A corner as the pins read it: the corner line (Point at the middle pose's height, Dir up) and per face (0 = the start
	// face, 1 = the new face) its normal and the in-face direction AWAY from the line.
	struct FCornerFrame
	{
		FVector Point = FVector::ZeroVector;
		FVector Dir = FVector::UpVector;
		FVector Normal[2] = { FVector::ZeroVector, FVector::ZeroVector };
		FVector Away[2] = { FVector::ZeroVector, FVector::ZeroVector };
	};
	// One limb's predicted hold for one plant - resolved once (both corners are fixed for the turn).
	struct FPredictedHold
	{
		int32 Plant = INDEX_NONE;                 // index into the limb's baked Plants; INDEX_NONE = none resolved yet
		bool bFound = false;                      // the trace found its face there
		int32 Face = 0;                           // 0 = the start face, 1 = the new face
		FVector Location = FVector::ZeroVector;   // the surface hit (or PlaneSpot without one)
		FVector Normal = FVector::ZeroVector;
		FVector PlaneSpot = FVector::ZeroVector;  // on the live face's plane at the crease, before the trace
	};
	// Valid = the clip has baked holds and both corners resolved: the pins are predicted. Invalid = the reactive pins.
	bool bContactFrameValid = false;
	FCornerFrame ClipFrame;   // the clip's own corner: the walls its start and end poses face, played from the live start
	FCornerFrame LiveFrame;   // the real one: the probe's crease
	FPredictedHold Predicted[RogueClimbLimb::Count];
};

/**
 * URogueCharacterMoverComponent: project-specific Mover component for the player.
 *
 * Hosts the climbing system's surface detection (and, later, climb-mode registration). This is the Mover
 * analog of the tutorial's UCustomCharacterMovementComponent. Under CMC the tutorial sweeps for walls in
 * TickComponent; here we run the same sweep on OnPreSimulationTick, which fires (on the game thread) right
 * before each Mover simulation tick, so a climb transition/mode can read fresh wall data.
 */
UCLASS(BlueprintType, Blueprintable, meta = (BlueprintSpawnableComponent))
class ACTIONROGUELIKE_API URogueCharacterMoverComponent : public UCharacterMoverComponent
{
	GENERATED_BODY()

public:
	URogueCharacterMoverComponent();

	// Registers our custom modes/transitions before the base builds its state machine (see the .cpp for why this is
	// done here rather than in the constructor).
	virtual void InitializeComponent() override;

	virtual void BeginPlay() override;
	
	// THE CLIMB GATE (refreshed each pre-sim tick by RefreshClimbSurface; the surface map decides - the hands first):
	//  - off the wall: a grab is available here - the hand row has >= ClimbHandRowMinCells holds, the frame the full map gives
	//    leans climbably (IsClimbableLean), and the capsule fits at its climb pose (ClimbFitSkin) - while airborne (if
	//    required), pushing into the wall, off the re-entry cooldown;
	//  - while climbing: enough hand holds and a sustainable lean. With ceiling climbing enabled, even a horizontal
	//    underside holds. Walkable ground still needs the get-up clip.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool CanClimbNow() const { return bCanClimb; }

	// Enough hand purchase for a stride, and neither lying on the ground nor waiting for a turn in place.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool CanMoveWhileClimbing() const { return bCanMoveOnWall; }

	// The STRIDE CHECK (RefreshClimbStrideCheck): the stride the stick asks for fails at its destination - no hold where the
	// swinging hand's next contact period starts (its next baked plant), the capsule doesn't fit where the body will be then,
	// or the frame there overhangs too far (or turns past ClimbStrideMaxTurnDegrees). Latched per hand swing - checked as a
	// hand's contact period ends (its stance curve, the IK weight, drops below PredictiveLockStanceValue), when the direction
	// changes, and from idle: the climb mode holds still, as at a release - it never falls - while the stick still reaches the
	// corner turn and the mantle. (The StrikeCommit / StrikeEnd markers only auto-complete a released strike.)
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbMoveBlocked() const { return bClimbMoveBlocked && IsClimbing(); }

	// --- CLIMB ENTRY (the grab from the air; Mover|Climbing|Entry) ---
	// The grab starts an ENTRY phase (the climb transition calls BeginClimbEntry): the body APPROACHES the wall with the
	// jump's own speed toward it (at least ClimbEntryMinApproachSpeed, at most ClimbEntryMaxApproachSpeed), landing on the
	// standoff, and BRACES - no climb move, so the climb plays its brace (idle) pose. The limb IK arms once the body has
	// arrived and the pose is ready (ClimbEntryPoseCurveName's blended value, else ClimbEntryIKDelay); the entry ends - and the climb
	// takes the stick - once the IK has armed AND ClimbEntryInputDeadZone has passed since the grab (a key held through the
	// jump doesn't climb on the instant). Hand-offs into the climb (a corner turn, the mantle down) start at the wall and skip it.
	void BeginClimbEntry(double SimTimeMs);

	// The entry phase is on (BeginClimbEntry until the IK has armed and the input dead zone passed): the climb braces - no
	// along-wall move, the stick is ignored.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbEntryActive() const { return bClimbEntryActive && IsClimbing(); }

	// The entry's approach is on (the body hasn't reached the wall's standoff yet): the climb mode moves it in at the
	// approach speeds instead of the standoff controller.
	bool IsClimbEntryApproaching() const { return IsClimbEntryActive() && !bClimbEntryArrived; }
	void GetClimbEntryApproachSpeeds(float& OutMinSpeed, float& OutMaxSpeed) const
	{
		OutMinSpeed = ClimbEntryMinApproachSpeed;
		OutMaxSpeed = ClimbEntryMaxApproachSpeed;
	}

	// THE GRAB'S GAP: how far the capsule is from touching the wall it would climb (cm) - from its nearest point to the climb
	// frame's plane (the surface the climb pose rests on, fitted to both seed rows): the nearer end of its axis, less its radius.
	// 0 = touching, whichever way the wall leans - an upright body meets a slab with its bottom, an overhang with its top. Max
	// without a frame. OutNearPoint = that axis end.
	double ComputeClimbEntryGap(FVector* OutNearPoint = nullptr) const;

	// How far ahead the grab's hand-row probe looks (cm): far enough to see the wall at the hand row's height (HandHeight above
	// the capsule centre) while the body's nearest point is the trigger's farthest gap off a slab leaning back as far as
	// MaxWallTiltFromVerticalDegrees - (gap + radius) / cos + (the hand row's height over the bottom of the axis) x tan.
	double GetClimbEntryProbeReach(double HandHeight) const;

	// True when the WHOLE lower body should hang (drives the dead-hang upper body): BOTH feet lack a reachable foothold
	// (per the per-foot probes). A single foot over a void does NOT trigger this - it stays braced and is resolved
	// per-foot (see the foot probes). The AnimBP time-smooths this into the hang blend alpha. Meaningful while climbing,
	// and FROZEN through a corner turn (value from when the turn began), so one bool drives the hang in both states.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsLowerBodyHanging() const { return bLowerBodyHanging; }

	// Per-foot foothold probe results are exposed as the BlueprintReadOnly members LeftFootProbe / RightFootProbe (read
	// `.bHanging` to drive each foot's tuck, and later `.TargetLocation`/`.TargetNormal` for the Control Rig plant IK).
	// These convenience accessors return each foot's hang bool directly for use as a tuck alpha.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsLeftFootHanging() const { return LeftFootProbe.bHanging; }

	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsRightFootHanging() const { return RightFootProbe.bHanging; }

	// By RogueClimbLimb id: that foot's probe found no foothold (false for the hands).
	bool IsFootHanging(int32 Limb) const;

	// True while the climb movement mode is the active movement mode (the sustained climb ONLY - see IsInClimbState).
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbing() const;

	// True in ANY climb-family mode: climb, mantle up, mantle down, corner turn. Each of those modes carries one child of
	// the Mover.Climb gameplay tag (Mover.Climb.Sustained/MantleUp/MantleDown/CornerTurn) - the same mechanism as Mover's own
	// IsOnGround()/IsAirborne() - and this matches the parent, so a future climb mode joins by adding its own child tag in
	// its constructor, and callers (AnimBP, gameplay) never need updating. The per-mode Is* queries match their child exact.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsInClimbState() const;
	
	// The RAW climb move intent in wall-relative axes: X = up(+)/down(-) the wall, Y = right(+)/left(-). Derived from
	// GetMovementIntent() projected onto the wall basis, then circle->square remapped so full diagonals reach the blendspace
	// corners. The limb pins' destination clip reads this (the clip you're heading into decides the plants). Feed the
	// blendspace with GetClimbBlendInput instead.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	FVector2D GetClimbMoveIntent() const;

	// The climb blendspace's INPUT (same axes as GetClimbMoveIntent): the intent eased in polar terms (RefreshClimbBlendInput).
	// The direction ROTATES toward the stick the shorter way (ClimbDirectionBlendSpeed), so the input walks the edge of the square
	// - only two neighbouring direction clips ever blend; the push eases separately (ClimbIdleBlendSpeed), toward the centre
	// idle on release; a change past ClimbStopAndGoAngle goes through the centre (a stop, then a go). Feed this to the
	// blendspace AXES with the blendspace's own smoothing OFF (Sample Smoothing "Weight Speed" 0, no axis interpolation):
	// then its weights are a pure function of this input, and the component reads the same weights for the body speed.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	FVector2D GetClimbBlendInput() const { return ClimbBlendInput; }

	// Round (pre-square) climb push amount (0..1), direction-independent: 1 at any full push. Feed this to the blendspace
	// PLAYRATE (x your motion-speed scale); the body follows the anim via ClimbDistance, so the playrate IS the climb speed.
	// Do NOT use |GetClimbMoveIntent()| for playrate - its square mapping reaches sqrt(2) on diagonals and would make
	// diagonal climbing play (and therefore move) too fast.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	float GetClimbMoveSpeedFraction() const;

	// The climb move input to feed the simulation this frame - called by the player's ProduceInput with the raw stick while
	// climbing or corner turning. Everything downstream reads it (the body's direction, the blendspace input, the limbs'
	// destination clip, the strike commit), so it filters once for all of them. Normally the raw input, passed through.
	// DIRECTION SETTLE: a change to another of the 8 climb directions only counts once held ClimbDirectionSettleSeconds (until
	// then the last settled input is returned), so the blip of releasing two keys on different frames never lands.
	// STRIKE COMMIT: if the stick is released while the strike in progress is past its StrikeCommit marker, it keeps returning
	// the last settled input until the clip crosses that strike's StrikeEnd marker - so the climb finishes pulling over
	// instead of stopping mid-strike - then lets go.
	FVector ResolveClimbMoveInput(const FVector& RawInput);

	// True while a released stick is being held to finish a committed strike (see ResolveClimbMoveInput).
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbStrikeCommitting() const { return bClimbStrikeCommitting && IsClimbing(); }

	// The along-wall SPEED (cm/s) for this tick, derived from the authored ClimbDistance curve's per-tick advance (its slope
	// IS the surge; no reference speed). Returns false when the push is idle or no ClimbDistance curve is on the pose - then
	// the climb mode keeps the solver's own velocity (decelerates to a stop with no input). Refreshed each pre-sim tick by
	// RefreshClimbDistanceSpeed().
	bool GetClimbAlongWallSpeed(float& OutSpeed) const { OutSpeed = ClimbAlongWallSpeedThisTick; return bClimbDistanceSpeedValid; }

	// THE CLIMB FRAME in world space (RefreshClimbFrame: the surface map's surface under the body + the body strip's normal).
	// Meaningful when CanClimbNow() is true.
	FVector GetClimbDominantSurfaceNormal() const { return ClimbDominantSurfaceNormalCache; }

	// True = the capsule tilts to lie against the climb surface (up follows the wall's up-slope) instead of staying world-vertical.
	bool ShouldAlignToClimbSurface() const { return bAlignToClimbSurface; }

	// THE CLIMBER'S OWN UP, on a face with this normal: "up the wall" for the climb (the body's orientation, the surface map's rows,
	// the move basis, the stick's X, the weight shift's axes). Gravity's up flattened onto the face, until a moving skin rolls the
	// climber (RefreshClimbUp: carried with the skin, settled back toward gravity's while the stick moves the body). In a corner
	// turn, the turn's own up (FRogueCornerTurnState::TurnUp, carried with the crease). Gravity's own rules - a lean, a ceiling, the
	// dead hang's drop, the mantle's lip, the corner probes - stay on GetUpDirection().
	// See Docs/climb/climb-moving-giant.md.
	FVector GetClimbWallUp(const FVector& Normal) const;

	// The climber's roll from gravity's up on the climb frame (degrees, + = the head toward the climber's right: clockwise seen from behind). 0
	// out of the sustained climb.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Moving Surface")
	float GetClimbUpRollDegrees() const { return bClimbUpValid ? ClimbUpGravityRollDegrees : 0.0f; }

	// The climber is upright enough for a traversal (the corner turn, the mantle up): rolled no more than
	// ClimbUpTraversalMaxRollDegrees from gravity's up. The mantle heads for gravity-upright poses, the corner turn for its corner
	// line's; their first strike eases the rest.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Moving Surface")
	bool IsClimbUpUpright() const { return !bClimbOnCeiling && !bClimbWaitingForTurn && FMath::Abs(GetClimbUpRollDegrees()) <= ClimbUpTraversalMaxRollDegrees; }

	// The climber rides a fast-spinning rigid mover as its world: the settle and the turn in place work toward the mover's own up,
	// not gravity's (RefreshClimbUp).
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Moving Surface")
	bool IsClimbUpOnMoverFrame() const { return bClimbUpValid && bClimbUpOnMoverFrame; }

	// Gravity has no reliable uphill direction here. Keep the climber's own heading even with the stick held.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbingCeiling() const { return bClimbOnCeiling; }

	// During a hanging stride only the pull moves the capsule along the surface.
	bool IsHangControllingMove() const { return bHangControlsMove; }
	FVector GetHangMoveDelta() const { return HangMoveDelta; }

	// Includes the tick before the limb sequencer lifts a hand.
	bool IsClimbWaitingForTurn() const { return bClimbWaitingForTurn; }

	// Turning in place on the wall, back toward upright, one re-grip at a time (RefreshClimbTurnInPlace - the "lizard turn").
	UFUNCTION(BlueprintPure, Category="Mover|Climbing|Moving Surface")
	bool IsClimbTurningInPlace() const { return ClimbTurnInPlace.bActive; }
	FVector GetClimbDominantSurfaceLocation() const { return ClimbDominantSurfaceLocationCache; }

	// THE CLIMB'S DISTANCE FROM THE WALL: how far the capsule centre is held off the climb frame's plane (ClimbWallStandoff;
	// 0 = the walking capsule radius). Every place the climb puts the body against a wall uses it - the climb mode's contact,
	// the grab, the entry, the stride check, the corner turn's poses, the mantle down's hang.
	float GetClimbStandoff() const;

	// THE BODY'S DISTANCE FROM THE CLIMB FRAME's plane: the standoff plus this tick's step clearance (ClimbStepClearance) - what
	// the climb mode holds the capsule centre at, what the entry arrives at. Over a flat wall they're equal. The clips still have
	// the wall at the standoff: the map's flat plane moves out with the clearance (RefreshClimbFrame), so the pose's hands and
	// feet still land on the surface, the arms reaching that much farther.
	float GetClimbBodyStandoff() const { return GetClimbStandoff() + ClimbStepClearance; }
	float GetClimbStepClearance() const { return ClimbStepClearance; }

	/**
	 * The climb's MOVE BASIS along the surface: the surface's up and right where the body is heading - ClimbMoveLookahead cm
	 * along the surface from the body, in the stick's direction (StickUpRight: X = up the wall, Y = right) - the climb frame's
	 * up / right turned by the minimal rotation onto the normal there, blended back to the frame's by how much surface is
	 * there. So a move round a curve follows the curve, not the body's average plane. Caches the basis for
	 * GetLastClimbMoveBasis. False (outputs untouched) without a frame: use the plane's basis.
	 */
	bool GetClimbMoveBasis(const FVector2D& StickUpRight, FVector& OutWallUp, FVector& OutWallRight) const;

	// The basis the climb mode last moved along (GetClimbMoveBasis), so the move intent reads back in the same wall axes it was
	// built in. False = none (the plane's basis was used).
	bool GetLastClimbMoveBasis(FVector& OutWallUp, FVector& OutWallRight) const;

	// --- Contextual-entry queries (used by URogueClimbTransition) ---

	// Minimum dot(moveIntentDir, -wallNormal) required to auto-grab. 1 = dead-on, 0 = any push toward the wall.
	float GetClimbEnterIntoWallDot() const { return ClimbEnterIntoWallDot; }

	// If true, contextual grab is only allowed while airborne.
	bool RequiresAirborneToGrab() const { return bRequireAirborneToGrab; }

	// True while contextual re-entry is blocked (just after leaving a climb) at the given sim time.
	bool IsClimbReentryOnCooldown(double SimTimeMs) const { return SimTimeMs < ClimbReentryUnblockSimTimeMs; }

	// Starts the contextual re-entry cooldown from the given sim time (called when leaving climb).
	void BeginClimbReentryCooldown(double SimTimeMs) { ClimbReentryUnblockSimTimeMs = SimTimeMs + ClimbReentryCooldownSeconds * 1000.0; }

	// --- Mantle (climb top-out) ---

	// True while the mantle movement mode is the active movement mode.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Mantle")
	bool IsMantling() const;

	// True when the mantle probe found a valid ledge + landing this tick (refreshed while climbing).
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Mantle")
	bool IsMantleLedgeAvailable() const { return bMantleLedgeAvailable; }

	// World transform the mantle warps to: capsule center on top of the ledge + facing away from the wall.
	// Meaningful when IsMantleLedgeAvailable() is true.
	FTransform GetMantleLandingTransform() const { return MantleLandingTransformCache; }

	// Minimum wall-up stick intent (X) required to start the mantle.
	float GetMantleUpIntentThreshold() const { return MantleUpIntentThreshold; }

	// Interp speed the mantle uses to ease its capsule from the climb's wall-tilted orientation back to world-vertical.
	float GetMantleUprightBlendSpeed() const { return MantleUprightBlendSpeed; }

	// True once the mantle should ease to vertical: immediately when no gate event tag is set, otherwise only after the
	// montage has fired MantleUprightBlendEventTag (an anim "Send Gameplay Event" notify routed through the action system).
	bool ShouldMantleBlendUpright() const { return !MantleUprightBlendEventTag.IsValid() || bMantleUprightBlendRequested; }

	UAnimMontage* GetMantleMontage() const { return MantleMontage; }

	UMotionWarpingComponent* GetMotionWarping() const { return MotionWarpingComp; }

	// Plays the mantle montage on the mesh, queues the anim-root-motion layered move, and sets the two warp targets
	// (edge then landing) from the cached probe result. Called by URogueMantleTransition::Trigger on entry. Returns
	// false (mantle skipped) if the montage/warp component is missing.
	bool BeginMantle();

	// --- Get up (lying on walkable ground -> standing; RogueCharacterMoverComponent_GetUp.cpp) ---
	// THE GET-UP RULE, one for every state no fixed clip owns - the climb (idle or moving) and a corner turn held at its rest;
	// never a strike, a mantle or the get-up itself. The body LIES on the ground when the surface it lies against - the climb
	// frame, or at the corner rest the crease Mid faces - slopes no more than GetUpLieSlopeDegrees for GetUpLieSettleSeconds;
	// it stops lying once that slope passes MantleMaxWalkableSlopeDegrees. Lying, the climb holds the ground (no climbing
	// moves), and the next input - any stick push, a held one included, or jump - gets up: GetUpMontage, a fixed clip with
	// root motion, facing where the head pointed. URogueGetUpTransition asks ShouldBeginGetUp, ahead of every other climb
	// transition (so at the corner rest a push gets up instead of driving the turn on), and BeginGetUp starts it.

	// True while the get-up movement mode is the active movement mode.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|GetUp")
	bool IsGettingUp() const;

	// True while the body lies on walkable ground where the rule applies: it holds there, and the next input gets up.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|GetUp")
	bool IsLyingOnGround() const { return bLyingOnGround; }

	// The rule's verdict for this tick's input (URogueGetUpTransition).
	bool ShouldBeginGetUp(const FMoverInputCmdContext& InputCmd) const;

	// Starts the get-up (URogueGetUpTransition::Trigger): its start pose on the ground, the climb pose's offset, the montage and
	// its root motion (as BeginMantle). Returns false (no get-up) if the montage or the mesh is missing.
	bool BeginGetUp();

	// The get-up mode's first tick: the capsule pose BeginGetUp put the get-up at (once; false after).
	bool ConsumeGetUpStart(FTransform& OutStart);

	// The get-up mode, after each tick's root motion: once the clip has stood the body up on its floor (the capsule's up within
	// 30 deg of the floor's normal), the floor's slope eases out at GetUpUprightBlendSpeed - the capsule turned about the mesh's
	// root, so the feet stay put - until the body stands on world-vertical. While the body still lies, nothing.
	void StraightenGetUp(float DeltaSeconds);

	// The get-up mode, after each tick's root motion and before StraightenGetUp: the clip's flat floor follows the real surface under
	// the mesh's root. The capsule moves along the floor's normal until the root is on the surface (the root's straight line becomes
	// the surface's curve), and while the body hasn't stood up yet the floor's normal eases toward the surface's there at
	// GetUpSurfaceTurnSpeed, the capsule turned about the root. Only a walkable surface within 50 cm of the root.
	void FollowGetUpSurface(float DeltaSeconds);

	// The get-up mode as it ends (Deactivate): the follow's summary in the log (game.climbing.DebugDraw), the floor let go.
	void EndGetUp();

	// The body has stood up on the clip's floor: the capsule's up within 30 deg of the floor's normal (StraightenGetUp owns the tilt from
	// then, FollowGetUpSurface before).
	bool IsGetUpStanding() const;

	UAnimMontage* GetGetUpMontage() const { return GetUpMontage; }

	// --- Mantle down (climb down from an edge) ---

	// True while the mantle-down movement mode is the active movement mode.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|MantleDown")
	bool IsMantlingDown() const;

	// True when the mantle-down probe found a valid edge + descendable face this tick (refreshed while grounded).
	// Published for a Zelda-style "press to climb down" affordance: the probe fully validates, so a press while this is
	// true always succeeds. Drive a HUD prompt / anim state off it.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|MantleDown")
	bool IsMantleDownAvailable() const { return bMantleDownAvailable; }

	// Detected wall-face normal cached at mantle-down commit. The mode reads THIS (not the live grid, which the forward
	// sweep loses mid-traversal while the character is out over the edge) to ease into the wall lean. Meaningful during
	// the mantle-down.
	FVector GetMantleDownWallNormal() const { return MantleDownWallNormalCache; }

	// True once the mantle-down should ease into the wall tilt: immediately when no gate event tag is set, otherwise only
	// after the montage has fired MantleDownTiltBlendEventTag (an anim "Send Gameplay Event" notify routed through the
	// action system). Mirror of ShouldMantleBlendUpright, inverted (upright -> wall lean).
	bool ShouldMantleDownBlendTilt() const { return !MantleDownTiltBlendEventTag.IsValid() || bMantleDownTiltBlendRequested; }

	// Interp speed the mantle-down uses to ease its capsule from upright into the climb's wall-tilted orientation.
	float GetMantleDownTiltBlendSpeed() const { return MantleDownTiltBlendSpeed; }

	UAnimMontage* GetMantleDownMontage() const { return MantleDownMontage; }

	// Plays the mantle-down montage on the mesh, queues the anim-root-motion layered move, and sets the two warp targets
	// (edge/lip then hang) from the cached probe result. Called by URogueMantleDownTransition::Trigger on entry. Returns
	// false (skipped) if the montage/warp component is missing.
	bool BeginMantleDown();

	// --- Corner turns ---

	// Corner probe result for one side (bRight = WallRight side, else left). Refreshed while climbing; see FClimbCornerProbeResult.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	FClimbCornerProbeResult GetClimbCorner(bool bRight) const { return bRight ? RightCorner : LeftCorner; }

	// The marched surface map of the wall around the climber (world space), rebuilt each pre-sim tick while climbing; bValid false
	// otherwise. See FClimbSurfaceMap / Docs/climb/surface-warp.md.
	const FClimbSurfaceMap& GetClimbSurfaceMap() const { return ClimbSurfaceMap; }

	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	bool IsCornerTurnAvailable(bool bRight) const { return bRight ? RightCorner.bAvailable : LeftCorner.bAvailable; }

	// True while the corner-turn movement mode is active.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	bool IsCornerTurning() const;

	// The corner clip being played and its playhead (seconds). Feed BOTH to a Sequence Evaluator (explicit time) in the
	// AnimBP: the capsule is already at the clip's (warped) root pose for this exact time, so pose and body stay locked.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	UAnimSequence* GetCornerTurnAnimation() const { return CornerTurn.Animation; }

	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	float GetCornerTurnPlayhead() const { return static_cast<float>(CornerTurn.Playhead); }

	// True while stopped at the corner rest (the 4-limb pose) with no input: ramp the breathing additive in on this.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	bool IsCornerTurnHolding() const { return IsCornerTurning() && CornerTurn.bHolding; }

	// Kept for existing AnimBP use: identical to IsLowerBodyHanging() during a turn (which now stays frozen through it),
	// false otherwise. Prefer IsLowerBodyHanging() everywhere so one smoothed alpha spans climb <-> corner without a reset.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	bool IsCornerTurnLowerBodyHanging() const { return IsCornerTurning() && bLowerBodyHanging; }

	float GetCornerTurnIntentThreshold() const { return CornerTurnIntentThreshold; }

	// True when a corner turn toward this side can start now: the probe found an available corner and a clip is assigned.
	bool CanBeginCornerTurn(bool bRight) const;

	// Commits a corner turn toward this side from the current probe result: picks the clip, finds its rest/commit times,
	// caches the per-strike warp (start -> Mid -> End), and latches the hang state. Called by URogueCornerTurnTransition.
	bool BeginCornerTurn(bool bRight);

	// One tick of the turn: advances the playhead from the stick (StickY, raw) or settles it toward the nearest rest, and
	// returns the capsule pose for the new playhead. Called once per tick by URogueCornerTurnMode.
	ERogueCornerTurnStep AdvanceCornerTurn(float StickY, float DeltaSeconds, FTransform& OutCapsuleTarget);

	// Ends the turn and seeds the climb plane to the face we finished on, so Climbing resumes on it without the normal
	// smoothing swinging over from the old face (and the grid stacks on the right plane from its first frame).
	void FinishCornerTurn(bool bOntoNewFace);

protected:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FRogueClimbCeilingTest;
	friend class FRogueClimbSharpCaseTest;
#endif

	UFUNCTION()
	void HandlePreSimulationTick(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd);

	// Transfer a suspended pose's facing to the first upright move, before Mover finalizes it.
	UFUNCTION()
	void HandleHangRelease(const FMoverTimeStep& TimeStep, FMoverSyncState& SyncState, FMoverAuxStateContext& AuxState);

	// Every frame once Mover has finalized it (OnPostFinalize, after it put the mesh back on its base visual transform): eases
	// the root offset out, catches the capsule's orientation snap on the climb's grab and exit, and lays the offset over the
	// mesh and the camera boom.
	UFUNCTION()
	void HandlePostFinalize(const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState);

	// Mover's mode switch (OnMovementModeChanged: after the old mode's Deactivate, before the new mode's first move, so on the
	// very tick it happens). Into any climb mode the capsule starts ignoring the climbable creatures; out of them it stops
	// (UpdateClimbCreatureIgnore).
	UFUNCTION()
	void HandleMovementModeChanged(const FName& PreviousMovementModeName, const FName& NewMovementModeName);

	// THE CLIMBER PASSES THROUGH A CREATURE'S BODIES. A climbable creature (URogueClimbSurfaceComponent) is climbed on its climb
	// surface, a skinned mesh only the climb queries read. Its own collision stays in the physics world: the physics asset's
	// bodies (blocking Pawn, so nobody walks into it) and its floor tiles (URogueClimbFloorComponent). In a climb mode the
	// capsule hugs the skin, where a body poking out (behind a bent knee, at the armpit) or a tile standing out past a curve
	// would shove it, so its moves (MoveIgnoreActors) and its own fit and push-out (MakeCapsuleQueryParams) ignore every such
	// creature. Out of the climb they count again: a tile is what the walking mode stands on.
	void UpdateClimbCreatureIgnore(bool bInClimbMode);

	// The rigid mover the body rides (its climb anchor's component, null for none or a skin) joins the capsule's MoveIgnoreComponents
	// in the climb - only it, not its whole actor, so a fan's next blade still collides - and leaves it once the body rides something
	// else. The carry's sweep would otherwise catch the piece it rides (the capsule hugs it at the standoff).
	void UpdateClimbRideIgnore(UPrimitiveComponent* Ridden);

	// The capsule's own fit and push-out queries (on its object type, RefreshClimbCapsuleSize): ClimbQueryParams plus what the
	// capsule's moves ignore (the creatures, in a climb mode).
	FCollisionQueryParams MakeCapsuleQueryParams() const;

	// RIDING A MOVING SKIN (base-relative climbing, Docs/climb/climb-moving-giant.md). A creature's skin moves under the climber
	// between ticks; the climb modes only move the capsule by their own move, in world space, with no movement base. So first,
	// before anything reads the capsule, the climb rides the skin: the body by the motion of a point of the skin under it, each
	// held limb by its own hold's, and every climb cache kept in world space moves with the body. Then the climb runs as before,
	// relative to the moved skin. On static ground there is no anchor and nothing moves. The sustained climb and the corner turn
	// (its own spots: CarryCornerTurnWithSkin); not the mantles yet.
	// CarryClimbWithSkin: the carry, first thing in the pre-sim tick. The capsule's move is handed to the sim's starting state by
	// CheckForExternalMovement.
	void CarryClimbWithSkin();

	// The points ridden next tick, last thing in the pre-sim tick (the same pose the climb just read): the body's under the climb
	// frame's point, every tick; a limb's at its hold, whenever it takes a new one.
	void RefreshClimbSkinAnchors();

	// THE GET-UP RULE's state, after RefreshClimbSurface (it reads this tick's climb frame): lying on the ground or not, with the
	// hysteresis above; lying, the climb makes no moves (bCanMoveOnWall).
	void RefreshGetUpGround();
	// The mesh's ease while getting up (HandlePostFinalize): GetUpMeshEaseStart - the mesh held where the climb had it - at the
	// montage's blend weight 0, none at full weight, in between by it. The montage's own crossfade, so the start doesn't pop.
	FTransform GetGetUpMeshEase() const;
	// The get-up montage's first frame as AUTHORED (its root as the clip has it - a clip can lie down by its root, Y down and Z along
	// the body, or by its pose over an upright root), from its first segment: OutRootFromLocked = the root relative to where the
	// montage locks it (RootMotionRootLock: the reference pose, the first frame or the origin), what the mesh must add to show the
	// authored pose; OutPelvis = GetUpPelvisBoneName in the authored component space; OutHeadDir = the way from the pelvis to
	// GetUpHeadBoneName along the authored floor (its XY plane).
	bool GetGetUpClipStart(FTransform& OutRootFromLocked, FVector& OutPelvis, FVector& OutHeadDir) const;

	// The limbs' part of each, shared by the climb and the corner turn: every limb carried by its own hold's motion (one with no
	// skin found under its hold by Body; null: it stays) / anchored at its hold whenever it takes a new one.
	void CarryClimbLimbsWithSkin(const FRogueRideMotion* Body);
	void RefreshClimbLimbAnchors();

	// THE CORNER TURN RIDING A MOVING SKIN (RogueCharacterMoverComponent_TraversalRide.cpp). The turn's body is a pure function of
	// the playhead between each strike's start and its target (EvaluateCornerTurnStrike), so it rides by carrying those ends, each
	// with the skin at its own spot (RogueCornerRide): the START - strike 1's start, the old face, the clip's own corner (the
	// climb's body anchor, handed over); the CREASE - Mid (strike 1's target, strike 2's start), the corner line, the live corner
	// frame the clip's holds are mapped through (the skin at the corner line under Mid); the NEW FACE - its plane, where End's
	// search starts, and End once found (the skin under it). The warp lands exactly on each carried end and spreads their
	// difference over the strike. Locked limbs ride their own holds as in the climb; a hold not locked yet is mapped again every
	// tick through the carried corner. A spot with no skin found under it rides the start's; on static ground nothing moves.
	// AnchorCornerTurn: the spots, as the turn begins (BeginCornerTurn). AnchorCornerTurnEnd: the new face's moves under End when
	// it's found (FindCornerTurnEnd).
	void AnchorCornerTurn();
	void AnchorCornerTurnEnd();
	// The carry, from CarryClimbWithSkin while corner turning: the spots' motions applied to the turn's state and the limbs, then
	// the capsule moved to the strike's pose at the playhead with its ends where the skin took them.
	void CarryCornerTurnWithSkin();
	// The turn ends on a face (FinishCornerTurn): that face's spot becomes the climb's body anchor (no tick without a ride), and the
	// climber's own up starts as the capsule's - a roll the skin gave the turn is kept, not stood upright in one tick.
	void HandCornerTurnRideToClimb(bool bOntoNewFace);
	// game.climbing.DebugClimbRide while corner turning: the spots and the limbs' holds.
	void DrawCornerTurnRide() const;

	// Advance the active turn before building the map. Measure roll and gate the stride on the fresh frame.
	void RefreshClimbUp(const FMoverInputCmdContext& InputCmd);

	// Hands first, then feet. The capsule turns about the hips while the spine takes the difference between the two.
	void RefreshClimbTurnInPlace(const FMoverInputCmdContext& InputCmd);
	bool ShouldBeginClimbTurnInPlace(float RollDegrees) const;
	void BeginClimbTurnInPlaceStep();
	void EndClimbTurnInPlace(const TCHAR* Why);
	// The step's body turn has caught up with its landed limbs.
	bool IsClimbTurnInPlaceStepDone() const;
	// Where the mesh will be once this step's turn is done: MeshXform turned about the hips by the turn still to come. The idle
	// holds resolved against it are the turned frame's.
	FTransform GetClimbTurnInPlaceTargetMeshXform(const FTransform& MeshXform) const;
	// How far the step's hands (or feet) have got (0..1): each limb's swing, through its re-grip arc, averaged over the step's limbs.
	float GetClimbTurnInPlacePhaseProgress(bool bHands) const;

	// Every anchor dropped (out of the sustained climb and the corner turn).
	void ResetClimbSkinAnchors();

	// A line trace through the point along its normal (each way by Reach): true with OutAnchor set if it lands on something ridden -
	// a creature's skin or a rigid mover (FRogueRideAnchor::SetFromHit); bOutStatic if it lands on anything else (nothing to ride);
	// both false for a miss.
	bool AnchorClimbPoint(const FVector& Point, const FVector& Normal, double Reach, FRogueRideAnchor& OutAnchor, bool& bOutStatic) const;

	// An anchor's motion since the last tick (FRogueRideAnchor::Advance) through THE TELEPORT GUARD: a jump no ride makes in a tick
	// (a SetWorldTransform with teleport, a snapped rotation, a respawned creature) - faster than RideMaxSpeed or RideMaxTurnSpeed
	// over this tick - drops the anchor (false, no motion): what rode it is ridden again from where things are now.
	bool AdvanceRideAnchor(FRogueRideAnchor& Anchor, FRogueRideMotion& OutMotion, const TCHAR* What);

	// The climber's simulation ticks after what moves the ridden point, so the carry reads this frame's pose or transform, not last
	// frame's: a skin's climb surface (it ticks after its animated mesh); for a rigid mover, whatever may set its transform - its
	// actor's ticking components (a rotating or interp movement component, a timeline; its mesh doesn't tick, so waiting on it would
	// do nothing), its actor's own Tick, and its level's level Blueprint Tick. Each added once, the first time the climb rides it. A
	// Level Sequence, or another actor's Tick, can't be waited on this way: ridden a frame late.
	void EnsureClimbTicksAfter(const FRogueRideAnchor& Anchor);
	void AddClimbTickPrerequisite(UActorComponent* Component);
	void AddClimbTickPrerequisite(AActor* Actor);

	// Mover's check between the pre-sim tick and the mode's move (Mover's own bAcceptExternalMovement, for our carry only): the sim
	// starts where the carry put the capsule, its velocity turned with the skin. Also adds a let-go's skin velocity.
	virtual void CheckForExternalMovement(const FMoverTickStartData& SimStartingData) override;

	// Action-system listener (bound in BeginPlay): starts the mantle upright blend when the montage fires
	// MantleUprightBlendEventTag. Sets bMantleUprightBlendRequested; consumed by ShouldMantleBlendUpright().
	UFUNCTION()
	void OnMantleUprightBlendEvent(FGameplayTag EventTag, FRogueGameplayEventData Payload);

	// Action-system listener (bound in BeginPlay): starts the mantle-down tilt blend when the montage fires
	// MantleDownTiltBlendEventTag. Sets bMantleDownTiltBlendRequested; consumed by ShouldMantleDownBlendTilt().
	UFUNCTION()
	void OnMantleDownTiltBlendEvent(FGameplayTag EventTag, FRogueGameplayEventData Payload);
	
	// THE CLIMB SURFACE, every pre-sim tick - the surface map decides, the hands first (replaces the 3x5 coverage grid):
	//  - CLIMBING: the full map in last tick's climb frame (or the caches a hand-off left, or a hand-row probe along the
	//    capsule's forward when there's neither), shaped by the stick (MakeClimbMapShape: reaching farther where it heads, the
	//    rows off the hand and feet rows only round the body), then the frame (RefreshClimbFrame), then the gates: the hand row's holds
	//    (CanClimbNow / CanMoveWhileClimbing) and the frame's lean (IsClimbableLean).
	//  - OFF THE WALL (not in any climb mode, and airborne if that's required): the ENTRY probe - the hand row only, along
	//    the capsule's flat forward. Holds there, facing the climber, and a push into the wall -> the full map + the frame, its
	//    lean, and the capsule's fit at its climb pose decide the grab (CanClimbNow), and the frame is handed to the climb.
	//  - A traversal (mantle, corner turn): nothing - the last map stays while the pose warp fades.
	void RefreshClimbSurface(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd);

	// THE MAP HELD AT REST: why the map held at idle must be built again this tick (the stick moves, the capsule drifted or the
	// climber's up turned from where it was built, the skin under a held limb moved away from it, ...), or nullptr to hold it.
	const TCHAR* GetClimbMapRebuildReason(const FMoverInputCmdContext& InputCmd, const FVector& Center) const;

	// The along-wall speed from the clips (GetClimbAlongWallSpeed). SPEED BLENDING when the move clips carry the
	// ClimbMoveWeight curve: each clip's OWN ClimbDistance advance between last tick's and this tick's move phase, weighted
	// like the pose (the blendspace's weights for GetClimbBlendInput, x the move presence) - root-motion style, so a weight
	// change (a re-press, a direction change) never adds or removes speed. Without that curve: the legacy read, the blended
	// ClimbDistance differenced across ticks. Resets when not climbing (the climb mode then keeps the solver's own velocity).
	void RefreshClimbDistanceSpeed();

	// Eases ClimbBlendInput toward the intent (GetClimbBlendInput): polar - the direction rotates, the push eases, a reversal
	// goes through the centre. Before RefreshClimbDistanceSpeed, which reads the blendspace weights for it.
	void RefreshClimbBlendInput();

	// The clean MOVE phase (0..1): ClimbPhase / ClimbMoveWeight - exact through the centre idle sample and the move <-> idle
	// state crossfade, as long as only the move clips carry those curves. Without ClimbMoveWeight (or with almost no move clip
	// in the pose): the raw ClimbPhase. False when there's no ClimbPhase at all.
	bool GetClimbMovePhase(float& OutPhase01) const;

	// Per-foot foothold probes (run each pre-sim tick while climbing; from GetFootProbeOrigin). Populates
	// LeftFootProbe/RightFootProbe and, from them, bLowerBodyHanging (BOTH feet without a foothold). Self-gates on
	// IsClimbing() + a valid plane.
	void RefreshFootProbes();

	// Where a foot's foothold probe starts. Moving: the ANIMATED foot socket (the decision follows the foot through its
	// swing). Idle: where the idle clip PUTS the foot - its baked landing (ClimbIdleClip's contact metadata) in the current
	// mesh frame - so nothing animated can move it: not the entry blend toward the brace pose, not the AnimBP's leg-hang
	// layers the decision itself drives, not the dead hang's drop. Falls back to the socket without a baked idle foot.
	FVector GetFootProbeOrigin(int32 Limb, bool bIdle) const;

	// Sphere-sweeps from FootLoc (GetFootProbeOrigin) from just off the wall toward the dominant plane; returns the foothold
	// result (bHanging when none reachable). Uses the coverage grid's plane only for the sweep direction, not the leg rows.
	// bWasHanging is the foot's previous state, for release hysteresis (a planted foot searches wider).
	FClimbFootProbeResult ProbeFoot(const FVector& FootLoc, bool bWasHanging) const;

	// Sphere-sweeps from FromLoc toward a given (Normal, PlanePoint) plane with explicit extents; returns the climbable
	// contact (bFound when hit), else FromLoc projected onto the plane. The general probe behind the predictive plant target
	// (ResolvePlantTarget) and the corner turn's two-face probe (RefreshLimbPins calls it per face and takes the nearest hit).
	FClimbHandGrip ProbeContactToward(const FVector& FromLoc, const FVector& Normal, const FVector& PlanePoint,
		float Radius, float Reach, float Backoff) const;

	// Per-limb stance pins (run each pre-sim tick AFTER the foot probes). Sustained climb: PREDICTIVE - each limb aims at its
	// baked landing on the destination clip (the dominant blendspace clip while moving, ClimbIdleClip while idle) and the idle
	// retreat sequencer settles the gripping limbs to the idle pose. Corner turn: REACTIVE - each limb probes both faces from
	// its live bone (ResolveLimbPin), since the corner clips carry no baked contacts. Populates the four FClimbLimbPin members.
	void RefreshLimbPins();

	// Corner-turn (reactive) pin resolution for one limb this tick. The limb's authored stance curve on the corner clip gates
	// pin/release (absent curve = dormant); in stance it acquires at the probed surface hit (bSurfaceFound + SurfaceLocation/
	// Normal) and holds it world-locked until the stance ends (the reach leash, run just before, keeps it in reach). An arm
	// over a void edge-searches back toward its last grip (VoidTarget = the clip's intended grip); a leg over a void stays
	// unpinned. Weight = the stance curve while pinned.
	void ResolveLimbPin(FClimbLimbPin& Pin, FName StanceCurveName, bool bSurfaceFound, const FVector& SurfaceLocation,
		const FVector& SurfaceNormal, const FVector& VoidTarget, const FVector& WallNormal, bool bIsArm) const;

	// PREDICTIVE limb resolution (the sustained climb). It aims the limb at its BAKED landing for the current stance
	// (URogueClimbContactMetaData on DominantClip), resolved against the live mesh root (MeshXform) and traced onto the real
	// surface - re-resolved each frame through the approach (so the body's forward travel is folded in, no fall-short) then
	// WORLD-LOCKED at full contact (W >= PredictiveLockStanceValue). The plant (big/small strike) is picked by the live
	// ClimbPhase curve; W is the destination clip's own stance curve at that phase. Weight = W, smoothed.
	void ResolveLimbPinPredictive(FClimbLimbPin& Pin, int32 Limb, FName StanceCurveName, const UAnimSequence* DominantClip,
		const FTransform& MeshXform, const FVector& WallNormal, const FVector& PlanePoint,
		float ProbeRadius, float ProbeReach, float ProbeBackoff, bool bIdle) const;

	// The world spot a predictive limb aims at for a baked plant: its root-relative landing resolved against the live mesh
	// (MeshXform), then - with the surface map on (bPlacePinsThroughSurfaceMap) - warped onto the real surface and kept within
	// the limb's leash reach, and finally traced onto the surface (along the local normal there, else -WallNormal). A miss
	// (over a void) aims at the anchor itself.
	FClimbHandGrip ResolvePlantTarget(const FRogueClimbLimbPlant& Plant, int32 Limb, const FTransform& MeshXform, const FVector& WallNormal,
		const FVector& PlanePoint, float ProbeRadius, float ProbeReach, float ProbeBackoff) const;

	// Idle-retreat SEQUENCER. BuildIdleRetreatPlan runs at committed idle: measures each gripping limb's distance to its idle
	// grip (IdleClip's baked landing), groups the limbs that need to move - farther than LimbRegripMinDistance, or dragged by
	// the leash (DraggedLimbs, a bit per RogueClimbLimb) - into contralateral pairs + singles, and ranks the steps into
	// RetreatPlan, most-displaced first. AdvanceIdleRetreat runs every committed-idle tick BEFORE the resolvers: it releases
	// the current step's limbs (lead, then the follower after the stagger) - each re-locks at its idle grip that same tick
	// and the re-grip swing carries it there - and moves on once they arrive. ResetIdleRetreat drops any plan + re-arms the timer.
	// (THE LIMB SEQUENCER - this, the turn in place, the re-grip swing and the weight shift - is defined in
	// RogueCharacterMoverComponent_ClimbLimbSequencer.cpp.) RefreshClimbLimbSequencer is its entry, from RefreshLimbPins at idle:
	// which plan runs (the turn in place first, when it should; else the retreat - at the commit, and again once it ends if
	// the leash dragged a held limb meanwhile, FClimbLimbPin::bLeashDragged: the re-grip queue) and the step.
	void RefreshClimbLimbSequencer(const FTransform& MeshXform, const FVector& WallNormal, const FVector& PlanePoint);
	// THE CORNER REST IS THE CORNER TURN'S IDLE: the same sequencer, from RefreshLimbPins' corner branch before the resolvers.
	// While a strike plays the corner clip owns the limbs (its stance curves swing them, the leash only drags): the plan is
	// dropped and the timer re-armed. Held at the rest (IsCornerTurnHolding) the clip can't swing a limb, so once the rest is
	// committed (IdleRetreatDelaySeconds) the climb's rule runs: a plan for every held limb off its rest hold, then again once it
	// ends if the leash dragged one meanwhile. BuildCornerRestRetreatPlan: each limb's home is the corner clip's rest plant
	// (FindCornerTurnPlant) mapped through the corner frame (PredictCornerHold) - what the corner resolver re-locks a released
	// limb on. On a moving skin that frame rides the crease, with the body, while each hold rides its own skin.
	void RefreshCornerRestSequencer();
	void BuildCornerRestRetreatPlan(uint8 DraggedLimbs);
	// Both plans' last part: the limbs to move (Displacement > 0, the distance to Home) grouped into contralateral pairs and
	// singles, ranked most-displaced first, started; Label names the plan in the log.
	void BuildRetreatPlanSteps(const float (&Displacement)[RogueClimbLimb::Count], const FVector (&Home)[RogueClimbLimb::Count], const TCHAR* Label);
	// The held limbs (a bit per RogueClimbLimb) the leash has dragged back to their limit since an idle-retreat plan last took
	// stock / clear every limb's flag (FClimbLimbPin::bLeashDragged).
	uint8 GetLimbsLeashedAtRest() const;
	void ClearLimbLeashDragged();
	void BuildIdleRetreatPlan(const UAnimSequence* IdleClip, const FTransform& MeshXform, const FVector& WallNormal, const FVector& PlanePoint,
		uint8 DraggedLimbs);
	void AdvanceIdleRetreat();
	void ResetIdleRetreat();

	// The world IK target this tick for a limb on an re-grip swing: a cubic Bezier from where it was released, straight
	// up off the wall, across, and straight down onto To (its current target) - sized from the distance on the first tick,
	// timed by RegripSwingProfile (or a smoothstep). OutNormal = the surface normal blended along the swing, tilted by
	// the effector peel (RegripHandPeelAngle / RegripFootPeelAngle). Clears
	// Pin.bRegripSwing when the swing completes (the sequencer's arrival).
	FVector EvaluateRegripSwing(FClimbLimbPin& Pin, const FVector& To, FVector& OutNormal) const;

	// Idle-retreat WEIGHT SHIFT. A limb is UNLOADED from its sequencer step's start until it lands (IsLimbUnloaded), and a
	// hanging foot counts as unloaded at idle (as if swinging). RefreshClimbWeightShift (end of RefreshLimbPins) shifts the body
	// toward the limbs still bearing weight, presses the hips in while a hand is unloaded, smooths it, and publishes
	// ClimbBodyShift + ClimbChestRotation in mesh space. Off in a full lower-body hang (both feet): the hang pose owns the body.
	bool IsLimbUnloaded(int32 Limb) const;
	void RefreshClimbWeightShift(const USkeletalMeshComponent* Mesh);

	// DEAD HANG (just before RefreshClimbWeightShift, which publishes the offset inside ClimbBodyShift): eases DeadHangAlpha
	// and solves the body offset - the LOWEST spot where both arms are within their dead-hang leash limit (a ball around each
	// hand) and the shoulders stay DeadHangShoulderClearance in front of the wall: the body swings in under the hands and
	// sinks until the first arm straightens.
	void RefreshDeadHang(const USkeletalMeshComponent* Mesh);

	// The dead hang is holding the hands (DeadHangAlpha > 0): the leash and the reach cap leave them alone - the drop already
	// keeps every arm within its leash limit, and re-checking against the sunk shoulders would creep the holds down.
	bool IsDeadHangHoldingHand(int32 Limb) const;

	// Publishes ClimbLimbIKPlanes (end of RefreshLimbPins): the wall face(s) the limb IK keeps knees/elbows clear of.
	void RefreshLimbIKPlanes(const USkeletalMeshComponent* Mesh);

	// THE CLIMBING MAP'S SHAPE (MakeClimbMapShape), for BuildClimbSurfaceMap: how far the map reaches to each side and past its
	// bottom / top, and the BODY BAND - the columns where the rows off the hand and feet rows are marched. The cell spacing never
	// changes (ClimbSurfaceMapHalfWidth / Columns, Bottom / Top / Rows set it): the reaches round up to whole cells.
	struct FClimbMapShape
	{
		double Left = 0.0;       // cm along s from the body's column to the left edge
		double Right = 0.0;      // ... to the right edge
		double ExtraBelow = 0.0; // cm of rows added below ClimbSurfaceMapBottom
		double ExtraAbove = 0.0; // ... above ClimbSurfaceMapTop
		double BandMinS = TNumericLimits<double>::Lowest(); // the body band (cm along s; the defaults = every column)
		double BandMaxS = TNumericLimits<double>::Max();
	};

	// The shape for this climbing tick, from the stick (the settled input the stride check reads right after) and the limbs'
	// holds - each of the 8 directions leads on its own axes, the map reaching ClimbSurfaceMapMoveLead past the holds it heads for:
	//  - SIDEWAYS: each side reaches the corner arming (GetCornerArmReach), the hand window and the planted limbs, plus a cell;
	//    the side the stick heads (its sideways part >= sin 22.5 deg) also the lead past its outermost limb (x that part).
	//  - UP / DOWN: the edge the stick heads moves out to the lead (x the push's up part) past the highest hold going up (the
	//    hands', at least the idle clip's hand row), the lowest going down (the feet's, at least its feet row) - so the next
	//    holds and the body there are measured, not extended past the edge.
	//  - THE BAND: the body's column to the lead (x the push's sideways part), +- the strip's half width and a cell (the shape
	//    normal reads one cell either side).
	// The corner and mantle probes trace on their own (the corner's ball only starts from the map's seed): no reach for them.
	FClimbMapShape MakeClimbMapShape(const FMoverInputCmdContext& InputCmd, const FVector& Center, const FVector& PlaneNormal) const;

	// The stick's HEADING on the wall, (right, up) normalized: the settled stick - zero in the entry's brace (the stick is
	// ignored there) or below FootPlantIdleInputDeadzone. An axis leads when the heading's part along it is at least
	// sin 22.5 deg (the map's reach, the ball's side).
	FVector2D GetClimbStickHeading(const FMoverInputCmdContext& InputCmd) const;

	// How far along the hand row the corner probe looks for a corner each tick on either side (RefreshCornerProbes): the
	// outer arming distance, or the standoff + the inner one, whichever is farther.
	double GetCornerArmReach() const;

	// Builds ClimbSurfaceMap in the frame (PlaneNormal, PlanePoint) around the capsule centre (FClimbSurfaceMap::BuildFromSeedRows,
	// the seed rows from GetClimbSeedRowHeights). bHandRowOnly = stage 1 only (the grab probe). FrontReach / BackReach < 0 = the
	// map's own settings. Shape = the climbing tick's shape (MakeClimbMapShape); null = the fixed, symmetric map, every row
	// across the whole width (the grab, the entry, the corner turn's end pose).
	void BuildClimbSurfaceMap(FClimbSurfaceMap& OutMap, const FVector& Center, const FVector& PlaneNormal, const FVector& PlanePoint,
		bool bHandRowOnly, double FrontReach = -1.0, double BackReach = -1.0, bool* bOutSeedRowsFromIdleClip = nullptr,
		const FClimbMapShape* Shape = nullptr) const;

	// Draws ClimbSurfaceMap under game.climbing.DebugSurfaceMap.
	void DrawClimbSurfaceMapDebug(bool bSeedRowsFromIdleClip) const;

	// THE CLIMB FRAME from the map just built: the point = the surface under the body (else the strip's covered surface), the
	// normal = the map's normals down a strip from the feet row to the hand row, weighted by coverage, lightly smoothed. Writes
	// it into ClimbDominantSurfaceNormalCache / LocationCache - so every climb consumer reads it - and rebases the map's flat
	// frame onto it (the plane the capsule turns to this tick). False (nothing written) without a covered sample.
	bool RefreshClimbFrame();

	// The body STRIP's surface, shifted by Offset in (s, t) from the body: the map's normals down the strip from the feet row to
	// the hand row (+- ClimbFrameStripHalfWidth), and their points, weighted by coverage. False = no surface along it.
	bool SampleClimbStrip(const FVector2D& Offset, FVector& OutNormal, FVector& OutPoint, FVector2D& OutMeanUV) const;

	// THE STEP CLEARANCE at BodyUV (cm, >= 0): how much farther out than the standoff the capsule must sit, off the plane
	// (PlanePoint, PlaneNormal), to clear what sticks out of the map round it. Every valid cell under the capsule's footprint
	// (a stadium in (s, t): the climb capsule's radius round its axis) that rises off the plane by more than the gap the
	// standoff leaves (standoff - capsule radius - ClimbFitSkin) pushes it out by the excess; a cell outside the footprint
	// counts less with its distance from it (a ClimbStepOverMaxDepth step counts nothing ClimbStepClearanceLead away), so the
	// body eases out before a step reaches it. A flat wall gives 0; at most ClimbStepOverMaxDepth. Only cells facing within 60
	// deg of the plane's normal count (a step's face; not a floor, nor the far wall of an inner corner). OutWorstPoint
	// (optional) = the surface point of the cell that set it.
	double ComputeClimbStepClearance(const FVector2D& BodyUV, const FVector& PlanePoint, const FVector& PlaneNormal,
		FVector* OutWorstPoint = nullptr) const;

	// THE ENTRY phase, each pre-sim tick after the frame: has the body arrived at the standoff, is the pose ready (the pose
	// curve's blended value, else the delay) - both, or the max duration: the limb pins arm; with the input dead zone passed
	// too, the entry ends. A climb with no entry (a hand-off) arms at once.
	void RefreshClimbEntry();

	// THE STRIDE CHECK (pre-sim, after the frame; 3b): validates the stride the stick asks for at its destination - the
	// clip's next hand hold on the surface, the capsule's fit there, the frame's overhang there (and the turn, if
	// ClimbStrideMaxTurnDegrees) - once per hand swing (re-checked as a hand lifts off its hold - its stance curve drops below
	// PredictiveLockStanceValue - when the direction changes, and from idle). Sets bClimbMoveBlocked.
	void RefreshClimbStrideCheck(const FMoverInputCmdContext& InputCmd);

	void RefreshHangTraverse(const FMoverInputCmdContext& InputCmd);
	FVector GetHangRight() const;
	bool PlanHangStep(const FVector2D& Heading);
	bool PlanHangTurn();
	void PublishHangPose(const FTransform& MeshTransform);

	// Debug (game.climbing.DebugShake): one log line per tick with the body's move and turn in the climb frame, the frame's
	// own change, the standoff error, the clip's speed, the stick and the stride check - to find what jitters.
	void LogClimbShake(const FMoverInputCmdContext& InputCmd);
	// Debug (game.climbing.DebugRollingBall): draws this tick's balls (ClimbBallRows) and logs their cost every 2 s next to the
	// map build's, with each side's bends. BallMs / BallSweeps: this tick's balls, both sides.
	void DrawClimbRollingBallDebug(double BallMs, int32 BallSweeps);
	// One check of the stride StickUpRight asks for, on Clip (the clip that stick plays) from PhaseTime (seconds into it).
	// LeadHand = the hand lifting off now (its stance curve name): only its next hold counts, and the body where it'll be when
	// that hand plants. NAME_None (from idle, a turn) = either hand's next hold, the body at the farther one.
	bool ValidateClimbStride(const FVector& StickUpRight, const UAnimSequence* Clip, float PhaseTime, FName LeadHand);

	// The climb clip the blendspace plays for a SQUARE-mapped intent (GetClimbMoveIntent's shape; X = up the wall, Y = right):
	// the heaviest sample there. GetDominantClimbClip asks it with the current intent; the stride check with the stick's.
	UAnimSequence* GetClimbClipForIntent(const FVector2D& Intent, float& OutWeight);

	// The capsule fits at (Center, facing into FaceNormal) - a skin-shrunk overlap (ClimbFitSkin), so resting one radius off a
	// face, or a hair's penetration, isn't a miss.
	bool DoesClimbCapsuleFit(const FVector& Center, const FVector& FaceNormal) const;

	// A pose for a strike that moves unswept (the corner turn): it must fit the REAL climb capsule, no skin. Where
	// something pokes in, it's pushed out along OutDirection by up to 10 cm (Location moved to the spot that fits). False if
	// nothing within that fits.
	bool FitClimbCapsulePushedOut(FVector& Location, const FQuat& Rotation, const FVector& OutDirection) const;

	// The rolling ball's settings: the climb capsule's radius and the ClimbBall* steps.
	FClimbRollingBallSettings MakeClimbBallSettings() const;

	// THE CLIMB'S COLLISION SIZE: the capsule as it is in any climb mode - ClimbCapsuleRadius and ClimbCapsuleHalfHeight (the
	// walking radius / half height where they're 0; never larger than those). What the climb's fit tests use. Scaled.
	void GetClimbCapsuleSize(float& OutRadius, float& OutHalfHeight) const;

	// THE WALKING SIZE: the capsule as authored on the character (cached at BeginPlay, before any climb shrinks it) - for fits
	// that end standing (the mantle up's landing) and probes measured from a standing body (the mantle probes).
	void GetWalkingCapsuleSize(float& OutRadius, float& OutHalfHeight) const;

	// THE CLIMB CAPSULE'S OFFSET: ClimbCapsuleVerticalOffset, clamped so the climb capsule stays inside the walking capsule's
	// height span (+-(walking half height - climb half height)). Scaled cm along the capsule's up.
	float GetClimbCapsuleOffset() const;

	// The offset the capsule carries right now (0 out of the climb, GetClimbCapsuleOffset in it once applied): the capsule
	// centre sits this far up its own axis from the walking body's centre, and the mesh hangs this much lower below it. For
	// anything that turns the capsule centre into a body point by a fixed amount (the mantle probes' feet, the map's rows).
	float GetClimbCapsuleShift() const { return ClimbCapsuleShift; }

	// Pre-sim: in any climb mode the capsule takes the climb radius and half height, round its centre (shrinking never
	// collides), moved up its axis by the climb offset (a teleport effect) with the mesh lowered by as much (Mover's visual-
	// component offset - the mesh doesn't move); out of them it grows back to the walking size with no offset - only where
	// the walking capsule fits (letting go, it may still be up against the wall): where the mesh stays put, else moved out by
	// the smallest push that frees it (FindCapsulePushOut), which the root ease hides.
	void RefreshClimbCapsuleSize();
	void CacheWalkingCapsuleSize();

	// The smallest move that frees a capsule from the blocking geometry it overlaps at Start: each round moves it out of its
	// deepest overlap (the primitive's penetration, ComputePenetration), up to four rounds. False when it isn't free within
	// MaxDistance of Start.
	bool FindCapsulePushOut(const FVector& Start, const FQuat& Rotation, const FCollisionShape& Shape, double MaxDistance, FVector& OutLocation) const;

	// THE EASED ROOT OFFSET: a jump of the capsule that the mesh and the camera shouldn't show - a push-out, the climb's vertical
	// offset (for the camera; the mesh already takes it back), an orientation snap - is added as its opposite: MeshLocal in the
	// capsule's local space (applied after the base visual transform: it pivots on the capsule's centre), CameraWorld to the
	// camera boom's origin. Both ease out at ClimbVisualEaseHalfLife.
	void AddClimbVisualEase(const FTransform& MeshLocal, const FVector& CameraWorld);
	// Lays the root offset over the mesh (its base visual transform x ClimbMeshEase) and the camera boom.
	void ApplyClimbVisualEase();

	// The seed rows' heights from the capsule centre along its up (cm): the average of ClimbIdleClip's two baked hand holds /
	// foot holds; the fallback heights without contact data. Pose-independent (rigid with the body). True = from the idle clip.
	bool GetClimbSeedRowHeights(double& OutHandHeight, double& OutFeetHeight) const;

	// Limb lookups by RogueClimbLimb id (the sequencer's limb handle).
	FClimbLimbPin& GetLimbPin(int32 Limb);
	const FClimbLimbPin& GetLimbPin(int32 Limb) const;
	FName GetLimbStanceCurveName(int32 Limb) const;

	// Unpin a limb for a RE-GRIP swing: the resolver re-locks it this same tick (idle grip at idle, the current clip's plant
	// while moving) and it travels there on the re-grip arc (bRegripSwing until it lands). Every lock-to-lock move goes
	// through this: the idle sequencer, the clip-switch re-grip and the reach leash's last resort (a limb it can't keep on
	// its face within reach).
	void BeginRegripSwing(FClimbLimbPin& Pin) const;

	// REACH LEASH (bLimbReachLeash), every climbing context, before the resolvers: a pinned target - or one still fading out
	// on its frozen grip - never sits farther from the limb's root than its limit: the span at LimbLeashMaxMidAngle, or
	// its distance when first held if the clip placed it farther (up to the full reach). Past that it's dragged by exactly the
	// excess: along the CLIP'S LINE (the climb push on the wall) the shorter way, else to the nearest spot in reach - on the
	// surface map when the pin is on it, else on its face's plane - then re-traced onto the real surface (the IK follow moves
	// with it, so the shown limb doesn't lag). A pinned limb it can't keep on its face within reach: bPredictive (the climb)
	// -> re-grips on the arc onto this tick's plant; the corner turn -> holds (its stance ends it; at the corner rest it's
	// flagged too). A drag of a pinned hold flags it (FClimbLimbPin::bLeashDragged): at idle - the climb's, or a corner turn's
	// rest - that limb joins the re-grip queue, so the drag only holds it there until its step; moving (a strike), the drag
	// lasts until the clip swings the limb.
	void LeashLimbTargetsWithinReach(const USkeletalMeshComponent* Mesh, bool bPredictive);

	// Clip-switch re-grip (bRegripOnClipSwitch), run on the switch tick before the resolvers: every LOCKED limb the new clip
	// also has in stance, whose new plant is farther than LimbRegripMinDistance, re-grips onto it - all at once.
	void RegripLockedLimbsOnClipSwitch(const UAnimSequence* Clip, const FTransform& MeshXform, const FVector& WallNormal,
		const FVector& PlanePoint);

	// Take a limb that left out of turn (the reach leash's last-resort re-grip) out of the rest of the idle-retreat plan.
	void DropLimbFromRetreatPlan(int32 Limb);

	// Straight reach of a limb (root to contact tip, reference pose, x mesh scale); cached per mesh asset.
	float GetLimbReachLength(const USkeletalMeshComponent* Mesh, int32 Limb) const;

	// THE LEASH LIMIT - one definition, used by the leash, the pin placement, the dead hang and (published on
	// FClimbLimbPin::Reach) the Climb Surface Warp node. Ratio limit = the span at LimbLeashMaxMidAngle (a hand the dead hang
	// holds: eased toward DeadHangLeashMaxMidAngle). A HELD limb's limit = its distance when first held, clamped to [ratio
	// limit, reach] - so a hold the clip placed farther isn't dragged off its spot; any other limb's = the ratio limit.
	float GetLimbLeashRatioLimit(const USkeletalMeshComponent* Mesh, int32 Limb) const;
	float GetLimbLeashLimit(const USkeletalMeshComponent* Mesh, int32 Limb) const;

	// The span at an interior mid-joint angle (180 = straight) as a fraction of the limb's reach: the law of cosines on the
	// limb's own upper / lower bone lengths, sqrt(a^2 + b^2 - 2ab cos theta) / (a + b) (sin(theta/2) for equal bones). Applied
	// to the reach to the contact point (palm / ball), i.e. with the hand / foot taken in line with the lower bone.
	float GetLimbReachRatioForMidAngle(const USkeletalMeshComponent* Mesh, int32 Limb, float MidAngleDegrees) const;

	// Held, as the reach leash sees it: pinned, or still fading out on its frozen grip - not approaching a plant, not on a
	// re-grip arc.
	static bool IsLimbHeldForLeash(const FClimbLimbPin& Pin);

	// The limb's contact point (palm socket / ball) as (the bone it hangs off, offset in that bone's space); cached per mesh.
	void GetLimbContact(const USkeletalMeshComponent* Mesh, int32 Limb, FName& OutBone, FVector& OutOffset) const;

	// Refreshes the per-mesh reach + contact caches when the mesh asset changes.
	void RefreshLimbReachCache(const USkeletalMesh* Asset) const;
	FName GetLimbRootBoneName(int32 Limb) const;
	FName GetLimbReachTipName(int32 Limb) const;

	// The reach cap (bCapLimbReach): Target pulled in toward the limb's root (last evaluated pose) so it never exceeds the span
	// at LimbReachLimitMidAngle, softly past LimbReachSoftStartMidAngle. Returns Target unchanged when within reach / off / no data.
	FVector CapToLimbReach(const USkeletalMeshComponent* Mesh, int32 Limb, const FVector& Target);

	// The highest-weight climb clip for the current blendspace input (GetClimbMoveIntent), queried off ClimbBlendSpace (the
	// component drives that input, so it can self-serve without AnimBP plumbing). Null when no BS / no samples. OutWeight = its weight.
	UAnimSequence* GetDominantClimbClip(float& OutWeight);

	// How long the climb POSE takes to crossfade on a clip switch (0 when bClipSwitchBlend is off): ClimbBlendSpace's Sample
	// Smoothing Weight Speed if set, else its axes' Input Interpolation time, else (its smoothing off, the component easing
	// the input) one neighbouring clip = 45 / ClimbDirectionBlendSpeed. The limb IK's clip-switch blend uses it, so it always
	// matches the pose.
	float GetClimbClipSwitchBlendTime() const;

	// The rate (1/s) the climb's presentation outputs - the limb IK weights, the weight shift, the IK wall plane - ease out at
	// on the hand-off into a mantle up: ~95% over the mantle montage's own Blend In, so they fade exactly as the montage takes
	// over the pose. 0 = drop at once: any other exit (a fall, a jump-off - the body leaves the wall) or a 0 blend-in.
	float GetClimbExitFadeSpeed() const;

	// Inside the blendspace clip-switch window (GetClimbClipSwitchBlendTime after the last switch)?
	bool IsInClimbClipSwitchBlend() const;

	// The IK follow rate this tick (target AND weight): LimbIKFollowSpeed, or inside a clip-switch window a rate covering ~95%
	// of the pose's crossfade.
	float GetLimbIKFollowSpeed() const;

	// True when the strike in progress on the dominant climb clip is past its commit marker: the most recent strike marker at
	// or before the live phase (circular - the clip loops) is a commit, not an end. False without markers / a clip / a phase.
	// bLogDecision logs the clip, phase and outcome (or why it couldn't decide) - used on the first check after a release.
	bool IsPastClimbStrikeCommit(bool bLogDecision = false);

	// The baked limb-contact entry for LimbId on Clip (reads the clip's URogueClimbContactMetaData), or null if unbaked.
	const FRogueClimbLimbContact* GetLimbContact(const UAnimSequence* Clip, FName LimbId) const;

	// Reads a float curve from the mesh's anim instance; returns false when the curve is absent from the current pose
	// (which keeps that limb's pin dormant - the per-limb opt-in).
	bool GetStanceCurveValue(FName CurveName, float& OutValue) const;

	// Arm void fallback: sample a couple of points along [VoidTarget -> LastGrip] and sphere-trace each toward the wall;
	// outputs the nearest-to-void climbable hit, else LastGrip (grace-hold). Returns false only with nothing to hold.
	bool FindHandFallbackGrip(const FVector& VoidTarget, const FVector& LastGrip, const FVector& WallNormal,
		FVector& OutLocation, FVector& OutNormal) const;

	// Up-and-over probe (run while climbing): finds the lip (FindMantleLip), gates on its height up the wall, finds the
	// walkable top inland of it, checks the capsule fits there, and caches the landing and edge transforms. Populates
	// bMantleLedgeAvailable / MantleLandingTransformCache / MantleEdgeTransformCache.
	void RefreshMantleProbe();

	// The lip march: probes PERPENDICULAR into the frame, stepped up the wall from just under the band's min to its max
	// (MantleLipMarchStep). A steep hit is still the face; a walkable hit or a miss is past the lip. The lip sits above the
	// highest face hit - a sharp edge (the next probe misses) or where a rounded top turns walkable (the next probe hits a
	// walkable slope) - refined by RefineSteps bisections. OutLipRise is along the wall from Feet; OutLipPoint is on the
	// surface; bOutRoundedTop says the probe past the lip hit a walkable slope rather than nothing.
	ERogueMantleLip FindMantleLip(const FVector& Feet, const FVector& WallUp, const FVector& WallNormal, float Reach, int32 RefineSteps,
		bool bDraw, float& OutLipRise, FVector& OutLipPoint, bool& bOutRoundedTop) const;

	// Precisely localizes the lip at mantle COMMIT: the lip march (FindMantleLip) on a few lateral columns, refined
	// further and averaged. Writes a feet warp transform for the "up" phase. Returns false if no column finds a lip (the
	// caller falls back to the probe's cached edge).
	bool ComputePreciseMantleEdge(FTransform& OutEdge) const;

	// Mantle-DOWN probe (run while grounded): a cheap "is there an edge?" gate (a lower-front capsule that must be
	// collision-free), then, only when armed, BACKWARD rays from out over the drop to find + validate a descendable
	// wall face below the lip, plus min-face-height / hang-fit / swing-clearance / facing checks. On full success caches
	// the two warp transforms (lip, hang) + the face normal and sets bMantleDownAvailable. Full validation each tick
	// (behind the cheap gate) so a button press only fires when it's guaranteed to succeed (Zelda-style affordance).
	void RefreshMantleDownProbe();

	// Corner probes (run each pre-sim tick while climbing): only the side the stick heads - the map's sideways lead, or the turn
	// transition's own test - since only a sideways stick can start a turn; the other side is "not probed". Rolls that side's
	// ball (ClimbBallRows) from the hand seed just as far as ReadCornerFromBall asks, then ProbeCorner. Populates
	// LeftCorner/RightCorner.
	void RefreshCornerProbes(const FMoverInputCmdContext& InputCmd);

	// THE BALL DRAWS THE LINE between a climb and a corner. Reading one side's ball from the body outward, the first stretch
	// that turns at least GetCornerMinTurnDegrees within CornerBodyWindow, starting within SearchTo (cm along the surface), is
	// the event: its bend runs from b0 (the last sample on face 1) to b1 (where the turn completes). It's a step, not a corner -
	// and nothing past a step is read - if past b1 the ball turns back by more than half of it before its contacts are
	// CornerLandingDepth off face 1's plane (3 = climbed over, up to ClimbStepOverMaxDepth deep; 14 = deeper: the dead band),
	// or if the new face has turned less than half the bend from the climb frame's face (the body's: 3). A ball that stops
	// before covering that depth offers nothing (13). Otherwise it's a corner: + inner, - outer. NeedLength asks the caller to
	// roll the ball on first.
	FClimbBallCornerReading ReadCornerFromBall(const FClimbRollingBallRow& Row, float Side, double SearchTo) const;

	// One side (Side = +1 right / -1 left) from its ball's reading: face 1 = the ball's last rest on it before the bend, face 2
	// = its first past it (contacts + surface normals); the corner line = their planes' intersection; Mid = the ball where half
	// the bend is turned, pushed out to the standoff and slid down to the body's height, then its fit. (The End waits for the
	// turn to reach the corner: FindCornerTurnEnd.)
	// bArmLimited: the corner must lie within the arm (CornerInnerArmDistance / CornerOuterArmDistance) along the surface; off
	// on a side a blocked stride heads (CornerBlockedMaxReach caps how far the reading searched instead).
	FClimbCornerProbeResult ProbeCorner(float Side, const FClimbRollingBallRow& Row, const FClimbBallCornerReading& Reading, bool bArmLimited) const;

	// STRIKE 2's END, found as the turn reaches the corner (AdvanceCornerTurn, pushing past the corner rest): a fresh ball rolled
	// along the new face from the probe's first rest on it, to where it's the end offset (CornerInner/OuterEndOffset) from the
	// corner line - pushed out to the standoff along its normal there, at Mid's height - then the capsule fit and the new face's
	// hand purchase (the grab's hand-row test). OutEnd = the pose. False if the new face ends first (it turns off by more than
	// half the corner, or the ball stops), the pose doesn't fit, or there's no hold; OutCode / OutVerdict say which.
	bool FindCornerTurnEnd(FTransform& OutEnd, uint8& OutCode, FString& OutVerdict) const;

	// The least turn a corner may have (degrees): the lower of CornerMinTurnDegrees and the map's turn limit less
	// CornerTurnMapMargin - so every crease the map stops at is one the corner can take.
	float GetCornerMinTurnDegrees() const;

	// PREDICTED CORNER PINS, set up as the turn begins (BeginCornerTurn): the clip's own corner - the walls its start and end
	// poses face, a capsule radius ahead, played from the live start - and the live one, the probe's crease. Only for a clip
	// with baked holds (URogueClimbContactBaker; the clip must be root-locked); otherwise the turn keeps the reactive pins.
	void SetupCornerTurnContactFrame(const FClimbCornerProbeResult& Corner);

	// One plant's predicted hold: where the clip holds (its landing on the UNWARPED clip at the plant time), that hold's face
	// (the clip face it lies nearer) and its place on it - distance from the corner line along the face, along the line, off
	// the face - rebuilt on the live face at the real crease, then line-traced into that face along its normal; only a hit on
	// that face counts. bReport: log and draw it (a new plant; not the same one mapped again as a moving skin carries the corner).
	FRogueCornerTurnState::FPredictedHold PredictCornerHold(int32 Limb, const FRogueClimbLimbPlant& Plant, bool bIsArm, bool bReport = true) const;

	// The corner clip's plant a limb holds at the playhead: at the corner rest every limb is planted, so it's the last plant made by
	// then (the plant nearest in time could be the next strike's, if it comes sooner than this one began); elsewhere the plant
	// nearest the playhead (the clip doesn't loop; scrubbing back resolves to the earlier one).
	const FRogueClimbLimbPlant* FindCornerTurnPlant(const FRogueClimbLimbContact& Contact, double Playhead) const;

	// Corner-turn pin for a limb the clip has baked holds for: weight = the corner clip's own stance curve at the playhead; the
	// plant it holds there (FindCornerTurnPlant); its predicted hold approached, then world-locked at PredictiveLockStanceValue if in
	// reach, released when the stance ends. A hold the climb handed over stays until its stance lets go. Over a void: a hand
	// searches back toward its last grip, a foot hangs.
	void ResolveCornerPinPredicted(FClimbLimbPin& Pin, int32 Limb, FName StanceCurveName, const FRogueClimbLimbContact& Contact,
		bool bIsArm);

	// The corner clip assigned for this corner type + side (null if none).
	UAnimSequence* GetCornerTurnAnimationFor(ERogueClimbCornerType Type, bool bRight) const;

	// Capsule pose of strike [0|1] at clip time Time: the clip's own root path from the strike start, skewed so the
	// strike ends exactly on its target. A pure function of Time (no accumulated state), so scrubbing, pausing,
	// reversing and settling all land on the same path.
	FTransform EvaluateCornerTurnStrike(int32 Strike, double Time) const;

	// Where the UNWARPED clip puts the capsule at Time, starting strike [0|1] from its start pose.
	FTransform ComputeCornerClipCapsule(int32 Strike, double Time) const;

	// The strict FACE rule the mantle probes keep: leans no more than MaxWallTiltFromVerticalDegrees either way, and isn't a
	// walkable top (steeper than MantleMaxWalkableSlopeDegrees). SteepnessDotProduct = dot(normal, up).
	bool IsSurfaceClimbable(float SteepnessDotProduct) const;

	// Grabs and new corner probes keep the wall limits. A sustained climb can also follow a continuous overhang.
	bool CanClimbCeilings() const { return bClimbCeilings && bAlignToClimbSurface; }
	bool IsClimbableLean(const FVector& Normal, bool bSustained = false) const;

	// cos(MantleMaxWalkableSlopeDegrees): a surface whose dot(normal, up) is at least this is walkable.
	float GetMantleWalkableDot() const { return FMath::Cos(FMath::DegreesToRadians(MantleMaxWalkableSlopeDegrees)); }

	// The grab's sample cutoff applies unless the sustained climb accepts all overhangs.
	bool IsTouchableSurface(const FVector& Normal) const;

	// Upward lift of the MANTLE probes while climbing (OnClimbAdditionalOffset), projected onto the given wall plane so it
	// follows the wall's up-slope instead of world up (== world up on a vertical wall). Pass the climb frame's normal.
	FVector GetClimbSampleUpBias(const FVector& PlaneNormal) const;

	// --- CLIMB SURFACE: grab, stay, the lean limits (RefreshClimbSurface; the surface map decides, the hands first) ---

	// ENTRY facing: the hand seed's wall must face the climber within this (horizontal, degrees) to grab.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "degrees"))
	float MinHorizontalDegreesToStartClimbing = 25.0f;

	// FRAMELESS climb probe reach: when a climb starts with no frame and no caches to build from (the rare hand-off without
	// either), the hand row is looked for this far ahead of the capsule centre (cm). The grab from the air doesn't use it - it
	// looks as far as GetClimbEntryProbeReach and grabs on the Mover|Climbing|Entry trigger (ClimbEntryContactGap, LeadTime, MaxGap).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm"))
	float ClimbSampleReach = 70.0f;

	// The MANTLE probes' lift up the wall while climbing (GetClimbSampleUpBias): hands reach high, legs curl.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm"))
	float OnClimbAdditionalOffset = 20.0f;

	// While climbing, tilt the capsule (and thus the mesh + detection) to lie against the surface: its up-axis
	// follows the wall's up-slope, its forward faces into the wall. On a vertical wall this is a no-op; on a
	// slanted wall it reads far better than standing bolt-upright. Toggle off to keep the old world-vertical pose.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection")
	bool bAlignToClimbSurface = true;

	// HAND PURCHASE: the hand row's cells within this of the body's column (cm along the surface) are the hands' holds.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbHandWindowHalfWidth = 35.0f;

	// THE LIP: with no wall at the idle hands' height, the hand row looks lower - up to this far (cm) - for the highest wall
	// below it, and the hands hold that edge: a hang at a ledge (the mantle down's hand-off), a grab at a wall's top, the top
	// of a climb a moment longer (more time for the mantle up). 0 = the hands hold only at their idle height.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbHandRowLipSearch = 30.0f;

	// Holds the hand row needs to GRAB ON and STAY ON (CanClimbNow). 1 = a single handhold is enough to cling.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ClampMin = "1"))
	int32 ClimbHandRowMinCells = 1;

	// Holds the hand row needs to MOVE (CanMoveWhileClimbing); below it a single handhold reads as an idle cling (the climb
	// mode zeros the along-wall intent). Keep >= ClimbHandRowMinCells.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ClampMin = "1"))
	int32 ClimbHandRowMinCellsToMove = 2;

	// The corner probe's SAME FACE test: a hit within this of the climb frame's normal is the same face (degrees).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "degrees"))
	float MaxClimbNormalDeviationDegrees = 35.0f;

	// The grab and corner probe's overhang limit, and the mantle's strict face rule (both ways).
	// Also limits the body and stride when ceiling climbing is disabled.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "89.0"))
	float MaxWallTiltFromVerticalDegrees = 40.0f;

	// Per-sample cutoff for grabs, corners and climbs without ceiling support.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "90.0"))
	float ClimbSurfaceCeilingDegrees = 80.0f;

	// An attached, surface-aligned climber may follow a continuous overhang all the way around.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Ceiling")
	bool bClimbCeilings = true;

	// Release the feet on ceiling entry. Once suspended, all travel uses short hand-over-hand steps.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|Ceiling", meta = (EditCondition = "bClimbCeilings && bDeadHang"))
	bool bClimbSuspendedIdle = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mover|Climbing|Ceiling", meta = (EditCondition = "bClimbCeilings && bDeadHang && bClimbSuspendedIdle"))
	FClimbHangSettings HangClimb;

	// Within this angle of a flat underside the climber keeps its heading. Leave beyond slope + hysteresis.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Ceiling", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "89.0"))
	float ClimbCeilingSlopeDegrees = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Ceiling", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "30.0"))
	float ClimbCeilingHysteresisDegrees = 5.0f;

	// FIT TOLERANCE for the climb's capsule fits (the grab, the stride check, the mantle up's landing, the mantle down's
	// corridor): the test capsule shrinks by this (cm), so a minor penetration the move resolves on its own still fits. The real
	// capsule keeps its size. With a climb capsule thinner than the standoff (ClimbCapsuleRadius < ClimbWallStandoff) the body
	// already sits clear of a flat wall, so this can be small. (The corner turn's poses test the real capsule instead.)
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbFitSkin = 3.0f;

	// THE STANDOFF: how far the capsule centre is held off the wall while climbing (cm) - where the climb clips have the wall
	// (their hands and feet land there). 0 = the walking capsule radius (the body just touching). Used everywhere the climb
	// places the body against a wall (GetClimbStandoff). Keep it >= ClimbCapsuleRadius, or the collision capsule is held inside
	// the wall.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbWallStandoff = 0.0f;

	// THE CLIMB CAPSULE: the capsule's radius while in any climb mode (cm) - about the torso, not the walking body's swinging
	// arms. Smaller than the standoff, it sits clear of a flat wall (no grinding, no snagging after a corner turn). It grows back
	// to the walking radius once out of the climb, where that fits. Projectiles hit the mesh's physics asset, not the capsule,
	// so this doesn't change what can hit the climber. 0 = keep the walking radius.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbCapsuleRadius = 25.0f;

	// THE CLIMB CAPSULE's half height in any climb mode (cm; at least its radius, at most the walking half height). It shrinks
	// round the capsule's centre - the body and the mesh stay put, both ends come in - and grows back to the walking half height
	// once out of the climb, where that fits: where the mesh stands, or else moved out of what it overlaps (a floor the legs
	// dipped into, a slab's foot) by the smallest push that frees it, eased (ClimbVisualEaseHalfLife). Every climb fit (the grab, the stride check, the corner turn's
	// poses, the mantles) and the step clearance's footprint use it. 0 = keep the walking half height.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbCapsuleHalfHeight = 0.0f;

	// THE CLIMB CAPSULE's vertical offset in any climb mode (cm, along the capsule's up; + = up). The walking capsule is centred
	// at the pelvis; this moves the short climb capsule up onto the TORSO - the rigid part, the one the braced climb poses
	// carry, the arms and legs folded round it and left to the IK. The capsule moves, the mesh doesn't (it hangs that much
	// lower on the capsule), and it's undone on leaving the climb. Clamped to keep the climb capsule inside the walking
	// capsule's height span (+-(walking half height - ClimbCapsuleHalfHeight)) - so it needs a ClimbCapsuleHalfHeight below
	// the walking one to have any room. The climb's distances from the body (the surface map's rows, its seed-row fallbacks)
	// stay measured from the walking body's centre, so they keep their tuning.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm"))
	float ClimbCapsuleVerticalOffset = 0.0f;

	// THE ROOT EASE: the half-life (s) over which the mesh and the camera catch up with a jump of the capsule they shouldn't
	// show - the capsule's orientation snapping to the wall on the grab and back upright on letting go (the mesh turns from its
	// old rotation round the capsule's centre), the walking capsule pushed out of a floor or a wall on growing back, and the
	// camera's share of the climb's vertical offset. Collision is unaffected: only the mesh and the camera boom are offset. Like
	// inertialization, for the root. 0 = off (they jump with the capsule).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbVisualEaseHalfLife = 0.08f;

	// THE CAMERA while the climb capsule carries its vertical offset (ClimbCapsuleVerticalOffset): off = the camera boom rises
	// with the capsule, eased (ClimbVisualEaseHalfLife); on = it stays at the walking body's centre, as if there were no offset.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection")
	bool bClimbCameraKeepsWalkingHeight = false;

	// STRIDE CHECK: the most the frame may turn between the body now and the stride's destination (degrees; 0 = off, the
	// default). Off because the map already draws the line: a bend it marches across is climbed, one it stops at is a corner.
	// A per-stride turn limit would also block a smooth cylinder - one ~90 cm strike round a 75 cm radius turns ~69 degrees.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbStrideMaxTurnDegrees = 0.0f;

	// STRIDE CHECK: how far the destination lies (cm along the surface) when the clip can't say - no baked holds or no
	// ClimbDistance curve - and how far the body moves before a clip without strike-end markers is checked again.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Detection", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbStrideFallbackDistance = 40.0f;

	// --- Per-foot IK probe (foothold detection) ---
	// Each foot sphere-sweeps from its animated bone toward the dominant plane to find a reachable foothold; the hit
	// decides plant vs hang PER FOOT (independent of the coverage grid's leg rows).

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK")
	FName LeftFootSocketName = FName("foot_l");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK")
	FName RightFootSocketName = FName("foot_r");

	// Sphere radius of the foothold probe - the search tolerance around the foot.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeRadius = 12.0f;

	// How far toward the wall (from the backed-off origin) a foot may reach and still count as planted - the IK
	// reachability range. Beyond this the foot hangs/tucks.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeReach = 45.0f;

	// How far to back the sweep origin OFF the wall (along the plane normal) so it starts in free space in front of the face.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeBackoff = 25.0f;

	// Hysteresis (Schmitt trigger): while a foot is already PLANTED its foothold search widens by this - on both the
	// sphere radius and the reach - so it takes a clearly-gone foothold to flip to hanging. Harder to release than to
	// acquire, which stops the plant/hang flicker at ledge edges. 0 = no hysteresis.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeReleaseHysteresis = 15.0f;

	// Idle latch: when the climb move push (GetClimbMoveSpeedFraction) is at or below this, movement counts as idle and a
	// hanging foot is NOT allowed to re-plant - so a foot at an edge settles into a stationary dangle instead of
	// flickering plant<->hang (that oscillation is only visible at idle). Above it (moving) feet re-plant normally.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FootPlantIdleInputDeadzone = 0.05f;

	// Temporal debounce: once a foot's plant<->hang state flips, it must hold the new state for this long before it may
	// flip again. Stops the plant/hang state switching too frequently at a ledge edge (a time rule, complementing the
	// position-based idle latch and release hysteresis above). 0 = off.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|FootIK", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float FootHangCooldownSeconds = 0.12f;

	// A HANGING foot (its probe found no foothold) lets go: its pin releases - no approach, no lock, no idle retreat, counted
	// as swinging by the weight shift - and its IK weight fades out at this rate, with the pin's HangAlpha fading in and its
	// WarpWeight out alongside (1/s, exponential: ~95% in 3/speed s). Match it to the AnimBP's per-leg hang blend, or drive
	// that blend by HangAlpha. 0 = instant.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|FootIK", meta = (ClampMin = "0.0"))
	float FootHangBlendSpeed = 10.0f;

	// --- Per-hand grip probe (sweep params for a hand's contact trace) ---
	// A hand's grip is found by sweeping toward the wall: from the baked landing's anchor (predictive climb) or the live hand
	// bone (corner turn). These tune that sweep; it also backs the arm edge-search fallback.

	// Sphere radius of the hand-grip probe (search tolerance around the anchor).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|HandIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float HandProbeRadius = 12.0f;

	// How far toward the wall (from the backed-off origin) to search for the grip.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|HandIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float HandProbeReach = 40.0f;

	// How far to back the sweep origin OFF the wall (along the plane normal) so it starts in free space in front of the face.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|HandIK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float HandProbeBackoff = 25.0f;

	// --- Per-limb stance pins (Control Rig plant/grip IK) ---
	// Each limb is pinned to the wall during its authored STANCE (holding) curve window and released during swing, so the
	// contact is world-locked (no slide) while the body climbs free. A per-clip float curve (0..1) per limb drives it; an
	// ABSENT curve leaves that limb's pin dormant (weight 0, no change), so you can author + enable this one limb at a time.

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName LeftFootStanceCurveName = FName("Stance_FootL");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName RightFootStanceCurveName = FName("Stance_FootR");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName LeftHandStanceCurveName = FName("Stance_HandL");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName RightHandStanceCurveName = FName("Stance_HandR");

	// Live hand bones the corner-turn pins trace from, so a hand pins where the corner CLIP reached (the corner clips carry
	// no baked contacts). The feet trace from LeftFootSocketName / RightFootSocketName the same way.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName LeftHandSocketName = FName("hand_l");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName RightHandSocketName = FName("hand_r");

	// Stance-curve value above which a limb counts as "holding" (fires the commit that establishes the world pin).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LimbStanceThreshold = 0.5f;

	// A limb whose NEW grip (the new clip's plant on a clip switch; its idle grip in the idle retreat) is within this of its
	// current one keeps the current one - a hop that short just looks restless.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Placement", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float LimbRegripMinDistance = 8.0f;

	// How far the pinned contact is held OFF the wall surface, along the surface normal (the "lip" standoff) - hand/foot
	// thickness, or a grip that stands proud of the face. Applied to the Control Rig target (LocalLocation) each tick from
	// the raw on-surface pin, so it never accumulates on a held pin. 0 = flush on the surface.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Placement", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float LimbPinSurfaceOffset = 2.0f;

	// IK FOLLOW - how fast the limb IK reaches what the climb asks for: ONE rate for both the IK target (where) and the IK
	// weight (how much - it chases the destination clip's stance curve). Exponential: each tick closes FollowSpeed x dt of the
	// remaining gap - ~63% after 1/speed s, ~95% after 3/speed s (15 -> 0.2 s). 0 = no smoothing (raw target and curve).
	// The target is followed in the body's frame while APPROACHING a plant (it rides with the body, so the body's travel adds
	// no lag) and in world while HELD (a held pin doesn't move, so a settled plant gets none): only real jumps are eased - an
	// acquire, a relocation, a direction change. A limb that was invisible last tick (weight 0) starts AT its target, never from
	// a stale point. Inside a blendspace clip-switch window both use that window's rate instead (bClipSwitchBlend). Lock and
	// release use the RAW stance value, so pin timing is unaffected. A re-grip arc replaces the target follow while in flight.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Follow", meta = (ClampMin = "0.0"))
	float LimbIKFollowSpeed = 15.0f;

	// --- Predictive limb IK (the sustained climb; consumes the baked URogueClimbContactMetaData) ---

	// The climb blendspace asset (the same one dragged into the AnimBP). The component queries it with the blend input it
	// already drives (GetClimbMoveIntent) to find the dominant climb clip, so it can read that clip's baked limb-contact
	// metadata - NO AnimBP plumbing needed. Required for limb IK while moving: null = no destination clip, so the moving
	// limbs stay dormant (IK weight 0, the clip plays as authored).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	TObjectPtr<UBlendSpace> ClimbBlendSpace;

	// Optional idle cling clip (your "climb idle" state's pose), BAKED like the move clips (flat 1.0 stance -> the baker's
	// always-planted fallback gives one landing per limb = the authored cling grips). When set, while IDLE the limbs settle
	// to these authored grips (its flat stance drives W=1) instead of holding wherever they last gripped. Null -> idle HOLDS
	// the last pins (the simpler behavior). Must be baked AND must carry the ClimbPhase curve (the baker stamps both).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	TObjectPtr<UAnimSequence> ClimbIdleClip;

	// STAGED idle retreat (needs ClimbIdleClip). On returning to idle, a limb caught mid-swing retreats to its idle grip
	// immediately, but limbs that were GRIPPING HOLD their move grips - so a quick resume is seamless. Only after the body has
	// been idle this long (no move input, else it wouldn't still be idle) do the gripping limbs ALSO retreat to the authored
	// idle pose - SEQUENCED (the knobs below), never all at once. 0 = start the sequence as soon as idle begins.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|IdleRetreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatDelaySeconds = 0.5f;

	// --- Idle-retreat SEQUENCER (the committed-idle retreat above) ---
	// The gripping limbs retreat to their idle grips in a sequence that never moves both hands or both feet together: a
	// CONTRALATERAL pair (a hand + the opposite foot) when both of that diagonal need to move - the other diagonal stays
	// planted as a stable support - otherwise one limb at a time. Most-displaced step first (a pair counts its sum); each
	// step waits for its limbs to ARRIVE before the next starts. A limb within LimbRegripMinDistance of its idle grip stays put.

	// Within a pair, the follower releases this long after the lead - overlapping, but never simultaneous.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|IdleRetreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatPairStagger = 0.1f;

	// Within a pair: true = the HAND leads; false = the more-displaced limb leads.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|IdleRetreat")
	bool bIdleRetreatPairHandLeads = true;

	// Pause between a step's limbs arriving and the next step starting. 0 = start the next step on arrival.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|IdleRetreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatStepGap = 0.05f;

	// Safety: a step that hasn't arrived this long after it started moves on anyway, so the sequence can't stall. Keep it
	// above the longest swing (distance / RegripSwingSpeed), or the next step starts while a limb is still travelling.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|IdleRetreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatStepTimeout = 2.0f;

	// REACH LEASH (every climbing context: moving, idle, corner turn) - a limb is never left out of reach. A pinned target -
	// or one still fading out on its frozen grip after a clip switch - farther from its root (shoulder / hip, live pose) than
	// the limb's span at LimbLeashMaxMidAngle - or than its distance when first held, for a hold the
	// clip placed farther (up to the full reach) - is dragged by exactly the excess: along the clip's line (the climb push on
	// the wall) the shorter way, else to the nearest spot back in reach, on the surface map when it can (curves are followed),
	// then re-traced onto the real surface. It reads as the body dragging a hand that won't let go, never pulling it
	// straight. No speed: the pin moves only while, and as fast as, the body pulls it.
	// AT IDLE the drag only bridges a wait: a dragged limb joins the idle retreat's re-grip queue (the next plan, built by
	// the usual rule once the running one ends), and the leash holds it at the limit until its step - so a hold a moving
	// skin keeps pulling away (a giant stretching) doesn't skate. While moving the drag lasts until the clip swings the limb.
	// Only a pinned limb it can't keep on its face (the face has no reachable point left, or that point is off the surface -
	// past an edge) lets go: the climb re-grips it on the arc onto the current plant; the corner turn holds it (the reach cap
	// bends it) until the corner clip's stance ends, or - at the corner rest, where it never does - until its step in the
	// re-grip queue. Replaces the over-extension release, the idle reach slide and the old
	// body-travel break distance. Off = pins hold wherever they are (the reach cap still bends an out-of-reach limb).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Reach")
	bool bLimbReachLeash = true;

	// REACH LIMITS ARE MID-JOINT ANGLES: the interior elbow / knee angle at the limit (180 = straight), like the solver's
	// MinMidAngle on the folded side. Each converts to a distance per limb with the law of cosines on that limb's own upper /
	// lower bone lengths (GetLimbReachRatioForMidAngle) - the span grows very slowly near straight (sin(theta/2) for equal
	// bones: 128 deg is already 90% of the reach), so an angle is what reads on screen.
	// The leash's limit: how far a held limb may open before the body drags its hold. At or below the reach cap's
	// LimbReachSoftStartMidAngle, the cap never touches a pinned limb.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Reach", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bLimbReachLeash"))
	float LimbLeashMaxMidAngle = 128.0f;

	// REACH CAP (visual; every IK target - climb, re-grip swing, corner turn). The target handed to the Control Rig never
	// sits farther from the limb's root than the span at LimbReachLimitMidAngle: below the span at LimbReachSoftStartMidAngle
	// it's untouched, beyond it the distance compresses smoothly (exponential ease - position and velocity stay continuous)
	// toward the limit and never passes it. An out-of-reach target - the start of a release swing, a clip-switch ease, a
	// stranded pin - then reads as "reaching toward it, still bent" instead of a locked-straight / stretched limb, and the cap
	// lets go by itself as the target comes back in reach. Pins and the spring keep the REAL target. With the leash on, pinned
	// targets stay below the cap, so it mostly catches targets still approaching a plant and a limb the leash couldn't keep on
	// its face. Put SoftStart at/above the extension your clips author at a plant, so normal plants stay exact. The dead hang's
	// held hands are exempt (their drop keeps them within their leash limit).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Reach")
	bool bCapLimbReach = true;

	// Mid-joint angle where the cap starts easing (keep it >= LimbLeashMaxMidAngle).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Reach", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bCapLimbReach"))
	float LimbReachSoftStartMidAngle = 128.0f;

	// The hard ceiling, as a mid-joint angle. At/below SoftStart = a plain hard cap at this angle.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Reach", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bCapLimbReach"))
	float LimbReachLimitMidAngle = 144.0f;

	// Limb roots for the reach measure (the chain's first joint). Hands measure to Left/RightHandSocketName (the palm
	// contact); feet to the tips below (the ball - where the foot pins aim - not the ankle).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Reach")
	FName LeftHandRootBoneName = FName("upperarm_l");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Reach")
	FName RightHandRootBoneName = FName("upperarm_r");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Reach")
	FName LeftFootRootBoneName = FName("thigh_l");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Reach")
	FName RightFootRootBoneName = FName("thigh_r");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Reach")
	FName LeftFootReachTipName = FName("ball_l");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Reach")
	FName RightFootReachTipName = FName("ball_r");

	// --- LIMB IK COLLIDERS (for the Control Rig's Climb Limb IK node, FRigUnit_RogueClimbLimbIK) ---
	// The climb wall as mesh-space half-spaces the knees/elbows keep clear of (ClimbLimbIKPlanes -> the node's Planes pin).
	// Sustained climb: the dominant plane. Inner corner turn: both faces (the free space is in front of both). Outer corner
	// turn / off the wall: none - around a convex edge the old face's plane runs through open air. A plane is the baseline
	// for flat walls; bumps and holes need world probes (not yet).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Colliders")
	bool bPublishLimbIKWallPlanes = true;

	// How far the knee/elbow joint's CENTRE must stay off the wall surface: the joint's own thickness plus a little air.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|Colliders", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bPublishLimbIKWallPlanes"))
	float LimbIKWallMargin = 8.0f;

	// --- CLIMB SURFACE MAP (ClimbSurfaceMap; Docs/climb/surface-warp.md) ---
	// THE climb's description of the wall over the whole reach area, rebuilt every climbing tick (and as a hand-row probe off
	// the wall) and MARCHED along the surface from two seed rows - the hands, then the feet - every other cell stepped to one
	// spacing along the surface from a neighbour, so the grid wraps round a curve (a cylinder's sides) and cells stay one
	// spacing apart ON the surface. Each cell records the surface point, normal and lean. The clips are authored on a flat wall,
	// so this is what the pose gets warped onto - and what the frame, the gates, the stride check and the corner probe read.
	// Columns run across, rows along the wall's up (gravity flattened onto it).

	// Cells across (sideways). Cost = ~2 line traces per cell per climbing tick.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ClampMin = "2", ClampMax = "32"))
	int32 ClimbSurfaceMapColumns = 7;

	// Cells along the wall's up.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ClampMin = "2", ClampMax = "32"))
	int32 ClimbSurfaceMapRows = 9;

	// How far to each side of the capsule centre the map reaches (cm, along the surface) - cover a sideways reach.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbSurfaceMapHalfWidth = 70.0f;

	// Lowest and highest rows, along the wall's up from the walking body's centre (the capsule centre less ClimbCapsuleVerticalOffset;
	// cm, along the surface) - below the feet to above the hands' reach.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "cm"))
	float ClimbSurfaceMapBottom = -110.0f;

	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "cm"))
	float ClimbSurfaceMapTop = 90.0f;

	// THE MOVE'S LEAD: how far past the limbs' holds the map reaches toward the stick (cm, along the surface) - past the hands'
	// going up, the feet's going down, the outermost limb's sideways (MakeClimbMapShape). The next strike's holds and the body
	// there are read within it: the stride check looks no farther ahead, and checks again as each hand lets go. The map is built
	// round the body every tick, so it needn't see a whole stride ahead; the corner and mantle probes trace on their own.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbSurfaceMapMoveLead = 70.0f;

	// The START trace (the one cell traced straight into the wall; the rest are marched) begins this far IN FRONT of the
	// plane (cm) - past anything that bulges toward the climber (a hold), so it begins in free space.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbSurfaceMapFrontReach = 40.0f;

	// ...and looks this far BEHIND the plane (cm). Deeper = no wall at that cell (the next one nearest the body is tried).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbSurfaceMapBackReach = 80.0f;

	// A march step whose surface normal turns more than this from the cell it left (degrees) is an edge or a corner, not a
	// curve: the march stops there. Round a cylinder of radius R one cell turns by spacing / R radians (a 23 cm spacing on a
	// 75 cm radius: ~18 degrees). A sharp outer edge is never crossed anyway (its far side runs parallel to the step's down
	// trace); this limit is for inner corners and tight bends.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ForceUnits = "deg", ClampMin = "1.0", ClampMax = "89.0"))
	float ClimbSurfaceMapMaxTurnPerCell = 50.0f;

	// SNAP RADIUS, in cells (one cell ~24 cm with the defaults): a warped point (the pose warp, a planned hold) past the wall's
	// edge moves onto the surface it finds within this, and the warp fades out as that surface gets farther - full up to half
	// of it, none at all of it. Beyond it (a foot dangling over a void) nothing is warped: the clip's pose stays.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ClampMin = "0.25", ClampMax = "4.0"))
	float ClimbSurfaceMapSnapCells = 1.0f;

	// PINS THROUGH THE MAP: each baked hold is warped onto the real surface (same (u, v) and clearance, measured from the
	// surface there) and kept within the leash's reach of the limb's root before the confirming trace - which then runs along
	// the local normal. So a pin lands where the warped swing arrives. Off = the flat-wall anchor traced along the plane normal.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap")
	bool bPlacePinsThroughSurfaceMap = true;

	// SURFACE WARP of the pose (the Control Rig's Climb Surface Warp node, before the Climb Limb IK): publishes
	// ClimbSurfaceWarpWeight - eased to 1 while climbing with a map, back to 0 otherwise (the last map is kept meanwhile, so the
	// warp fades out instead of dropping). Off = weight 0, the pose isn't warped.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap")
	bool bClimbSurfaceWarp = true;

	// How fast ClimbSurfaceWarpWeight eases in and out (1/s, exponential: ~95% in 3/speed s). 0 = instant.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap", meta = (ClampMin = "0.0", EditCondition = "bClimbSurfaceWarp"))
	float ClimbSurfaceWarpBlendSpeed = 8.0f;

	// --- SEED ROWS + CLIMB FRAME ---
	// The map grows from two rows of the wall: the HAND row (where the idle hands hold) is traced first and marched over every
	// cell it can reach; the FEET row (where the idle feet stand) only fills what the hands can't reach - past a ledge or a gap.
	// Their heights come from ClimbIdleClip's baked holds (the average of the two hands / the two feet, from the capsule centre
	// along the wall's up). These are the fallback without contact data, from the walking body's centre (the capsule centre less
	// ClimbCapsuleVerticalOffset). Keep both inside ClimbSurfaceMapBottom..Top: a row
	// outside the map is traced at the map's edge row instead (logged once).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame", meta = (ForceUnits = "cm"))
	float ClimbHandRowFallbackHeight = 80.0f;

	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame", meta = (ForceUnits = "cm"))
	float ClimbFeetRowFallbackHeight = -90.0f;

	// Each seed row is traced at the body's column first, then this many columns to either side (nearest first) until one hits.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame", meta = (ClampMin = "0", ClampMax = "4"))
	int32 ClimbSurfaceMapSeedSideCells = 1;

	// The climb frame's NORMAL is the map's normals sampled down a strip from the feet row to the hand row (the whole body,
	// so the capsule's tilt fits hands and feet), weighted by how much surface is under each sample. How far to either side of
	// the body's column the strip reaches (cm along the surface): 0 = the body's column only; wider = calmer on faceted rock,
	// but near an inner corner the side wall starts to tilt the frame.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbFrameStripHalfWidth = 0.0f;

	// Smoothing on the frame's normal (1/s, exponential; 0 = raw). The strip average already calms a smooth surface; this is
	// for faceted meshes - and every bit of it is lag on a curve (the grid's plane ran at 10).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame", meta = (ClampMin = "0.0"))
	float ClimbFrameNormalSmoothingSpeed = 20.0f;

	// NORMALS FROM THE SURFACE'S SHAPE (FClimbSurfaceMap::SampleShapeNormal) for the climb frame (the strip - and so the stride
	// check's destination frame) and the move direction: the cross product of the map's neighbouring points, instead of the
	// normal of the triangle each trace hit. On a faceted mesh (UE's cylinder has 32 sides: 11.25 deg each) the traced normal
	// stays put across a facet and jumps at its edge - the frame stepped, flipped back and forth at each edge for a few ticks,
	// and the body, the map and the limbs shook. Shape normals turn smoothly; on a flat wall they're the face's normal. Holds
	// and pins keep the traced normal (the real contact). Off = the traced normals.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame")
	bool bClimbFrameShapeNormals = true;

	// MOVE DIRECTION along the surface: the body moves along the surface's tangent this far ahead of it in the stick's direction
	// (cm along the surface). 0 = the tangent right at the body: follows a smooth curve exactly (the standoff fixes the tiny
	// per-tick drift). More = turns into a bend early - useful at a crease, but on a convex curve of radius R it aims
	// ~Lookahead / R radians into the wall (the collision and the standoff absorb it, at the cost of grinding on tight curves).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|SurfaceMap|Frame", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbMoveLookahead = 5.0f;

	// --- RE-GRIP SWING (how a limb travels from one grip to another - every lock-to-lock move: an idle-retreat step, a
	// clip-switch re-grip, the reach leash's last resort) ---
	// A re-gripping limb is carried along a cubic Bezier - straight up off its grip (along the surface normal), across, and
	// straight down onto the new grip: the procedural "step" of spider/creature rigs - instead of sliding along the wall.

	// Off = the limb-IK spring slides the target along the wall to the new grip instead (no lift, no peel).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing")
	bool bRegripArc = true;

	// Arc OFF only: a re-gripping limb has ARRIVED once its spring-eased IK target is within this of the new grip (the move
	// is then the IK follow sliding the target across; LimbIKFollowSpeed sets how long it takes).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ForceUnits = "cm", ClampMin = "0.1", EditCondition = "!bRegripArc"))
	float RegripArrivalTolerance = 2.0f;

	// Travel speed: a swing lasts its distance / this, but at least RegripSwingMinDuration.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ForceUnits = "cm/s", ClampMin = "1.0", EditCondition = "bRegripArc"))
	float RegripSwingSpeed = 100.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ForceUnits = "s", ClampMin = "0.01", EditCondition = "bRegripArc"))
	float RegripSwingMinDuration = 0.3f;

	// Peak lift off the wall, as a fraction of the swing distance (a short re-grip barely hops, a long one arcs), capped at
	// RegripSwingMaxLift.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ClampMin = "0.0", EditCondition = "bRegripArc"))
	float RegripSwingLiftRatio = 0.3f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bRegripArc"))
	float RegripSwingMaxLift = 15.0f;

	// Optional timing profile along the arc (X = time 0..1, Y = progress 0..1, should start at 0 and end at 1). Empty = a
	// smoothstep ease-in/out. Shape it for a quick lift and a soft set-down: steep at the start, flattening into the end.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (EditCondition = "bRegripArc"))
	TObjectPtr<UCurveFloat> RegripSwingProfile;

	// Effector PEEL during a swing: the published normal (what the Control Rig orients the hand/foot from) leans toward the
	// in-plane "away from the body" direction and back, tracking the lift (0 on both grips, peak mid-swing). With the palm/
	// sole laid across the normal, the edge nearest the body comes off first and the far edge (fingertips/toes) leaves last
	// and lands first. Negative flips it; 0 = no peel.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ForceUnits = "deg", ClampMin = "-90.0", ClampMax = "90.0", EditCondition = "bRegripArc"))
	float RegripHandPeelAngle = 25.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|RegripSwing", meta = (ForceUnits = "deg", ClampMin = "-90.0", ClampMax = "90.0", EditCondition = "bRegripArc"))
	float RegripFootPeelAngle = 15.0f;

	// --- Idle-retreat WEIGHT SHIFT (the body moves onto the remaining holds; RefreshClimbWeightShift) ---
	// While the sequencer has a limb UNLOADED (from its step's start until it lands), the pelvis shifts toward the centroid
	// of the limbs still bearing weight, the hips press in when a hand lets go, and the chest tilts/leans with it. Published
	// as ClimbBodyShift + ClimbChestRotation (mesh space) for the Control Rig: offset `pelvis`, then rotate the spine, BEFORE
	// the limb IK - the planted limbs, world-locked, bend to absorb it. Zero at rest. EditAnywhere: tweakable live in PIE.

	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift")
	bool bIdleWeightShift = true;

	// The body shifts by (load-bearing centroid - all-four centroid) x these, split along the wall: sideways (horizontal) and
	// up/down (gravity flattened onto the wall). A single limb lifting shifts toward the other three; a diagonal pair barely
	// shifts (the support diagonal runs through the body's centre).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftLateralGain = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftVerticalGain = 0.3f;

	// Cap on the along-wall shift. Keep it small: two-bone IK can't stretch, so a planted limb would pull off its hold.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftMaxDistance = 8.0f;

	// Hips pressed toward the wall while a HAND is unloaded (keeps the weight on the feet). Separate from the cap above.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftHipInDepth = 3.0f;

	// Hip-in fades out as the wall leans back into a slab (climbers stand OFF a slab): full on vertical/overhang, zero once
	// the wall leans back this far.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "deg", ClampMin = "1.0", ClampMax = "90.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftHipInSlabFadeAngle = 30.0f;

	// The step's limbs unload at its start; they LIFT this much later, so the body is already moving. 0 = lift at once (the
	// body then shifts during the swing).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "s", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftLead = 0.12f;

	// Critically damped smoothing of the shift (no overshoot): ~60% of the way after this long, ~90% after twice it.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "s", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftSmoothingTime = 0.12f;

	// Speed cap on the shift (incl. hip-in; the chest follows the shift, so its rotation rate is capped with it). The
	// smoothing alone can move fast when the target jumps far - crossed limbs put the load centroid well across, and the
	// next step can swing it to the other side. 0 = uncapped.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "cm/s", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftMaxSpeed = 25.0f;

	// Chest (a): sideways tilt toward the supporting side - the chest's top swings toward the sideways shift. 0 = off.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (EditCondition = "bIdleWeightShift"))
	float WeightShiftChestTiltPerCm = 1.0f;

	// Chest (b): lean back as the hips press in, sized to keep the shoulders where they were (atan(hip-in / shoulder
	// height)) so the planted arms are unaffected. 1 = that exact counter, 0 = off.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftChestLeanScale = 1.0f;

	// Pelvis-to-shoulder distance, for sizing the lean-back.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|WeightShift", meta = (ForceUnits = "cm", ClampMin = "1.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftShoulderHeight = 50.0f;

	// --- DEAD HANG (RefreshDeadHang) ---
	// Both feet hanging and no input: the body hangs from the pinned hands - it moves to the LOWEST spot where both arms are
	// within the hands' leash limit (at DeadHangLeashMaxMidAngle) and the shoulders stay clear of the wall, i.e. it swings in
	// under the hands and sinks until the first arm straightens. Presentation only: the offset is added to ClimbBodyShift (the
	// rig's pelvis offset) - the capsule and the coverage grid never move. While fully hanging there's no idle retreat, and a
	// hand caught mid-swing goes back to its last grip. Publishes DeadHangAlpha.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|DeadHang")
	bool bDeadHang = true;

	// How long the full hang must sit with no input before the body starts to sink.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|DeadHang", meta = (ForceUnits = "s", ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangDelaySeconds = 0.3f;

	// How fast DeadHangAlpha (and with it the drop) eases in and back out (1/s, exponential: ~95% in 3/speed s). Out is
	// faster: input should pull the body back up promptly. 0 = instant.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|DeadHang", meta = (ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangBlendInSpeed = 4.0f;

	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|DeadHang", meta = (ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangBlendOutSpeed = 10.0f;

	// The HANDS' leash limit while the dead hang holds them, as a mid-joint angle (180 = straight): the leash limit eases from
	// LimbLeashMaxMidAngle to this with DeadHangAlpha, and the body settles where both arms are within it. 164 = ~16 deg of
	// elbow bend (~99% of the reach) - nearly straight arms.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|DeadHang", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bDeadHang"))
	float DeadHangLeashMaxMidAngle = 164.0f;

	// As the body swings in under the hands, the shoulder joints stay at least this far in front of the wall the hands are on
	// (cm) - roughly the shoulder joint to the front of the chest, so the torso rests against the face instead of entering it.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|DeadHang", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangShoulderClearance = 15.0f;

	// Stance-curve value at/above which a predictive approach WORLD-LOCKS (the plant). Below it the destination re-resolves
	// each frame against the live root (folding in the body's travel - no fall-short); at/above it the pin freezes in world.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Placement", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PredictiveLockStanceValue = 0.95f;

	// --- CLIMB ENTRY (the grab from the air: approach + brace, then the limb IK arms; see BeginClimbEntry) ---

	// APPROACH: the body keeps the jump's speed toward the wall into the climb - but at least this (cm/s): a slow or sideways
	// grab is pushed in at this speed, a grab moving away from the wall too. It lands exactly on the standoff, never overshoots.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "cm/s", ClampMin = "1.0"))
	float ClimbEntryMinApproachSpeed = 150.0f;

	// APPROACH: the most of the jump's speed toward the wall that's kept (cm/s) - a sprint-jump slams in otherwise. 0 = no cap.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "cm/s", ClampMin = "0.0"))
	float ClimbEntryMaxApproachSpeed = 0.0f;

	// ARRIVED: the approach is over once the capsule is within this of its standoff from the wall (cm).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "cm", ClampMin = "0.1"))
	float ClimbEntryArriveTolerance = 1.0f;

	// THE GRAB'S TRIGGER - WHEN, not whether. The hand-row probe finds the wall far out (GetClimbEntryProbeReach), every gate
	// judges it (facing, the stick, the frame's lean, the holds), but the grab waits for the BODY: until then the jump flies on
	// its own arc, so the entry's driven approach only closes the last of the gap. The gap: ComputeClimbEntryGap (the capsule's
	// nearest point to the climb frame's plane; 0 = touching, at any lean).
	// TOUCHING: the grab fires once the gap is within this (cm), however slowly the body moves - a jump straight up against
	// the wall, a drift into it.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbEntryContactGap = 10.0f;

	// ARRIVING: ... or once the body will close the gap within this (s) at its speed toward the wall (along the frame's normal) -
	// a fast jump starts the brace a moment before it lands. 0 = touching only.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbEntryLeadTime = 0.15f;

	// ... but never from farther than this (cm): a sprint jump doesn't grab from across the room. It also sizes how far the
	// probe looks (GetClimbEntryProbeReach).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbEntryMaxGap = 40.0f;

	// THE POSE, from the AnimBP: a curve that is 1 on what the climb plays while it braces (the climb idle) and absent from
	// everything else - its value in the final pose is then the climb branch's blend weight, whatever blends it in (a Blend
	// Poses by Bool, a state machine). The limb IK arms once it reaches ClimbEntryIKPoseWeight. The idle's own stance curves
	// (baked at a flat 1) qualify; a dedicated curve on every climb clip is sturdier. None, or not on the pose = ClimbEntryIKDelay.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry")
	FName ClimbEntryPoseCurveName = FName("Stance_HandL");

	// The pose curve's value at which the limb IK arms (0..1): 0.67 is 0.2 s into a linear 0.3 s blend. A gate, not a
	// multiplier - the AnimBP's blend already scales what the IK shows.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ClimbEntryIKPoseWeight = 0.67f;

	// THE POSE, by time - the fallback: the limb IK waits this long after the grab (s) when the pose curve isn't on the pose (or
	// none is named). Set it a little under the AnimBP's blend into the climb.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbEntryIKDelay = 0.2f;

	// INPUT DEAD ZONE: the climb ignores the stick for this long after the grab (s) - the body braces even once the limb IK has
	// armed - so a forward key held through the jump (it reads as "up" on the wall) doesn't climb the instant the body lands;
	// the entry settles first. Keep it >= the IK's wait. 0 = the stick counts as soon as the IK arms.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbEntryInputDeadZone = 0.4f;

	// SAFETY: the limb IK arms after this however far the entry got (s) (a bump that stops the approach short of the
	// standoff, an anim state that never blends in); the input dead zone still runs its course.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "s", ClampMin = "0.05"))
	float ClimbEntryMaxDuration = 1.0f;

	// Name of the monotonic 0->1 phase curve the baker stamps on each climb clip. Read live (blended, via the anim instance)
	// to pick which baked plant (strike) a limb is approaching by CLIP POSITION - robust to where in the cycle climb was
	// entered, unlike a rising-edge counter. Must match the baker's PhaseCurveName.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|Setup")
	FName ClimbPhaseCurveName = FName("ClimbPhase");

	// BLENDSPACE CLIP SWITCH (e.g. W then D: Up -> Up-Right mid-strike): the dominant clip - and with it every limb's destination
	// landing - changes at once. For as long as the POSE takes to crossfade (GetClimbClipSwitchBlendTime: read off
	// ClimbBlendSpace's own smoothing, so there's nothing to keep in sync) the limbs blend instead of popping: the IK follow
	// runs at a rate covering ~95% of that time for the target AND the weight, and the weight eases OUT instead of dropping
	// to 0 when the new clip says the limb is mid-swing. Progress within ONE clip is unaffected (its plant-to-plant jumps
	// happen at weight 0). Off = the old instant switch (the follow keeps LimbIKFollowSpeed).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|ClipSwitch")
	bool bClipSwitchBlend = true;

	// CLIP-SWITCH RE-GRIP (case "locked + new clip in stance"): on a switch, a LOCKED limb the new clip also has in stance
	// would otherwise keep its old hold - a pose that suits the old clip, not the new one. Instead it re-grips: it lets go
	// and travels the re-grip arc (lift, travel, place + peel) onto the new clip's plant. All qualifying limbs go at once -
	// while moving the policy follows the input instantly; scheduling is for idle only. Once per limb per plant (a flickering
	// switch can't make it hop); a new plant within LimbRegripMinDistance keeps the hold. Off = keep the hold (the reach
	// leash keeps it in reach until the clip swings it).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|LimbIK|ClipSwitch")
	bool bRegripOnClipSwitch = true;

	// Arm void fallback: when a hand is in its stance but found no grip, sample along the segment from the intended (void)
	// grip back to the last good grip and pin to the climbable hit NEAREST the void (most reach). These are the two sample
	// positions (0 = at the void target, 1 = at the last grip); "near" is checked first. None hit -> grace-hold the last grip.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandFallbackSampleNear = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|LimbIK|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandFallbackSampleFar = 0.75f;

	// --- Contextual entry ---

	// How directly the player must push into the wall to auto-grab: dot(moveIntentDir, -wallNormal) must reach this.
	// 1 = must push dead-on, 0.5 ~= within 60 deg, 0 = any push toward the wall.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ClampMin = "-1.0", ClampMax = "1.0"))
	float ClimbEnterIntoWallDot = 0.5f;

	// If true, only auto-grab while airborne (i.e. you jumped/fell at the wall); prevents grabbing while walking on the ground.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry")
	bool bRequireAirborneToGrab = true;

	// After leaving a climb, block contextual re-entry for this long so a jump-off isn't instantly cancelled by a re-grab.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Entry", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbReentryCooldownSeconds = 0.3f;

	// --- Climb speed (distance-driven, synced to the climb anim) ---

	// Monotonic 0->stride float curve authored on every climb clip (cumulative along-wall travel in cm; flat = hold/reach,
	// steep = pull - bake it from the root-motion sibling with URogueClimbDistanceBaker). The body advances by that curve's
	// change each tick, so its slope IS the surge and there is NO reference speed (the input magnitude is already in the
	// anim playrate). A clip missing it moves at plain solver speed (push x ClimbMaxSpeed).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Speed")
	FName ClimbDistanceCurveName = FName("ClimbDistance");

	// A constant 1 curve on every MOVE clip and on nothing else (URogueClimbDistanceBaker stamps it). Its blended value = how
	// much of the pose is move clips (the centre idle sample and the idle state carry none), so the component can undo that
	// dilution: the clean move phase = ClimbPhase / this, and the body speed blends each clip's own advance (speed blending).
	// Requires the idle clip(s) NOT to carry ClimbPhase. Missing = the legacy blended-distance read.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Speed")
	FName ClimbMoveWeightCurveName = FName("ClimbMoveWeight");

	// --- Blendspace input (RefreshClimbBlendInput -> GetClimbBlendInput) ---

	// DIRECTION blend: how fast the clips turn to a new direction (deg/s, the shorter way). The input walks the edge of the
	// square, so a turn crossfades neighbouring direction clips, 45 degrees apart, one after another: one neighbour takes
	// 45 / this (120 -> 0.375 s). Also sizes the limbs' clip-switch window. 0 = instant.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|BlendInput", meta = (ForceUnits = "deg/s", ClampMin = "0.0"))
	float ClimbDirectionBlendSpeed = 120.0f;

	// IDLE blend: how fast the pose eases between idle (the blendspace centre) and moving - start, stop, re-press, and the dip
	// through the centre on a stop-and-go (1/s, exponential: ~95% in 3 / this, 6 -> 0.5 s). 0 = instant.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|BlendInput", meta = (ClampMin = "0.0"))
	float ClimbIdleBlendSpeed = 6.0f;

	// STOP AND GO: a direction change bigger than this (deg) doesn't turn through the side clips - the pose eases to idle
	// first (the idle blend), then out in the new direction - so a reversal reads as a stop, then a go.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|BlendInput", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbStopAndGoAngle = 135.0f;

	// DIRECTION SETTLE: a change to another of the 8 climb directions (45 degrees each) only counts once it has been held this
	// long; until then the last settled input is fed on (ResolveClimbMoveInput). Releasing two keys rarely happens on the same
	// frame - up-right briefly reads as up alone - and that blip would switch the limbs' destination clip and be replayed by
	// the strike commit. A press from idle and a release are immediate; only a real turn waits (the pose takes 45 /
	// ClimbDirectionBlendSpeed per neighbour anyway). 0 = off.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|BlendInput", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbDirectionSettleSeconds = 0.08f;

	// --- Strike commit (finish the pull on release) ---
	// The climb clips are two-strike: each strike is a reach, then a pull. Author two markers per strike on every climb clip:
	// a commit marker (the point of no return - e.g. once the reaching limbs have planted) and an end marker (the end of the
	// pull: four limbs planted, torso over them). Releasing the stick after a strike's commit marker keeps the climb going
	// to that strike's end marker, so it stops in an authored four-point hold close to idle; releasing before it stops as
	// before (blend to idle + retreat). A clip without the markers never commits. Either SYNC markers or plain NOTIFIES of
	// these names work; sync markers additionally keep the blendspace's samples phase-aligned on diagonal blends.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Strike")
	bool bCommitClimbStrikes = true;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Strike", meta = (EditCondition = "bCommitClimbStrikes"))
	FName ClimbStrikeCommitMarkerName = FName("StrikeCommit");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Strike", meta = (EditCondition = "bCommitClimbStrikes"))
	FName ClimbStrikeEndMarkerName = FName("StrikeEnd");

	// --- Mantle (climb top-out) ---
	// The lip-height BAND below is the single authority for BOTH the gameplay gate and the probe's reach: the lip march
	// (FindMantleLip) runs from just under its min to its max, so detection and the height policy can't drift apart.

	// The LIP's height up the wall (along the climb frame's up) from the feet must be within [min, max] to mantle - "the
	// hands have reached the lip", the same reading on a wall and a slab. The lip is a sharp edge, or where a rounded top
	// turns walkable (MantleMaxWalkableSlopeDegrees). Min rejects a lip already passed; max one still out of reach.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm"))
	float MantleMinLedgeHeightFromFeet = 170.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm"))
	float MantleMaxLedgeHeightFromFeet = 220.0f;

	// The lip march's step up the wall (FindMantleLip): (max - min) / step + 2 traces a tick while climbing, plus two
	// bisections. Smaller finds a thin lip more surely; the bisections set the precision either way.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm", ClampMin = "2.0"))
	float MantleLipMarchStep = 10.0f;

	// How far inland of the lip (horizontally) the landing is searched. The lip probes reach this plus the walking capsule
	// radius into the wall.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm"))
	float MantleForwardReach = 55.0f;

	// How far below the lip to search for the landing surface (a top that falls away inland).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm"))
	float MantleDownReach = 100.0f;
	
	// Backward offset of the MantleUp warp target (cyan sphere)
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm"))
	float MantleEdgeBackward = 10.0f;
	
	// Up offset of the Mantle warp target (cyan sphere)
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm"))
	float MantleEdgeUp = 10.0f;

	// --- Precise lip scan (runs ONCE when the mantle commits, not per-frame) ---
	// Perf<->precision: bisections after each column's lip march. Each halves the remaining error (MantleLipMarchStep / 2^n),
	// at one extra trace per lateral sample. Lower = cheaper/coarser.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ClampMin = "1", ClampMax = "12"))
	int32 MantleLipScanIterations = 6;

	// Perf<->precision: lateral columns across the grab width; the lip is averaged over them (smooths a ragged/slanted
	// lip and rejects a single stray hit). 1 = one centre column (cheapest). Each column = a lip march + Iterations traces.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ClampMin = "1", ClampMax = "9"))
	int32 MantleLipLateralSamples = 3;

	// Half-width of the lateral spread for the lip samples (ignored when MantleLipLateralSamples == 1).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float MantleLipScanHalfWidth = 20.0f;

	// The steepest slope (from horizontal) that counts as WALKABLE - one threshold, shared on purpose: the mantle's landing
	// and resting contact, the lip (where a rounded top turns walkable), and the climb's body rule (a frame this flat hands
	// off to walking, IsClimbableLean). Code compares against its cosine, GetMantleWalkableDot().
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "89.0"))
	float MantleMaxWalkableSlopeDegrees = 30.0f;

	// Fit test: how high above the landing the capsule starts before sweeping straight down to find its rest. Must clear
	// the walk surface's uphill slope rise within the capsule footprint (~CapR*tan(maxSlope)) so the sweep starts in free
	// space; the sweep also travels this far below, so a too-small value can miss a low rest. Bigger = safer, slightly costlier.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float MantleFitSweepClearance = 40.0f;

	// Min wall-up stick intent (X) required to trigger the mantle.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MantleUpIntentThreshold = 0.6f;

	// With a get-up clip (GetUpMontage), a top that meets the climb's face at less than this bend - the angle between the face and
	// the top where the mantle would land - isn't mantled: the climb crawls over the crest, lies on the top and the held stick gets
	// up (the get-up rule). Only a slab leaning back onto a gently sloped top bends this little (a rounded top, a dome, a giant's
	// shoulder): a wall to a flat top is 90 deg, a 45 deg slab to a flat top 45.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|Mantle", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "90.0"))
	float MantleGetUpMaxBendDegrees = 30.0f;

	// How fast the mantle eases its capsule from the climb's wall-tilted orientation back to world-vertical (interp
	// speed; higher = snappier). Removes the orientation pop at the climb->mantle handoff on tilted walls. 0 = snap.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle", meta = (ClampMin = "0.0"))
	float MantleUprightBlendSpeed = 8.0f;

	// Gameplay event tag the mantle montage fires to START the upright blend (routed through the action system's
	// GameplayEventReceivedDelegate). Leave UNSET to blend immediately at mantle entry (the pre-notify behavior); set it
	// to the montage's "Send Gameplay Event" notify tag to hold the wall tilt until that authored point in the animation.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle")
	FGameplayTag MantleUprightBlendEventTag;

	// Authored ROOT-MOTION mantle montage. Author TWO Motion Warping (SkewWarp) windows: the "pull up" section
	// targeting MantleUpWarpTargetName, then the "step over" section targeting MantleForwardWarpTargetName.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle")
	TObjectPtr<UAnimMontage> MantleMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle")
	float MantleMontagePlayRate = 1.0f;

	// Warp-target names on the montage's two Motion Warping windows. "Up" targets the lip/edge (drives straight up the
	// wall face), "Forward" targets the landing on top (steps over) - the two-phase path avoids clipping the wall corner.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle")
	FName MantleUpWarpTargetName = FName("MantleUp");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Mantle")
	FName MantleForwardWarpTargetName = FName("MantleForward");

	// --- Get up (lying on walkable ground -> standing) ---
	// Authored ROOT-MOTION get-up montage (DefaultSlot): face down at its first frame, lying along the root's forward (the head
	// that way), standing at its end. Its Blend In is the crossfade from the climb pose; the climb's IK and weight shift fade over
	// it. Unset = no lying: a climb frame that turns walkable ends the climb (hands off to walking), as before.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|GetUp")
	TObjectPtr<UAnimMontage> GetUpMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|GetUp")
	float GetUpMontagePlayRate = 1.0f;

	// The body lies on the ground once the surface it lies against slopes no more than this (degrees from level), for
	// GetUpLieSettleSeconds; it stops lying once the slope passes MantleMaxWalkableSlopeDegrees. The gap keeps a moving skin
	// hovering near the walkable limit from starting a get-up while you climb along it.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|GetUp", meta = (ForceUnits = "deg", ClampMin = "0.0", ClampMax = "89.0"))
	float GetUpLieSlopeDegrees = 25.0f;

	// How long the slope must stay within GetUpLieSlopeDegrees before the body counts as lying.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|GetUp", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float GetUpLieSettleSeconds = 0.2f;

	// How fast the get-up straightens a slope out once the clip has stood the body up on it (interp speed; 0 = it stands
	// perpendicular to the ground and walking stands it upright at the end).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|GetUp", meta = (ClampMin = "0.0"))
	float GetUpUprightBlendSpeed = 8.0f;

	// The bone the get-up's start pose is placed by: the montage's first frame puts it where the body's is.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|GetUp")
	FName GetUpPelvisBoneName = FName("pelvis");

	// With the pelvis, which way the clip's first frame lies along its floor (pelvis -> head): turned onto the way the body's head points.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|GetUp")
	FName GetUpHeadBoneName = FName("head");

	// How fast the clip's floor turns to the surface under its root while the body hasn't stood up yet (interp speed; 0 = it keeps
	// the floor it started on and only its height follows the surface). It starts from the ground under the pelvis; the root can be
	// a metre away, where a curved surface faces another way.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|GetUp", meta = (ClampMin = "0.0"))
	float GetUpSurfaceTurnSpeed = 10.0f;

	// --- Mantle down (climb down from an edge) ---
	// Stage 1 arming gate: a capsule in the lower front of the character. When it is collision-free the ground has
	// ended ahead (an edge / drop), which arms the (heavier) face validation below. Placed forward of the feet so you
	// must actually be at the edge.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownGateRadius = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownGateHalfHeight = 30.0f;

	// Forward offset (from the feet) of the arming-gate capsule centre.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownGateForwardOffset = 45.0f;

	// Downward offset (below the feet) of the arming-gate capsule centre, so it probes for a floor just ahead.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownGateDownOffset = 10.0f;

	// Stage 2: how far forward of the feet (plus capsule radius) to place the BACKWARD-ray origins - out over the drop,
	// beyond the lip, so a ray fired back toward the wall strikes the near face.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownFaceSearchForward = 40.0f;

	// Number of vertical backward-ray samples down the face (topmost hit ~= the lip; needs >= 2 to span a real face).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ClampMin = "2"))
	int32 MantleDownFaceProbeCount = 6;

	// Depth below the feet at which the FIRST (topmost) backward ray sits - just under the top surface so it reads the
	// face, not the top lip.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownFaceProbeTopInset = 15.0f;

	// How far below the feet the backward-ray band extends (the deepest sample). Also bounds the face-height search.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownMaxDepth = 140.0f;

	// Minimum near-vertical face below the lip (measured along the wall's up-slope) for there to be something to hang on;
	// rejects a mere step-down. No maximum: any tall wall is fine to climb down onto.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownMinFaceHeight = 60.0f;

	// How far below the lip (along the wall) the hang capsule centre rests - roughly where the hands grab the lip and
	// the body dangles. Sets the "down" warp target.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownHangDrop = 60.0f;

	// How far above the lip (ALONG THE WALL) the clearance corridor's TOP extends. The corridor is one capsule lying
	// parallel to the wall from the hang feet up past the lip to here - it tests the whole swing-over-and-hang volume at
	// once. Keep this modest: on a steep back-tilt the top leans back over the standing area with the wall.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownSwingClearanceUp = 30.0f;

	// Max HORIZONTAL angle between the character's facing and the face outward normal to allow the drop (both flattened
	// before the compare, so the window is the same at any wall tilt). Motion warping snaps the remainder; ~25deg lets
	// you approach the edge loosely without lining up dead-on.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "degrees"))
	float MantleDownFacingToleranceDegrees = 25.0f;

	// Backward nudge (toward the top, away from the drop) of the lip/edge warp target so the feet land just inside the
	// edge for the "forward" phase rather than out over it.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ForceUnits = "cm"))
	float MantleDownEdgeBackward = 10.0f;

	// Authored ROOT-MOTION mantle-down montage (stand at the edge -> grab lip -> swing down to a hang facing the wall).
	// Author TWO Motion Warping (SkewWarp) windows: the "forward" section targeting MantleDownForwardWarpTargetName
	// (over the lip), then the "down" section targeting MantleDownDownWarpTargetName (onto the face). Enable rotation
	// warp on the down window so the ~180deg turn + the approach-angle snap resolve onto the wall.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown")
	TObjectPtr<UAnimMontage> MantleDownMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown")
	float MantleDownMontagePlayRate = 1.0f;

	// Warp-target names on the montage's two Motion Warping windows. "Forward" targets the lip pivot (over the edge),
	// "Down" targets the hang on the face (the climb hand-off pose) - the two-phase path traces the corner.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown")
	FName MantleDownForwardWarpTargetName = FName("MantleDownForward");

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown")
	FName MantleDownDownWarpTargetName = FName("MantleDownDown");

	// How fast the mantle-down eases its capsule from upright into the climb's wall lean (interp speed; higher = snappier;
	// 0 = snap). The event (below) gates WHEN this starts.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown", meta = (ClampMin = "0.0"))
	float MantleDownTiltBlendSpeed = 8.0f;

	// Gameplay event tag the mantle-down montage fires to START the tilt blend into the wall lean (routed through the
	// action system). Leave UNSET to blend immediately at entry; set it to hold upright until that authored frame.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|MantleDown")
	FGameplayTag MantleDownTiltBlendEventTag;

	// --- The rolling ball (RogueClimbRollingBall.h) ---
	// A ball the size of the climb capsule (its radius = GetClimbCapsuleSize's) rolled along the hand row's height to each side
	// with sphere sweeps: it follows the outer surface of whatever is there, bridges what it can't fit into and nestles in
	// creases - the body's view of the wall. The corner probe reads it (ReadCornerFromBall). ADAPTIVE STEPS: the long step on a
	// smooth stretch (cm of the ball centre's path; capped at 0.9 x the radius so the ball pivots round an edge instead of losing
	// it), the short step right after one that turned ClimbBallSmoothDegrees or more, doubling back up while smooth.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|RollingBall", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbBallStep = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|RollingBall", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbBallMinStep = 8.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|RollingBall", meta = (ForceUnits = "degrees", ClampMin = "0.1", ClampMax = "90.0"))
	float ClimbBallSmoothDegrees = 8.0f;

	// --- Corner turns (probe) ---
	// The ROLLING BALL draws the line between a climb and a corner (ReadCornerFromBall): each side's ball is read from the body
	// outward, and the first stretch that turns at least the min turn within CornerBodyWindow is the event. It's a STEP (no turn -
	// climbing over it is the stride's job) if the surface turns back before it's CornerLandingDepth off your face, or if the new face is
	// back within half the bend of the face the body is on (a step whose first half is behind the ball, or under the min turn);
	// otherwise a corner - inner
	// where the ball turned concave (it ran into the new face), outer where it pivoted round an edge. The faces are where the
	// ball rests just before and just past the bend, so the turn and the corner line are measured at the crease (on a curved
	// face the body's frame has turned away from it), and clutter in a crease narrower than the ball is bridged. A gentle curve
	// (turning less than the min within the window) is climbed.

	// (No height knob: the ball rolls at the surface map's HAND row - the same single authority as the climb itself. A valid
	// climb only needs the hand row, so the turn does too; lower probes would wrongly reject a corner while hanging, where the
	// faces only exist up at the hands.)

	// INNER arming: the inner corner must lie within (capsule radius + this) of the body, along the surface.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerInnerArmDistance = 20.0f;

	// BLOCKED -> TURN: when the stride check blocks a stride toward this side (the next hold lies past an edge, the capsule
	// would hit a side wall), the corner probe on that side reads the ball for a corner up to this far (cm along the surface),
	// past the arms - however far the stride check stopped the climb from it. The climb stops a stride short of a corner, beyond
	// the arm distances, so without it a turnable corner was never offered. A side with nothing to turn onto (a thin wall, a
	// narrow gap) still finds no valid corner and stays blocked. The farther, the more the corner clip's warp stretches its
	// path. 0 = off.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerBlockedMaxReach = 120.0f;

	// OUTER arming: the outer edge must lie within this of the body, along the surface.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerOuterArmDistance = 30.0f;

	// Accepted turn angle (between the two face normals); the clips are authored for ~90 and the warp absorbs the rest of this
	// window. The effective min is the lower of this and (ClimbSurfaceMapMaxTurnPerCell - CornerTurnMapMargin): any crease the
	// map won't march across (the climb can't stride over it) must be a turn the corner can take - no dead band
	// (GetCornerMinTurnDegrees).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float CornerMinTurnDegrees = 60.0f;

	// THE MARGIN under the map's turn limit: the corner accepts turns down to (ClimbSurfaceMapMaxTurnPerCell - this). The map
	// and the ball read a crease in different places - the map's step from a cell just before it to a hit right at it, the ball
	// from its last rest before it to its first past it - and on convex faces the normals turn away from the crease, so the ball
	// reads a few degrees lower. Without a margin a crease just over the map's limit stopped the map and read just under it as a
	// corner: neither climbed nor turned (two overlapping 3 m cylinders).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "45.0"))
	float CornerTurnMapMargin = 10.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float CornerMaxTurnDegrees = 120.0f;

	// A BODY WIDTH along the ball's path (cm): a corner turns at least the min turn within this - a gentler curve is climbed.
	// Wider = rounder corners count as corners.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "10.0"))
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
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerLandingDepth = 75.0f;

	// THE DEEPEST STEP CLIMBED OVER (cm off the face you're on): a block, ledge or recess no deeper than this is climbed over
	// in stride. Between this and CornerLandingDepth a step is too deep to climb over and too shallow to turn round: blocked
	// (the dead band, verdict 14). The stride's (Option 2) limit; the corner probe only reports which side of it a step is.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Steps", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbStepOverMaxDepth = 25.0f;

	// HOW EARLY THE BODY MOVES OUT FOR A STEP (cm along the surface): a step sticking out of the wall pushes the body out by as
	// much as it rises past the standoff's gap (GetClimbBodyStandoff) once under the capsule, and already as it nears - a
	// ClimbStepOverMaxDepth step starts counting this far from the capsule's outline, less with distance (a shallower one,
	// closer). Longer = an earlier, gentler move out; the move itself is capped at ClimbIntoWallSpeed. 0 = only once it's under
	// the capsule.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Steps", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbStepClearanceLead = 30.0f;


	// How far along the NEW face, away from the corner line, the End pose sits (capsule centre). Tune per type until the
	// clip's own root travel lands close to it (the warp should correct, not create, the motion). Inner must exceed the
	// capsule radius or the End capsule overlaps the old face.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerInnerEndOffset = 50.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Corner", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float CornerOuterEndOffset = 50.0f;

	// --- Corner turns (the input-driven traversal) ---
	// The stick drives the clip's playhead; the capsule follows the clip's root path warped onto the probe's Mid/End.
	// Clip requirements: a ROOT-MOTION sequence (verify the retargeter's dotted root line AND that the root yaws ~90deg),
	// "Force Root Lock" ON (the AnimBP plays it in a Sequence Evaluator, where only that flag keeps the mesh on the capsule),
	// and a named notify (CornerTurnRestNotifyName) on the 4-limb corner rest frame.

	// Clip per corner type x side. "Left/Right" = the side the corner is on, i.e. the stick direction that enters it.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn")
	TObjectPtr<UAnimSequence> CornerInnerLeftAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn")
	TObjectPtr<UAnimSequence> CornerInnerRightAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn")
	TObjectPtr<UAnimSequence> CornerOuterLeftAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn")
	TObjectPtr<UAnimSequence> CornerOuterRightAnimation;

	// Name of the notify marking the corner rest frame (between the two strikes) on each corner clip. Its time is the
	// hold pose AND the boundary between the two warps (strike 1 ends on the probe's Mid). Missing -> mid-clip + warning.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn")
	FName CornerTurnRestNotifyName = FName("CornerRest");

	// Sideways stick (raw Y) needed to commit a turn; it must also dominate the up/down axis.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnIntentThreshold = 0.5f;

	// Below this sideways push the stick counts as released and the playhead settles.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnInputDeadzone = 0.15f;

	// Playhead rate at full push (1 = the clip's authored speed). Partial push scales it, like the climb playrate.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn", meta = (ClampMin = "0.0"))
	float CornerTurnPlayRate = 1.0f;

	// Playhead rate while settling to a rest after release.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn", meta = (ClampMin = "0.0"))
	float CornerTurnSettlePlayRate = 1.0f;

	// Per strike, the fraction of the strike after which a release settles FORWARD (finishes the strike); before it, the
	// playhead settles back to the strike's start. Put it just after the hand grabs. 0 = always finish once started.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnStrike1CommitFraction = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float CornerTurnStrike2CommitFraction = 0.4f;

	// Pushing the stick the other way scrubs the clip backward (back toward the start / the corner rest). Off = an
	// opposite push just counts as a release (settle), for clips that look wrong reversed.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|CornerTurn")
	bool bCornerTurnAllowReverse = true;

	// Letting go of a moving skin into the air (a drop, a jump off) keeps the skin's velocity at the body, so a climber flung off
	// a swinging arm flies with it. Off = the air starts from the climb's own velocity only, as off a static wall.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface")
	bool bClimbLetGoKeepsSkinVelocity = true;

	// How far each way along its normal a point is looked for on the skin to anchor it (cm): the climb frame's point (a blend of
	// the surface round the body: off the skin by a little on a curve), and a limb's hold (on the skin, the contact sweep's point).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface", meta = (ClampMin = "1.0", ForceUnits = "cm"))
	float ClimbBodyAnchorReach = 40.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface", meta = (ClampMin = "1.0", ForceUnits = "cm"))
	float ClimbLimbAnchorReach = 15.0f;

	// How fast the climber's up turns back toward gravity's while the stick moves the body (deg/s). The strides re-grip as it turns.
	// 0 = it never settles: the climber keeps whatever roll the skin gave it.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface", meta = (ForceUnits = "deg/s", ClampMin = "0.0"))
	float ClimbUpSettleSpeed = 60.0f;

	// The corner turn and the mantle up start only with the climber rolled no more than this from gravity's up (IsClimbUpUpright).
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbUpTraversalMaxRollDegrees = 20.0f;

	// THE MOVER'S FRAME: on a rigid mover spinning about the climb frame's normal faster than ClimbUpSettleSpeed (the settle couldn't
	// turn the climber back) for this long, the climber rides the spin as its world - the settle and the turn in place work toward the
	// mover's own up, carried with it - and back below that speed for as long, toward gravity's again (eased in at the settle speed).
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|Moving Surface", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbUpMoverFrameTime = 0.5f;

	// THE TELEPORT GUARD (AdvanceRideAnchor): a ridden point that moves faster than this, or turns faster than RideMaxTurnSpeed, over
	// a tick has jumped (teleported, snapped), not moved: its anchor is dropped. Above any real ride - a 5 m fan blade at 180 deg/s
	// moves its tip about 16 m/s.
	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|Moving Surface", meta = (ForceUnits = "cm/s", ClampMin = "0.0"))
	float RideMaxSpeed = 3000.0f;

	UPROPERTY(EditAnywhere, Category = "Mover|Climbing|Moving Surface", meta = (ForceUnits = "deg/s", ClampMin = "0.0"))
	float RideMaxTurnSpeed = 720.0f;

	// On move input, turn in place until the remaining roll can settle during movement.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place")
	bool bClimbTurnInPlace = true;

	// Maximum roll from the current reference up that can start a climb move.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "180.0"))
	float ClimbMoveMaxRollDegrees = 45.0f;

	// The largest hand-then-foot step. Re-measure after each step in case the surface is rolling.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place", meta = (ForceUnits = "degrees", ClampMin = "1.0", ClampMax = "90.0"))
	float ClimbTurnInPlaceMaxStepDegrees = 60.0f;

	// How much of a step the spine takes as a bend while the hands re-grip (published with ClimbChestRotation). The capsule turns
	// whatever is past it with the hands; the rest with the feet, while the spine unbends.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "90.0"))
	float ClimbTurnInPlaceMaxBendDegrees = 25.0f;

	// The fastest the body turns, chest and capsule alike (deg/s): its turn follows the limbs' swings, but no faster than this.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place", meta = (ForceUnits = "deg/s", ClampMin = "1.0"))
	float ClimbTurnInPlaceMaxTurnSpeed = 240.0f;

	// Scales arcs, weight-shift leads and gaps in a turn. Ordinary idle retreats keep their timing.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place", meta = (ClampMin = "0.1"))
	float ClimbTurnInPlacePlayRate = 4.0f;

	// The bone the body turns about (the hips). Missing: the capsule's centre.
	UPROPERTY(EditDefaultsOnly, Category = "Mover|Climbing|Moving Surface|Turn In Place")
	FName ClimbTurnInPlacePivotBone = TEXT("pelvis");

	FCollisionQueryParams ClimbQueryParams;

	// The creatures UpdateClimbCreatureIgnore added to the capsule's MoveIgnoreActors, to take out again on the way out.
	TArray<TWeakObjectPtr<AActor>> ClimbIgnoredCreatures;
	// The rigid mover UpdateClimbRideIgnore added to the capsule's MoveIgnoreComponents.
	TWeakObjectPtr<UPrimitiveComponent> ClimbIgnoredRideComponent;

	// --- Riding a moving skin (CarryClimbWithSkin, RefreshClimbSkinAnchors) ---
	// A point the climb rides: a point of a creature's skin, or known to be on something static (rides nothing), or unknown
	// (a miss: the body keeps its last anchor, a limb rides with the body).
	struct FClimbRideAnchor
	{
		FRogueRideAnchor Ride;
		bool bStatic = false;
		// A limb's: the hold it was taken at, moved by every carry since. A pin whose hold isn't this any more re-anchors.
		FVector AnchoredAt = FVector::ZeroVector;
		bool bTried = false;
	};
	FClimbRideAnchor ClimbBodyAnchor;
	FClimbRideAnchor ClimbLimbAnchors[RogueClimbLimb::Count];
	// The corner turn's spots (RogueCornerRide), carried by CarryCornerTurnWithSkin; the limbs keep ClimbLimbAnchors through the turn.
	FClimbRideAnchor CornerTurnAnchors[RogueCornerRide::Count];
	// This tick's carry moved the capsule (CheckForExternalMovement hands it to the sim), and the body's turn with it.
	bool bClimbCarriedThisTick = false;
	FQuat ClimbCarryRotation = FQuat::Identity;
	// The skin's velocity at the capsule, from the last carry (cm/s): what a let-go into the air keeps.
	FVector ClimbCarryVelocity = FVector::ZeroVector;
	// Set by a let-go into the air (HandleMovementModeChanged), added to the next sim tick's starting velocity.
	FVector PendingClimbExitVelocity = FVector::ZeroVector;
	FVector PendingHangExitFacing = FVector::ZeroVector;
	// The components and actors the simulation already ticks after (EnsureClimbTicksAfter).
	TArray<TWeakObjectPtr<UActorComponent>> ClimbTickPrerequisites;
	TArray<TWeakObjectPtr<AActor>> ClimbTickPrerequisiteActors;
	bool bWarnedNoStandaloneLiaison = false;
	// The climber's own up (RefreshClimbUp; GetClimbWallUp flattens it onto a face), and its roll from gravity's on the climb frame.
	// Not valid out of the sustained climb: gravity's up then.
	FVector ClimbUp = FVector::UpVector;
	bool bClimbUpValid = false;
	float ClimbUpRollDegrees = 0.0f;        // from the reference up (the settle and the turn in place work on it)
	float ClimbUpGravityRollDegrees = 0.0f; // from gravity's (the traversals' gate, GetClimbUpRollDegrees)
	// The up the climber settles toward (RefreshClimbUp): gravity's - or, riding a fast-spinning rigid mover (bClimbUpOnMoverFrame),
	// the mover's own, carried with it. ClimbRideSpinSpeed: the body's ridden mover's spin about the climb frame's normal this tick
	// (deg/s; 0 on a skin, static ground or off the climb). ClimbMoverFrameSwitchSinceMs: when the spin crossed ClimbUpSettleSpeed
	// the way that would switch the frame (-1 = it hasn't).
	FVector ClimbReferenceUp = FVector::UpVector;
	bool bClimbUpOnMoverFrame = false;
	float ClimbRideSpinSpeed = 0.0f;
	double ClimbMoverFrameSwitchSinceMs = -1.0;
	// The turn in place (RefreshClimbTurnInPlace). Angles in radians about the climb frame's normal, + = the head toward the
	// climber's right.
	struct FClimbTurnInPlaceState
	{
		bool bActive = false;
		int32 Step = 0;                           // this turn's step, from 1
		float StepAngle = 0.0f;                   // the step's whole turn
		float BendShare = 0.0f;                   // the spine's part of it, taken with the hands and given back with the feet
		float Applied = 0.0f;                     // the capsule's turn so far this step
		float HandProgress = 0.0f;                // the hands' and the feet's swings so far (0..1), no faster than the turn speed
		float FootProgress = 0.0f;
		FVector PivotLocal = FVector::ZeroVector; // the hips, in the capsule's frame (fixed there: the capsule turns about them)
	};
	FClimbTurnInPlaceState ClimbTurnInPlace;
	// The spine's bend, published with the chest rotation (eased out after a cancel).
	float ClimbTurnInPlaceBend = 0.0f;
	bool bClimbOnCeiling = false;
	bool bDeadHangSuspended = false; // two landed hands, retained through the release blend
	bool bHangControlsMove = false;
	bool bHangFacingReversed = false; // relative to the transported surface frame
	bool bHangBackHeld = false;
	bool bHangTurnQueued = false;
	FVector2D PendingHangHeading = FVector2D::ZeroVector; // a tap during grip alignment or a turn, in surface coordinates
	using EHangPhase = ERogueHangPhase;
	// Each grip follows its own part of a curved roof. Offsets and normals ride the same skin as the pin.
	struct FHangReach
	{
		FVector Delta = FVector::ZeroVector;
		FVector FromNormal = FVector::ZeroVector;
		FVector ToNormal = FVector::ZeroVector;
	};
	struct FHangStep
	{
		FClimbHangSettings Settings;
		EHangPhase Phase = EHangPhase::Idle;
		double StartedMs = 0.0;
		float Progress = 0.f;
		FVector2D Direction = FVector2D::ZeroVector; // surface map right and up, latched until both hands land
		double PullDistance = 0.0;
		FHangReach Left;
		FHangReach Right;
		bool bRightLeads = false;
		bool bForwardTransfer = false; // release the trailing hand at the catch, before the pull
		bool bAligning = false; // move each hand toward the shared row, without a capsule pull
		bool bTurning = false;
	};
	FHangStep HangStep;
	FVector HangMoveDelta = FVector::ZeroVector;
	bool bClimbWaitingForTurn = false;

	ACharacter* CacheOwnerCharacter;

	// --- Cached climb-surface state (refreshed each pre-sim tick by RefreshClimbSurface) ---

	// CanClimbNow: off the wall, a grab is available; while climbing, the climb holds.
	bool bCanClimb = false;
	// Enough hand purchase to traverse (hand row >= ClimbHandRowMinCellsToMove); gates along-wall locomotion in the climb mode.
	bool bCanMoveOnWall = false;
	// The stride check failed (RefreshClimbStrideCheck): the climb mode holds still. Latched per strike - the key below.
	bool bClimbMoveBlocked = false;
	bool bClimbStrideCheckValid = false;
	int32 ClimbStrideCheckDirection = INDEX_NONE;
	TWeakObjectPtr<const UAnimSequence> ClimbStrideCheckClip;
	// The playhead (seconds into the stride's clip) last tick: a strike-end marker crossed since then starts a new strike.
	float ClimbStridePrevPhaseTime = 0.0f;
	// The side a blocked stride heads (+1 right, -1 left, 0 = none / up-down): the corner probe on that side reaches to where
	// the hand row ends (CornerBlockedMaxReach).
	float ClimbStrideBlockedSide = 0.0f;
	// The last live move phase (0..1): where the clip stands frozen at idle, so where the next stride starts from.
	float ClimbStrideLastPhase = 0.0f;
	FVector ClimbStrideCheckLocation = FVector::ZeroVector;
	// The last stride check's verdict, for the debug draw (every tick while the stick is held).
	struct FClimbStrideCheckDebug
	{
		bool bHasPose = false;
		FVector CapsuleCenter = FVector::ZeroVector;
		FQuat CapsuleRotation = FQuat::Identity;
		bool bFits = true;
		bool bLeanOk = true;
		bool bTurnOk = true;
		bool bHandsOk = true;
		// How far the stride takes the body (cm along the surface) - the corner probe's extra reach on a blocked side.
		double BodyTravel = 0.0;
		// The step clearance at the destination (cm): how much farther out than the standoff the ghost capsule sits.
		double StepClearance = 0.0;
		TArray<TPair<FVector, bool>, TInlineAllocator<2>> Holds; // each hand's predicted hold, and whether there's surface there
	};
	FClimbStrideCheckDebug ClimbStrideCheckDebug;
	// One warning per session when a stride check's destination strip reaches past the map's body band (ValidateClimbStride).
	bool bWarnedStrideOutsideBand = false;
	// BOTH feet lack a reachable foothold -> the whole lower body hangs (dead-hang upper body). Set from the foot probes.
	bool bLowerBodyHanging = false;

	// Per-foot foothold probe results (refreshed each pre-sim tick while climbing). Drive the per-foot tuck / plant IK.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing", meta = (AllowPrivateAccess = "true"))
	FClimbFootProbeResult LeftFootProbe;
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing", meta = (AllowPrivateAccess = "true"))
	FClimbFootProbeResult RightFootProbe;

	// Per-limb Control Rig plant/grip pins; refreshed by RefreshLimbPins after the foot/hand probes. These PERSIST across
	// ticks (they carry the pin latch), so unlike the probe structs they are not reset each refresh.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK", meta = (AllowPrivateAccess = "true"))
	FClimbLimbPin LeftFootPin;
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK", meta = (AllowPrivateAccess = "true"))
	FClimbLimbPin RightFootPin;
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK", meta = (AllowPrivateAccess = "true"))
	FClimbLimbPin LeftHandPin;
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK", meta = (AllowPrivateAccess = "true"))
	FClimbLimbPin RightHandPin;

	// Idle-retreat weight shift for the Control Rig, both in the MESH COMPONENT's space (RefreshClimbWeightShift). Apply
	// before the limb IK: add ClimbBodyShift to `pelvis` (global), then rotate the spine chain by ClimbChestRotation
	// (global, split across the spine bones). Zero / identity at rest.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|WeightShift", meta = (AllowPrivateAccess = "true"))
	FVector ClimbBodyShift = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|WeightShift", meta = (AllowPrivateAccess = "true"))
	FRotator ClimbChestRotation = FRotator::ZeroRotator;

	// The climb wall(s) as MESH-SPACE half-spaces for the Control Rig's Climb Limb IK (feed straight into its Planes pin): one
	// while climbing, both faces in an inner corner turn, none otherwise (RefreshLimbIKPlanes, end of RefreshLimbPins).
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK", meta = (AllowPrivateAccess = "true"))
	TArray<FRogueLimbIKPlane> ClimbLimbIKPlanes;

	// The marched surface map of the wall around the climber, WORLD space (RefreshClimbSurface). World, not mesh space: the
	// movement update moves the body after this is built, so a consumer converts with the transform it actually renders with.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap", meta = (AllowPrivateAccess = "true"))
	FClimbSurfaceMap ClimbSurfaceMap;

	// THE MAP HELD AT REST (RefreshClimbSurface, GetClimbMapRebuildReason): at idle the map is built once and then kept, moved with
	// the body's skin (CarryClimbWithSkin), instead of being traced again every tick - a breathing skin, re-traced each tick,
	// shifted the pose warp and the legs shook with it. Built again once the stick moves, or the capsule, the climber's up or the
	// skin under a held limb moves away from it by more than 2 cm / 3 degrees. What it was built at, carried with it since:
	bool bClimbMapHeld = false;                         // built at idle: may be held next tick
	bool bClimbMapSeedRowsFromIdleClip = false;         // its build's seed rows, for the debug draw while it's held
	FVector ClimbMapBuildCenter = FVector::ZeroVector;  // the capsule centre it was built at
	FVector ClimbMapBuildUp = FVector::ZeroVector;      // the climber's up on the wall it was built in
	// Per limb: how far the skin under its hold has moved away from the held map since the build (each tick the hold's own skin
	// motion minus the body's, summed), and how far it has turned. Zeroed at the build and when the limb takes a new hold.
	FVector ClimbMapLimbDrift[RogueClimbLimb::Count];
	FQuat ClimbMapLimbTurn[RogueClimbLimb::Count];

	// THE CLIMB FRAME from the map (RefreshClimbFrame), also written into the dominant plane caches. Kept here as well: the
	// next map is built in it, and its normal smoothing eases from it. Set by a grab (the entry probe hands it to the climb);
	// invalid in a corner turn or a mantle - the next climb starts from the caches the hand-off left (a corner turn snaps them
	// onto the new face), or from a hand-row probe along the capsule's forward.
	FVector ClimbFrameNormal = FVector::ZeroVector;
	FVector ClimbFrameLocation = FVector::ZeroVector;
	bool bClimbFrameValid = false;
	// Where this tick's frame point came from (debug): the surface under the body, or the strip's covered surface.
	bool bClimbFramePointUnderBody = false;
	// The (s, t) the move direction looks ahead from (GetClimbMoveBasis): the body's own spot on the map, blended toward the
	// strip's covered middle as the surface under the body runs out (in a hang: up at the hands). RefreshClimbFrame.
	FVector2D ClimbMoveReferenceUV = FVector2D::ZeroVector;
	// THE STEP CLEARANCE this tick (cm): how much farther out than the standoff the body is held, to clear a step sticking out
	// round it (ComputeClimbStepClearance at the body). RefreshClimbFrame; 0 off the wall and on the climb's first frame.
	float ClimbStepClearance = 0.0f;
	// The surface point of the cell that set it (debug).
	FVector ClimbStepClearancePoint = FVector::ZeroVector;
	// The basis the climb mode last moved along (GetClimbMoveBasis / GetLastClimbMoveBasis).
	mutable FVector ClimbMoveBasisUp = FVector::ZeroVector;
	mutable FVector ClimbMoveBasisRight = FVector::ZeroVector;
	mutable bool bClimbMoveBasisValid = false;
	// One warning per session when a seed row falls outside the map (ClimbSurfaceMapBottom..Top).
	mutable bool bWarnedSeedRowOutsideMap = false;

	// Strength of the pose's surface warp for the Control Rig's Climb Surface Warp node (its Weight pin): 1 while climbing
	// with a map, eased (ClimbSurfaceWarpBlendSpeed); 0 off the wall. RefreshClimbSurface.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|SurfaceMap", meta = (AllowPrivateAccess = "true"))
	float ClimbSurfaceWarpWeight = 0.0f;

	// Dead hang strength for the AnimBP / Control Rig (shrug, head, ...): 0..1, eased in after the full hang settles with no
	// input, out on input (RefreshDeadHang). The drop itself is already inside ClimbBodyShift.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|DeadHang", meta = (AllowPrivateAccess = "true"))
	float DeadHangAlpha = 0.0f;

	// The weight shift's smoothed WORLD offset + its rate (CriticallyDampedSmoothing state).
	FVector BodyShiftWorld = FVector::ZeroVector;
	FVector BodyShiftRate = FVector::ZeroVector;

	// Dead hang state: the last tick the full hang was NOT idle (the delay counts from it), the solved body offset and the
	// offset as applied this tick, and the WHOLE body shift last published (weight shift + dead hang, world) - the evaluated
	// pose already contains it, so it's taken back off the shoulders before solving.
	double DeadHangArmSimTimeMs = 0.0;
	FVector DeadHangOffsetWorld = FVector::ZeroVector;   // the solved body offset (world), followed smoothly while held
	FVector DeadHangDropWorld = FVector::ZeroVector;     // as applied: DeadHangOffsetWorld x DeadHangAlpha
	FVector LastPublishedBodyShiftWorld = FVector::ZeroVector;
	bool bDeadHangWasActive = false;

	// Cache index for UBlendSpace::GetSamplesFromBlendInput (perf; seeded INDEX_NONE). Used by GetDominantClimbClip.
	int32 ClimbBSTriangulationCache = INDEX_NONE;

	// Blendspace clip-switch detection (RefreshLimbPins): the dominant clip on the last MOVING tick (cleared at idle / off the
	// sustained climb, so idle<->move edges don't count) and the sim time of the last switch (opens the GetClimbClipSwitchBlendTime window).
	TWeakObjectPtr<const UAnimSequence> LastDominantClimbClip;
	double ClimbClipSwitchMs = -1.0e9;

	// Sim time (ms) of the current pre-sim tick, set at the top of HandlePreSimulationTick; feeds the per-foot hang-flip
	// debounce (FootHangCooldownSeconds).
	double LastPreSimTimeMs = 0.0;

	// Duration (s) of the current pre-sim step, derived from consecutive LastPreSimTimeMs (clamped); feeds the limb-IK weight
	// smoothing + target spring and the ClimbDistance speed.
	float LastPreSimDeltaSeconds = 0.0f;

	// The capsule's authored (walking) size, UNSCALED - cached before any climb shrinks it (CacheWalkingCapsuleSize).
	bool bWalkingCapsuleCached = false;
	float WalkingCapsuleRadius = 0.0f;
	float WalkingCapsuleHalfHeight = 0.0f;
	// Out of the climb with the walking capsule not fitting yet, or in it with the offset capsule not fitting yet (logged once
	// per wait).
	bool bClimbCapsuleRestoreBlocked = false;
	// The vertical offset the capsule CARRIES NOW (cm, scaled, along its own up; GetClimbCapsuleShift). A change is queued in
	// the pre-sim (a teleport effect + Mover's visual-component offset) and lands in that sim tick, so it's promoted from
	// Pending at the next pre-sim - until then the capsule and the mesh are both still where the old shift put them.
	float ClimbCapsuleShift = 0.0f;
	float PendingClimbCapsuleShift = 0.0f;
	bool bClimbCapsuleShiftPending = false;

	// THE EASED ROOT OFFSET (AddClimbVisualEase): the mesh's in the capsule's local space (its relative transform = the base
	// visual transform x this), the camera boom origin's in world space. Both ease to nothing (HandlePostFinalize).
	FTransform ClimbMeshEase = FTransform::Identity;
	FVector ClimbCameraEase = FVector::ZeroVector;
	double ClimbVisualEaseLastTime = -1.0;
	// The capsule's rotation and climb state at the last finalize: the orientation snap's "before".
	FQuat ClimbEaseLastCapsuleQuat = FQuat::Identity;
	bool bClimbEaseLastSustained = false;
	bool bClimbEaseLastSuspended = false;
	bool bClimbEaseLastInClimbState = false;
	bool bClimbEaseHasLast = false;
	// The camera boom (the owner's spring arm, found in BeginPlay), its authored relative location, and whether it's off it now
	// (put back once, when nothing is left to offset).
	TWeakObjectPtr<USceneComponent> ClimbCameraBoom;
	FVector ClimbCameraBoomBaseLocation = FVector::ZeroVector;
	bool bClimbCameraBoomOffset = false;

	// LogClimbShake's last tick.
	bool bShakeLastValid = false;
	FVector ShakeLastLocation = FVector::ZeroVector;
	FQuat ShakeLastRotation = FQuat::Identity;
	FVector ShakeLastFrameNormal = FVector::ZeroVector;
	FVector ShakeLastFramePoint = FVector::ZeroVector;

	// This tick's rolling balls (RefreshCornerProbes), [0] = left, [1] = right.
	FClimbRollingBallRow ClimbBallRows[2];

	// The rolling ball's cost window (DrawClimbRollingBallDebug), beside the map's: its last build's time and line traces (the
	// map's trace counts every line trace it makes).
	mutable int32 ClimbMapTraceCount = 0;
	double LastClimbMapBuildMs = 0.0;
	int32 LastClimbMapTraces = 0;
	int32 RollingBallTicks = 0;
	double RollingBallWindowStartMs = 0.0;
	double RollingBallLastRunMs = 0.0;
	double RollingBallMapMsSum = 0.0;
	double RollingBallMapMsMax = 0.0;
	double RollingBallMsSum = 0.0;
	double RollingBallMsMax = 0.0;
	int64 RollingBallMapTracesSum = 0;
	int64 RollingBallSweepsSum = 0;

	// Idle-retreat sequencer state. IdleRetreatArmSimTimeMs = the last tick we were NOT idle-climbing (moving, corner turning,
	// off the wall), so committed idle = IdleRetreatDelaySeconds past it. The plan is built at the commit (bIdleRetreatPlanned;
	// again once it ends if the leash dragged a held limb meanwhile)
	// and stepped by RetreatStepIndex; RetreatStepStartMs is when the current step begins (in the future during the inter-step
	// gap), and the two flags record which of its limbs have been released.
	double IdleRetreatArmSimTimeMs = 0.0;
	bool bIdleRetreatPlanned = false;
	TArray<FClimbRetreatStep> RetreatPlan;
	int32 RetreatStepIndex = INDEX_NONE;
	double RetreatStepStartMs = 0.0;
	bool bRetreatLeadReleased = false;
	bool bRetreatFollowReleased = false;

	// Last tick's idle state (an idle<->move edge clears every limb's bClipSwitchRegripped) and the cached straight reach per
	// limb (reference pose; rebuilt when the mesh asset changes - the reach leash and the reach cap measure against it).
	bool bLimbPinsWasIdle = false;
	// The climb's limb pins have armed (the entry ended, or a hand-off started the climb at the wall); dropped off the climb.
	bool bClimbPinsArmed = false;
	// The ENTRY phase (BeginClimbEntry): on, the body has reached the standoff, and when it began (sim ms).
	bool bClimbEntryActive = false;
	bool bClimbEntryArrived = false;
	double ClimbEntryStartMs = 0.0;
	mutable float LimbReachLengthCache[RogueClimbLimb::Count] = {};
	// The two IK bones' reference lengths (root -> elbow / knee, elbow / knee -> hand / foot), for the angle limits.
	mutable float LimbUpperLengthCache[RogueClimbLimb::Count] = {};
	mutable float LimbLowerLengthCache[RogueClimbLimb::Count] = {};
	mutable FName LimbContactBoneCache[RogueClimbLimb::Count];
	mutable FVector LimbContactOffsetCache[RogueClimbLimb::Count];
	mutable TWeakObjectPtr<const USkeletalMesh> LimbReachLengthCacheMesh;

	// The mesh transform at the last IK-follow update: an APPROACHING target is carried along by the body's motion since then
	// before it chases its raw target (RefreshLimbPins), so the body's travel adds no follow lag.
	FTransform LimbFollowMeshXform = FTransform::Identity;
	bool bHasLimbFollowMeshXform = false;

	// The climb wall the limb IK was last given (world), so the pins fading out into a mantle up keep their wall collider
	// (RefreshLimbIKPlanes) instead of losing it the tick the climb ends.
	FVector LimbIKLastWallPoint = FVector::ZeroVector;
	FVector LimbIKLastWallNormal = FVector::ZeroVector;

	// Per-foot sim time (ms) until which that foot's plant/hang state may not flip again (FootHangCooldownSeconds debounce).
	double LeftFootHangUnlockSimTimeMs = 0.0;
	double RightFootHangUnlockSimTimeMs = 0.0;

	// Distance-driven along-wall speed state (RefreshClimbDistanceSpeed): the speed this tick + whether a ClimbDistance curve
	// drove it, plus the previous curve value and the tracked loop stride (for the wrap).
	float ClimbAlongWallSpeedThisTick = 0.0f;
	bool bClimbDistanceSpeedValid = false;
	float ClimbDistancePrev = 0.0f;
	bool bHasClimbDistancePrev = false;
	float ClimbDistanceStride = 0.0f;

	// Speed blending (RefreshClimbDistanceSpeed): the clean move phase last tick, and the triangulation cache for querying the
	// blendspace with ClimbBlendInput.
	float ClimbMovePhasePrev = 0.0f;
	bool bHasClimbMovePhasePrev = false;
	int32 ClimbBlendInputTriangulationCache = INDEX_NONE;
	mutable bool bWarnedClimbPhaseOnIdle = false;

	// The blendspace input (RefreshClimbBlendInput): its direction (round, unit - same axes as the intent) and push (0..1),
	// whether a reversal is passing through the centre, and the published square-mapped input.
	FVector2D ClimbBlendDir = FVector2D(1.0, 0.0);
	float ClimbBlendPush = 0.0f;
	bool bClimbBlendReversing = false;
	FVector2D ClimbBlendInput = FVector2D::ZeroVector;

	// Strike commit (ResolveClimbMoveInput): the last SETTLED commanded (non-idle) climb input - held after a release to finish
	// a committed strike - and whether it is being held right now.
	FVector ClimbLastMoveInput = FVector::ZeroVector;
	bool bClimbStrikeCommitting = false;

	// Direction settle (ResolveClimbMoveInput): another of the 8 directions waiting to be adopted (INDEX_NONE = none) and the
	// game time it started.
	int32 ClimbPendingDirection = INDEX_NONE;
	double ClimbPendingDirectionSinceSeconds = 0.0;

	FVector ClimbDominantSurfaceNormalCache = FVector::ZeroVector;
	FVector ClimbDominantSurfaceLocationCache = FVector::ZeroVector;

	// Sim time (ms) until which contextual climb re-entry is blocked. Set by BeginClimbReentryCooldown on exit.
	double ClimbReentryUnblockSimTimeMs = 0.0;

	// --- Cached mantle-probe state (refreshed each pre-sim-tick while climbing) ---
	bool bMantleLedgeAvailable = false;
	// Why the lip in reach can or can't be mantled (RefreshMantleProbe's readout): the verdict last logged, and the one
	// waiting to hold for a moment before it is (a reading hovering on a threshold would log every tick).
	uint16 MantleProbeLastVerdict = 0;
	uint16 MantleProbePendingVerdict = 0;
	double MantleProbePendingSince = 0.0;
	FTransform MantleLandingTransformCache = FTransform::Identity;   // "forward" warp target: the landing on top
	FTransform MantleEdgeTransformCache = FTransform::Identity;      // "up" warp target: the lip/edge at the wall face

	// Set by OnMantleUprightBlendEvent when the montage fires the upright-blend event; reset per mantle in BeginMantle.
	// Gates the mantle mode's ease-to-vertical (see ShouldMantleBlendUpright).
	bool bMantleUprightBlendRequested = false;

	// --- The get-up rule (RefreshGetUpGround, BeginGetUp) ---
	bool bLyingOnGround = false;
	double GetUpLieSinceMs = -1.0;                       // when the slope came within GetUpLieSlopeDegrees (-1 = it isn't)
	FVector GetUpGroundNormal = FVector::ZeroVector;     // the surface the body lies against, this tick
	FTransform GetUpStartPose = FTransform::Identity;    // the capsule on the ground, for the get-up mode's first tick
	bool bGetUpStartPending = false;
	FVector GetUpFloorNormal = FVector::ZeroVector;      // the clip's floor in the world while getting up: the ground's normal, then straightened
	double GetUpSurfaceTotalGap = 0.0;                   // FollowGetUpSurface: how far off the clip's flat floor the root was moved, in all
	double GetUpSurfaceMaxStep = 0.0;                    // ... and in its largest tick (EndGetUp's log)
	FTransform GetUpMeshEaseStart = FTransform::Identity;   // the mesh's offset on the capsule that holds it where the climb had it (GetGetUpMeshEase)

	// --- Cached mantle-down-probe state (refreshed each pre-sim-tick while grounded) ---
	bool bMantleDownAvailable = false;
	FTransform MantleDownEdgeTransformCache = FTransform::Identity;   // "forward" warp target: the lip pivot, over the edge
	FTransform MantleDownHangTransformCache = FTransform::Identity;   // "down" warp target: the hang on the face (climb pose)
	FVector MantleDownWallNormalCache = FVector::ZeroVector;          // detected face normal; the mode's tilt reads this

	// Set by OnMantleDownTiltBlendEvent when the montage fires the tilt-blend event; reset per drop in BeginMantleDown.
	// Gates the mantle-down mode's ease-into-wall-lean (see ShouldMantleDownBlendTilt).
	bool bMantleDownTiltBlendRequested = false;

	// --- Cached corner-probe state (refreshed each pre-sim tick while climbing) ---
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner", meta = (AllowPrivateAccess = "true"))
	FClimbCornerProbeResult LeftCorner;
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|Corner", meta = (AllowPrivateAccess = "true"))
	FClimbCornerProbeResult RightCorner;

	// The last corner verdict logged per side (0 = left, 1 = right; 255 = none yet) - a line is logged when it changes.
	uint8 LastCornerVerdictCode[2] = { 255, 255 };

	// The in-progress corner turn (meaningful while IsCornerTurning()).
	FRogueCornerTurnState CornerTurn;

	// Owner's warping component (found in BeginPlay); drives the mantle's motion-warp alignment to the ledge.
	UPROPERTY(Transient)
	TObjectPtr<UMotionWarpingComponent> MotionWarpingComp;
};
