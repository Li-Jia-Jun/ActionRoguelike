# Climbing — A moving giant

A walking giant moves its skin under the climber between ticks. The climb modes move the capsule only by their own move, in world space, with no movement base. So the probes saw the skin move, the standoff pulled the body back toward the wall at `ClimbIntoWallSpeed`, and along the wall nothing followed at all. Now the climb **rides the skin first**, then climbs as before:
- **The body** moves with one point of the skin under it.
- **Each held limb** moves with its own hold.
- **The climber's up** rolls with the skin too, and settles back to gravity's as the body moves ([below](#the-climbers-own-up)).

A point of the skin is a triangle and barycentric weights on it, the same anchor the [floor tiles](climb-giant-floor.md) ride. Its frame (the normal, an edge) is read every tick, and between two reads it moves rigidly: **P′ = To + ΔR (P − From)**, with **ΔR = R(now) · R(last)⁻¹**. From, To and R are the frame's origin and rotation at the two reads. Part of the [Climbing docs](README.md); the skin is the giant's climb surface, from [Animated giant](climb-animated-giant.md).

![Three panels. 1, ride the skin, then climb: a giant's skin at the last tick (dashed) and now (solid), moved and turned; the skin point under the climb frame (a triangle and barycentric weights) with its frame at both times; the capsule is carried with it, P' = To + delta R (P - From), then the climb mode makes its own move along the wall. 2, each limb rides its own hold: the giant's elbow bends; the climber's body rides the skin under its climb frame on the upper arm, re-picked every tick; a foot rides its hold there; the hand's hold on the forearm turns with the forearm. 3, one tick: the giant's animation and climb surface tick first (a tick prerequisite); the climber's pre-sim tick carries the capsule, the climb's caches and the held limbs by each anchor's motion, runs the probes, map, frame and pins as before, then anchors for the next tick; CheckForExternalMovement starts the sim at the carried capsule with its velocity turned; the climb mode makes its own move, relative to the skin.](images/climb-moving-giant.svg)

## Status
| Piece | Status |
|---|---|
| Sustained climb: the body and the held limbs ride the skin, the tick order, a let-go keeps the skin's velocity | Body and limbs ride the skin: seen in PIE. The rest of the checklist as the test scene grows |
| The climber's own up: rides the skin's roll, settles to gravity's while moving; corner turn and mantle up wait for upright | The settle seen in PIE (a 45° roll, A / D), kept at 60°/s. The rest of the checklist as the test scene grows |
| Settling at rest (an in-place re-grip turn), the swing (feet let go under violent motion) | To do |
| Corner turn | To do: its strikes and corner frame are kept in world space |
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
- **Why not Mover's own movement base (`FRelativeBaseInfo`):**
  - it rides one bone rigidly, wrong where the skin blends bones (the reason the floor tiles ride the skin);
  - it turns the pawn by the yaw of the base only (`UBasedMovementUtils::UpdateSimpleBasedMovement`). A limb that pitches tilts the wall, and the climber has to tilt with it.
- **The traversals, next** (each a target the move heads for, so it rides that target's triangle):

| Mode | Rides | Picked when |
|---|---|---|
| Corner turn, strike 1 | the old face's rest at the bend | `BeginCornerTurn` |
| Corner turn, strike 2 | the End's hit on the new face | `FindCornerTurnEnd` finds it |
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
- **Not carried, rebuilt every tick:** the surface map, the rolling balls, the foot probes, the corner and mantle probes.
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
- **`EnsureClimbTicksAfter`:** the first time the climb rides a creature, the Standalone backend's `AddTickDependency(Surface, Before, SimulateMovement)`.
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
  - **The roll** is measured about the frame's normal N: atan2((G × U) · N, G · U), where G is gravity's up flattened onto the frame.
  - **The settle:** while the stick is held past the idle dead zone, U turns toward G at `ClimbUpSettleSpeed`. At rest it only rides, and the limbs keep their holds.
    - **It's timed, not tied to travel.** The pose eases out of idle in about 0.5 s (`ClimbIdleBlendSpeed`), so most of a big roll (45° in 0.75 s) turns out as the body gets going. The limbs still planted carry that part of the turn, and the first strides re-grip in the turned frame.
    - **Kept that way on purpose:** in PIE the turn on planted limbs reads well. Tying it to the body's travel (degrees per cm) was considered and not taken.
- **Traversals wait for upright** (`IsClimbUpUpright`: a roll within `ClimbUpTraversalMaxRollDegrees`). This gates `CanBeginCornerTurn` and the mantle-up transition.
  - Their poses are gravity-upright.
  - The corner turn's first strike starts from the capsule's own rotation, so a small roll eases out rather than popping.
  - Pushing toward a corner or a ledge settles the climber first.
- **Gravity's up every tick, as before,** with `game.climbing.ClimbRidesSkin 0`, or with `bAlignToClimbSurface` off (the body kept world-vertical).

## Cost (estimated)
- **Per tick:** one surface line trace (the body's anchor, ~1 µs) and up to five three-corner skins (~50 ns each).
- **Per new hold:** one line trace.
- **Stat:** `Climb: ride the skin (carry + anchors)` in `stat RogueClimbSurface`. The traces also count in `Surface: line traces`.

## Tuning
| Property (the mover component) | Default | What it sets |
|---|---:|---|
| `bClimbLetGoKeepsSkinVelocity` | on | a let-go into the air keeps the skin's velocity |
| `ClimbBodyAnchorReach` | 40 cm | how far each way along the frame's normal the body's point is looked for |
| `ClimbLimbAnchorReach` | 15 cm | the same for a hold, along its normal |
| `ClimbUpSettleSpeed` | 60 °/s | how fast the climber's up turns back to gravity's while the stick moves the body (0 = never) |
| `ClimbUpTraversalMaxRollDegrees` | 20° | the most roll a corner turn or a mantle up starts from |

`game.climbing.ClimbRidesSkin 0` turns the ride off, to compare.

## Debug
`game.climbing.DebugClimbRide 1` draws the points ridden:
- **magenta, big:** the body's, with a line to the capsule and "riding <creature>: triangle N, skin X cm/s" (the skin's speed at the capsule, from this tick's carry);
- **magenta, small:** a limb's hold on a skin;
- **grey:** a hold on static ground.
- With no skin under the body: "climb ride: static ground" or "no skin found".
- **With a roll:** from the frame's point, a magenta arrow (the climber's up) and a grey one (gravity's up on the wall), with "climber's up: roll ±N deg". It adds "settling" while the stick turns it back, and "(no corner turn / mantle up)" past `ClimbUpTraversalMaxRollDegrees`.
- `GetClimbUpRollDegrees` (Blueprint) gives the roll, for the AnimBP or a HUD.

## Limits
- **The sustained climb only.** A corner turn or a mantle still heads for targets kept in world space: on a moving giant it lags. The anchors are dropped during it and taken again on the first climbing tick back, so the ride resumes a tick later.
- **A carry the world blocks** (the giant walks you into a cliff) leaves the body behind; the standoff pulls it back.
- **The grab's approach speed** is the jump's own, measured in the world, not against the moving wall.
- **Only a skin is ridden.** A hit on anything else counts as static ground: a moving platform isn't ridden yet (an anchor could be a component and an offset).
- **One triangle's turn.** The point is barycentric, so it follows the skin's stretch, but the frame turns as its triangle does.
- **A bending joint still shears.** The body rolls with the skin under its frame point. Holds on another part (hands on the shin, feet on the foot) turn by the joint's bend; the reach leash drags them if they part too far.
- **At rest the roll stays.** The climber can idle sideways, or head down on a part the giant turned over, until the stick moves it. Next: an in-place re-grip turn at rest, then the swing (the feet let go under violent motion, and the body hangs and settles from the hands).
- **The corner probes measure in gravity's frame.** That's fine while upright, which the corner turn waits for.
- **Letting go while rolled** stands the capsule upright at once (the walking capsule's fit test, as when letting go of a slab).

## To check in PIE
Verified: the body and the limbs ride the skin. The rest is checked as the test scene grows:
- A standing giant on its idle: the body stays put as the idle breathes. Compare with `game.climbing.ClimbRidesSkin 0`.
- A walking giant: climb a leg, the torso, an arm. Body and limbs stay on their holds.
- The side of a walking giant's foot: the body rolls with its holds, with no crossed arms. Compare with `game.climbing.ClimbRidesSkin 0`.
- `game.climbing.DebugClimbRide 1` with a roll: push the stick and the roll falls at about 60°/s ("settling"); let go and it stays.
- Push toward a corner or a ledge while rolled more than 20°: the turn or the mantle waits, then starts with no pop.
- A static wall: no roll, the climb as before.
- `game.climbing.DebugClimbRide 1`: the magenta dots stay under the hands and feet; the skin speed reads sensibly.
- Hands and feet across a bending joint (elbow, knee): each stays on its hold.
- Let go of, or jump off, a moving limb: you fly with it.
- Grab a walking giant from a jump.
- No "out-of-band" warnings from `LogMover` while climbing.
- `stat RogueClimbSurface`: the new line.
