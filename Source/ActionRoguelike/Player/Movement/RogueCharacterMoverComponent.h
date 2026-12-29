// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "DefaultMovementSet/CharacterMoverComponent.h"
#include "DrawDebugHelpers.h"
#include "GameplayTagContainer.h"
#include "ActionSystem/GameplayEvent/FRogueGameplayEventData.h"
#include "RogueLimbSwivelSolver.h"
#include "RogueClimbSurfaceMap.h"
#include "RogueClimbRollingBall.h"
#include "RogueRideAnchor.h"
#include "RogueHangSwing.h"
#include "RogueClimbProfile.h"
#include "RogueCharacterMoverComponent.generated.h"

class UAnimMontage;
class UAnimSequence;
class UCanvas;
class UMotionWarpingComponent;
class URogueClimbSurfaceComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
struct FRogueClimbLimbContact;
struct FRogueClimbLimbPlant;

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

	// Visual IK weight. A braced stride uses the authored stance curve, with a short
	// crossfade when the clip changes. The logical world lock is tracked separately.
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

	// Suspension inputs for ceiling travel and forced hangs, read from the left grip.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	FRogueHangPhysicsModelDrive HangDrive;

	// Feet use the full 0..1 transition for IK, surface warp and the per-leg pose.
	// Hands stay pinned and use their alpha for the suspended pose.
	// Ordinary wall hangs keep the hand alpha at zero and use ClimbBodyShift.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	float HangAlpha = 0.0f;

	// Final per-leg hanging idle layer weight. Feed this directly to the AnimBP blend.
	UPROPERTY(BlueprintReadOnly, Category = "Mover|Climbing|LimbIK")
	float LegHangPoseWeight = 0.0f;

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

	// Use the same forward-inclusive commitment thresholds for stick release and a forced catch.
	RogueCornerRide::Type CommittedRest() const
	{
		if (Playhead < RestTimes[1] && Playhead < CommitTimes[0])
		{
			return RogueCornerRide::Start;
		}
		return bEndReady && Playhead > RestTimes[1] && Playhead >= CommitTimes[1]
			? RogueCornerRide::NewFace : RogueCornerRide::Crease;
	}
	double RestTimes[3] = { 0.0, 0.0, 0.0 };     // clip start / the 4-limb corner rest / clip end
	double CommitTimes[2] = { 0.0, 0.0 };        // per strike: released before -> settle back, after -> settle forward
	bool bHolding = false;                       // stopped at the corner rest (Rest1) with no input - drives the breathing additive
	const FTransform& RestPose(RogueCornerRide::Type Spot) const
	{
		return Spot == RogueCornerRide::Start ? StrikeStart[0] : StrikeTarget[Spot == RogueCornerRide::Crease ? 0 : 1];
	}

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

	// Shared authored settings. Unassigned components use the native defaults.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mover|Climbing")
	TObjectPtr<URogueClimbProfile> ClimbProfile;

	// Override only this character's profile. Pass null to restore the authored profile.
	UFUNCTION(BlueprintCallable, Category = "Mover|Climbing")
	void SetClimbProfileOverride(URogueClimbProfile* Override);

	// The settings in use, including the native defaults when no asset is assigned.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	const URogueClimbProfile* GetActiveClimbProfile() const
	{
		const URogueClimbProfile* Active = ClimbProfileOverride ? ClimbProfileOverride.Get() : ClimbProfile.Get();
		return Active ? Active : GetDefault<URogueClimbProfile>();
	}

	const URogueClimbProfile& Profile() const { return *GetActiveClimbProfile(); }

	// Registers our custom modes/transitions before the base builds its state machine (see the .cpp for why this is
	// done here rather than in the constructor).
	virtual void InitializeComponent() override;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	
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
		OutMinSpeed = Profile().Entry.ClimbEntryMinApproachSpeed;
		OutMaxSpeed = Profile().Entry.ClimbEntryMaxApproachSpeed;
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

	// Raw foothold decisions. For animation, read LegHangPoseWeight on LeftFootPin or RightFootPin.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsLeftFootHanging() const { return LeftFootProbe.bHanging; }

	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsRightFootHanging() const { return RightFootProbe.bHanging; }

	// By RogueClimbLimb id: that foot's probe found no foothold (false for the hands).
	bool IsFootHanging(int32 Limb) const;

	// The sustained climb and forced hang share a surface frame, pins and AnimBP pose.
	// Traversals are separate (see IsInClimbState).
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbing() const;

	// After an intentional rigid-base teleport, carry the climber and holds on the base or any attached part.
	// Unannounced jumps still drop the ride through the normal teleport guard.
	void TeleportWithClimbBase(const USceneComponent* Base);

	// Actual carried motion at the capsule for a test report, excluding the climber's own movement.
	bool GetClimbRideMotion(const USceneComponent* Source, FVector& Velocity, FVector& FilteredAcceleration) const;

	// All climb-family modes, including traversals. Matches the parent Mover.Climb tag.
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
	bool ShouldAlignToClimbSurface() const { return Profile().Detection.bAlignToClimbSurface; }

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
	bool IsClimbUpUpright() const { return !IsHangControllingMove() && !bClimbOnCeiling && !bClimbWaitingForTurn && FMath::Abs(GetClimbUpRollDegrees()) <= Profile().Orientation.ClimbUpTraversalMaxRollDegrees; }

	// The climber rides a fast-spinning rigid mover as its world: the settle and the turn in place work toward the mover's own up,
	// not gravity's (RefreshClimbUp).
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Moving Surface")
	bool IsClimbUpOnMoverFrame() const { return bClimbUpValid && bClimbUpOnMoverFrame; }

	// Gravity has no reliable uphill direction here. Keep the climber's own heading even with the stick held.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing")
	bool IsClimbingCeiling() const { return bClimbOnCeiling; }

	// Committed Mover mode, including a forced catch under a ceiling.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Moving Surface")
	bool IsForcedHanging() const;

	// Pre-sim prepares the next pose before Mover evaluates transitions. Use that
	// decision for the pins, solver and input gates, even on the hand-off frame.
	bool HasForcedHangCatch() const { return ForcedHang.Phase != EForcedHangPhase::Inactive; }
	bool IsReturningToCorner() const { return ForcedHang.bReturningToCorner; }

	// A ceiling stride may pull the capsule. A forced hang just rides the wall.
	bool IsHangControllingMove() const { return bHangControlsMove || HangTransfer.Active() || HasForcedHangCatch(); }
	bool IsHangRebasing() const { return HangVisualBeforeRebase.IsSet(); }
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
	float GetClimbEnterIntoWallDot() const { return Profile().Entry.ClimbEnterIntoWallDot; }

	// If true, contextual grab is only allowed while airborne.
	bool RequiresAirborneToGrab() const { return Profile().Entry.bRequireAirborneToGrab; }

	// True while contextual re-entry is blocked (just after leaving a climb) at the given sim time.
	bool IsClimbReentryOnCooldown(double SimTimeMs) const { return SimTimeMs < ClimbReentryUnblockSimTimeMs; }

	// Starts the contextual re-entry cooldown from the given sim time (called when leaving climb).
	void BeginClimbReentryCooldown(double SimTimeMs) { ClimbReentryUnblockSimTimeMs = SimTimeMs + Profile().Entry.ClimbReentryCooldownSeconds * 1000.0; }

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
	float GetMantleUpIntentThreshold() const { return Profile().MantleUp.MantleUpIntentThreshold; }

	// Interp speed the mantle uses to ease its capsule from the climb's wall-tilted orientation back to world-vertical.
	float GetMantleUprightBlendSpeed() const { return Profile().MantleUp.MantleUprightBlendSpeed; }

	// True once the mantle should ease to vertical: immediately when no gate event tag is set, otherwise only after the
	// montage has fired MantleUprightBlendEventTag (an anim "Send Gameplay Event" notify routed through the action system).
	bool ShouldMantleBlendUpright() const { return !Profile().MantleUp.MantleUprightBlendEventTag.IsValid() || bMantleUprightBlendRequested; }

	UAnimMontage* GetMantleMontage() const { return Profile().MantleUp.MantleMontage; }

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

	UAnimMontage* GetGetUpMontage() const { return Profile().GetUp.GetUpMontage; }

	// --- Mantle down (climb down from an edge) ---

	// True while the mantle-down movement mode is the active movement mode.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|MantleDown")
	bool IsMantlingDown() const;

	// True when the mantle-down probe found a valid edge + descendable face this tick (refreshed while grounded).
	// Published for a Zelda-style "press to climb down" affordance: the probe fully validates, so a press while this is
	// true always succeeds. Drive a HUD prompt / anim state off it.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|MantleDown")
	bool IsMantleDownAvailable() const { return bMantleDownAvailable; }

	UAnimMontage* GetMantleDownMontage() const { return Profile().MantleDown.MantleDownMontage; }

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

	// Select the corner clip during the turn and while suspension fades onto its middle rest.
	// Movement stays in ForcedHang until recovery finishes.
	UFUNCTION(BlueprintPure, Category = "Mover|Climbing|Corner")
	bool ShouldUseCornerPose() const;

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

	float GetCornerTurnIntentThreshold() const { return Profile().CornerTurn.CornerTurnIntentThreshold; }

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
	friend class FRogueClimbLegBlendTest;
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
	// relative to the moved skin. A mantle rides the lip, a corner turn rides its three rests, and static ground needs no carry.
	// CarryClimbWithSkin: the carry, first thing in the pre-sim tick. The capsule's move is handed to the sim's starting state by
	// CheckForExternalMovement.
	void CarryClimbWithSkin(const USceneComponent* TeleportedBase = nullptr);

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
	void CarryClimbLimbsWithSkin(const FRogueRideMotion* Body, const USceneComponent* TeleportedBase = nullptr);
	void RefreshClimbLimbAnchors();

	// A mantle rides one edge for both warp windows. Mantle up returns to upright for walking.
	void AnchorMantleAtLip(bool bDown, float FirstWarpEnd = 0.f);
	// Once a mantle up or get-up starts straightening, carry the feet in full but only turn the body in yaw.
	FRogueRideMotion GetStandingCapsuleMotion(const FRogueRideMotion& Motion) const;
	void CarryMantleTargets(const FRogueRideMotion& Motion, bool bDown);
	void PublishMantleTargets(bool bDown);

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
	void CarryCornerTurnWithSkin(const USceneComponent* TeleportedBase);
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

	// Drop all climb anchors when leaving the ride or replacing it with a committed mantle edge.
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

	// Resolve world contacts after the foot probes, then publish the IK targets and weights.
	void RefreshLimbPins();

	// Crossfade only the handoff between clips. A live curve owns the weight after that.
	void BeginStanceBlend(float Rate);
	void AdvanceStanceBlend();
	float StanceWeight(int32 Limb, float CurveValue) const;

	// Fallback for a corner limb without baked contacts. Preview a hit during the ramp,
	// then world-lock it at LimbStanceThreshold. Returns whether there is a target.
	bool ResolveCornerPinReactive(FClimbLimbPin& Pin, float Stance, const FClimbHandGrip& Grip, bool bIsArm) const;

	// PREDICTIVE limb resolution (the sustained climb). It aims the limb at its BAKED landing for the current stance
	// (URogueClimbContactMetaData on DominantClip), resolved against the live mesh root (MeshXform) and traced onto the real
	// surface - re-resolved each frame through the approach (so the body's forward travel is folded in, no fall-short) then
	// WORLD-LOCKED at full contact (W >= PredictiveLockStanceValue). The plant (big/small strike) is picked by the live
	// ClimbPhase curve. During a stride the clip's own stance curve controls both fades.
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

	// Both the climb map and the forced-hang contact map march over the same world and animated surfaces.
	void TraceClimbSurfaceMap(FClimbSurfaceMap& OutMap, const FVector& Origin, const FVector& Normal,
		FClimbSurfaceMapBuildSettings Settings, const FClimbSurfaceMapSeedRows& Seeds) const;

	// Draws the active map under game.climbing.DebugSurfaceMap.
	void DrawClimbSurfaceMapDebug(const FClimbSurfaceMap& Map, bool bSeedRowsFromIdleClip) const;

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

	// Smooth transfers follow the connected surface. Sharp transfers bridge two faces.
	// Rebase only when the rig fully owns the suspended body.
	enum class EHangTransfer : uint8 { None, SmoothEntry, SmoothExit, SharpEntry, SharpExit };
	struct FHangSurfaceTransfer
	{
		EHangTransfer Kind = EHangTransfer::None;
		bool Active() const { return Kind != EHangTransfer::None; }
		bool IsEntry() const { return Kind == EHangTransfer::SmoothEntry || Kind == EHangTransfer::SharpEntry; }
		bool IsSharp() const { return Kind == EHangTransfer::SharpEntry || Kind == EHangTransfer::SharpExit; }
		FTransform WallPose = FTransform::Identity;
		FTransform RoofPose = FTransform::Identity;
		FClimbHandGrip Wall[RogueClimbLimb::Count];
		FClimbHandGrip Start[RogueClimbLimb::Count];
		FClimbHandGrip Roof[2];
		FVector EntryCenter = FVector::ZeroVector;
		FVector Crease = FVector::ZeroVector;
		float Time = 0.f;
		float Look = 0.f;
		float Suspension = 0.f;
		float Feet[2] = {};
		float EntryLegHang[2] = {};
		float EntryWeight[RogueClimbLimb::Count] = {};
		float PrepareAlpha = 0.f;
		float Hands[2] = {};
		int32 Lead = 0;
		bool bFinished = false;
	};
	FHangSurfaceTransfer HangTransfer;
	FVector HangConsumedInput = FVector::ZeroVector;
	bool TryHangTransfer(const FMoverInputCmdContext& InputCmd, EHangTransfer SmoothRequest);
	bool IsHangApproachBlocked(const FVector& Mid, const FVector& Ahead, const FVector& Crease, const FVector& OtherNormal);
	bool PlanHangWallPose(FHangSurfaceTransfer& Plan, const FVector& Mid, const FVector& Normal);
	bool PlanSharpJunction(FHangSurfaceTransfer& Plan, bool bFromRoof);
	void AdvanceHangTransfer();
	void ApplyHangTransferPins();
	void CarryHangTransfer(const FRogueRideMotion& Motion);
	void DrawHangTransfer() const;
	void RefreshHangTraverse(const FMoverInputCmdContext& InputCmd);
	void SecureCeilingCatch();
	double HangLoadRatio(double& OutAcceleration) const;
	void SampleClimbRide(const FRogueRideMotion* Motion);
	void RefreshForcedHang();
	void BeginForcedHang(bool bCeiling);
	bool PrepareForcedHangRecovery();
	bool CatchCornerRest(RogueCornerRide::Type Spot);
	bool CatchMantle();
	void RefreshForcedCornerFrame();
	void PlaceHangFrame(const FTransform& Pose, const FVector& Surface);
	void SecureForcedHangGrips(const FClimbHandGrip* Grips);
	bool TrySecureWallGrips();
	bool FindForcedHangGrip(int32 Limb, FClimbHandGrip& OutGrip) const;
	const FClimbSurfaceMap& RefreshHangContactMap();
	void UpdateHangContacts();
	void InterruptForcedHangRecovery();
	void UpdateForcedHangRecovery(bool bLeftWasHanging, bool bRightWasHanging);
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
	void FinishHangRebase();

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

	// Follow rate for targets and non-stride weights. Braced strides use the authored weight directly.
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
		bool bDraw, float& OutLipRise, FVector& OutLipPoint, bool& bOutRoundedTop, FHitResult* OutFaceHit = nullptr) const;

	// Precisely localizes the lip at mantle COMMIT: the lip march (FindMantleLip) on a few lateral columns, refined
	// further and averaged. Writes a feet warp transform for the "up" phase. Returns false if no column finds a lip (the
	// caller falls back to the probe's cached edge).
	bool ComputePreciseMantleEdge(FTransform& OutEdge) const;

	// Mantle-DOWN probe (run while grounded): a cheap "is there an edge?" gate (a lower-front capsule that must be
	// collision-free), then, only when armed, BACKWARD rays from out over the drop to find + validate a descendable
	// wall face below the lip, plus min-face-height / hang-fit / swing-clearance / facing checks. On full success caches
	// the two warp transforms (lip, hang) and sets bMantleDownAvailable. Full validation each tick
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

	// Resolve a baked corner target, locking at PredictiveLockStanceValue when in reach.
	// Returns false when this limb has no usable hold.
	bool ResolveCornerPinPredicted(FClimbLimbPin& Pin, int32 Limb, float Stance, const FRogueClimbLimbContact& Contact,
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
	bool CanClimbCeilings() const { return Profile().Ceiling.bClimbCeilings && Profile().Detection.bAlignToClimbSurface; }
	bool IsClimbableLean(const FVector& Normal, bool bSustained = false) const;

	// A trace normal can round just past an authored limit. Widen each inclusive angle by
	// the same amount before converting to a dot so the tolerance stays in degrees.
	static constexpr float SurfaceAngleToleranceDegrees = 0.001f;

	float GetMaxWallTiltDot() const
	{
		return FMath::Sin(FMath::DegreesToRadians(Profile().Detection.MaxWallTiltFromVerticalDegrees + SurfaceAngleToleranceDegrees));
	}

	float GetMantleWalkableDot() const
	{
		return FMath::Cos(FMath::DegreesToRadians(Profile().MantleUp.MantleMaxWalkableSlopeDegrees + SurfaceAngleToleranceDegrees));
	}

	// The grab's sample cutoff applies unless the sustained climb accepts all overhangs.
	bool IsTouchableSurface(const FVector& Normal) const;

	// Upward lift of the MANTLE probes while climbing (OnClimbAdditionalOffset), projected onto the given wall plane so it
	// follows the wall's up-slope instead of world up (== world up on a vertical wall). Pass the climb frame's normal.
	FVector GetClimbSampleUpBias(const FVector& PlaneNormal) const;

	UPROPERTY(Transient)
	TObjectPtr<URogueClimbProfile> ClimbProfileOverride;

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
	enum class EForcedHangPhase : uint8 { Inactive, Catching, Swinging, Settling, Recovering };
	enum class EHangReturn : uint8 { None, Wall, LowerBody, Ceiling, Ground, Corner };
	struct FForcedHangState
	{
		TWeakObjectPtr<USceneComponent> Source;
		FVector Velocity = FVector::ZeroVector;
		FVector Acceleration = FVector::ZeroVector;
		double PreviousDt = 0.0;
		double QuietTime = 0.0;
		double SwingSpeed = 0.0;
		double SettledTime = 0.0;
		FClimbSurfaceMap ContactMap; // Grip-centered, used only by the three body spheres during a catch.
		EHangReturn Destination = EHangReturn::None;
		bool bCornerRest = false;
		bool bReturningToCorner = false;
		bool bCornerFootHanging[2] = {};
		bool bWaitForGroundRelease = false;
		float CeilingBlend = 0.f;
		float RestGripProgress = 1.f; // Shared by both palms. Physics always uses the final holds.
		EForcedHangPhase Phase = EForcedHangPhase::Inactive;
		bool IsWallRecovery() const { return Wall.bForced && Phase == EForcedHangPhase::Recovering; }
		void Advance(float Dt, double LoadRatio, const FClimbForcedHangSettings& Settings);
		void EndCatch();
		const TCHAR* PhaseName() const;
		double RecoveryTime = 0.0; // Normalized time, independent of the curve's output.
		float RecoveryStartAlpha = 0.f;
		float RecoveryProgress = 0.f;
		struct FFootRecovery
		{
			float StartHangAlpha = 0.f;
			float StartWeight = 0.f;
			float JoinedAt = 0.f;
			float Progress = 0.f;

			// Let the returning leg carry the foot most of the way before IK takes over.
			float BlendWeight(float Stance) const { return FMath::Lerp(StartWeight, Stance, FMath::Square(Progress)); }
		};
		FFootRecovery Feet[2];
		bool bPelvisNearWall = false;
		FRogueHangWallDrive Wall;
	};
	FForcedHangState ForcedHang;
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
		FClimbBodySwingSettings BodySwing;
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

	// Crossfade from the previous pose's IK weights to the incoming clip's live curves.
	float ClimbStanceFrom[RogueClimbLimb::Count] = {};
	float ClimbStanceBlend = 1.f;
	float ClimbStanceBlendRate = 0.f;

	// Foot stance before the per-leg hang blend, for idle interpolation and clip switches.
	float FootStanceWeight[2] = {};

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
	// Keep the last evaluated pose in its original frame until the rig consumes the rebased grips.
	TOptional<FTransform> HangVisualBeforeRebase;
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
	// Up and down probe in mutually exclusive modes. Keep the last actual face hit below the lip,
	// including its component and triangle, before applying any animation offsets to the targets.
	FHitResult MantleLipHit;
	// Mantle up switches from the wall start to the landing when its first warp ends.
	// Mantle down uses the wall frame at the lip throughout. X points into the face and Z toward the head.
	struct FMantleCatch
	{
		FTransform Wall = FTransform::Identity;
		FTransform Top = FTransform::Identity;
		FRogueRideMotion LipMotion;
		float FirstWarpEnd = 0.f;
		bool bTopValid = false;
		bool bOnTop = false;
		const FTransform& Support() const { return bOnTop ? Top : Wall; }
	} MantleCatch;
	bool bMantleLedgeAvailable = false;
#if ENABLE_DRAW_DEBUG
	// The climb test maps can run without a HUD. Project the current probe's label on the debug canvas.
	FDelegateHandle MantleLabelHandle;
	FVector MantleLabelPosition = FVector::ZeroVector;
	FString MantleLabelText;
	FColor MantleLabelColor = FColor::White;
	uint64 MantleLabelFrame = 0;
	void DrawMantleLabel(UCanvas* Canvas, APlayerController* Controller) const;
#endif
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
