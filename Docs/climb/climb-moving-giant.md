# Climbing — A moving giant

A walking giant moves its skin under the climber between ticks. The climb modes move the capsule only by their own move, in world space, with no movement base. So the probes saw the skin move, the standoff pulled the body back toward the wall at `ClimbIntoWallSpeed`, and along the wall nothing followed at all. Now the climb **rides the skin first**, then climbs as before:
- **The body** moves with one point of the skin under it.
- **Each held limb** moves with its own hold.
- **The climber's up** rolls with the skin too, and settles back to gravity's as the body moves ([below](#the-climbers-own-up)), or at rest by re-gripping, hands first ([below](#turn-in-place)).

A point of the skin is a triangle and barycentric weights on it, the same anchor the [floor tiles](climb-giant-floor.md) ride. Its frame (the normal, an edge) is read every tick, and between two reads it moves rigidly: **P′ = To + ΔR (P − From)**, with **ΔR = R(now) · R(last)⁻¹**. From, To and R are the frame's origin and rotation at the two reads. Part of the [Climbing docs](README.md); the skin is the giant's climb surface, from [Animated giant](climb-animated-giant.md).

![Three panels. 1, ride the skin, then climb: a giant's skin at the last tick (dashed) and now (solid), moved and turned; the skin point under the climb frame (a triangle and barycentric weights) with its frame at both times; the capsule is carried with it, P' = To + delta R (P - From), then the climb mode makes its own move along the wall. 2, each limb rides its own hold: the giant's elbow bends; the climber's body rides the skin under its climb frame on the upper arm, re-picked every tick; a foot rides its hold there; the hand's hold on the forearm turns with the forearm. 3, one tick: the giant's animation and climb surface tick first (a tick prerequisite); the climber's pre-sim tick carries the capsule, the climb's caches and the held limbs by each anchor's motion, runs the probes, map, frame and pins as before, then anchors for the next tick; CheckForExternalMovement starts the sim at the carried capsule with its velocity turned; the climb mode makes its own move, relative to the skin.](images/climb-moving-giant.svg)

## Status
| Piece | Status |
|---|---|
| Sustained climb: the body and the held limbs ride the skin, the tick order, a let-go keeps the skin's velocity | Body and limbs ride the skin: seen in PIE. The rest of the checklist as the test scene grows |
| The climber's own up: rides the skin's roll, settles to gravity's while moving; corner turn and mantle up wait for upright | The settle seen in PIE (a 45° roll, A / D), kept at 60°/s. The rest of the checklist as the test scene grows |
| Turn in place: at rest, a rolled climber turns back upright by re-gripping, hands first (the "lizard turn") | Seen in PIE (2026-12-16) |
| The swing: the feet let go under violent motion; head-down rolls | To do |
| Corner turn: its three spots ride the skin (the start, the crease, the new face), locked holds their own; the End search's direction from the turn's side; the corner rest is its idle (the re-grip queue) | Built 2026-12-16, not tried in PIE |
| Mantle up / down | To do: their warp targets are kept in world space |

## Why the body didn't follow
- **No base.** Every climb mode saves its result with no movement base (`nullptr /*no movement base*/` in `URogueClimbMode::CaptureFinalState`, and the same in the corner turn and both mantles). The capsule keeps its world position while the skin moves away.
- **Only the standoff reacted.** The climb mode's contact controller pulls the body to its standoff from the wall, at most `ClimbIntoWallSpeed`. That is into the wall only; a skin sliding along the wall drags nothing.
- **Nothing pushes.** In a climb mode the capsule ignores the whole giant (see [Standing on a giant](climb-giant-floor.md#climbers-pass-through-the-giant)), so the body doesn't get shoved along either.

## Which point to ride
- **The point doesn't have to be under the body.** Any point on the same rigid part of the body gives the same motion. A point elsewhere is off only by how much the skin between them deforms in one tick.
- **The motion is one point's, between two reads.** So the point can change every tick with no pop: the next tick just measures another point.
- **The body:** the skin at the climb frame's point (the surface under the body; the strip's, at the hands and feet, where there's none), picked again every tick.
  - A line trace through it along the frame's normal, ±`ClimbBodyAnchorReach` (40 cm), through the climb's own query (`RogueSurfaceQuery`, the Climb channel).
  - On a creature's skin: that point is ridden next tick.
  - On the physics world: static ground, nothing to ride.
  - A miss keeps the last point: still the skin, near the body.
- **Each limb:** its hold, anchored when the limb takes a new one (a lock, a re-grip, the reach leash dragging it, the dead hang's return). A trace ±`ClimbLimbAnchorReach` (15 cm) along the hold's normal.
  - A hold on static ground stays where it is, while the body rides.
  - A miss rides with the body.
  - So a hand on the forearm and a foot on the thigh each follow their own part as the elbow bends. The [reach leash](idle-retreat.md) drags a hold if body and hold part too far.
  - At rest, a limb the leash has to drag joins the idle retreat's re-grip queue instead of skating on; the leash holds it at its limit until its step ([Stopping well](idle-retreat.md), layer 5).
- **Why not Mover's own movement base (`FRelativeBaseInfo`):**
  - it rides one bone rigidly, wrong where the skin blends bones (the reason the floor tiles ride the skin);
  - it turns the pawn by the yaw of the base only (`UBasedMovementUtils::UpdateSimpleBasedMovement`). A limb that pitches tilts the wall, and the climber has to tilt with it.
- **The traversals** keep their targets in world space, so each rides by carrying its targets, each with the skin at its own spot. The corner turn does ([below](#corner-turn)). The mantles are next:

| Mode | Rides | Picked when |
|---|---|---|
| Mantle up | the landing's hit; the lip target stored in its frame | `BeginMantle` |
| Mantle down | the hang's hit on the face; the edge target stored in its frame | `BeginMantleDown` |

## The carry
In `URogueCharacterMoverComponent::HandlePreSimulationTick`:
1. **`CarryClimbWithSkin`**, before anything reads the capsule: each anchor's frame is read for this frame's pose, and its motion since the last read is applied.
2. **The climb's refreshes, unchanged:** the capsule size, the surface map and the climb frame, the entry, the stride check, the pins, the probes. They now see the carried capsule on the moved skin.
3. **`RefreshClimbSkinAnchors`**, last: the points next tick rides, read in the pose the climb just read.

Then Mover runs `CheckForExternalMovement` (below) and the climb mode's own move.

### What moves
- **The capsule,** by the body's motion: moved and turned, swept against the world (the giant itself is ignored in a climb mode).
- **The climb's world-space caches,** by the body's motion. Anything read before it is rebuilt this tick, eased toward a new value, or compared with where the body is now:
  - the climb frame (it seeds the surface map and is smoothed from last tick's) and the dominant surface caches;
  - the move basis, and the climber's own up ([below](#the-climbers-own-up));
  - the stride check's location and its debug pose;
  - the limb IK's last wall plane;
  - the weight shift's and the dead hang's world offsets (turned, not moved);
  - the camera ease;
  - the shake log's last pose (`game.climbing.DebugShake` then measures the climb's own motion, relative to the skin).
- **Not carried, rebuilt every tick:** the surface map while moving, the rolling balls, the foot probes, the corner and mantle probes.
- **The surface map at rest is held and carried.** Traced again every tick, a breathing skin moved the map a little each tick; the pose warp moved with it, and the legs shook on locked holds. So at idle the map is built once and then moved with the body's motion (`FClimbSurfaceMap::ApplyRigidMotion`), like the capsule:
  - **Built again** when the stick moves, or once something has moved away from it by more than 2 cm or 3° (constants, `RogueClimbRide::MapHoldMax*`): the capsule from where the map was built (the standoff, the turn in place), the climber's up, or the skin under a held limb.
  - **The skin under a hold** is measured for free: each tick the hold's own skin motion minus the body's, summed since the build (`ClimbMapLimbDrift` / `ClimbMapLimbTurn`). A stretch or a bending joint shows there; breathing doesn't add up.
  - **The cost:** at rest the map no longer follows the skin's small motions under it (up to 2 cm). The holds still ride the skin; the gap is what the warp's clearance and the reach cap already absorb. And at rest the map traces nothing.
- **Each limb,** by its hold's motion: the pin and its normal, the last pin, a re-grip swing's start, and what the rig is shown (the IK follow and the displayed point).
  - An approaching limb's follow already rides the mesh (`LimbFollowMeshXform`, last tick's mesh → this tick's, the carry included), so it isn't carried twice.
- **A zero point is an unset cache** and stays unset.

### Handing the move to Mover
- **The sim starts from the sync state, not the component.** Mover runs the pre-sim tick, then `CheckForExternalMovement`, then the mode (`MoverComponent.cpp:542, 551, 618`).
- **`CheckForExternalMovement` is overridden** for our carry only. It does what Mover's own `bAcceptExternalMovement` does (`MoverComponent.cpp:2729–2737`):
  - writes the carried capsule into the starting state;
  - turns its velocity by ΔR;
  - skips the "moved out-of-band" warning.
- **Why not a teleport effect** (the capsule push-out's `FTeleportEffect`): instant effects are applied inside the mode's tick (`MovementModeStateMachine.cpp:230`), after the pre-sim tick. The probes would read the capsule before the carry.

### Tick order
- **Without it, the body trails by a frame.** Mover's `SimulateMovement` tick runs the pre-sim tick. Unordered, it may run before the giant's animation this frame: the carry would read last frame's pose.
- **`EnsureClimbTicksAfter`:** the first time the climb rides a creature, the Standalone backend's `AddTickDependency(Surface, Before, SimulateMovement)` (a rigid mover: its actor's ticking components, its actor's Tick and its level Blueprint's Tick, [Rigid movers](climb-rigid-movers.md#tick-order)).
  - The climb surface ticks after the giant's mesh, and the mesh's tick doesn't complete until its parallel animation has.
  - A prerequisite added during a tick holds from the next frame.
  - No cycle: the giant never waits on the climber.
- **Other backends** get a warning, once: the climb may ride a frame late.

### Velocity
- **The climb's own velocity stays relative to the skin.** The along-wall solver brakes the stick's speed, not the giant's.
- **Letting go into the air** keeps the skin's velocity at the capsule (the last carry ÷ its tick). That covers a drop, a jump off, and the climb losing its holds.
  - It is added to the next sim tick's starting velocity (`bClimbLetGoKeepsSkinVelocity`), so a climber flung off a swinging arm flies with it.
  - One tick late: on the tick of the switch, the air mode's first step starts from the climb's own velocity.

## The climber's own up
The carry turns the capsule with the skin, but the climb mode then turned the body back upright every tick: it built "up the wall" from gravity's up. Split the skin's turn about the wall into two parts. The body always kept the **tilt** (the normal turns), because it faces into the wall. It dropped the **roll** about the normal. The holds keep the roll, so on a part that rolls (the side of a foot, pitching as the giant walks) they circled a body that stayed upright: an arm crossed over, both feet ended on one side. Now the climber has its own up: **U ← ΔR · U**, flattened onto the climb frame each tick and turned back toward gravity's at `ClimbUpSettleSpeed`, but only while the stick moves the body.

![Three panels, seen from in front of the wall. 1, before: the skin rolls 50 degrees and the four holds roll with it, but the climb keeps the body upright to gravity, so the right arm crosses over to the left and both feet end up on one side. 2, the climber's own up: carried with the skin like the holds, so the body rolls with them and each limb reaches its own hold; the climber's up (magenta) and gravity's up on the wall (grey) differ by the roll; idle, it only rides. 3, settles as the body moves: pushing the stick moves the body along its own up, which turns back toward gravity's at ClimbUpSettleSpeed; each stride re-grips, so the new holds land in the turned frame and the climber ends upright.](images/climb-moving-giant-up.svg)

- **One idea, one function.** "Up the wall" was gravity's up flattened onto the face, written out in each place that needs it. Those places now ask `GetClimbWallUp(Normal)`:
  - the climb mode's orientation and its move basis, so the stick's X is up the wall in the climber's frame;
  - the surface map's frame (`BuildClimbSurfaceMap`, the frame's `Rebase`, `MakeClimbMapShape`), and through it the seed rows, the clips' holds and the pins;
  - the stride check's destination pose and the capsule fit (`DoesClimbCapsuleFit`);
  - the grab's sample bias, the weight shift's axes, the blend-space intent and the shake log.
- **Gravity's rules stay on gravity's up** (`GetUpDirection`): a lean the body can climb (`IsClimbableLean`), what a hand or a foot may touch (`IsTouchableSurface`), the dead hang's drop, the hip-in's slab fade, the mantle probes and the corner probes.
- **`RefreshClimbUp`** runs right after the carry, before the surface map:
  - **It starts from gravity's up** when the sustained climb starts, because the grab and a traversal's hand-back are upright. It goes back to gravity's on the way out (`HandleMovementModeChanged`).
  - **It turns with the body's skin** in the carry, like the climb frame.
  - **It's flattened onto the climb frame.**
  - **The roll** is measured about the frame's normal N: atan2((G × U) · N, G · U), where G is gravity's up flattened onto the frame. + = the head turned toward the climber's right (clockwise, seen from behind).
  - **The settle:** while the stick is held past the idle dead zone, U turns toward G at `ClimbUpSettleSpeed`. At rest it only rides, and the limbs keep their holds.
    - **It's timed, not tied to travel.** The pose eases out of idle in about 0.5 s (`ClimbIdleBlendSpeed`), so most of a big roll (45° in 0.75 s) turns out as the body gets going. The limbs still planted carry that part of the turn, and the first strides re-grip in the turned frame.
    - **Kept that way on purpose:** in PIE the turn on planted limbs reads well. Tying it to the body's travel (degrees per cm) was considered and not taken.
- **Traversals wait for upright** (`IsClimbUpUpright`: a roll within `ClimbUpTraversalMaxRollDegrees`). This gates `CanBeginCornerTurn` and the mantle-up transition.
  - Their poses are gravity-upright.
  - The corner turn's first strike starts from the capsule's own rotation, so a small roll eases out rather than popping.
  - Pushing toward a corner or a ledge settles the climber first.
- **Gravity's up every tick, as before,** with `game.climbing.ClimbRidesSkin 0`, or with `bAlignToClimbSurface` off (the body kept world-vertical).

## Turn in place
At rest the climber kept the roll the skin gave it until the stick moved it. The idle retreat moves the limbs back to the idle pose in the body's own rolled frame, and it never turns the body. The "capsule glide" that once moved the body with all four limbs planted was removed for looking odd. So a climber at rest now turns back upright the way a lizard turns on a wall: the hands go first and the body bends after them, then the feet follow, one limb at a time. A roll R becomes n = ⌈|R| / 40°⌉ even steps of −R / n each. Each step is a turn A about the hips in two halves. The halves are driven by the hands' progress h and the feet's progress f (0 to 1), and the spine takes B = min(|A|, 25°): **chest = A·h**, **capsule = (A − B)·h + B·f**, **bend = B·(h − f)**.

![Three panels, seen from behind the climber. 1, at rest and rolled 40 degrees to the right on a calm skin: one step of 40 degrees, a turn about the hips. 2, the hands: the left hand re-grips first, then the right, each onto its idle hold in the turned frame; the spine bends 25 degrees after them and the capsule turns the other 15, so the chest is upright while the hips are still turned 25 degrees and the feet are on their old holds. 3, the feet: the right foot, then the left, re-grip; the capsule turns the last 25 degrees while the spine unbends, so the chest stays and the hips catch up. The climber is upright.](images/climb-moving-giant-turn-in-place.svg)

- **When it starts:**
  - at committed idle (`IdleRetreatDelaySeconds` with no stick), with no plan running;
  - rolled more than `ClimbTurnInPlaceMinRollDegrees` (25°), up to `ClimbTurnInPlaceMaxRollDegrees` (180° for now);
  - on a calm skin: the skin turns slower than `ClimbTurnInPlaceCalmTurnSpeed` (15°/s) at the body for `ClimbTurnInPlaceCalmTime` (0.3 s), read from the carry. A turn waits for this to start; one already started carries on.
  - The check runs again after an idle retreat finishes, because a skin can roll a climber who is resting.
- **The steps** are even, at most `ClimbTurnInPlaceMaxStepDegrees` (40°) each. The roll is measured again as each step starts, so the last step lands on gravity's up: 30° is one step, 50° two of 25°, 90° three of 30°. If a step lands with no more than `ClimbTurnInPlaceMinStepDegrees` (10°) left, the turn ends there; the settle takes the rest as the body moves. (A leftover can appear if the skin turned the climber during the step.)
- **One step turns about the hips** (`ClimbTurnInPlacePivotBone`, the pelvis). The pivot is taken once, in the capsule's frame; the capsule turns about it, so it stays put.
  - **The hands:** each re-grips onto its idle hold in the turned frame. The spine bends after them, up to `ClimbTurnInPlaceMaxBendDegrees` (25°), through the chest rotation the weight shift publishes (the Control Rig spreads it over spine_01–05). The capsule turns whatever the bend can't take (15° of a 40° step).
  - **The feet:** each re-grips the same way. Meanwhile the capsule turns the rest and the spine unbends, so the chest stays where the hands put it and the hips catch up.
- **The leading limb is on the side the limbs travel toward.** A turn swings the hands one way and the feet the other.
  - Turning left (the head toward the left hand): the hands travel left, so the order is LH, RH; then the feet travel right, so RF, LF.
  - Turning right: RH, LH, LF, RF.
  - Nothing crosses, and the first hand and the first foot to move are a diagonal.
- **The limbs step as an idle-retreat plan of singles** (`BeginClimbTurnInPlaceStep`).
  - `AdvanceIdleRetreat` lifts each limb, the [weight shift](idle-retreat.md) leads the lift as for any retreat step, and the re-grip swing carries the limb.
  - The resolvers re-lock it against the mesh as the step's turn will leave it, so the hold lands in the turned frame. That mesh comes from `GetClimbTurnInPlaceTargetMeshXform`: the live mesh turned about the hips by the part of the turn still to come.
- **The body moves only while a limb is in flight.** h and f are the swings' progress through their arcs, averaged over the step's hands (or feet). The body follows them, never faster than `ClimbTurnInPlaceMaxTurnSpeed` (90°/s) and never backward, so it pauses with the limbs between steps.
- **The capsule's turn** happens in `RefreshClimbTurnInPlace`, right after the carry and before `RefreshClimbUp`.
  - The capsule turns about the hips and is swept, like the carry, and the climber's up turns by the same angle.
  - The climb mode faces the capsule along the climber's up, so it keeps the turn, and `CheckForExternalMovement` hands it to the sim.
  - Held limbs stay on their holds.
- **The stick cancels it at once,** before the blended input reads "moving".
  - Limbs in flight land on the turned frame's holds.
  - The bend eases out at the turn speed.
  - The settle takes the rest of the roll as the body moves.
- **Anything that drops the idle retreat also stops it:** a full hang, a corner turn, leaving the climb.
- **The code:** `RogueCharacterMoverComponent_ClimbLimbSequencer.cpp`, alongside the idle retreat it builds on, the re-grip swing and the weight shift.

## Corner turn
The corner turn kept its strikes and its corner in world space, so on a walking giant its body and holds stayed put while the skin moved away. Its body is a pure function of the playhead between each strike's start and its target ([the warp](corner-turns.md#why-writing-a-custom-warping-instead-of-using-the-built-in-motion-warp)), so it rides by carrying those ends. Each end rides the skin at its own spot, not one anchor per strike: in the [skin stretch](climb-skin-stretch.md) report, spots a corner turn's span apart (100–200 cm) drift 20 cm apart at the median while the giant walks, and 50 cm in its attack clips. Each end moves by its spot's motion, **X′ = To + ΔR (X − From)**, and the warp, **pose(t) = clip(t) + (target′ − clip end′) · α(t)**, lands exactly on both ends and spreads their difference over the strike. The clip is played from the carried start, so its own end moves with it.

![Three panels. 1, top view of an inner corner: three spots ride the skin. The start, under the climb frame on the old face, carries strike 1's start, the old face and the clip's own corner. The crease, at the corner line under Mid, carries Mid, strike 1's target and strike 2's start, the corner line and the corner frame the clip's holds are mapped through. The new face, under End, carries its plane and End. Each locked hold rides its own triangle. 2, a strike between carried ends: the skin stretches, so the start and the target move differently, each by its own spot's motion; the clip is played from the carried start, and the warp adds the gap between where it ends and the carried target in proportion to its progress, so the body starts exactly on the start's skin and ends exactly on the target's. 3, handed over and back: the climb's body anchor becomes the start as the turn begins; settling back to the start hands the start back to the climb, reaching the end hands over the new face; the limbs keep their own anchors throughout, and the climber's up starts as the capsule's.](images/climb-moving-giant-corner-turn.svg)

- **Three spots** (`RogueCornerRide`), each an `FRogueRideAnchor`:

| Spot | Taken | What rides it |
|---|---|---|
| Start | as the turn begins: the climb's body anchor, handed over | strike 1's start, and where its unwarped clip ends; the old face's plane; the clip's own corner (`ClipFrame`, also played from the start) |
| Crease | as the turn begins: a trace from Mid toward the corner line, on past it by `ClimbBodyAnchorReach` (a rounded outer edge sits behind the line, a rounded inner crease in front of it) | Mid: strike 1's target, strike 2's start, and where strike 2's unwarped clip ends; the corner line; the live corner frame the clip's holds are mapped through (`LiveFrame`); End until it's found |
| New face | as the turn begins: where the probe's ball first rested on it; again under End once `FindCornerTurnEnd` finds it | the new face's plane (End's search starts there; the climb resumes on it); End |

- **A spot with no skin under it** rides the start's. On static ground nothing moves, so a static corner turns as before.
- **The capsule:** `CarryCornerTurnWithSkin`, first in the pre-sim tick (from `CarryClimbWithSkin`), applies the motions, then moves the capsule to the strike's pose at the playhead with its ends carried.
  - The turn's own move is unswept, so it's moved, not swept, too (the capsule keeps its collision).
  - `CheckForExternalMovement` hands it to the sim, and the corner mode moves on from there.
  - The body's world-space offsets (the weight shift easing out, the camera ease) turn with it.
- **The limbs:** the clip owns them during a strike, as in any move.
  - A locked hold rides its own triangle, as in the climb. The climb's limb anchors carry straight through the turn, and each lock anchors its new hold (`RefreshClimbLimbAnchors`).
  - A hold not locked yet is mapped again every tick through the carried corner and traced onto its face where the face is now (`PredictCornerHold`, logged and drawn only for a new plant).
  - The reach leash drags a hold the skin pulls out of reach.
- **The End search's direction** comes from the turn's side: End is measured along the way the ball rolls on the new face (its normal × the turn's own up, times the side; [Corner turns](corner-turns.md#corner-turns--input-driven-turn-c-done-clips--animbp-pending): the up the turn began in, carried with the crease). On a real corner that's the same as before. A corner the skin has flattened can no longer flip it.
- **Handed back to the climb:** the face the turn ends on becomes the climb's body anchor, read on the turn's last tick, so the ride never skips a tick.
  - Settling back to the start hands back the start; reaching the end hands over the new face.
  - The climber's own up starts as the capsule's: a roll the skin gave the turn is kept, and the settle takes it back as the body moves.
- **The corner rest is the turn's idle** ([Stopping well](idle-retreat.md), layer 5). There the clip can't swing a limb, so once the rest is committed the limbs re-grip to their rest holds one support at a time, and a hold the skin drags joins the re-grip queue.
  - **Home** is the corner clip's rest plant mapped through the crease's frame, so it rides with the body while each hold rides its own skin: a stretch shows as the gap between them.
  - **While a strike plays** the clip owns the limbs, as in any move: the plan is dropped and the leash only drags.
- **The code:** `RogueCharacterMoverComponent_TraversalRide.cpp`, where the mantles will go too.

## Cost (estimated)
- **Per tick:** one surface line trace (the body's anchor, ~1 µs) and up to five three-corner skins (~50 ns each).
- **Per new hold:** one line trace.
- **A corner turn:** three line traces as it begins and one when End is found; per tick, three three-corner skins, and a trace for each hold still approaching.
- **Stat:** `Climb: ride the skin (carry + anchors)` in `stat RogueClimbSurface`. The traces also count in `Surface: line traces`.

## Tuning
| Property (the mover component) | Default | What it sets |
|---|---:|---|
| `bClimbLetGoKeepsSkinVelocity` | on | a let-go into the air keeps the skin's velocity |
| `ClimbBodyAnchorReach` | 40 cm | how far each way along the frame's normal the body's point is looked for |
| `ClimbLimbAnchorReach` | 15 cm | the same for a hold, along its normal |
| `ClimbUpSettleSpeed` | 60 °/s | how fast the climber's up turns back to gravity's while the stick moves the body (0 = never) |
| `ClimbUpTraversalMaxRollDegrees` | 20° | the most roll a corner turn or a mantle up starts from |
| `bClimbTurnInPlaceAtRest` | on | the turn in place at rest |
| `ClimbTurnInPlaceMinRollDegrees` | 25° | the roll it starts above |
| `ClimbTurnInPlaceMaxRollDegrees` | 180° | the most roll it turns (above it, kept for the swing) |
| `ClimbTurnInPlaceMaxStepDegrees` | 40° | the most one step turns |
| `ClimbTurnInPlaceMinStepDegrees` | 10° | it ends once no more than this is left |
| `ClimbTurnInPlaceMaxBendDegrees` | 25° | the spine's share of a step |
| `ClimbTurnInPlaceMaxTurnSpeed` | 90 °/s | the fastest the body turns |
| `ClimbTurnInPlaceCalmTurnSpeed` | 15 °/s | a calm skin turns slower than this at the body … |
| `ClimbTurnInPlaceCalmTime` | 0.3 s | … for this long |
| `ClimbTurnInPlacePivotBone` | pelvis | the bone the body turns about |

`game.climbing.ClimbRidesSkin 0` turns the ride off, to compare. `game.climbing.ClimbTurnInPlace 0` turns the turn in place off.

## Debug
`game.climbing.DebugClimbRide 1` draws the points ridden:
- **magenta, big:** the body's, with a line to the capsule and "riding <creature>: triangle N, skin X cm/s" (the skin's speed at the capsule, from this tick's carry);
- **magenta, small:** a limb's hold on a skin;
- **grey:** a hold on static ground.
- With no skin under the body: "climb ride: static ground" or "no skin found".
- **With a roll:** from the frame's point, a magenta arrow (the climber's up) and a grey one (gravity's up on the wall), with "climber's up: roll ±N deg". It adds "settling" while the stick turns it back, and "(no corner turn / mantle up)" past `ClimbUpTraversalMaxRollDegrees`.
- **The turn in place:**
  - a yellow dot at the hips, the pivot;
  - a green arrow, the up the step ends on, with "turn in place N: ±A deg - hands h%, feet f%, spine ±b";
  - "climber's up" adds "turning in place" while it runs;
  - with the skin still too fast: "turn in place waits: the skin turns N deg/s".
- **The `[ClimbTurnInPlace]` log** gives each step (the roll, the steps to go, the split, the limbs in order) and how it ended ("upright", "cancelled by the stick", "stopped", "off the climb").
- **The limbs:** `game.climbing.DebugDraw` shows their pins and swings, as for any retreat.
- **The corner turn:** a magenta sphere at each spot's skin point, labelled `start`, `crease`, `new face` (then `end`) with its triangle; silver at the spot itself for one on static ground or riding the start's. As the turn begins, `[ClimbRide] corner turn rides: start ... | crease ... | new face ...` says what each spot found.
- `GetClimbUpRollDegrees` and `IsClimbTurningInPlace` (Blueprint) give the roll and the turn in place, for the AnimBP or a HUD.

## Future plan: a corner the skin flattens
Not built; kept here until PIE shows these cases actually happen. A stretching skin can flatten a corner during a corner turn. Nothing ends a turn early, so the climber stays in the corner turn, and the warp cancels the clip's turn that the real corner no longer has. The corner clip's root path is L-shaped, with the turn packed near the Mid, so most of each strike becomes a plain sideways move. The awkward part is the one hand per strike that swings 90° round the corner: the leading hand in strike 1, the trailing hand in strike 2. Its swing is the clip's FK, authored round a real corner, so on a flat face an outer corner's reach sinks into the surface and an inner corner's floats off it. It still lands on its mapped hold.
- **The fix:** blend that hand's flight from the clip's FK swing to the re-grip swing (`EvaluateRegripSwing`: a Bézier from its last hold to its predicted hold, along the surface normals) by how far the live corner differs from the clip's (`LiveFrame` vs `ClipFrame` face normals). On a real corner the blend is 0 and the clip plays as authored. On a flat one it is 1 and the hand hops like a re-grip. In-between corners (a 90° clip on a 60° skin corner) get a partial blend.
- **A fallback guard, if it still looks bad:** at the corner rest, if the live corner angle has dropped below about half the clip's, don't start strike 2.

## Limits
- **Not the mantles or the get-up yet.** A mantle still heads for targets kept in world space, and the [get-up](get-up.md)'s root motion moves in the world: on a moving giant they lag. The anchors are dropped during it and taken again on the first climbing tick back, so the ride resumes a tick later.
- **The corner frame rides one triangle,** the crease's. A crease the skin opens or closes turns the frame's face normals a little wrong; the trace onto the real face absorbs that for the holds.
- **End is checked once,** when it's found (the capsule fit, the new face's hand purchase), not again as the skin moves.
- **A carry the world blocks** (the giant walks you into a cliff) leaves the body behind; the standoff pulls it back.
- **The grab's approach speed** is the jump's own, measured in the world, not against the moving wall.
- **A skin, or an opted-in rigid mover.** The anchor (`FRogueRideAnchor`, renamed from `FRogueSkinAnchor`) also rides a rigid component tagged `Climb.RidesMover` (the component or its actor): see [Rigid movers](climb-rigid-movers.md). A hit on anything else counts as static ground.
- **One triangle's turn.** The point is barycentric, so it follows the skin's stretch, but the frame turns as its triangle does.
- **A bending joint still shears.** The body rolls with the skin under its frame point. Holds on another part (hands on the shin, feet on the foot) turn by the joint's bend; the reach leash drags them if they part too far, and at rest they join the idle retreat's re-grip queue. A hold pushed toward the body (a crease closing) isn't caught yet: the limb folds.
- **At rest, a roll waits for a calm skin.** A climber on a limb that keeps turning faster than 15°/s keeps its roll until the limb calms or the stick moves it.
- **A head-down roll is turned the same way, for now.** Above about 100°, the swing is meant to take over: the feet let go, and the body hangs and settles from the hands. Until the swing exists, the turn in place turns any roll up to `ClimbTurnInPlaceMaxRollDegrees`, in steps of up to 40°.
- **The pivot is fixed for the whole turn:** the hips as it starts. The weight shift moves the pelvis a few cm, but not the pivot.
- **A hold out of reach in the turned frame** keeps approaching until the chest brings it within reach; the reach cap bends the arm toward it meanwhile.
- **With the re-grip arc off** (`bRegripArc`) there is no flight progress to follow. The body waits for each landing, then turns at the turn speed.
- **The corner probes measure in gravity's frame.** That's fine while upright, which the corner turn waits for.
- **Letting go while rolled** stands the capsule upright at once (the walking capsule's fit test, as when letting go of a slab).

## To check in PIE
Verified: the body and the limbs ride the skin. The rest is checked as the test scene grows:
- A standing giant on its idle: the body stays put as the idle breathes. Compare with `game.climbing.ClimbRidesSkin 0`.
- A walking giant: climb a leg, the torso, an arm. Body and limbs stay on their holds.
- The side of a walking giant's foot: the body rolls with its holds, with no crossed arms. Compare with `game.climbing.ClimbRidesSkin 0`.
- `game.climbing.DebugClimbRide 1` with a roll: push the stick and the roll falls at about 60°/s ("settling"); let go and it stays.
- Push toward a corner or a ledge while rolled more than 20°: the turn or the mantle waits, then starts with no pop.
- The turn in place: roll on a walking giant's foot, then let it stand. After the idle delay, on a calm skin, the climber turns upright, hands first, then feet ("[ClimbTurnInPlace]" in the log). Try about 30° (one step), 50° (two of 25°) and 90° (three of 30°), both ways.
- The turn's look: does the chest lead the hips? Is the 25° bend about right? Compare with `game.climbing.ClimbTurnInPlace 0`.
- Push the stick mid-turn: it stops at once, the bend eases out, and the settle takes over.
- A static wall: no roll, the climb as before; the turn in place never starts.
- `game.climbing.DebugClimbRide 1`: the magenta dots stay under the hands and feet; the skin speed reads sensibly.
- Hands and feet across a bending joint (elbow, knee): each stays on its hold.
- At rest on a stretching part (the thigh or upper arm in an attack): a hold the skin pulls away is dragged (orange line) only until its step; then the limbs re-grip one support at a time (`[ClimbRetreat] dragged by the leash at rest: XX - joins the re-grip queue`, then a plan). A limb dragged while a plan runs goes in the next plan. Two limbs dragged at once never let go together.
- At rest on a breathing giant: the legs and the surface map stay still (`game.climbing.DebugSurfaceMap`). `game.climbing.DebugClimbRide 1` logs `[ClimbMap] built again at rest: ...` with the reason; on a calm skin it should be rare.
- A corner turn on a walking giant, an inner and an outer corner: the body and the holds stay on the skin through both strikes and at the corner rest. `game.climbing.DebugClimbRide 1` shows the three spots and logs `[ClimbRide] corner turn rides: ...`. Compare with `game.climbing.ClimbRidesSkin 0`.
- Settle back to the start, and push on to the end: no pop at the hand-back, and the climb rides on at once.
- A corner turn on a part that rolls: the turn ends rolled, and the settle takes it back as you move, with no snap upright.
- At the corner rest on a stretching part: a hold the skin pulls away is dragged (orange line) only until its step; then the limbs re-grip to their rest holds one support at a time (`[ClimbRetreat] dragged by the leash at the corner rest: XX - joins the re-grip queue`, then a `corner rest plan`). Pushing on drops the plan at once.
- A corner on a static wall: the turn as before. Held at the rest, a limb still on the climb's hold more than `LimbRegripMinDistance` from the corner clip's rest hold re-grips onto it once (`corner rest plan`).
- Let go of, or jump off, a moving limb: you fly with it.
- Grab a walking giant from a jump.
- No "out-of-band" warnings from `LogMover` while climbing.
- `stat RogueClimbSurface`: the new line.
