# Climbing — Get up

A climb can end up lying on walkable ground: a giant's skin turns under a resting climber, a corner turn's carry hands back onto a face that became walkable, or the climb crests a shallow top, which it now crawls over instead of mantling ([below](#shallow-tops-no-mantle)). Before, the climb let go there on its own (`CanClimbNow()` false → Falling → land) and stood the capsule upright in one tick, even when the skin only passed through walkable for a moment. Now one rule, in the mover component, covers every state no fixed clip owns: **lying on the ground, the climb holds it, and the next input gets up** through an authored get-up clip. The body lies when the surface it lies against slopes within 25° for 0.2 s, **n · up ≥ cos 25°**, and stops lying once it passes the walkable limit, **n · up < cos 40°**. The get-up puts the clip's first frame, as authored, onto the ground under the pelvis (its floor on the ground's normal, its head's way on the body's, its pelvis on the body's at its own height): **mesh = (the root from where the montage locks it) · ClipToWorld**. A clip that lies down by its root, as the climb does, needs no turn, and its root motion stands the capsule up. The mesh is held where the climb had it and eased into its new place with the montage's own blend weight, **ease = (base⁻¹ · MeshOld · capsule⁻¹) × (1 − w)**, so the start doesn't pop; the AnimBP needs nothing get-up-specific. Part of the [Climbing docs](README.md).

![Three panels, side views. 1, lying: the climb holds the ground. A climber lies face down along gently sloping ground, the climb capsule along the body; the ground counts as lying once its slope is within 25 degrees for 0.2 seconds, and stops counting past 40 degrees; lying, there are no climbing moves, and any stick push or jump gets up. 2, the mesh turns onto the ground, drawn for a clip lying by its pose over an upright root: the climb lies down by turning the mesh (its up along the body, toward the head), such a clip by its pose (its up the ground's normal); the clip's first frame is put on the ground under the pelvis, its floor on the ground's normal, its head's way on the body's, its pelvis on the body's; a clip lying by its root, Y down, needs no turn, and its root motion stands the capsule up itself; the mesh is held where the climb had it, an offset on the capsule eased out by the montage's own blend weight, so the outgoing climb pose doesn't jump. 3, crossfade, then stand: the montage blends in from the climb pose, the climb's IK and weight shift fade with it; the clip stands the body up on the slope, then the slope eases out to vertical about the feet; it ends in Walking after the walking capsule's fit test.](images/get-up.svg)

## The rule
- **Where it applies:** every state no fixed clip owns.

| State | The rule |
|---|---|
| The climb, idle or moving | applies |
| Forced hang | On supported ground, both prone and face-up landings keep the two-hand grip until a fresh press. |
| A corner turn held at its rest (the mid pose, the turn's idle) | applies |
| A corner strike (the playhead moving), mantle up / down, the get-up itself | doesn't: a fixed clip is playing |
| Walking, falling | doesn't |

- **The surface the body lies against, n:** the climb frame's normal; at a corner turn's rest, the crease's bisector (Mid's pose faces into it, standing along the corner line). On a moving giant both ride the skin. This is the body's plane: the climb frame is the surface along the body's whole column, feet to hands, eased. The get-up then stands on the ground under the pelvis, which can differ ([below](#the-get-up)).
- **Lying** (`RefreshGetUpGround`, in the pre-sim tick right after the climb surface):
  - starts once n · up ≥ cos `GetUpLieSlopeDegrees` (25°) has held for `GetUpLieSettleSeconds` (0.2 s);
  - ends once n · up < cos `MantleMaxWalkableSlopeDegrees` (40°).
  - *Why the gap:* a giant's back hovering near 30° while you climb along it with the stick held would otherwise start a get-up you didn't want.
  - Between 25° and 40° the climber keeps the current state. A climber who is already lying down stays there, and one who is climbing can keep moving.
- **While lying** the climber stays attached to the moving surface with climbing moves disabled. An ordinary climb keeps its braced contacts. A forced hang keeps both hanging grips.
- **The next input gets up** (`ShouldBeginGetUp`): any stick push past the idle dead zone, a held one included, or jump.
  - A held stick counts when climbing over a shallow crest. After forced hang, release movement and give fresh input to stand.
  - *Jump too:* on the ground there's nowhere to let go to.
  - *Any direction:* the climb can't move on walkable ground, so the stick has nothing else to do there.
- **`URogueGetUpTransition` comes first** among the global transitions, ahead of the mantle, the corner turn (a stick starts those too) and the climb's jump-off. Mover evaluates transitions before the mode ticks, so at a corner rest the push gets up instead of driving strike 2.
- **No get-up clip** (`GetUpMontage` unset): no lying; a frame that turns walkable ends the climb as before.
- **The code:** `RogueCharacterMoverComponent_GetUp.cpp` (the rule), `RogueGetUpMode` and `RogueGetUpTransition`.

## Choosing the landing pose

When a [forced hang](swing-body-physics.md) settles within `GetUpLieSlopeDegrees` and the pelvis has walkable support, the mover enters **ForcedHang → GroundHold**. Both hands stay anchored, whether the climber lies face down or face up. The body follows the moving grips without starting a montage. The hold tolerates slope changes within the walkable range. A new jolt resumes the swing.

A fresh movement or jump press starts the release. Movement held through the swing must first return to the dead zone. On the press, `SampleGroundLanding` reads both shoulders and the pelvis from the displayed pose. The projected spine gives the heading. The cross product of the left-to-right shoulder vector and the spine gives the chest direction. A positive dot product with the floor normal selects the face-up clip when configured.

The mover validates the floor under the current pelvis. If the pose, placement or montage is unavailable, the grips stay loaded for another press while support holds. On success, **ForcedHang → Recovering** blends the hanging pose directly into frame zero of the selected montage over its Blend In time. **GettingUp** then resumes the same montage with root motion. A one-frame tap is sufficient.

During that blend, `RefreshClimbSkinAnchors` keeps the original body anchor while the hands continue to follow their holds. The new capsule position can be above another component on the same moving platform, as with `LeftRide` and `Dome` in `TestClimbGiantGetUp`. Selecting it mid-release would clear the catch in `SampleClimbRide`. `BeginGetUp` picks up the floor under the pelvis once the release completes.

Ordinary climbs onto shallow tops still use the face-down clip.

## Getting up into a crouch

`SelectGetUpMontage` uses the same `ShouldCrouchOnLanding` rule as mantle up. A crouched mover or a floor with `Movement.CrouchSurface` on its component or owning actor requests a low finish. A walkable hit under the pelvis takes priority. If the trace misses, the last climb support supplies the tag.

| Start | Standard montage | Optional crouch montage in `DA_Climb_Default` | Selection time |
|---|---|---|---|
| Face down | `AM_Getup` | `AM_Getup_Crouch` | `BeginGroundGripRelease` after a forced hang, otherwise `BeginGetUp` |
| Face up | `AM_Getup_Front` | `AM_Getup_Front_Crouch` | `BeginGroundGripRelease`, before the paused first frame |

Each missing crouch montage falls back to the standard montage for that start pose. The original montage settings still enable the respective recovery paths. The mover resumes the same paused clip after grip release and keeps its selection through mesh easing and root motion. `EndGetUp` clears it. Walking then evaluates the floor tag normally.

Both low clips run for 1.5 s at rate 1. They start at the first **played** frame of the corresponding standing montage (source frame 12 for `Getup` and 30 for `Getup_Front` at 60 fps). Their roots turn upright for the walking capsule while the body settles into `A_GiantCrouch_Idle`. Keep root motion enabled with Ref Pose root lock. The 0.56 s Quintic In Out blend starts at the end of the clip and covers the AnimBP transition back to ground locomotion.

## Shallow tops: no mantle
A mantle pulls the body up and over a lip. Where a slab leans back onto a gently sloped top, there's hardly a lip to pull over, and the wall clip's fold reads wrong. With a get-up clip, such a top isn't mantled: the climb crawls over the crest, lies on the top, and the stick held up gets up. The mantle probe measures the bend between the body and the top, **bend = acos(n_face · n_top)**, and stands down under `MantleGetUpMaxBendDegrees` (30°).
- **n_face** is the climb plane (`ClimbDominantSurfaceNormalCache`); the capsule's long axis lies along it, so this is the angle between the body and the top. **n_top** is the top where the mantle would land (its landing trace, `MantleForwardReach` inland of the lip).
- **Only a shallow crest bends this little.** The climb only holds faces steeper than walkable (over 40° from level), and the mantle's top is walkable (40° or less). So a bend under 30° is a slab leaning back onto a sloped top: a rounded top, a dome, a giant's shoulder. A wall to a flat top (90°) and a 45° slab to a flat top (45°) still mantle.
- **The climb can crawl over it:** the surface map ends only at a turn sharper than `ClimbSurfaceMapMaxTurnPerCell` (50° per cell), so a bend under 30°, even a sharp crease, is climbed on. On the top the frame turns walkable, the body lies once within 25° for 0.2 s, and the held stick gets up.
- **Why not get up at the lip:** the mantle arms with the lip 170–220 cm up the wall, and a get-up rises roughly in place (30–60 cm of travel): it would stand the body up on the slab below the crest.
- **Without a get-up clip** the mantle takes every top, as before.
- **Debug:** the mantle probe's verdict, `shallow top: bend N deg - climbing over, the get-up takes it`.

## The get-up
`URogueGetUpMode` (`GettingUp`, tag `Mover.Climb.GetUp`) is a fixed clip like the mantle: the montage plays the pose, and an `FLayeredMove_AnimRootMotion` (OverrideAll) moves the capsule by its root motion. It's in the climb family, so the climb capsule stays and the climb pose stays under the montage while it blends in.
- **The start pose** (`BeginGetUp`): the capsule turned onto the ground.
  - **Its ground: the real surface under the pelvis,** traced into it along n (from 10 cm above the pelvis to the standoff plus `ClimbBodyAnchorReach` past it). Not the body's plane: on a slope that curves (a crest, the feet still on the steeper part) the climb frame isn't the ground the get-up stands on, and the clip stood up at the body's angle. A ground under the pelvis that isn't walkable, or no hit: the body's plane.
  - **The clip's first frame, as authored** (`GetGetUpClipStart`, from the montage's first segment): its root, its pelvis (`GetUpPelvisBoneName`) and the way it lies along its floor, pelvis to head (`GetUpHeadBoneName`), all in the clip's own space with the root included.
  - **Two ways a clip lies down.** By its pose over an upright root (most mocap), or by its root itself: Y down, Z along the body, the climb's own way (yours: a Mixamo-style root). The montage draws the pose relative to its root, with the root where it locks it (`RootMotionRootLock`: the reference pose, the first frame, or the origin), and the root's own motion goes to the capsule.
  - **ClipToWorld** turns the clip's floor onto the ground (its Z → the ground's normal) and its head's way onto the body's (the capsule's up while the climb lies the body along the ground), and puts its pelvis where the body's is along the ground, at the clip's own height above it. The clip stands up on the real ground, neither floating nor sunk (the climb held the body at its standoff).
  - **The mesh:** **(the root from where the montage locks it) · ClipToWorld**, so it shows the authored first frame there; the capsule is the one the mesh hangs that way from. For a clip lying by its pose the mesh turns onto the ground (Z = its normal). For one lying by its root the mesh keeps the climb's own lying frame, rebuilt on the traced ground, and the clip's root motion stands the capsule up as it plays.
  - The mode puts the capsule there on its first tick, unswept, the same frame the montage starts. Its moves stay unswept for the clip; the capsule keeps its collision (it stays in its triggers and can be hit).
  - *Why:* first built for a clip lying by its pose, the get-up turned the mesh onto the ground's normal; a clip lying by its root then added its own 90° stand-up rotation on top, and stood up against a near-vertical floor.
- **The mesh, held where the climb had it** (`GetGetUpMeshEase`, applied in `HandlePostFinalize` as the climb's root ease). The capsule goes onto the ground at once, but the pose that shows as the montage blends in is still the climb's, and the mesh moves under it:
  - the clip's first frame is placed by its pelvis, and its root sits elsewhere relative to the pelvis than the climb clips': yours at the toes, theirs ~30 cm past the feet. The mesh moves that far along the body, plus the small turn from the body's plane onto the ground's;
  - so the mesh keeps its old world transform, a visual offset on the capsule, **ease = base⁻¹ · MeshOld · capsule⁻¹**, eased out by the montage's own blend weight w: **× (1 − w)**. At weight 0 the climb pose shows where it was; at full weight the clip lies where it was placed;
  - *why the blend weight, not a half-life:* following the blend exactly, a move keeps the pelvis still through the whole blend (the mesh's shift and the pose's blend cancel);
  - *a turn bulges:* a clip lying by its pose turns the mesh 90° at the start, and an eased turn bulges the body mid-blend (~30 cm, the [mantle's note](mantle.md#a-get-up-for-slabs)); such a clip would want its outgoing pose countered at the pelvis instead. Yours lies by its root, so the turn is small;
  - *why in code:* the get-up handles its own hand-off where it starts; the AnimBP treats the get-up like any montage.
  - *Crossfade, not inertialization:* the ease follows the montage's blend weight, and an inertialized blend-in is at full weight at once.
- **During the clip:**
  - the clip's root motion moves and turns the capsule, all of it (a clip lying by its root stands the capsule up this way);
  - **once the body stands on its floor** (the capsule's up within 30° of the floor's normal), the floor's slope eases out to world-vertical at `GetUpUprightBlendSpeed` (`StraightenGetUp`), turned about the mesh's root so the feet stay put. Not sooner: straightening a body that still lies would lift it off the slope;
  - **the clip's flat floor follows the real surface under its root** (`FollowGetUpSurface`, after the root motion each tick). The surface is traced under the mesh's root along the floor's normal (±50 cm, walkable only):
    - **height, every tick:** the capsule moves along the floor's normal until the root is on the surface. The root steps along the floor's plane each tick, so the clip's straight root line becomes the surface's curve;
    - **tilt, until the body stands:** the floor's normal eases toward the surface's under the root at `GetUpSurfaceTurnSpeed` (10), turned about the root. The first frame's floor came from the ground under the pelvis, a metre from your clip's root, and a faceted surface's normals jump;
    - *Why:* the clip's root runs a straight line along a flat floor, and a curve falls away from that floor by about **d²/2R** after a travel d (radius R): ~12 cm after 1 m on a 4 m arch, nothing at the start. The body ended under the ground and popped up as Walking took over; a fixed lift (`GetUpEndLift`, tried first) fits no point of that;
  - the climb's limb IK, weight shift and IK wall plane fade over the montage's Blend In (`GetClimbExitFadeSpeed`, as into a mantle up); the foot hang flags freeze;
  - the mesh's ease follows the montage's blend weight (above), not the climb's half-life; the camera boom's origin eases over the move, as in the climb's capsule hand-offs.
- **The end.** The walking capsule grows where the mesh stands before Walking runs its first floor check. The same fit and push-out checks apply as after a mantle. The montage clears its exit velocity.

### Moving ground

1. `BeginGetUp` takes the walkable hit under the pelvis as its ride anchor. The clip's root can still be over the edge at this point. A missed probe keeps the last climbing support. A confirmed static hit clears the ride.
2. Before root motion each tick, `CarryClimbWithSkin` moves the capsule, the clip's floor normal and the fading grips with the support. The montage supplies the motion relative to that surface. A [rigid mover](climb-rigid-movers.md) uses its component transform. An [animated surface](climb-moving-giant.md) uses the moving triangle.
3. Once the body stands, `FollowGetUpSurface` uses its existing walkable root hit for the next step. On skin, this moves the anchor to the triangle supporting the feet. While straightening, the feet follow the full motion and the capsule inherits yaw. `StraightenGetUp` controls the remaining tilt.
4. `EndGetUp` releases the climb anchor. Walking takes over through its own movement base.

## Setup
1. **A montage** from the get-up clip (`Content/ActionRougelike/Animation/Getup`), in `DefaultSlot`. The clip:
   - starts **face down** and ends standing, lying down either by its pose over an upright root or by its root (Y down, Z along the body); either way its floor is its XY plane;
   - has **real root motion** (Enable Root Motion; any Root Motion Root Lock: the get-up reads it);
   - Use a Standard **Blend In** so the mesh ease follows the montage weight. The default get-ups use a Standard **Blend Out** into locomotion.
2. **Assign** `AM_Getup` to `GetUpMontage` and `AM_Getup_Front` to `FaceUpGetUpMontage` in the [climb profile](README.md#tuning-a-character) under **Traversal → Get Up**.
   - `Getup_Front` is baked onto Manny from the supplied Mixamo FBX. Match the start of the montage segment when replacing the asset. The grip release holds that pose.
   - Assign the two optional low finishes as shown in [Getting up into a crouch](#getting-up-into-a-crouch).
3. **The AnimBP:**
   - nothing get-up-specific: the get-up is a montage in `DefaultSlot` like the mantle;
   - keep the climb pose under `DefaultSlot` while getting up, as during a mantle: a climb state keyed on the climb family (`IsInClimbState`, true through the get-up), not on `IsClimbing`, which leaves it as the get-up starts;
   - keep the Control Rig evaluated while the pin weights fade (already the rule for the mantle).
4. **Check** the `[ClimbGetUp] getting up with` log for the selected montage, authored pelvis height and root rotation.

## Tuning
| Property (the mover component) | Default | What it sets |
|---|---:|---|
| `GetUpMontage` | unset | Face-down clip. Required for the ground hold. |
| `FaceUpGetUpMontage` | unset | Optional back landing and stand-up. Leave unset to use the original face-down recovery. |
| `GetUpCrouchMontage` | unset | Optional low finish from face down. Falls back to `GetUpMontage`. |
| `FaceUpGetUpCrouchMontage` | unset | Optional low finish from face up. Falls back to `FaceUpGetUpMontage`. |
| `GetUpMontagePlayRate` | 1 | Playback rate for all get-up clips |
| `GetUpLieSlopeDegrees` | 25° | the slope the body lies within (entering) |
| `GetUpLieSettleSeconds` | 0.2 s | how long it must stay within it |
| `MantleMaxWalkableSlopeDegrees` | 40° | Slope beyond which the climber stops lying down. Shared with the mantle landing check |
| `GetUpUprightBlendSpeed` | 8 | how fast a slope eases out once the body stands (0 = it stands perpendicular to the ground; Walking stands it upright at the end) |
| `GetUpPelvisBoneName` | pelvis | the bone the start pose is placed by |
| `GetUpHeadBoneName` | head | with the pelvis, the way the clip's first frame lies along its floor |
| `GetUpSurfaceTurnSpeed` | 10 | how fast the clip's floor turns to the surface under its root while the body hasn't stood up (0 = only its height follows) |
| `MantleGetUpMaxBendDegrees` | 30° | a top the face meets at less than this isn't mantled: the climb crawls over and gets up |

## Debug
`game.climbing.DebugClimbRide 1` logs `[ClimbRide] get-up ground` with the initial contact source and the selected support.

`game.climbing.DebugGetUp`:
- **`[ClimbGetUp] lying on the ground (slope N deg) - the next input gets up`** / **`off the ground`** as it changes; a cyan label at the capsule while lying.
- **`[ClimbGetUp] settled chest dot floor`** reports the orientation measured during forced-hang recovery. **`getting up with`** reports the chosen montage, slope, ground trace and first-frame placement.
- **`[ClimbGetUp] done: the root followed the surface - moved N cm off the clip's flat floor in all, M cm in its largest tick`** as the get-up ends; while it plays, a cyan point where the root is kept on the surface, with the floor's normal.
- `IsLyingOnGround` and `IsGettingUp` are Blueprint-readable.

## Limits
- **One support at a time.** The get-up follows one surface point. A deforming surface can move differently under the head and feet. A jolt during the get-up does not trigger forced hang.
- **The start pose is placed by the pelvis and the pelvis-to-head way:** a clip whose body is twisted relative to that line (a leg far out, the shoulders rolled) still lines up only along it, and the rest blends in the crossfade.
- **Only the root follows the surface:** the lying body ahead of it (your clip's head is ~1.5 m ahead) lies on the clip's flat floor, the tangent at the root. On a convex arch it floats a little off early in the clip, on a concave one it sinks; the crossfade from the climb pose covers the start.
- **The straightening waits for the capsule's up:** a clip lying by its pose over an upright root has its capsule up on the floor's normal from the start, so its slope eases out at once (lifting the lying body off a slope a little); a clip lying by its root waits until it stands.
- **The mesh's ease is fixed at the start:** the climb pose under the montage is taken as still while it blends in (the idle).
- **The ease reads the montage's weight after the move each frame:** if the anim updates after it, the ease runs a frame behind the blend (a frame's share of the ~30 cm move: a centimetre or two).
- **Side landings** use the sign of the settled chest direction. There is no dedicated roll from the side.
- **Lying with no input waits:** the climber holds the ground until you push, on static ground too.
- **On static ground lying comes from shallow crests:** a steep top is mantled first, the grab won't take a walkable face, and a corner turn isn't offered onto one. It comes from a top the face meets at under 30° (crawled over), a slope the climb descends onto, a corner rest the skin turns, a corner turn a mover rolled onto a face that became ground (its second half is built in the turn's own up, [Corner turns](corner-turns.md)), and the giant.
- **On a planar top between 25° and 40°**, a climber crawling over a shallow crest keeps climbing until the surface flattens to the 25° threshold.

## To check in PIE
- In **TestClimbAngles → 04 / SWING**, climb near the middle of the front face and press **B**. Keep movement held through the landing. Check that the hands stay together on their grips. Release movement and tap a direction, or press jump once. The climber should release, sit up and stand. Press **0** to reset.
- Start a get-up on a moving platform. Translate and turn it during the clip, then check that the character enters Walking directly and keeps riding.
- The montage set up (above): a Standard Blend In.
- Climb onto ground that turns walkable (a slab that flattens, a giant's back as it bends over): `lying on the ground`, no climbing moves; push any way, or jump: the get-up plays from the lying pose with no pop, and you walk.
- The crossfade: does the body stay put as the montage blends in? A pelvis that lifts or twists means the clip's first frame doesn't match the body's pose (the start placement), or the Blend In isn't a crossfade.
- On a slope between 25° and 40°, check that climbing continues on approach from a wall and lying persists on approach from level ground.
- A rounded top or a dome (your angle test scene): where the face meets the top at under 30°, the mantle stands down (`[MantleProbe] ... shallow top`), the climb crawls over the crest, and the held stick gets up on the top. A steeper top still mantles.
- At a corner rest the skin turns walkable: the push gets up instead of starting strike 2.
- A corner turn held at its rest while a spinning slab rolls it 90° (`TestClimbAngles`): push on, strike 2 ends lying on the slab's top, and the held stick gets up.
- Without `GetUpMontage`: a walkable frame ends the climb as before.
