# Climbing — Rigid movers

A climbable creature's skin moves under the climber, and so can a rigid piece of the level: a spinning fan, a moving platform, a turning wheel. The climb already rode skins, one anchor per point (the body, each held limb, the corner turn's spots). Now that anchor has two sources, and whatever rides it doesn't know which: a **skin** point (a triangle and barycentric weights, read every tick), or a **rigid mover** point (the hit point kept in the hit component's own space). Between two ticks either gives the same rigid motion: **P′ = To + ΔR (P − From)**, with **ΔR = R(now) · R(last)⁻¹**. A mover opts in: the tag `Climb.RidesMover` on the component (just that piece) or its actor (every Movable piece of it), and the component is Movable and not simulating physics. On a mover spinning about the wall's normal faster than the settle (60°/s), the climber rides the spin as its world. Part of the [Climbing docs](README.md); the skin's side is [Climbing a moving giant](climb-moving-giant.md).

![Three panels. 1, one anchor, two sources: a creature's skin, a triangle with barycentric weights read every tick, and a rigid mover, a fan blade with the ridden point kept in the blade component's own space; between two ticks either gives the same rigid motion, the point moved from From to To and the frame turned by delta R, and whatever rides it moves by P' = To + delta R (P - From). 2, the climber's up on a fast spin: a windmill blade turning about the wall's normal; below the settle speed, 60 degrees a second, the climber settles back toward gravity's up as on the giant; spinning faster for half a second, it rides the spin as its world, its reference up carried with the blade; slower again for as long, gravity's returns, eased in. 3, opting in: the tag Climb.RidesMover on the component or its actor, the component Movable and not simulating physics, moved by a ticking component such as a rotating movement component, its actor's Tick or the level Blueprint's Tick, which the climb ticks after; the capsule ignores only the ridden component, so the next blade still collides; a jump faster than 30 metres or 720 degrees a second drops the anchor; a let-go keeps the blade's tangential velocity.](images/climb-rigid-movers.svg)

## Status
| Piece | Status |
|---|---|
| `FRogueRideAnchor` (renamed from `FRogueSkinAnchor`, with `FRogueRideMotion`): skin and rigid-mover sources; the classification; the teleport guard | Built 2026-12-17, not tried in PIE |
| Tick order (every ticking component of a mover's actor) and the capsule ignoring the ridden piece | Built, not tried in PIE |
| The climber's up in the mover's frame on a fast spin | Built, not tried in PIE |
| [Mantle up and down](mantle.md#moving-ledges) | Both warp windows ride the lip. Tested in PIE on slow rigid movers. |
| [Get-up](get-up.md#moving-ground) | Ride the ground under the pelvis, then the feet as the body stands. Walking takes over at the end. |

## The anchor

During a ceiling hang, the anchors move the held wrists. [Body swing physics](swing-body-physics.md) explains how the supporting wrists pull on the chest while the hip swings below it.

- **Two sources, one motion** (`FRogueRideAnchor`, `RogueRideAnchor.h`):
  - **Skin:** a creature's climb surface, a triangle and the point's barycentric weights. Its frame there is the skin's (the triangle's normal and an edge), skinned from the triangle's three corners every tick, so it follows the skin's stretch.
  - **Rigid mover:** the hit component and the hit point in that component's local space. Its frame there is the component's rotation at the point. The **hit component**, not its actor's root: a fan's blade usually turns relative to its root.
  - `Advance` reads the new frame and returns the motion since the last read. Everything that rides an anchor moves by that motion, unchanged: the body's carry, each held limb's pin, the corner turn's three spots, the climber's up, the held surface map, the let-go velocity.
- **Classification** (`SetFromHit`, through `AnchorClimbPoint`'s trace on the climb's own query):
  - a creature's climb surface → skin;
  - a rigid mover (`IsRideableMover`) → mover;
  - anything else → static ground (nothing to ride).
- **Opting in, per component or per actor:**
  - the tag `Climb.RidesMover` (`FRogueRideAnchor::RideableMoverTag`) on the component (its Component Tags: just that piece) or on its actor (its Tags: every Movable piece of it);
  - the component's Mobility is **Movable**: a static part of the same actor (a fan's housing) stays static;
  - it **isn't simulating physics**: a simulated body's transform comes from the physics step, out of step with the climb, and the climber would neither push it nor read it in time. Excluded for now.
  - *Why a tag and not every Movable component:* intent. A pawn, a prop or a door would otherwise be ridden by accident, and an explicit tag says the level means it.
- **Per-point riding, as on the giant:** the body rides the point under its climb frame (picked again every tick), each held limb the point under its own hold. Holds on two pieces (two blades, a blade and a static wall) each follow their own; when they part, the reach leash drags the limb, and at rest a dragged limb joins the idle retreat's re-grip queue ([Stopping well](idle-retreat.md), layer 5). Fast-spin dragging is accepted for now.

## Tick order
The carry runs first in the climber's pre-sim tick. It must read the mover's transform for this frame, not last frame's, or the body trails by a frame of motion (a 5 m blade at 60°/s moves its tip ~9 cm per frame at 60 fps).
- **`EnsureClimbTicksAfter(anchor)`**, the first time the climb rides something: the Standalone backend's `AddTickDependency(component, Before, SimulateMovement)` on what moves it.
  - A skin: its climb surface (it ticks after its animated mesh), as before.
  - A mover: whatever may write its transform. Its mesh component doesn't tick, so waiting on it would do nothing.
    - **every ticking component of its actor:** a rotating or interp movement component, a timeline;
    - **its actor's own Tick:** a Blueprint that turns itself (`AddPrerequisite` on the backend's SimulateMovement tick function, since an actor's tick isn't a component's);
    - **its level's level Blueprint Tick:** a level that turns it (a test map's `AddActorLocalRotation` on Tick).
- **Can't be waited on:** a Level Sequence, or another actor's Tick turning it. Those are ridden a frame late.

## Collision
- **The capsule ignores the ridden piece** in the climb (`UpdateClimbRideIgnore`, every carry): the body anchor's mover component joins the capsule's `MoveIgnoreComponents`, and leaves it once the body rides something else. The carry's sweep would otherwise catch the piece the capsule hugs at its standoff.
- **Only that component, not its actor** (creatures ignore the whole actor, `UpdateClimbCreatureIgnore`): a fan's next blade must still collide, or it would sweep straight through the body.
- The capsule's own fit and push-out (`MakeCapsuleQueryParams`) pick the ignored component up too.

## The climber's up on a fast spin
An idle climber rides the roll until a sustained [head-down pose releases the feet](hang.md#forced-hang-on-a-moving-wall). The release measures roll against gravity even when the turn reference follows the mover. On move input a braced climber first re-grips if the roll exceeds `ClimbMoveMaxRollDegrees` (30° in `DA_Climb_Default`). During travel the remaining roll settles at `ClimbUpSettleSpeed` (60°/s). A rigid mover spinning faster than that rate supplies its own reference up.
- **Which spins matter:** only a spin about the wall's normal (a windmill blade, a wheel's face) rolls the climber. A spin about the vertical (a carousel) only yaws: nothing to settle. A tumbling piece tilts the face itself, and gravity's lean rules stay in charge there: past walkable the body lies down and the [get-up](get-up.md) rule applies; past the overhang limit it can't hold.
- **The mover's frame** (`RefreshClimbUp`): the body's ridden mover spins about the climb frame's normal faster than `ClimbUpSettleSpeed` for `ClimbUpMoverFrameTime` (0.5 s) → the **reference up** the settle works toward, and the turn in place turns to, becomes the mover's own: the climber's up as the spin is taken up (nothing to turn), carried with the mover since. The climber rides the spin as its world.
  - On input the turn measures the roll relative to this reference. A change in the spin alone never starts a turn.
  - Slower than the settle for as long → gravity's reference again, eased back in at the settle speed.
  - **Rigid movers only.** On a creature the reference stays gravity's, as before (`ClimbRideSpinSpeed` is 0 on a skin).
- **Gravity still gates the traversals:** the corner turn and the mantle up start only with the climber upright to gravity (`IsClimbUpUpright`, `ClimbUpTraversalMaxRollDegrees`), since their probes and poses are gravity-built.
  - A corner turn already under way goes on in its own up, carried with the corner: a spin at its rest rolls its second half with the wall. Rolled 90°, the face it turns onto is the slab's top: it ends lying there and the next input gets up ([Corner turns](corner-turns.md)). `GetClimbUpRollDegrees` stays the roll from gravity's up; the turn in place and the settle use the roll from the reference.

## The teleport guard
A mover set with a teleport, or a rotation snapped in one frame, reads as a huge motion, and riding it would fling the climber.
- `AdvanceRideAnchor`: a ridden point that moved faster than `RideMaxSpeed` (30 m/s) or turned faster than `RideMaxTurnSpeed` (720°/s) over this tick has jumped, not moved: its anchor is **dropped**, and what rode it is ridden again from where things are now (the body re-anchors next tick; a limb rides the body until its next hold).
- Rates over the tick's time, not per-tick amounts, so it doesn't depend on the frame rate.
- On skins too: a teleported or respawned creature is caught the same way.

## The let-go
Nothing new: the let-go velocity is the carry's velocity at the capsule (`ClimbCarryVelocity`), the chord of the blade's arc over a tick, about ω × r. A let-go from a spinning blade flings tangentially.
- **Walking on a mover afterwards** (a get-up or a mantle that ends on one) is Mover's own movement base, made for rigid movable components.

## Tuning
| Property (the mover component) | Default | What it sets |
|---|---:|---|
| `ClimbUpMoverFrameTime` | 0.5 s | how long a spin must outrun the settle (or stop) before the reference up switches |
| `RideMaxSpeed` | 3000 cm/s | the teleport guard's speed: above any real ride (a 5 m blade at 180°/s moves its tip ~16 m/s) |
| `RideMaxTurnSpeed` | 720 °/s | the teleport guard's turn rate |
| `ClimbUpSettleSpeed` | 60 °/s | (existing) the settle; a faster spin switches to the mover's frame |

The tag is fixed: `Climb.RidesMover`, on the component or its actor.

## Debug
`game.climbing.DebugClimbRide 1`:
- the body's ridden point and label: `riding <actor>'s <component> (a mover): N cm/s, spin S deg/s` (and `(its frame)` while in the mover's frame); a skin reads `<creature> triangle N` as before;
- `[ClimbRide] the climber's up: the mover's frame ... / gravity's again ...` when the reference switches;
- the climber's up arrows: magenta = the climber's, grey = gravity's, **cyan** = the mover's up in its frame; the label says which the roll is from;
- `[ClimbRide] <what>: <actor> jumped N cm / M deg in T s ... - let go of it` when the teleport guard drops an anchor;
- the corner turn's spots name a mover the same way.
- **No `riding ...` label on a moving piece:** it was classified as static ground. Check the tag (`Climb.RidesMover`, in the component's Component Tags or the actor's Tags), the component's Mobility (Movable) and Simulate Physics (off).

## Limits
- **Traversal limits.** A mantle assumes the face, lip and destination move together. A jolt can [interrupt either direction](mantle.md#forced-hang-during-a-mantle). Mantle up uses the carried start or landing. Mantle down always targets the lip. A get-up follows the support through the clip.
- **A mover turned by a Level Sequence, or by another actor's Tick,** is ridden a frame late (Tick order, above).
- **Simulated physics bodies aren't ridden.**
- **Fast spins drag holds on other pieces:** a hand on a static wall while the body rides a blade is dragged at the blade's speed until its step (at rest) or the clip's next swing (moving).
- **A spin's frame is the body's mover's:** limbs on another piece turn with their own piece, but the reference up follows only the body's.
- **Corner turns and mantles off a spinning blade** start only while it's near upright to gravity (a turn at its rest finishes in the blade's frame).

## To check in PIE
- A fan or wheel tagged `Climb.RidesMover` (its blade component or the actor), the blade Movable, turned by a Rotating Movement component, its own Tick, or the level Blueprint's Tick (`TestClimbAngles`' Spin Wall: its mesh component is tagged).
- Slow (under 60°/s): climb a blade; the body and the holds stay on it; push the stick and the roll settles toward gravity's, as on the giant.
- Fast (over 60°/s): after half a second `[ClimbRide] the climber's up: the mover's frame`; the climber rides the spin, the settle no longer fights it; let it slow down: gravity's again.
- A hand on a static wall beside the blade: dragged, then re-gripped at rest.
- Let go from a spinning blade: you fly off tangentially.
- Teleport the fan (set its transform with teleport): `jumped ... let go of it`, no fling.
- A corner turn held at its rest while the wall rolls 90°: push on, strike 2 ends lying on the slab's top, and the held stick gets up. Rolled the other way (onto its underside): the turn holds at the rest (`the new face has 0 hand hold(s)`); pull back to return.
- The same fan without the tag: static, as before.
