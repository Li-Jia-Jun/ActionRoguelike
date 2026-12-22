#pragma once

#include "CoreMinimal.h"
#include "RogueClimbSurfaceSettings.generated.h"

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbDetectionSettings
{
	GENERATED_BODY()

	// ENTRY facing: the hand seed's wall must face the climber within this (horizontal, degrees) to grab.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "degrees"))
	float MinHorizontalDegreesToStartClimbing = 25.0f;

	// FRAMELESS climb probe reach: when a climb starts with no frame and no caches to build from (the rare hand-off without
	// either), the hand row is looked for this far ahead of the capsule centre (cm). The grab from the air doesn't use it - it
	// looks as far as GetClimbEntryProbeReach and grabs on the Mover|Climbing|Entry trigger (ClimbEntryContactGap, LeadTime, MaxGap).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "cm"))
	float ClimbSampleReach = 70.0f;

	// The MANTLE probes' lift up the wall while climbing (GetClimbSampleUpBias): hands reach high, legs curl.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "cm"))
	float OnClimbAdditionalOffset = 20.0f;

	// While climbing, tilt the capsule (and thus the mesh + detection) to lie against the surface: its up-axis
	// follows the wall's up-slope, its forward faces into the wall. On a vertical wall this is a no-op; on a
	// slanted wall it reads far better than standing bolt-upright. Toggle off to keep the old world-vertical pose.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection")
	bool bAlignToClimbSurface = true;

	// HAND PURCHASE: the hand row's cells within this of the body's column (cm along the surface) are the hands' holds.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbHandWindowHalfWidth = 35.0f;

	// THE LIP: with no wall at the idle hands' height, the hand row looks lower - up to this far (cm) - for the highest wall
	// below it, and the hands hold that edge: a hang at a ledge (the mantle down's hand-off), a grab at a wall's top, the top
	// of a climb a moment longer (more time for the mantle up). 0 = the hands hold only at their idle height.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbHandRowLipSearch = 30.0f;

	// Holds the hand row needs to GRAB ON and STAY ON (CanClimbNow). 1 = a single handhold is enough to cling.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ClampMin = "1"))
	int32 ClimbHandRowMinCells = 1;

	// Holds the hand row needs to MOVE (CanMoveWhileClimbing); below it a single handhold reads as an idle cling (the climb
	// mode zeros the along-wall intent). Keep >= ClimbHandRowMinCells.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ClampMin = "1"))
	int32 ClimbHandRowMinCellsToMove = 2;

	// The corner probe's SAME FACE test: a hit within this of the climb frame's normal is the same face (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "degrees"))
	float MaxClimbNormalDeviationDegrees = 35.0f;

	// The grab and corner probe's overhang limit, and the mantle's strict face rule (both ways).
	// Also limits the body and stride when ceiling climbing is disabled.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "89.0"))
	float MaxWallTiltFromVerticalDegrees = 40.0f;

	// Per-sample cutoff for grabs, corners and climbs without ceiling support.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Detection", meta = (ForceUnits = "degrees", ClampMin = "0.0", ClampMax = "90.0"))
	float ClimbSurfaceCeilingDegrees = 80.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbSamplingSettings
{
	GENERATED_BODY()

	// Cells across (sideways). Cost = ~2 line traces per cell per climbing tick.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ClampMin = "2", ClampMax = "32"))
	int32 ClimbSurfaceMapColumns = 7;

	// Cells along the wall's up.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ClampMin = "2", ClampMax = "32"))
	int32 ClimbSurfaceMapRows = 9;

	// How far to each side of the capsule centre the map reaches (cm, along the surface) - cover a sideways reach.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbSurfaceMapHalfWidth = 70.0f;

	// Lowest and highest rows, along the wall's up from the walking body's centre (the capsule centre less ClimbCapsuleVerticalOffset;
	// cm, along the surface) - below the feet to above the hands' reach.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm"))
	float ClimbSurfaceMapBottom = -110.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm"))
	float ClimbSurfaceMapTop = 90.0f;

	// THE MOVE'S LEAD: how far past the limbs' holds the map reaches toward the stick (cm, along the surface) - past the hands'
	// going up, the feet's going down, the outermost limb's sideways (MakeClimbMapShape). The next strike's holds and the body
	// there are read within it: the stride check looks no farther ahead, and checks again as each hand lets go. The map is built
	// round the body every tick, so it needn't see a whole stride ahead; the corner and mantle probes trace on their own.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbSurfaceMapMoveLead = 70.0f;

	// The START trace (the one cell traced straight into the wall; the rest are marched) begins this far IN FRONT of the
	// plane (cm) - past anything that bulges toward the climber (a hold), so it begins in free space.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbSurfaceMapFrontReach = 40.0f;

	// ...and looks this far BEHIND the plane (cm). Deeper = no wall at that cell (the next one nearest the body is tried).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbSurfaceMapBackReach = 80.0f;

	// A march step whose surface normal turns more than this from the cell it left (degrees) is an edge or a corner, not a
	// curve: the march stops there. Round a cylinder of radius R one cell turns by spacing / R radians (a 23 cm spacing on a
	// 75 cm radius: ~18 degrees). A sharp outer edge is never crossed anyway (its far side runs parallel to the step's down
	// trace); this limit is for inner corners and tight bends.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "deg", ClampMin = "1.0", ClampMax = "89.0"))
	float ClimbSurfaceMapMaxTurnPerCell = 50.0f;

	// SNAP RADIUS, in cells (one cell ~24 cm with the defaults): a warped point (the pose warp, a planned hold) past the wall's
	// edge moves onto the surface it finds within this, and the warp fades out as that surface gets farther - full up to half
	// of it, none at all of it. Beyond it (a foot dangling over a void) nothing is warped: the clip's pose stays.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ClampMin = "0.25", ClampMax = "4.0"))
	float ClimbSurfaceMapSnapCells = 1.0f;

	// PINS THROUGH THE MAP: each baked hold is warped onto the real surface (same (u, v) and clearance, measured from the
	// surface there) and kept within the leash's reach of the limb's root before the confirming trace - which then runs along
	// the local normal. So a pin lands where the warped swing arrives. Off = the flat-wall anchor traced along the plane normal.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map")
	bool bPlacePinsThroughSurfaceMap = true;

	// SURFACE WARP of the pose (the Control Rig's Climb Surface Warp node, before the Climb Limb IK): publishes
	// ClimbSurfaceWarpWeight - eased to 1 while climbing with a map, back to 0 otherwise (the last map is kept meanwhile, so the
	// warp fades out instead of dropping). Off = weight 0, the pose isn't warped.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map")
	bool bClimbSurfaceWarp = true;

	// How fast ClimbSurfaceWarpWeight eases in and out (1/s, exponential: ~95% in 3/speed s). 0 = instant.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ClampMin = "0.0", EditCondition = "bClimbSurfaceWarp"))
	float ClimbSurfaceWarpBlendSpeed = 8.0f;

	// --- SEED ROWS + CLIMB FRAME ---
	// The map grows from two rows of the wall: the HAND row (where the idle hands hold) is traced first and marched over every
	// cell it can reach; the FEET row (where the idle feet stand) only fills what the hands can't reach - past a ledge or a gap.
	// Their heights come from ClimbIdleClip's baked holds (the average of the two hands / the two feet, from the capsule centre
	// along the wall's up). These are the fallback without contact data, from the walking body's centre (the capsule centre less
	// ClimbCapsuleVerticalOffset). Keep both inside ClimbSurfaceMapBottom..Top: a row
	// outside the map is traced at the map's edge row instead (logged once).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm"))
	float ClimbHandRowFallbackHeight = 80.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ForceUnits = "cm"))
	float ClimbFeetRowFallbackHeight = -90.0f;

	// Each seed row is traced at the body's column first, then this many columns to either side (nearest first) until one hits.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface Map", meta = (ClampMin = "0", ClampMax = "4"))
	int32 ClimbSurfaceMapSeedSideCells = 1;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbFrameSettings
{
	GENERATED_BODY()

	// The climb frame's NORMAL is the map's normals sampled down a strip from the feet row to the hand row (the whole body,
	// so the capsule's tilt fits hands and feet), weighted by how much surface is under each sample. How far to either side of
	// the body's column the strip reaches (cm along the surface): 0 = the body's column only; wider = calmer on faceted rock,
	// but near an inner corner the side wall starts to tilt the frame.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Frame", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbFrameStripHalfWidth = 0.0f;

	// Smoothing on the frame's normal (1/s, exponential; 0 = raw). The strip average already calms a smooth surface; this is
	// for faceted meshes - and every bit of it is lag on a curve (the grid's plane ran at 10).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Frame", meta = (ClampMin = "0.0"))
	float ClimbFrameNormalSmoothingSpeed = 20.0f;

	// NORMALS FROM THE SURFACE'S SHAPE (FClimbSurfaceMap::SampleShapeNormal) for the climb frame (the strip - and so the stride
	// check's destination frame) and the move direction: the cross product of the map's neighbouring points, instead of the
	// normal of the triangle each trace hit. On a faceted mesh (UE's cylinder has 32 sides: 11.25 deg each) the traced normal
	// stays put across a facet and jumps at its edge - the frame stepped, flipped back and forth at each edge for a few ticks,
	// and the body, the map and the limbs shook. Shape normals turn smoothly; on a flat wall they're the face's normal. Holds
	// and pins keep the traced normal (the real contact). Off = the traced normals.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Frame")
	bool bClimbFrameShapeNormals = true;

	// MOVE DIRECTION along the surface: the body moves along the surface's tangent this far ahead of it in the stick's direction
	// (cm along the surface). 0 = the tangent right at the body: follows a smooth curve exactly (the standoff fixes the tiny
	// per-tick drift). More = turns into a bend early - useful at a crease, but on a convex curve of radius R it aims
	// ~Lookahead / R radians into the wall (the collision and the standoff absorb it, at the cost of grinding on tight curves).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Frame", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbMoveLookahead = 5.0f;

	// THE DEEPEST STEP CLIMBED OVER (cm off the face you're on): a block, ledge or recess no deeper than this is climbed over
	// in stride. Between this and CornerLandingDepth a step is too deep to climb over and too shallow to turn round: blocked
	// (the dead band, verdict 14). The stride's (Option 2) limit; the corner probe only reports which side of it a step is.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Frame", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbStepOverMaxDepth = 25.0f;

	// HOW EARLY THE BODY MOVES OUT FOR A STEP (cm along the surface): a step sticking out of the wall pushes the body out by as
	// much as it rises past the standoff's gap (GetClimbBodyStandoff) once under the capsule, and already as it nears - a
	// ClimbStepOverMaxDepth step starts counting this far from the capsule's outline, less with distance (a shallower one,
	// closer). Longer = an earlier, gentler move out; the move itself is capped at ClimbIntoWallSpeed. 0 = only once it's under
	// the capsule.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Climb Frame", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbStepClearanceLead = 30.0f;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbCapsuleSettings
{
	GENERATED_BODY()

	// FIT TOLERANCE for the climb's capsule fits (the grab, the stride check, the mantle up's landing, the mantle down's
	// corridor): the test capsule shrinks by this (cm), so a minor penetration the move resolves on its own still fits. The real
	// capsule keeps its size. With a climb capsule thinner than the standoff (ClimbCapsuleRadius < ClimbWallStandoff) the body
	// already sits clear of a flat wall, so this can be small. (The corner turn's poses test the real capsule instead.)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbFitSkin = 3.0f;

	// THE STANDOFF: how far the capsule centre is held off the wall while climbing (cm) - where the climb clips have the wall
	// (their hands and feet land there). 0 = the walking capsule radius (the body just touching). Used everywhere the climb
	// places the body against a wall (GetClimbStandoff). Keep it >= ClimbCapsuleRadius, or the collision capsule is held inside
	// the wall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbWallStandoff = 0.0f;

	// THE CLIMB CAPSULE: the capsule's radius while in any climb mode (cm) - about the torso, not the walking body's swinging
	// arms. Smaller than the standoff, it sits clear of a flat wall (no grinding, no snagging after a corner turn). It grows back
	// to the walking radius once out of the climb, where that fits. Projectiles hit the mesh's physics asset, not the capsule,
	// so this doesn't change what can hit the climber. 0 = keep the walking radius.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbCapsuleRadius = 25.0f;

	// THE CLIMB CAPSULE's half height in any climb mode (cm; at least its radius, at most the walking half height). It shrinks
	// round the capsule's centre - the body and the mesh stay put, both ends come in - and grows back to the walking half height
	// once out of the climb, where that fits: where the mesh stands, or else moved out of what it overlaps (a floor the legs
	// dipped into, a slab's foot) by the smallest push that frees it, eased (ClimbVisualEaseHalfLife). Every climb fit (the grab, the stride check, the corner turn's
	// poses, the mantles) and the step clearance's footprint use it. 0 = keep the walking half height.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ForceUnits = "cm", ClampMin = "0.0"))
	float ClimbCapsuleHalfHeight = 0.0f;

	// THE CLIMB CAPSULE's vertical offset in any climb mode (cm, along the capsule's up; + = up). The walking capsule is centred
	// at the pelvis; this moves the short climb capsule up onto the TORSO - the rigid part, the one the braced climb poses
	// carry, the arms and legs folded round it and left to the IK. The capsule moves, the mesh doesn't (it hangs that much
	// lower on the capsule), and it's undone on leaving the climb. Clamped to keep the climb capsule inside the walking
	// capsule's height span (+-(walking half height - ClimbCapsuleHalfHeight)) - so it needs a ClimbCapsuleHalfHeight below
	// the walking one to have any room. The climb's distances from the body (the surface map's rows, its seed-row fallbacks)
	// stay measured from the walking body's centre, so they keep their tuning.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ForceUnits = "cm"))
	float ClimbCapsuleVerticalOffset = 0.0f;

	// THE ROOT EASE: the half-life (s) over which the mesh and the camera catch up with a jump of the capsule they shouldn't
	// show - the capsule's orientation snapping to the wall on the grab and back upright on letting go (the mesh turns from its
	// old rotation round the capsule's centre), the walking capsule pushed out of a floor or a wall on growing back, and the
	// camera's share of the climb's vertical offset. Collision is unaffected: only the mesh and the camera boom are offset. Like
	// inertialization, for the root. 0 = off (they jump with the capsule).
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule", meta = (ForceUnits = "s", ClampMin = "0.0"))
	float ClimbVisualEaseHalfLife = 0.08f;

	// THE CAMERA while the climb capsule carries its vertical offset (ClimbCapsuleVerticalOffset): off = the camera boom rises
	// with the capsule, eased (ClimbVisualEaseHalfLife); on = it stays at the walking body's centre, as if there were no offset.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Capsule")
	bool bClimbCameraKeepsWalkingHeight = false;
};

USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FClimbRollingBallTuning
{
	GENERATED_BODY()

	// --- The rolling ball (RogueClimbRollingBall.h) ---
	// A ball the size of the climb capsule (its radius = GetClimbCapsuleSize's) rolled along the hand row's height to each side
	// with sphere sweeps: it follows the outer surface of whatever is there, bridges what it can't fit into and nestles in
	// creases - the body's view of the wall. The corner probe reads it (ReadCornerFromBall). ADAPTIVE STEPS: the long step on a
	// smooth stretch (cm of the ball centre's path; capped at 0.9 x the radius so the ball pivots round an edge instead of losing
	// it), the short step right after one that turned ClimbBallSmoothDegrees or more, doubling back up while smooth.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rolling Ball", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbBallStep = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rolling Ball", meta = (ForceUnits = "cm", ClampMin = "1.0"))
	float ClimbBallMinStep = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rolling Ball", meta = (ForceUnits = "degrees", ClampMin = "0.1", ClampMax = "90.0"))
	float ClimbBallSmoothDegrees = 8.0f;
};
