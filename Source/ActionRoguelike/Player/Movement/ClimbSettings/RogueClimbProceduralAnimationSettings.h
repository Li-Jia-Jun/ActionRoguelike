#pragma once

#include "CoreMinimal.h"
#include "RogueClimbProceduralAnimationSettings.generated.h"

class UCurveFloat;

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbLimbSetupSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftFootSocketName = FName("foot_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightFootSocketName = FName("foot_r");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftFootStanceCurveName = FName("Stance_FootL");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightFootStanceCurveName = FName("Stance_FootR");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftHandStanceCurveName = FName("Stance_HandL");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightHandStanceCurveName = FName("Stance_HandR");

	// Live hand bones the corner-turn pins trace from, so a hand pins where the corner CLIP reached (the corner clips carry
	// no baked contacts). The feet trace from LeftFootSocketName / RightFootSocketName the same way.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftHandSocketName = FName("hand_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightHandSocketName = FName("hand_r");

	// Limb roots for the reach measure (the chain's first joint). Hands measure to Left/RightHandSocketName (the palm
	// contact); feet to the tips below (the ball - where the foot pins aim - not the ankle).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftHandRootBoneName = FName("upperarm_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightHandRootBoneName = FName("upperarm_r");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftFootRootBoneName = FName("thigh_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightFootRootBoneName = FName("thigh_r");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName LeftFootReachTipName = FName("ball_l");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb Setup")
	FName RightFootReachTipName = FName("ball_r");
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbFootIKSettings
{
	GENERATED_BODY()

	// Sphere radius of the foothold probe - the search tolerance around the foot.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeRadius = 12.0f;

	// How far toward the wall (from the backed-off origin) a foot may reach and still count as planted - the IK
	// reachability range. Beyond this the foot hangs/tucks.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeReach = 45.0f;

	// How far to back the sweep origin OFF the wall (along the plane normal) so it starts in free space in front of the face.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeBackoff = 25.0f;

	// Hysteresis (Schmitt trigger): while a foot is already PLANTED its foothold search widens by this - on both the
	// sphere radius and the reach - so it takes a clearly-gone foothold to flip to hanging. Harder to release than to
	// acquire, which stops the plant/hang flicker at ledge edges. 0 = no hysteresis.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float FootProbeReleaseHysteresis = 15.0f;

	// Idle latch: when the climb move push (GetClimbMoveSpeedFraction) is at or below this, movement counts as idle and a
	// hanging foot is NOT allowed to re-plant - so a foot at an edge settles into a stationary dangle instead of
	// flickering plant<->hang (that oscillation is only visible at idle). Above it (moving) feet re-plant normally.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float FootPlantIdleInputDeadzone = 0.05f;

	// Temporal debounce: once a foot's plant<->hang state flips, it must hold the new state for this long before it may
	// flip again. Stops the plant/hang state switching too frequently at a ledge edge (a time rule, complementing the
	// position-based idle latch and release hysteresis above). 0 = off.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float FootHangCooldownSeconds = 0.12f;

	// Seconds for a full linear blend between braced and dangling on a regular climb, in either direction.
	// The leg pose and surface warp share this timing. Zero switches immediately.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float LegHangBlendTime = 0.5f;

	// How quickly a hanging foot releases its IK weight. Forced hangs also use this rate to drop the leg
	// before the recovery curve takes over. Exponential (1/s), about 95% in 3/speed seconds. Zero is instant.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Foot IK", meta = (ClampMin = "0.0"))
	float FootHangBlendSpeed = 10.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbHandIKSettings
{
	GENERATED_BODY()

	// Sphere radius of the hand-grip probe (search tolerance around the anchor).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float HandProbeRadius = 12.0f;

	// How far toward the wall (from the backed-off origin) to search for the grip.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float HandProbeReach = 40.0f;

	// How far to back the sweep origin OFF the wall (along the plane normal) so it starts in free space in front of the face.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float HandProbeBackoff = 25.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbLimbIKSettings
{
	GENERATED_BODY()

	// Stance-curve value above which a limb counts as "holding" (fires the commit that establishes the world pin).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float LimbStanceThreshold = 0.5f;

	// A limb whose NEW grip (the new clip's plant on a clip switch; its idle grip in the idle retreat) is within this of its
	// current one keeps the current one - a hop that short just looks restless.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float LimbRegripMinDistance = 8.0f;

	// How far the pinned contact is held OFF the wall surface, along the surface normal (the "lip" standoff) - hand/foot
	// thickness, or a grip that stands proud of the face. Applied to the Control Rig target (LocalLocation) each tick from
	// the raw on-surface pin, so it never accumulates on a held pin. 0 = flush on the surface.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float LimbPinSurfaceOffset = 2.0f;

	// IK FOLLOW - how fast the limb IK reaches what the climb asks for: ONE rate for both the IK target (where) and the IK
	// weight (how much - it chases the destination clip's stance curve). Exponential: each tick closes FollowSpeed x dt of the
	// remaining gap - ~63% after 1/speed s, ~95% after 3/speed s (15 -> 0.2 s). 0 = no smoothing (raw target and curve).
	// The target is followed in the body's frame while APPROACHING a plant (it rides with the body, so the body's travel adds
	// no lag) and in world while HELD (a held pin doesn't move, so a settled plant gets none): only real jumps are eased - an
	// acquire, a relocation, a direction change. A limb that was invisible last tick (weight 0) starts AT its target, never from
	// a stale point. Inside a blendspace clip-switch window both use that window's rate instead (bClipSwitchBlend). Lock and
	// release use the RAW stance value, so pin timing is unaffected. A re-grip arc replaces the target follow while in flight.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ClampMin = "0.0"))
	float LimbIKFollowSpeed = 15.0f;

	// --- LIMB IK COLLIDERS (for the Control Rig's Climb Limb IK node, FRigUnit_RogueClimbLimbIK) ---
	// The climb wall as mesh-space half-spaces the knees/elbows keep clear of (ClimbLimbIKPlanes -> the node's Planes pin).
	// Sustained climb: the dominant plane. Inner corner turn: both faces (the free space is in front of both). Outer corner
	// turn / off the wall: none - around a convex edge the old face's plane runs through open air. A plane is the baseline
	// for flat walls; bumps and holes need world probes (not yet).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK")
	bool bPublishLimbIKWallPlanes = true;

	// How far the knee/elbow joint's CENTRE must stay off the wall surface: the joint's own thickness plus a little air.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bPublishLimbIKWallPlanes"))
	float LimbIKWallMargin = 8.0f;

	// Stance-curve value at/above which a predictive approach WORLD-LOCKS (the plant). Below it the destination re-resolves
	// each frame against the live root (folding in the body's travel - no fall-short); at/above it the pin freezes in world.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PredictiveLockStanceValue = 0.95f;

	// BLENDSPACE CLIP SWITCH (e.g. W then D: Up -> Up-Right mid-strike): the dominant clip - and with it every limb's destination
	// landing - changes at once. For as long as the POSE takes to crossfade (GetClimbClipSwitchBlendTime: read off
	// ClimbBlendSpace's own smoothing, so there's nothing to keep in sync) the limbs blend instead of popping: the IK follow
	// runs at a rate covering ~95% of that time for the target AND the weight, and the weight eases OUT instead of dropping
	// to 0 when the new clip says the limb is mid-swing. Progress within ONE clip is unaffected (its plant-to-plant jumps
	// happen at weight 0). Off = the old instant switch (the follow keeps LimbIKFollowSpeed).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK")
	bool bClipSwitchBlend = true;

	// CLIP-SWITCH RE-GRIP (case "locked + new clip in stance"): on a switch, a LOCKED limb the new clip also has in stance
	// would otherwise keep its old hold - a pose that suits the old clip, not the new one. Instead it re-grips: it lets go
	// and travels the re-grip arc (lift, travel, place + peel) onto the new clip's plant. All qualifying limbs go at once -
	// while moving the policy follows the input instantly; scheduling is for idle only. Once per limb per plant (a flickering
	// switch can't make it hop); a new plant within LimbRegripMinDistance keeps the hold. Off = keep the hold (the reach
	// leash keeps it in reach until the clip swings it).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK")
	bool bRegripOnClipSwitch = true;

	// Arm void fallback: when a hand is in its stance but found no grip, sample along the segment from the intended (void)
	// grip back to the last good grip and pin to the climbable hit NEAREST the void (most reach). These are the two sample
	// positions (0 = at the void target, 1 = at the last grip); "near" is checked first. None hit -> grace-hold the last grip.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandFallbackSampleNear = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Limb IK", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandFallbackSampleFar = 0.75f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbReachSettings
{
	GENERATED_BODY()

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
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reach")
	bool bLimbReachLeash = true;

	// REACH LIMITS ARE MID-JOINT ANGLES: the interior elbow / knee angle at the limit (180 = straight), like the solver's
	// MinMidAngle on the folded side. Each converts to a distance per limb with the law of cosines on that limb's own upper /
	// lower bone lengths (GetLimbReachRatioForMidAngle) - the span grows very slowly near straight (sin(theta/2) for equal
	// bones: 128 deg is already 90% of the reach), so an angle is what reads on screen.
	// The leash's limit: how far a held limb may open before the body drags its hold. At or below the reach cap's
	// LimbReachSoftStartMidAngle, the cap never touches a pinned limb.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reach", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bLimbReachLeash"))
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
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reach")
	bool bCapLimbReach = true;

	// Mid-joint angle where the cap starts easing (keep it >= LimbLeashMaxMidAngle).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reach", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bCapLimbReach"))
	float LimbReachSoftStartMidAngle = 128.0f;

	// The hard ceiling, as a mid-joint angle. At/below SoftStart = a plain hard cap at this angle.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reach", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bCapLimbReach"))
	float LimbReachLimitMidAngle = 144.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbIdleRetreatSettings
{
	GENERATED_BODY()

	// STAGED idle retreat (needs ClimbIdleClip). On returning to idle, a limb caught mid-swing retreats to its idle grip
	// immediately, but limbs that were GRIPPING HOLD their move grips - so a quick resume is seamless. Only after the body has
	// been idle this long (no move input, else it wouldn't still be idle) do the gripping limbs ALSO retreat to the authored
	// idle pose - SEQUENCED (the knobs below), never all at once. 0 = start the sequence as soon as idle begins.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Idle Retreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatDelaySeconds = 0.5f;

	// Within a pair, the follower releases this long after the lead - overlapping, but never simultaneous.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Idle Retreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatPairStagger = 0.1f;

	// Within a pair: true = the HAND leads; false = the more-displaced limb leads.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Idle Retreat")
	bool bIdleRetreatPairHandLeads = true;

	// Pause between a step's limbs arriving and the next step starting. 0 = start the next step on arrival.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Idle Retreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatStepGap = 0.05f;

	// Safety: a step that hasn't arrived this long after it started moves on anyway, so the sequence can't stall. Keep it
	// above the longest swing (distance / RegripSwingSpeed), or the next step starts while a limb is still travelling.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Idle Retreat", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float IdleRetreatStepTimeout = 2.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbRegripSettings
{
	GENERATED_BODY()

	// Off = the limb-IK spring slides the target along the wall to the new grip instead (no lift, no peel).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip")
	bool bRegripArc = true;

	// Arc OFF only: a re-gripping limb has ARRIVED once its spring-eased IK target is within this of the new grip (the move
	// is then the IK follow sliding the target across; LimbIKFollowSpeed sets how long it takes).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ForceUnits = "cm", ClampMin = "0.1", EditCondition = "!bRegripArc"))
	float RegripArrivalTolerance = 2.0f;

	// Travel speed: a swing lasts its distance / this, but at least RegripSwingMinDuration.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ForceUnits = "cm/s", ClampMin = "1.0", EditCondition = "bRegripArc"))
	float RegripSwingSpeed = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ForceUnits = "s", ClampMin = "0.01", EditCondition = "bRegripArc"))
	float RegripSwingMinDuration = 0.3f;

	// Peak lift off the wall, as a fraction of the swing distance (a short re-grip barely hops, a long one arcs), capped at
	// RegripSwingMaxLift.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ClampMin = "0.0", EditCondition = "bRegripArc"))
	float RegripSwingLiftRatio = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bRegripArc"))
	float RegripSwingMaxLift = 15.0f;

	// Optional timing profile along the arc (X = time 0..1, Y = progress 0..1, should start at 0 and end at 1). Empty = a
	// smoothstep ease-in/out. Shape it for a quick lift and a soft set-down: steep at the start, flattening into the end.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (EditCondition = "bRegripArc"))
	TObjectPtr<UCurveFloat> RegripSwingProfile = nullptr;

	// Effector PEEL during a swing: the published normal (what the Control Rig orients the hand/foot from) leans toward the
	// in-plane "away from the body" direction and back, tracking the lift (0 on both grips, peak mid-swing). With the palm/
	// sole laid across the normal, the edge nearest the body comes off first and the far edge (fingertips/toes) leaves last
	// and lands first. Negative flips it; 0 = no peel.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ForceUnits = "deg", ClampMin = "-90.0", ClampMax = "90.0", EditCondition = "bRegripArc"))
	float RegripHandPeelAngle = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Regrip", meta = (ForceUnits = "deg", ClampMin = "-90.0", ClampMax = "90.0", EditCondition = "bRegripArc"))
	float RegripFootPeelAngle = 15.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbWeightShiftSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift")
	bool bIdleWeightShift = true;

	// The body shifts by (load-bearing centroid - all-four centroid) x these, split along the wall: sideways (horizontal) and
	// up/down (gravity flattened onto the wall). A single limb lifting shifts toward the other three; a diagonal pair barely
	// shifts (the support diagonal runs through the body's centre).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftLateralGain = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftVerticalGain = 0.3f;

	// Cap on the along-wall shift. Keep it small: two-bone IK can't stretch, so a planted limb would pull off its hold.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftMaxDistance = 8.0f;

	// Hips pressed toward the wall while a HAND is unloaded (keeps the weight on the feet). Separate from the cap above.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftHipInDepth = 3.0f;

	// Hip-in fades out as the wall leans back into a slab (climbers stand OFF a slab): full on vertical/overhang, zero once
	// the wall leans back this far.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "deg", ClampMin = "1.0", ClampMax = "90.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftHipInSlabFadeAngle = 30.0f;

	// The step's limbs unload at its start; they LIFT this much later, so the body is already moving. 0 = lift at once (the
	// body then shifts during the swing).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "s", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftLead = 0.12f;

	// Critically damped smoothing of the shift (no overshoot): ~60% of the way after this long, ~90% after twice it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "s", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftSmoothingTime = 0.12f;

	// Speed cap on the shift (incl. hip-in; the chest follows the shift, so its rotation rate is capped with it). The
	// smoothing alone can move fast when the target jumps far - crossed limbs put the load centroid well across, and the
	// next step can swing it to the other side. 0 = uncapped.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "cm/s", ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftMaxSpeed = 25.0f;

	// Chest (a): sideways tilt toward the supporting side - the chest's top swings toward the sideways shift. 0 = off.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (EditCondition = "bIdleWeightShift"))
	float WeightShiftChestTiltPerCm = 1.0f;

	// Chest (b): lean back as the hips press in, sized to keep the shoulders where they were (atan(hip-in / shoulder
	// height)) so the planted arms are unaffected. 1 = that exact counter, 0 = off.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ClampMin = "0.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftChestLeanScale = 1.0f;

	// Pelvis-to-shoulder distance, for sizing the lean-back.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weight Shift", meta = (ForceUnits = "cm", ClampMin = "1.0", EditCondition = "bIdleWeightShift"))
	float WeightShiftShoulderHeight = 50.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbDeadHangSettings
{
	GENERATED_BODY()

	// --- DEAD HANG (RefreshDeadHang) ---
	// Both feet hanging and no input: the body hangs from the pinned hands - it moves to the LOWEST spot where both arms are
	// within the hands' leash limit (at DeadHangLeashMaxMidAngle) and the shoulders stay clear of the wall, i.e. it swings in
	// under the hands and sinks until the first arm straightens. Presentation only: the offset is added to ClimbBodyShift (the
	// rig's pelvis offset) - the capsule and the coverage grid never move. While fully hanging there's no idle retreat, and a
	// hand caught mid-swing goes back to its last grip. Publishes DeadHangAlpha.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dead Hang")
	bool bDeadHang = true;

	// How long the full hang must sit with no input before the body starts to sink.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dead Hang", meta = (ForceUnits = "s", ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangDelaySeconds = 0.3f;

	// How fast DeadHangAlpha (and with it the drop) eases in and back out (1/s, exponential: ~95% in 3/speed s). Out is
	// faster: input should pull the body back up promptly. 0 = instant.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dead Hang", meta = (ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangBlendInSpeed = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dead Hang", meta = (ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangBlendOutSpeed = 10.0f;

	// The HANDS' leash limit while the dead hang holds them, as a mid-joint angle (180 = straight): the leash limit eases from
	// LimbLeashMaxMidAngle to this with DeadHangAlpha, and the body settles where both arms are within it. 164 = ~16 deg of
	// elbow bend (~99% of the reach) - nearly straight arms.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dead Hang", meta = (ForceUnits = "deg", ClampMin = "30.0", ClampMax = "180.0", EditCondition = "bDeadHang"))
	float DeadHangLeashMaxMidAngle = 164.0f;

	// As the body swings in under the hands, the shoulder joints stay at least this far in front of the wall the hands are on
	// (cm) - roughly the shoulder joint to the front of the chest, so the torso rests against the face instead of entering it.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dead Hang", meta = (ForceUnits = "cm", ClampMin = "0.0", EditCondition = "bDeadHang"))
	float DeadHangShoulderClearance = 15.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbBodySwingSettings
{
	GENERATED_BODY()

	// Effective upper-body mass, including the arms. Chest inertia scales with this mass.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ForceUnits = "kg", ClampMin = "10", UIMax = "80"))
	float ChestMass = 31.f;

	// Effective pelvis and leg mass. Both masses contribute to the load at the grips.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ForceUnits = "kg", ClampMin = "10", UIMax = "100"))
	float HipMass = 42.f;

	// Resistance to horizontal motion relative to the loaded grips. Leaves vertical damping unchanged.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0", ClampMax = "1"))
	float BodySwingDamping = 0.30f;

	// Extra resistance starts at this swing speed around the loaded grip(s) and peaks at twice this speed.
	// Measured separately for the chest and pelvis, excluding motion shared with the grips.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ForceUnits = "cm/s", ClampMin = "1", UIMax = "1500"))
	float SwingSpeedDampingThreshold = 300.f;

	// Maximum extra damping rate (1/s) along the swing arc. Zero disables it. Leaves arm extension to the support springs.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0", ClampMax = "60"))
	float HighSpeedDampingStrength = 60.f;

	// Resistance to shoulder roll during arm support. At full rod support the shoulders follow the rod.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0", ClampMax = "1"))
	float TorsoAngularStiffness = 0.30f;

	// Resistance to bending between the chest and pelvis. Higher values reduce hip lag.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0", ClampMax = "1"))
	float SpineStiffness = 0.30f;

	// Multiplier on the grip-to-shoulder spring. Higher values make the shoulder follow the loaded hand more tightly.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0.25", ClampMax = "2"))
	float ArmStiffness = 1.f;

	// Multiplier on damping along each arm or the virtual rod. Higher values resist changes in length.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0", ClampMax = "2"))
	float ArmDampingScale = 1.f;

	// Multiplier on active shortening of the arms. Zero removes the voluntary pull-up but still respects wrist reach.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body Swing", meta = (ClampMin = "0", ClampMax = "2"))
	float ArmContraction = 1.f;
};
