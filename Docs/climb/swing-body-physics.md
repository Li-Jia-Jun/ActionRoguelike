# Forced hang mode and body swing physics

Part of the [climbing docs](README.md). See [Ceiling climbing](climb-ceiling.md) for the pose studies and [Hang](hang.md#body-swing-during-hanging-climbs) for the playable demo and tuning controls.

When a giant shakes the climber loose, the hands stay attached while gravity swings the body around them. Two decisions govern the motion. **Where can the hands catch?** That depends on the interrupted move. **Which pose can take over when the swing settles?** That depends on the support available at recovery.

This guide starts with the [mode lifecycle](#mode-lifecycle), [corner commitment](#corner-commitment) and [recovery](#choosing-a-recovery-pose). The [physics walkthrough](#body-swing-physics) follows one evaluation from the skeleton through the solver to the animated pose.

## Mode lifecycle

`ForcedHang` is a dedicated Mover mode. It can interrupt braced climbing, an idle lower-body hang, ceiling travel, a corner turn or either [mantle](mantle.md#forced-hang-during-a-mantle). The [moving station](hang.md#forced-hang-on-a-moving-wall) lets you change the surface orientation before the climber recovers.

An ordinary lower-body hang stays in `Climbing`. Suspended ceiling travel uses [`HangTraverse`](hang.md#moving-between-a-wall-and-a-ceiling). Both can enter `ForcedHang`.

```mermaid
stateDiagram-v2
    state "Sustained climb" as Climb
    state "Corner turn" as Corner
    state "Mantle up" as MantleUp
    state "Mantle down" as MantleDown
    state ForcedHang {
        [*] --> Catching
        Catching --> Swinging : Palms reach rest grips
        Swinging --> Settling : Ride quiets down
        Settling --> Swinging : Ride picks up again
        Settling --> Reorienting : Heading outside tolerance
        Reorienting --> Settling : Recheck live facing after one turn
        Reorienting --> Swinging : New jolt
        Reorienting --> Inactive : Lost anchor
        Reorienting --> Recovering : Facing restored and destination valid
        Settling --> GroundHold : Back resting on a walkable floor
        GroundHold --> Swinging : Ride picks up again
        GroundHold --> Settling : Floor changes slope
        GroundHold --> Recovering : Fresh movement or jump press
        Settling --> Recovering : Other valid destination
        Recovering --> Swinging : New jolt
        Recovering --> Swinging : Both footholds lost on wall
    }
    Climb --> ForcedHang : Ride load or sustained idle inversion
    HangTraverse --> ForcedHang : Release threshold crossed or roof turns behind climber
    Corner --> ForcedHang : Catch at committed rest
    MantleUp --> ForcedHang : Catch at start or destination
    MantleDown --> ForcedHang : Grip the moving lip
    ForcedHang --> Climb : Braced recovery complete
    ForcedHang --> GettingUp : Back landing grip release complete
    ForcedHang --> HangTraverse : Ceiling support restored
    ForcedHang --> Corner : Valid middle rest
    ForcedHang --> Falling : Jump or lose climbable surface
```

**Catching.** Compare the speed and filtered acceleration of the moving surface with the [release thresholds](hang.md#forced-hang-on-a-moving-wall). Either can trigger the catch. The climber's own stride or corner animation must never count as surface acceleration. Capture the current body motion, resolve both grips together and stop the interrupted move. The solver starts on the release frame. The palms can still be blending toward the secured holds.

A slow roll can also leave an idle braced climber upside down with very little ride load. [Inversion release](hang.md#forced-hang-on-a-moving-wall) starts the same two-hand catch once the angle and time thresholds are met. Once the feet release, the climb frame can remain inverted while the body swings upright. The solver and recovery ignore that frame's roll. The usual ride and swing checks decide when to recover.

| Interrupted action | Where to catch | What carries into the swing |
| --- | --- | --- |
| Braced idle, stride or one foot hanging | Resolve the idle hand pair on the current face. | Seed chest and pelvis from the displayed pose and world velocities. |
| Idle lower-body hang | Keep the existing grips if they can support the catch. | Start from the already lowered body, so it does not drop a second time. |
| Ceiling idle, step or turn | Secure both hands and cancel the pending pull or turn. | Keep the running simulation and [blend from the arm springs to the rod](#switching-support-under-a-moving-ceiling). |
| Corner turn | Use the [committed rest](#corner-commitment) on the moving geometry. | Preserve body momentum and the selected rest's moving anchor. |
| Mantle up | Use the [start before the first warp ends, then the final destination](mantle.md#forced-hang-during-a-mantle). | Stop root motion, preserve chest and pelvis momentum, and derive grip travel from the moving lip. |
| Mantle down | Grip the [wall side of the lip](mantle.md#forced-hang-during-a-mantle) throughout both warps. | Preserve the same momentum and fit the wall pose beneath the moving grips. |

**Swinging.** The surface carries the capsule and the anchors carry the grips. Control Rig advances the chest and pelvis. Normal climbing input cannot advance a stride, a ceiling reach or a corner strike. A second jolt during recovery resumes the swing with the current momentum.

**Settling.** Speed and filtered acceleration must fall below **Recovery Fraction** of their release thresholds for **Recovery Delay**. The climber can still swing after the ride stops. Subtract the velocity of the grip midpoint from each body's measured velocity, then remove the component along the line from the grip midpoint to that body. Both the chest and pelvis must stay below **Recovery Swing Speed** for 0.08 s. This uses the [same tangential motion](#damping-fast-swings) that the solver damps. The quiet periods can overlap.

**Reorienting.** If the suspended climber settles facing away from the desired heading, [turn in one exchange](#turning-back-to-the-wall). A new jolt interrupts the exchange and closes both hands again. A catch that began on a ceiling can finish on a wall, and vice versa.

**GroundHold.** A back landing with a face-up clip keeps the two loaded hand anchors. The floor supports the settled body. Carry the chest and pelvis with the grip midpoint until a new input, a jolt or a change of surface. The rig keeps the settled leg bend through the montage blend-in. It checks knee, heel and toe clearance against the plane sampled under the pelvis each frame.

**Recovering.** Validate the destination while the rod still supports the body. By default the climber [regains each support in sequence](#limb-recovery). A face-down ground return uses the timed blend. The face-up grip release uses the montage's Blend In. The anchors keep moving with the surface. A new jolt interrupts recovery, and losing both footholds on a wall prompts a fresh evaluation.

Use `game.climbing.DebugClimbRide 1` to watch the phase. Each `[HangRetreat]` line shows the step's lead, follower and starting brace weight. The limb numbers are 0 left foot, 1 right foot, 2 left hand and 3 right hand. A follower of −1 means a single limb moves. In a [swing trace](#measuring-swing-jitter-and-pops), follow `mode` and `phase` on `HangPose`. The `forced` and `recovery` flags describe the wall solver and its recovery.

### Corner commitment

Only a catch at the middle rest preserves the turn itself. While suspended there, the three corner anchors keep moving and the playhead stays at R1. The crease bisector supplies the capsule frame because the two palms can lie on different faces. For each body sphere the solver uses the more restrictive face at an inside corner or the exposed face at an outside corner. This approximates both sides as planes near the crease. The ordinary wall map takes over again when the turn ends.

At the instant the load crosses the threshold, ask **where would the turn settle if the player released the stick now?** Use the same playhead and commit times as [`AdvanceCornerTurn`](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent.cpp). Choose once, before advancing the animation again. The same rule works while reversing.

```text
R0 old face                R1 corner rest                 R2 new face
o----------|---------------o----------|-------------------o
       commit 1                   commit 2
  catch R0 |         catch R1         |      catch R2
```

| Playhead at release | Catch location | After settling |
| --- | --- | --- |
| Strike 1 before commitment | R0, the carried start of strike 1 | Re-evaluate the old face. |
| Strike 1 at or past commitment | R1, the carried crease | Resume the turn at its middle rest. |
| Holding at the crease or strike 2 before commitment | R1, the same crease | Resume the turn at its middle rest. |
| Strike 2 at or past commitment | R2, the carried end of strike 2 | Re-evaluate the new face. |

Equality commits forward. A blocked second strike stays at R1 until the endpoint has been validated. The [turn's three anchors](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_TraversalRide.cpp) follow the old face, crease and new face independently. Use their current transforms. Movement from the interrupted pose to the selected rest is a pose adjustment and must be excluded from the grip velocity used by the solver.

### Choosing a recovery pose

The destination depends on where the grips ended up. For example, a wall can pitch down into a ceiling during a swing, or roll upside down and leave the climber on the same face with the opposite orientation.

Start at the live grip midpoint. For a wall, project gravity's up direction onto the current surface and normalize it. Use that direction and the idle grip offsets to place the candidate capsule. Rebuild the surface map there and check capsule clearance, reachable grips and foot purchase. Close to horizontal, the projected direction becomes unreliable, so use the ceiling or ground rules instead.

**Reaching the first foothold.** Under an overhang, the hips can hang directly below the grips and still be far from the wall. Multiply the vertical drop from the grip midpoint to the hips by the downward component of the surface normal. The larger of this distance and the pelvis radius gives the resting distance from the wall. Add **Recovery Gap** to get the maximum distance for starting a brace. For example, a 110 cm drop under a 30° overhang gives 55 cm of clearance to the pelvis center. With a 15 cm gap, recovery can start within 70 cm once the swing settles and the climber faces the wall.

**Keeping the displayed pose steady.** After a 180° roll, putting the capsule upright can move its center by twice the idle hand height. The rig may still be evaluating a pose in the previous mesh frame. Publish the next grip targets in the new frame, but keep the mesh in its previous world transform until that pose has been sampled. Then restore the normal mesh transform before the next foot probes. This keeps the capsule adjustment out of the measured body velocity. The camera boom uses the usual climb easing.

| Supported pose | Hand-off |
| --- | --- |
| Still-valid R1 catch | Hold the corner at its middle rest. The player can continue or reverse. |
| Wall with one or two footholds | Establish an upright idle. The closest available foot lands first. A foot over empty space stays free. |
| Wall with no footholds | Return control in lower-body hang with both legs free. |
| Ceiling | Preserve the transported heading and return to arm support without planting the feet. |
| Walkable ground supporting the body | Check the settled chest direction. Face down, recover to the brace. Face up, retain the two-hand grip until input starts the [get-up](get-up.md#choosing-the-landing-pose). |

**Returning to R1.** When the crease passes validation, `ShouldUseCornerPose()` selects the corner clip at its frozen middle frame while suspension still has full weight. Resolve each foot against its own face. If a clip has no baked contact, probe both faces from the destination stance before starting that foot's arc. The hanging toe may be too far away to find either face. `ForcedHang` keeps control while the corner pose becomes visible. `CornerTurning` resumes on the same frame so the player can continue or reverse.

The pelvis gap is relevant when returning to a brace. Requiring a nearby wall or a valid foot for every destination would leave a climber over a gap stuck in forced hang. If a corner has deformed too far to hold R1, evaluate the reachable faces before giving up support.

### Turning back to the wall

The two masses tell us where the torso is. They cannot tell us which way it faces around the line from the chest to the grip midpoint. The solver carries this additional orientation in `RodTilt`. When the rod changes direction, rotate the previous frame just enough to follow it. After the hands finish moving, gravity can bring the chest below them with the back still against the wall.

1. **Measure the displayed turn.** Before carrying the climber, Mover reads the shoulder line and the grip midpoint in the same frame. Project the shoulder line onto the plane perpendicular to the rod. Tilt the wall-facing shoulder line onto that plane using the rotation from gravity up to the rod. Measure the signed angle from the displayed line to the goal about the rod. This separates twist from a sideways lean. At a corner the goal uses the crease bisector.
2. **Choose a heading.** The [shared turn action](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangReorientation.cpp) uses the current surface. A wall needs an inward facing. A ceiling preserves the climber’s navigation heading. A ground return skips this step. Measure the whole signed turn, up to 180°. Inside **Facing Tolerance** just wait for the shoulder turn to slow below 45°/s. For corrections up to 45° keep both hands loaded.
3. **Prepare the exchange.** For a larger correction, look into the turn and load one hand. A left turn frees the right hand first. Reverse the roles for a right turn. The [rod spring](../../Source/ActionRoguelike/Player/Movement/RogueHangRodSupport.cpp) shortens over the first 18% of **Effort Duration**. The chest receives an outward push along the swing tangent from 18% to 44%. Both simulated masses keep responding to gravity and wall clearance.
4. **Reach, transfer and follow.** Keep the two underlying anchors attached to the moving mesh. The visible lead hand lifts off, arcs toward a temporary grip 7 cm beside its final position, and lands. Transfer support to it before the other hand leaves. The second hand takes its final position and the first slides into place. The rod pivots under the loaded grip. The traveling hand contributes no spring force, reach constraint or arrival velocity. These compact grips use a local tangent plane, so their contacts are approximate on irregular surfaces.
5. **Turn the shoulders.** The [turn clock](../../Source/ActionRoguelike/Player/Movement/RogueClimbHangReorientation.h) gives a continuous signed angle from 16% to 84% of the exchange. [Each physics substep](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp) applies the change in angle around the current rod. A player-requested ceiling turn uses the same phases with real roof contacts. It pauses at 90° during load transfer to avoid pulling a widely spaced wrist across the body.
6. **Let the pelvis follow.** The [suspended rig](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp) twists the pelvis and thighs around their tilted axes. The upper spine counter-rotates so the shoulder heading stays on the intended path. Only axial rotation uses this extra spring. The existing chest and pelvis positions still determine the spine direction.

For each substep of length `dt`, let `q` be the pelvis angle relative to the shoulders, `v` its own angular velocity, and `Δθ` the shoulder turn. Integrate `v += (−ω²q − 2ζωv) × dt`, then `q += v × dt − Δθ`. Use `ω = 17 rad/s`, damping ratio `ζ = 0.78` and a ±35° twist limit. On a new jolt the shoulder rate coasts under damping and both hands return to the compact grip.

The spring starts releasing as the shoulder turn ends. Lowering finishes at `1.2 × Effort Duration`, then **Relax Time** runs before the next recovery check. The next check measures the live heading again in case the surface moved during the turn.

Use `game.climbing.DebugClimbRide 1` to see the requested angle, lead hand, push and pull on each `[HangTurn]` line. With `game.climbing.DebugHangSwing 1`, `HangPose.facingErrorDeg` measures visible facing, `effortTime` counts seconds since the pull and `support` gives the right-hand load fraction. `HangSim.twistDegPerSec` and `pelvisTwistDeg` show the shoulder rate around the rod and the pelvis lag.

### Limb recovery

**Moving Surface → Forced Hang → Use Limb Recovery** enables a separate [recovery sequence](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangRecovery.cpp). It shares the [idle retreat](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_ClimbLimbSequencer.cpp) arcs, timing and weight shift. The physical grips must stay attached throughout a catch. Releasing an ordinary idle pin here would also release a simulation anchor, so only the visible targets travel.

1. **Capture the visible grip.** Read both palms and wrist rotations in the last displayed pose, including the compact grip and any roll. Carry them with the surface. The supporting wrist stays in its grasp until that hand moves.
2. **Land a foot.** Compare both live targets with the hanging toes. The closer available toe lifts from its current position, then approaches its contact along the surface normal. The leg pose and foot IK follow that toe's progress. Fade the existing knee clearance correction so a pelvis crossing the edge cannot suddenly kick both dangling legs.
3. **Shift weight and re-grip.** For a left-foot landing, the left foot and right hand support the climber while the left hand and right foot move as a staggered pair. The right hand finishes alone. Mirror the order for a right-foot landing. The ordinary weight shift uses these supports at its usual strength. With one foothold, omit the other foot.
4. **Finish the pose.** The torso advances with the limbs. With four contacts, landing the first foot completes one quarter of the return and the diagonal pair brings it to three quarters. A late foothold shares the remaining motion. A pause between steps also pauses the torso's return.

With **no footholds**, move the hand farther from its target first, then the other hand. Both legs stay free and the ordinary weight shift stays off. On a wall the climber settles into lower-body hang. On a ceiling both hands arrive before the 0.15 s transfer from the rod to the two arm springs.

**Timing.** Recovery Delay already waits for the ride to settle. The first step can start immediately after validation. Each step uses Weight Shift Lead when applicable, the idle pair order and stagger, and the ordinary re-grip speed, minimum duration and profile. Long arcs fit into the step timeout after the stagger, subject to the minimum swing duration. Idle Retreat Step Gap separates steps. Turning off Use Limb Recovery restores the simultaneous blend, including Recovery Duration and Recovery Curve for a wall or corner. Face-down ground recovery uses the timed blend. For a back landing, the get-up montage controls the release time.

### Mode responsibilities

| Owner | Decision |
| --- | --- |
| [`URogueCharacterMoverComponent`](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_ForcedHang.cpp) | Sample the ride before carry. In pre-simulation, resolve the catch and advance the phase once. The [ceiling sequencer](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangTraverse.cpp) knows which hands to secure during a step or turn. Foot probes classify the wall return. The recovery sequence advances after all destination pins resolve. |
| [`URogueForcedHangTransition`](../../Source/ActionRoguelike/Player/Movement/RogueForcedHangTransition.cpp) | Read the prepared catch to switch between `ForcedHang` and `Climbing`, `HangTraverse` or the corner turn. Mover may evaluate transitions again in the same tick, so this decision never moves a grip or advances a clock. |
| [`URogueForcedHangMode`](../../Source/ActionRoguelike/Player/Movement/RogueForcedHangMode.cpp) | Hold the capsule at its surface standoff. Reuse the climb's swept motion and orientation without adding travel from the stick, an interrupted stride or the swinging pelvis. |
| [`URogueClimbTransition`](../../Source/ActionRoguelike/Player/Movement/RogueClimbTransition.cpp) | Jump and surface loss take priority in all three surface modes. The internal hand-off never restarts grab entry or triggers a re-grab cooldown. |
| [Swing solver](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp) and [Control Rig](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp) | Advance the shared physics state and pose the skeleton. Neither chooses which movement mode runs next. |

`Climbing` and `HangTraverse` share `Mover.Climb.Sustained`. `ForcedHang` uses `Mover.Climb.ForcedHang`. All three keep `IsClimbing()` true so the existing AnimBP, anchors, surface map and camera retain the same frame. `IsForcedHanging()` reads the committed mode on either a wall or a ceiling. During pre-simulation, `HasForcedHangCatch()` answers which pose to prepare before Mover commits that switch.

## Body swing physics

Start in [the suspended idle rig](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L213). The rig combines a pose, two palm targets and the surface near the body. Only **two masses** move in the simulation. The hands support the chest and the hip swings below it. Three overlapping spheres describe the space the torso occupies. Two angular limits control how far the torso and legs can bend.

```text
Front view at rest                                 Up ^
                                                      |
  left wrist o                           o right wrist
              \                         /
               \   arms pull under     /
                \       tension       /
   left shoulder o-------------------o right shoulder
                  \                 /
                   \_______o_______/   rigid shoulder offsets
                         chest         can move and rotate
                           |
                           |           fixed spine length
                           |           swings within shoulder limit
                           o hip
                          / \
                         /   \         thighs follow hip motion
```

Three types are worth keeping open while reading.

| Type | What it tells you |
| --- | --- |
| [`FRogueHangPhysicsModelDrive`](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.h#L116) | Which hand leads, which hands support weight, how far the step has progressed, and how the springs are tuned. |
| [`FRogueHangPhysicsModelFrame`](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.h#L253) | The geometry and drive for this rig evaluation. Here *frame* means a snapshot of inputs. The surface frame used for climbing directions is a separate concept. |
| [`FRogueHangPhysicsState`](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.h#L274) | The positions, rotations and velocities that the rig keeps between evaluations in `Swing`. |

## 1. Extract hanging geometry from the skeleton

[The rig starts at the pelvis](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L57). `Pivot` is the pelvis position in the incoming pose. Two rotations establish the base hanging pose before the rig solves for the hands.

- `Tilt` turns the torso around the pelvis using gravity and the character's hanging direction.
- `Shrug` raises each clavicle toward the ears. The [`ClavicleLift` input](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.h#L43) defaults to 22° at full hang weight.

`RaisedShoulders[0]` and `RaisedShoulders[1]` are the resulting left and right shoulder positions before the body shifts.

The hand pin describes where the **palm** touches the surface. The arm ends at the **wrist**. To find `WristGoal`, the rig rotates the wrist-to-palm offset into the hanging hand orientation and subtracts it from the palm target.

```cpp
const FVector WristGoal = Targets[Side] - HandTilt.RotateVector(Location(Arm.Palm) - Wrist.GetLocation());
```

[The next two lines](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L106) describe how far the shoulder can be from that wrist.

```cpp
Spans[Side] = FMath::Sqrt(A * A + B * B - 2.0 * A * B * CosElbow);
ShoulderToWristGoal[Side] = WristGoal - Shoulder;
```

- `A` and `B` are the measured upper arm and forearm lengths. The law of cosines gives `Span`, the maximum reach at the [configured elbow angle](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.h#L53). The default is 164°, leaving a slight bend.
- `ShoulderToWristGoal[Side]` is a displacement. Imagine translating the entire torso until that shoulder coincides with the wrist. `ShoulderToWristGoal[Side]` is exactly that translation. This explains why adding it back to `RaisedShoulders[Side]` recovers `WristGoal`.

## 2. Find the resting hang

Imagine sliding the torso straight down while both hands stay planted. Eventually one arm reaches its limit. Moving the torso sideways a little might let it hang lower.

[The rig solves for that translation, `Shift`](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L166). At idle, each arm allows a sphere of possible torso translations centered on `ShoulderToWristGoal[Side]` with radius `Span`. The solver picks the lowest translation inside both spheres that also satisfies its clearance plane.

![The same shift shown on the climber and in a vertical slice through both reach spheres. The lowest point of the hatched overlap is 12 cm right and 20 cm down.](images/swing-body-physics-rest-shift.png)

The left view tracks the pelvis. The right view plots **how far the whole body moves**. Both arrows show the same `Shift`. In this example both hang offsets are zero, so the blue and orange dots are the two `ShoulderToWristGoal` vectors measured from `(0, 0)`. Each circle is a vertical slice through a 60 cm reach sphere.

Start at the hollow dot. Moving straight down, the right arm reaches its limit after just 8 cm. Moving 12 cm to the right lets the body drop 20 cm in total. At the green dot, each wrist is 36 cm sideways and 48 cm above its shoulder, exactly 60 cm away. Any lower and at least one arm would have to stretch.

## 3. Build the physics model (`FRogueHangPhysicsModelFrame`)

[The rig builds one frame per active evaluation](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L213). It packages the resting geometry from sections 1 and 2 with the current movement inputs. Positions and offsets are in world space, and distances are in centimeters.

### 3.1 Establish the chest position

```cpp
const FTransform& World = ExecuteContext.GetToWorldSpaceTransform();
const FVector Chest = (RaisedShoulders[0] + RaisedShoulders[1]) * 0.5 - Up * 7.5;
const FVector Offsets[] = { LeftHangOffset, RightHangOffset };
FRogueHangPhysicsModelFrame Frame;
Frame.Drive = HangDrive;
Frame.Up = World.TransformVectorNoScale(Up);
Frame.RestChest = World.TransformPosition(Chest + Shift);
```

`Frame.Drive` carries the step phase, hand support information and tuning settings. `Frame.Up` points opposite gravity. The rig uses `TransformVectorNoScale` to keep it a unit vector.

Follow the chest point through the calculation.

| Name | Meaning |
| --- | --- |
| `Chest` | A point in rig space, 7.5 cm below the raised shoulder midpoint at unit scale. This offset is a modeling choice. |
| `Frame.RestChest` | The same point after applying `Shift` and converting to world space. It describes where the two-handed hang would settle. |
| `Swing.Chest` | The simulated chest position in world space. It can swing away from the reference and carry momentum into the next step. |

### 3.2 Measure the spine length

```cpp
Frame.SpineLength = World.TransformVector(Chest - Pivot).Size();
```

`Frame.SpineLength` is the straight-line distance from the chest point to the pelvis. Translating both by `Shift` leaves that distance unchanged, so the rig measures it before the translation. The simulation keeps this distance fixed as the hip swings.

### 3.3 Attach the arms

Each entry in `Frame.Arms` connects a shoulder on the rigid chest to a wrist target. Index 0 is the left arm and index 1 is the right.

```cpp
for (int32 Side = 0; Side < 2; ++Side)
{
    auto& Arm = Frame.Arms[Side];
    Arm.ShoulderOffset = World.TransformVector(RaisedShoulders[Side] - Chest);
    Arm.Wrist = World.TransformPosition(RaisedShoulders[Side] + ShoulderToWristGoal[Side]);
    Arm.RestWrist = Arm.Wrist + World.TransformVector(Offsets[Side]);
    Arm.Span = Spans[Side] * World.GetScale3D().GetAbsMax();
}
```

| Field | What it represents |
| --- | --- |
| `Arm.ShoulderOffset` | The rigid lever from the chest to the shoulder. It rotates with the chest. |
| `Arm.Wrist` | The live wrist target, including the free hand's arc. Adding `ShoulderToWristGoal[Side]` to the raised shoulder recovers `WristGoal`. |
| `Arm.RestWrist` | The reference wrist position the physics model uses for the resting hang. At idle it coincides with `Arm.Wrist`. |
| `Arm.Span` | The maximum shoulder-to-wrist distance at the elbow angle limit, scaled to world units. |

**Why does the physics model need `Arm.RestWrist`?** When the right hand releases, `Arm.Wrist` follows the hand's arc toward the next grip. `Arm.RestWrist` stays at the original grip during the reach. This lets the hand swing freely without shifting the resting chest position calculated in section 2.

For example, if the hand swings 10 cm right and 5 cm down, [Mover calculates `RightHangOffset`](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangTraverse.cpp#L632) as 10 cm left and 5 cm up. Adding that offset to the live wrist position recovers `Arm.RestWrist`. In the diagram, the orange sphere stays centered at `(+48, +28)`. Once the pull begins, both reference grips advance together.

`TransformPosition` converts the wrist location into a world point. `TransformVector` rotates and scales the offsets without adding the rig's world position.

### 3.4 The surface map as a new input

The wrists tell us **where the climber is attached**. They cannot tell us **where the wall is under the pelvis**. Imagine the hands on a giant's kneecap and the pelvis hanging in front of the shin. The surface can curve away below the hands or the shin can swing toward the climber. A single plane through the palms would give the same answer in both cases.

At rest the climb map samples the full width at the hands and feet, with a narrow strip between them. A swing can carry the pelvis outside that strip while there is still solid skin beneath it. During a forced catch, [Mover builds a separate contact map](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_ForcedHang.cpp#L175) centered between the two pinned palms. Each row spans the full width. **Forced Hang → Contact Map Half Extent** defaults to 150 cm from the center to each edge. That gives a 300 × 300 cm square with 13 × 13 samples, 25 cm apart along the surface. Increasing the extent spreads the same samples farther apart.

A rigid mover carries the grid with it. On an animated mesh, Mover samples the skin each update because the surface under the hips can move independently of the grips. If the grip row finds no surface, Mover uses the ordinary map for that update. Regular ceiling travel, grip planning and recovery placement keep using the climb map. At a corner's middle rest the solver uses the two adjoining faces. Enable `game.climbing.DebugDraw 1` and `game.climbing.DebugSurfaceMap 1` to see the grid used for body contacts during a catch.

1. **Choose where to look.** On the game thread, [Mover](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_ForcedHang.cpp#L212) reads the last displayed pose. The chest sample is 7.5 cm below the shoulder midpoint. The hip sample is at the pelvis bone. Halfway between them is the abdomen sample. These are search locations for the map. The simulation retains its own positions and velocities.
2. **Look up a local surface.** For each location, [`Locate`](../../Source/ActionRoguelike/Player/Movement/RogueClimbSurfaceMap.cpp#L760) finds coordinates on the grid wrapped around the skin. [`Sample`](../../Source/ActionRoguelike/Player/Movement/RogueClimbSurfaceMap.cpp#L556) interpolates a point `P`, outward unit normal `N` and coverage. A point and a normal define a tangent plane. The three planes coincide under a flat roof and can face different directions around a knee.
3. **Decide whether to trust the plane.** Only samples within the map bounds, with at least 50% coverage and normals facing the same side as the climb surface, can constrain motion. The map can extend its edge tangent to guide a reach. Treating that extension as solid could make the climber hit an invisible wall past an edge.
4. **Pass a snapshot to Control Rig.** Each `FRogueHangContact` carries `Point`, `Normal`, `Radius` and `bConstrain`. These travel in `Frame.Drive.Wall` for ceiling and wall hangs. The worker thread can run every physics substep using these values alone. Only the game thread traces the map. The sphere tests add no traces inside the solver. The lower legs and feet have no contact spheres and can still clip a protrusion.

The sample belongs to one animation update. During that update the simulated sphere can move. At each substep we test its **current simulated center** against the moving plane. On the next update Mover can pick a different patch of skin.

## 4. Initialize and advance the physics simulation (`FRogueHangPhysicsState`)

Follow the two inputs at the top. [Mover publishes the hand targets, movement settings and surface contacts](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangTraverse.cpp#L503), and the incoming animation supplies the skeleton. The green loop shows what the physics model keeps between evaluations. The orange section shows how Control Rig uses that state to pose the character before hand IK.

![Hanging climb workflow for sections 4 and 5. Control Rig builds Frame from Mover and animation inputs. Advance runs fixed Integrate steps and preserves Swing. The rig copies the simulated pose, adjusts reach, writes the bones and passes the pose to final hand IK.](images/swing-body-physics-workflow.png)

The rig rebuilds `Frame` each evaluation. [The rig node keeps `Swing`](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.h#L56) between evaluations so the body carries its position and momentum into the next step. [This call](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L234) connects the two.

```cpp
Swing.Advance(Frame, ExecuteContext.GetDeltaTime<float>());
```

[On a regular ceiling entry](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L458), the hip starts directly below the chest.

```cpp
Chest = Frame.RestChest;
Hip = Chest - Frame.Up * Frame.SpineLength;
```

On subsequent evaluations, [`Advance`](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L506) divides the full frame time into equal substeps of [at most 1/240 second](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L13). For an exact 1/60 s interval, [`Integrate`](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L146) takes four steps. A slightly longer interval can round up to five. At 90 fps it runs three times at 3.70 ms each. The solver interpolates the supporting wrists and stride progress so the final substep reaches the current pose every frame. No time carries over to the next evaluation.

1. **Ceiling travel uses separate arm springs.** [Each loaded arm acts like a damped spring](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L37). The solver measures the wrist and shoulder at the start of the substep, then checks reach at the end. Its pull can move the chest and turn it because the force acts at the shoulder. A free wrist contributes no force or torque.
2. **The hip swings below the chest.** [The solver updates velocities from forces, then positions from velocities](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L212). The hip can lag behind a moving chest even if the chest stays level. The solver enforces the spine length and the supporting arms' reach limits.
3. **The thighs trail the hip.** The hip swinging below the chest is the second pendulum. [Both thighs share a separate angular spring](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L135) driven by hip acceleration. `LegLean` is its rotation in radians and `LegRate` is its rate in radians per second. The thighs exert no force back on the hip.

### Moving wall entry

[Forced hang](hang.md#forced-hang-on-a-moving-wall) begins with the last displayed pose, even halfway through a stride. [Mover](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_ForcedHang.cpp) samples the chest and pelvis in world space before carrying the capsule. Two successive samples give each mass its own incoming velocity, including motion from climbing. The trigger uses a separate measurement of the ride at the capsule center, so an ordinary climbing stride on a stationary wall cannot shake the feet loose.

The mover resolves the rest grips from the braced idle clip and estimates each new hold's first frame of travel from the translation and rotation of the ride. The hold then follows its own surface anchor. During **Rest Grip Blend Time**, the visible palms ease from the interrupted stride toward the common pivot. The rig reconstructs the two anchored wrists before integration, so drawing the hands together cannot inject extra momentum into the swing.

On release, [the solver](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L398) initializes from those positions and velocities. It subtracts each hold's travel from the current wrist target to reconstruct where the grip started this step. Both hands stay loaded. The first substep can already apply tension at the shoulders while the rendered pose is only beginning to blend. The moving wrists supply force and torque once. Adding the anchor acceleration again as a force would double-count the ride.

Imagine the wall moving rapidly to your right. The hands travel right with it. The pelvis initially lags to the left, then swings past the grips when the wall stops. If the wall translates steadily, the body eventually travels at the same speed. The speed threshold can still keep the feet off the wall.

### Virtual rod for forced hangs

[One integrator](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp) advances the chest and hip in both modes. Ceiling travel uses two arm springs. A forced wall catch immediately selects [rod support](../../Source/ActionRoguelike/Player/Movement/RogueHangRodSupport.cpp). The virtual rod joins the wrist midpoint to the raised shoulder midpoint. During a turn the pivot transfers to the supporting hand. The rod adds no mass.

1. **Catch.** Measure the rod before the wall carries the grips. Start with that distance and ease the spring's equilibrium length toward the rig's two-hand rest with a 75 ms time constant. Keep the incoming chest and hip velocities.
2. **Grip spacing.** Keep both original holds attached to the surface. Their midpoint carries the climber. Take the unit direction from left shoulder to right shoulder and project it onto the grip plane. Multiply by half of **Moving Surface → Forced Hang → Grip Spacing**. Add this offset for the right hand and subtract it for the left. The solver uses the same rule around the wrist midpoint.
3. **Force and orientation.** The midpoint spring uses the stiffness and damping of two parallel arm springs and supports the full weight. At full rod weight, the pull passes through the chest center. The rig measures an axis perpendicular to the raised shoulder line. Rotating that axis toward the pivot keeps the shoulders square to the rod, even when the torso tilts past the free chest spring's rotation limit. The shoulder cone still limits how far the spine bends relative to the rod.
4. **Reach.** Intersect the swing ray with the reach spheres of the loaded arms. The first arm to straighten limits the rod length. Retract along the ray and remove only the radial speed that would continue stretching an arm. While one hand is in flight, only the supporting arm limits the rod. The two ride anchors still supply surface velocity.
5. **Displayed pose.** Apply [wall clearance](hang.md#wall-clearance-during-giant-swings), aim the shoulders at the pivot and pose both hands. Rotating a palm shifts its wrist. Aim the shoulders again at the load-weighted wrist position. Limit the traveling wrist to its available span. If retracting toward the grips would push the torso into the wall, alternate corrections against the local contact planes and support lengths. This pass leaves the simulation's momentum alone.

With **0 cm** spacing, each virtual arm forms a right triangle with the rod and half the shoulder width. For two equal 61.7 cm arms and 38 cm shoulders, the longest rod is `sqrt(61.7² − 19²) ≈ 58.7 cm`. The visible wrists can still differ from this ideal triangle because each palm has its own offset.

### How the hands follow the shoulders

During a 180° swing, the left and right surface anchors can end up on opposite sides relative to the shoulders. Using the original anchor order for the displayed hands would cross the forearms. Instead, [the suspended rig](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp) uses the current shoulder direction `R` and the average outward grip normal `N`.

```text
half = (R − N × dot(R, N)) × GripSpacing / 2
left  = center − half
right = center + half
```

Use the projected vector directly, without normalizing it again. With 8 cm spacing, turning the shoulder line 60° out of the plane narrows the pair to 4 cm. At 90° both targets meet smoothly. The projection cannot reverse their order along the shoulder line.

The fingers follow the rod. **Grip Palm Inward Degrees** turns each palm from the chest's forward direction toward the other hand. The same rule works with the climber's back against the wall. **Grip Penetration Depth** puts the contact plane slightly inside the raw surface. The rig seats each hand against that plane using a 3 cm radius at the wrist and 2 cm at three knuckles. This approximates hand thickness without extra traces. A curved or broken surface can still leave a gap.

The rig passes the resulting palm targets to the arm IK nodes. The original contacts remain available for recovery. Outside a forced catch the rig passes through the input targets unchanged.

In the `[HangPose]` log, `targetL` and `targetR` are the inputs from Mover. They coincide at full grip. Check `palmL` and `palmR` for the final positions after the rig adds spacing and hand thickness.

### Switching support under a moving ceiling

If the climber is already hanging, the simulation has valid positions, velocities and shoulder rotation. [`RefreshForcedHang`](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_ForcedHang.cpp) checks the same speed and acceleration thresholds as the wall catch. A jolt cancels the remaining capsule pull and [secures two holds](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangTraverse.cpp) immediately. During a lead reach the hand returns to its previous grip. During follow it takes the planned landing. The visible hands ease into the rotating grip as support transfers to the rod.

A rotating ceiling can also carry the climber into a wall exit **below both release thresholds**. Compare the hanging right axis with the right axis of the upright wall pose before changing the capsule. A negative dot product puts the wall behind the climber. In that case, keep the ceiling grips and use the same catch. A front-facing exit still uses the ordinary smooth transfer.

For the first step the solver reconstructs the secured wrists before the carry. This keeps the interrupted hand arc out of the estimated support velocity. It measures the initial rod length from the existing chest and rotated shoulder offsets. It then blends the two support loads over 0.15 s.

Keep the original ceiling heading while the arms still carry any load. Switching their reference to the opposite heading would flip the shoulders for a frame. Once the rod has full support it can change reference while preserving the visible orientation. The [reorientation sequence](#turning-back-to-the-wall) then rotates the body.

```text
w = smoothstep(0, 1, blend progress)
force  = (1 − w) × arm force  + w × rod force
torque = (1 − w) × arm torque
```

The solver integrates the two masses **once**. The support weight also blends the original wrist separation toward the configured spacing and the shoulder rotation toward the rod. During [limb recovery](#limb-recovery), Mover drives each visible palm back to its anchor independently. On a ceiling the support weight then eases back to zero. If the roof has rotated into a wall, the rod stays loaded while suspension fades into the new idle.

### Swing profiles

The solver reads two sets of values from **Procedural Animation** in `DA_Climb_Default`. For each setting it uses the same weight as the support transfer above.

```text
setting = (1 − w) × Ceiling Body Swing setting + w × Forced Hang Body Swing setting
```

During ordinary ceiling travel, `w = 0`. A wall catch starts at `w = 1`. A moving ceiling blends in and out over the 0.15 s support transfer, including between integration substeps. The chest and pelvis keep their positions and velocities across the transfer. Matching values in the two profiles leave the coefficients unchanged even as the support changes.

- **Chest Mass** and **Hip Mass** determine how each body accelerates under a force and how they share corrections to the spine length. The grips support their combined weight. Chest inertia is `16,500 × Chest Mass / 31` kg·cm², preserving the same mass distribution as the 31 kg reference chest.
- **Body Swing Damping** resists horizontal motion relative to the grips. **Spine Stiffness** controls how strongly the hips follow the chest.
- **Arm Stiffness** changes the spring strength along the arms or rod. Damping along that same direction scales by `√Arm Stiffness × Arm Damping Scale`. A single rod takes the load of both arms, so it uses twice the spring and damping of one base arm.
- **Arm Contraction** drives voluntary pulls. **Torso Angular Stiffness** resists shoulder roll under arm support. At full rod support the shoulders follow the rod directly and there is no voluntary pull.

### Damping fast swings

Imagine the giant's foot carrying both hands at 2,000 cm/s. If the chest travels with them at 1,900 cm/s in the same direction, only 100 cm/s of relative motion remains. If the foot stops and the chest keeps moving, the relative speed rises sharply. This is when the climber should tense up.

Mover sends the mesh transform together with the local grips. Control Rig uses that same transform to reconstruct the world-space wrists, even if animation runs on a worker after the mesh has already moved again. Pairing a grip with a newer transform can make one frame of travel look like a stop and the next look like a double step. Either produces a misleading relative speed.

At the start of each substep, [the solver](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp) finds the loaded wrist or the midpoint of the two loaded wrists. It uses the same weights for their velocity. It then does the following calculation separately for the chest and pelvis.

```text
relative = body velocity − support velocity
radius   = unit direction from support to body
tangent  = relative − radius × dot(relative, radius)
weight   = smoothstep(threshold, 2 × threshold, length(tangent))
extra acceleration = −strength × weight × tangent
```

The tangential component follows the swing arc. Motion along the radius stays under the existing springs and constraints. The extra acceleration acts during integration, so the grips still track the surface and fast impulses can exceed the threshold. This approximates active muscular resistance.

With the native settings, extra damping is zero at 300 cm/s, 30 per second at 450 cm/s and 60 per second at 600 cm/s or faster. At a 1/240 s substep, the strongest of these removes 25% of the current tangential velocity before accounting for the other forces. Setting **High Speed Damping Strength** to zero leaves all ordinary damping in place.

Enter `game.climbing.DebugHangDamping 1` while hanging to watch the last force calculation of each frame. Leave the master `game.climbing.DebugDraw` on. The readout turns orange when either mass gets extra damping. Use `game.climbing.DebugHangDamping 0` to hide it.

| Readout | Meaning |
|---|---|
| Relative (cm/s) | Total speed of the chest or pelvis relative to the loaded grip or grip midpoint. |
| Swing (cm/s) | The part of that speed along the swing arc. This drives the damping ramp shown at the top. |
| Extra (1/s) | The additional damping rate applied to that mass in this substep. |
| Spring damping (kg/s) | Resistance to changes in arm or rod length. During a transfer, both coefficients appear with the rod's blend percentage. |

The readout samples velocity before the last substep applies forces and constraints. The `HangSim` trace samples velocity afterward, so the two can differ during fast motion.

### Testing the body spheres against the surface map

Suppose a fast sideways move has pulled the torso almost level with the ceiling. The arm lengths can still be valid while the shoulders start rising through the roof. We need a second question after predicting the positions from forces. **How much space is left between the body and the surface?**

Each sphere has its own plane from section 3.4. The [default dimensions](../../Source/ActionRoguelike/Player/Movement/RogueHangConstraintComponent.h) are in cm.

| Sphere | Center `X` in the simulation | Radius `r` | What a correction moves |
| --- | --- | ---: | --- |
| Chest | `Chest` | 16 | Chest mass |
| Abdomen | `(Chest + Hip) / 2` | 14 | Both masses by the same amount |
| Pelvis | `Hip` | 14 | Hip mass |

The abdomen covers a rounded bulge between the other two samples. It has no velocity history of its own. Moving both endpoints by the same amount moves their midpoint by that amount and keeps the spine length unchanged. A capsule could cover the whole segment against a flat plane. Three samples let us vary the radius and the tangent plane along the segment.

**Step 1. Measure signed clearance.** The dot product measures distance along the outward normal. Subtracting the radius gives the gap at the sphere's skin.

```text
gap = dot(X − P, N) − r
```

Take a flat ceiling at world `Z = 0` with `N = (0, 0, −1)`. A chest center at `Z = −18` has 2 cm of clearance. At `Z = −14` the gap is −2 cm. We allow 1 cm of overlap, so the solver moves the center 1 cm down to `Z = −15`. The sideways position is unchanged.

**Step 2. Account for the moving surface.** [`FSurfaceStep`](../../Source/ActionRoguelike/Player/Movement/RogueHangSurface.cpp) compares the previous and current planes at the **same** point `X₀` at the start of the substep. The change in plane distance over the frame gives the normal speed at that point.

```text
d₀ = dot(P₀ − X₀, N₀)
d₁ = dot(P₁ − X₀, N₁)
surface speed = (d₁ − d₀) / frame time
relative speed = dot(body velocity, interpolated normal) − surface speed
```

Sliding the sample across a stationary flat surface gives zero normal speed. A rotating surface can have a different normal speed at the hip and chest. The substep interpolates the distances and normal. If the old plane is missing or turns by 60° or more, the solver estimates the previous distance from the support velocity.

**Step 3. Slow the approach and enforce the boundary.** In the final 3 cm, a spring and damper slow inward motion. With `v` the relative speed and `h` the substep duration, the speed change is capped at the amount needed to stop closing.

```text
if −1 < gap < 3 and v < 0
    acceleration = 30 × (30 × (3 − gap) − 2 × v)
    velocity += N × min(−v, acceleration × h)

if gap ≤ −1
    position += N × (−1 − gap)
    velocity -= N × min(0, v)
```

The boundary preserves tangential travel and lets the climber separate freely. There is no bounce impulse. A moving plane can still carry the body outward. This is a local approximation. A small area between samples, an uncovered edge or a rapidly deforming fold can still clip.

### Angular limits at the shoulders and pelvis

The surface test answers where the torso fits. The [angular solver](../../Source/ActionRoguelike/Player/Movement/RogueHangAngular.cpp) answers **how far one segment can bend relative to its parent**. Picture the arms and torso both swinging 70° sideways. If they point the same way, the shoulder bend is 0°. If the arms swing 70° but the torso swings 50°, the bend is 20°.

| Joint approximation | Parent direction | Child direction | Forward | Backward | Sideways |
| --- | --- | --- | ---: | ---: | ---: |
| Shoulder | Supporting wrist to shoulder, using midpoints for two hands | Chest to hip | 40° | 20° | 30° |
| Pelvis | Chest to hip | Shared thigh swing from `LegLean` | 65° | 15° | 25° |

These defaults describe the animation model. The shoulder cone represents both arms together. The pelvis cone bounds the procedural offset of the legs. Individual elbows, knees and the authored pose still contribute to the final silhouette.

1. **Find the bend.** Normalize the parent and child directions. Their dot product is the cosine of the bend angle. Project the child onto the plane perpendicular to the parent and normalize that projection to find the direction of the bend.
2. **Find the allowed angle in that direction.** Rotate character forward with the parent from its down-at-rest orientation. Let `f` be the dot product of this forward axis with the bend direction. Choose `P` as the forward limit when `f ≥ 0` and the backward limit otherwise. Let `L` be the lateral limit. The radius of the ellipse in angular coordinates is

   ```text
   limit = 1 / sqrt(f² / P² + (1 − f²) / L²)
   ```

   Straight forward gives `P`, sideways gives `L`. Halfway between forward and sideways, the shoulder limit is about 34°. A diagonal input cannot spend both full angles at once.
3. **Slow the bend.** At the default **Soft Limit Start** of 0.8, a 30° sideways shoulder limit starts resisting at 24°. The solver subtracts the parent's angular velocity from the child's and damps the component that increases the bend. A joint returning toward neutral can move freely.
4. **Enforce the limit.** Beyond the boundary the child direction rotates back to the cone edge. For the shoulder this relocates the hip along the fixed-length spine and removes further outward angular speed. For the pelvis it changes `LegLean` and `LegRate` only. No thigh impulse reaches the hip.

**Preview the same math.** Open `BP_PlayerCharacter`, select **Hang Constraints** in the component tree and open the Viewport. Under **Visualization**, set **Preview Swing Direction** to 0° for forward, 90° for right or 180° for backward. **Preview Swing Angle** tilts the whole chain. Set **Preview Shoulder Bend** or **Preview Pelvis Bend** to 1 to put that segment on its boundary. The blue lines show the simplified hanging pose, white spheres the torso, green lines the free region, yellow the start of resistance and red the maximum. The [editor visualizer](../../Source/ActionRoguelikeEditor/Private/RogueHangConstraintVisualizer.cpp) and the solver use the same `FRogueHangCone::Angle` function.

### Putting the constraints together in one substep

Moving the hip to clear the surface can stretch the spine. Restoring the spine can then stretch an arm. [`Integrate`](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp) alternates the checks five times so they can settle together.

```text
Interpolate grips, support weight and local planes
Apply forces and torques, advance velocities, then positions
Repeat five times
    Restore spine length
    Limit the shoulder bend
    Test chest, pelvis and abdomen against their planes
    Enforce the loaded arm spans or the rod reach
Update the visual leg spring from the change in hip velocity
Limit the thigh swing relative to the corrected spine
```

Only the first pass applies soft resistance. The remaining passes enforce geometry and remove motion into a limit. This avoids multiplying the spring strength by the iteration count. The resulting positions and velocities carry into the next substep. Section 5 follows the copies that become the rendered pose.

### Why a steady ride jittered at 90 fps

At 6 m/s, the wall moves **6.67 cm per frame** at 90 fps. The old solver ran only whole 1/240 s steps and carried leftover time into the next frame. That produced a repeating **2, 3, 3** step pattern. Even a hip moving at exactly the wall's speed would advance **5, 7.5, 7.5 cm**. It kept up over three frames but visibly slipped back and forth relative to the wall.

The [semi-fixed solver](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L506) takes three equal 3.70 ms steps at 90 fps, so the hip and grips finish each frame at the same time. Within each step, both support models sample the wrists and shoulders at the same instant. Sampling the wrist one step ahead had pulled the body slightly ahead of the wall.

The [HangSwing test](../../Source/ActionRoguelike/Player/Movement/RogueClimbSuspensionTests.cpp#L100) lets the initial swing decay for four seconds, then compares adjacent simulated hip positions before IK. It measures the length of the difference between two displacement vectors, in cm per frame.

```cpp
const double TravelError = ((Sim.Hip - PreviousHip) - Speed / Rate).Size();
```

On the 90 fps ride, the **maximum travel error fell from 1.695 cm to 0.046 cm**. The test checks position separately because a constant offset cancels out when subtracting adjacent positions. The log analyzer below uses a different metric, `hipDeviationCm`, to measure jitter when the wall's speed varies.

### Fast grip travel

`TestClimbPendulum` swings the wall around a distant pivot. A grip traveling at 2,700 cm/s moves 45 cm at 60 fps and 90 cm at 30 fps. Resetting the pendulum on every step longer than 55 cm would repeatedly drop the climber back into the rest pose at the lower frame rate.

Mover sends the displacement of each anchored hand and the duration of that sample. The rig uses that duration for the forced swing even if it receives the sample one frame later. For a step over 55 cm, [the solver](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L435) checks each wrist against two predictions.

- The current surface motion should account for the displacement.
- The previous grip velocity multiplied by the new sample duration should predict a similar displacement.

Both errors must be within 55 cm. A larger discrepancy, missing history or a gap over 0.1 s still resets the simulation. Ordinary ceiling strides keep their original distance check.

### Measuring swing jitter and pops

1. In `TestClimbAngles`, turn around at spawn and climb **04 / SWING**. Use the same height and side of the wall when comparing runs. Distance from the pivot changes the acceleration.
2. Enter `game.climbing.DebugHangSwing 1` in the console. Leave the master `game.climbing.DebugDraw 1` on. Try **1** for sideways travel, **4** for yaw and **5** for roll. Press **0** to reset before the next move. Disable the trace with `game.climbing.DebugHangSwing 0`. It writes several lines per frame.
3. From the project root run `python Docs/climb/analyze_hang_swing.py Saved/Logs/ActionRoguelike.log` using Python 3.7 or newer. Substitute the log for your session if different. The [script](analyze_hang_swing.py) prints a summary and writes a sibling `.swing.csv`.

| Log entry | What to inspect |
| --- | --- |
| `HangRide` | Source component transform, ride velocity at the capsule, smoothed acceleration, frame duration and station key. |
| `HangSim` | Wrist positions, substep count (`steps`) and duration (`stepDt`), raw chest and pelvis positions and velocities, total linear momentum, torso rotation vector, spin and its angular momentum about the chest center. `rodWeight` tracks support transfer. `chestPlane`, `abdomenPlane` and `hipPlane` flag usable surface samples. On integrated frames, `supportV` is the loaded grip velocity. `chestRelV` and `hipRelV` subtract that velocity. `chestSwingSpeed` and `hipSwingSpeed` give the final tangential speeds in cm/s. |
| `HangRig` | Mesh transform, wall clearance offsets, pelvis before the arm reach check, reach correction and resulting pelvis. `shoulderUp` is the dot product of the incoming shoulder line with gravity up. Values near ±1 occur when the wall rolls through a quarter turn. `solve=rod` describes the radial reach check used on walls and at ceiling idle, including when the two arm springs still supply the force. |
| `HangPose` | Committed Mover mode, catch phase, capsule transform, evaluated pelvis transform, chest position, bone velocities and palm targets versus evaluated palms. The mover reads these before the next carry. |

The rig can consume an older input. The script joins the simulation to its rig by input ID and matches the rig to the visible pose by actor, source and evaluation frame. Check `lagFrames` and `poseErrorCm` before attributing a jump to a particular stage. The latter compares `rigHipCS` and `poseHipCS` in mesh axes, including scale, so movement of the mesh between input and display does not count as a pose error. Older captures use the world positions. A missing rig sample leaves blank fields. Teleports and missing frames break the series.

With parallel animation, the next rig evaluation can occasionally finish before Mover reads the bones. If `poseErrorCm` spikes on a single row, compare `poseHipCS` with `rigHipCS` from the adjacent evaluation. An exact match there indicates a difference in sample timing. Check the consecutive `HangSim` positions separately for a jump in the simulation.

The analyzer reports the 95th percentile and peak swing speeds for the chest and pelvis. Compare the same ride and grip with **High Speed Damping Strength** at zero and at the desired setting. The 95th percentile shows how fast the body swings in the more demanding parts of the ride, while the peak can reflect a single contact correction.

World-space lengths are in cm, time in seconds, masses in kg and angles in radians. Rotations labeled `Q` are XYZW quaternions. `momentum` is in kg·cm/s and `spinMomentum` in kg·cm²/s. `impulseKgMS` is the magnitude of the change in total linear momentum converted to kg·m/s.

- **Pops.** Compare `simHipStepCm`, `beforeReachStepCm` and `hipStepCm` on the same frame. Each measures travel since the previous frame in the moving wall's local axes. A large increase between the last two points to the final arm reach correction. Compare `reachCorrection` on both sides of the jump. Older captures can also show the transition from `direct` to `fallback`.
- **Jitter.** `hipDeviationCm` measures how far a sample lies from the time-weighted line between its neighbors in wall space. Smooth acceleration contributes too, so compare the same stretch at similar frame rates. For key **1** the script reports RMS deviation over the middle third of the 6 m/s cruise. For older fixed-step captures, `predictedHip` estimates where the simulated hip would be after the leftover time at its current velocity. With semi-fixed steps, `remainder` is zero and `predictedHip` equals `simHip`.

## 5. Apply the simulated motion to the skeleton

### Keeping the body oriented through a full swing

There are two different rotations to watch in `TestClimbPendulum`.

1. **The wall rolls 90°.** The incoming animation can put one shoulder directly above the other. The [suspended pose](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L65) uses Mover’s horizontal heading and gravity to orient the body. It only needs a horizontal component of the shoulder line when the heading is missing. Skipping the rig here would show the underlying clip for several frames and leave the simulation far behind the hands.
2. **The body swings upside down.** Near a 180° turn, tiny position changes can change the axis of the shortest rotation from world up. [Each substep](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp) transports the previous rod frame to the new chest-to-grip direction. A change in the wall or ceiling reference heading preserves the displayed orientation. The rod retains accumulated twist until [reorientation](#turning-back-to-the-wall).

### Applying the pose

[The rig copies the simulated positions](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L244) into `PoseChest` and `PoseHip`. During a reach, it can adjust these copies to prepare for the next grip. This explains why you may see the torso lift while a free hand is still in flight.

The rig converts the motion back into rig space and [checks both arms against their live wrist targets](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L336). It then [writes the pose to the bones](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L409).

| Bone | What drives it |
| --- | --- |
| Pelvis | The corrected `Shift` moves the body. `SpineTilt` aligns the torso with the line between `PoseHip` and `PoseChest`. |
| Upper spine (`spine_05`) | The rig cancels the inherited spine tilt and applies `ChestTilt`. Ordinary ceiling travel uses `Swing.ChestAngle`. At full rod support, the line between the raised shoulders stays perpendicular to the line from the wrist midpoint to the shoulder midpoint. |
| Neck and head | [During a forced swing](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L455), the line from pelvis to shoulder midpoint defines up for the entire neck. The rig adds the local look offset at 30% on `neck_01`, 65% on `neck_02` and 100% on `head`. |
| Both thighs | The rig cancels the same inherited tilt and applies `LegTilt` from `Swing.LegLean`. |

For example, when the torso swings 90° sideways, both neck bones and the head follow the full 90° tilt. With **Upward Pitch** at 20°, the three bones then aim 6°, 13° and 20° above the character's own forward direction. These angles are absolute targets in the tilted frame. On a wall, the hang pose weight controls entry and recovery. On a ceiling, the head follows the blend into and out of midpoint support.

Finally, [the rig applies the clavicle lift and restores each wrist's orientation](../../Source/ActionRoguelike/Player/Movement/RigUnit_RogueClimbSuspendedIdle.cpp#L471). The final hand IK can then place the palms on their targets.

### Follow a fast sideways swing all the way to the pose

Try **1** on the [moving ceiling](hang.md#forced-hang-on-a-moving-wall) with **Side Speed Scale** at 1.5. The station covers the same 12 m path in two thirds of the time. Peak speed rises from 6 to 9 m/s. Peak acceleration scales with the square of the multiplier, so the initial jolt is 2.25 times as strong.

1. **At the hands**, the grips travel with the roof. The chest and pelvis keep their incoming momentum. The shoulders trail the grips, then the hips trail the shoulders.
2. **Near the roof**, the spheres slow the approach. The shoulder cone limits the difference between arm and spine directions. A large overall swing is still possible.
3. **At the reach check**, a planted pair retracts along its current swing direction if an arm is too long. The old height fallback could place the shoulders directly under the hands while retaining a horizontal spine. That sudden translation made the arms appear to reset.
4. **On screen**, the shoulders should travel through a continuous arc, the palms should stay planted and the thighs can lag only as far as their pelvis cone permits. The same sequence runs in the other direction when the station brakes.

## Worked example — Check the geometry by hand

[The swing test](../../Source/ActionRoguelike/Player/Movement/RogueClimbSuspensionTests.cpp#L25) supplies a simple example in world centimeters. These are test values. The live rig measures the character each evaluation.

Take `Up = (0, 0, 1)`, a chest at `(0, 0, -69)`, and a spine length of 41 cm. With zero chest rotation, follow the right arm.

```text
Hip            = Chest - Up * 41              = (0,  0, -110)
Right shoulder = Chest + (0, 19, 7.5)         = (0, 19, -61.5)
Right wrist    =                                (0, 24,   0)
Shoulder to wrist = Right wrist - Right shoulder = (0, 5, 61.5)
Arm span       = sqrt(5² + 61.5²)             ≈ 61.70 cm
```

[The next part of the test](../../Source/ActionRoguelike/Player/Movement/RogueClimbSuspensionTests.cpp#L42) runs two copies of the same left-hand-supported hang for 18 ticks. Only one copy moves the free right wrist. Both finish with the same chest position, hip position and chest spin. That is a useful way to see the difference between moving a hand target and moving a support.

## 6. Where does the pulling force come from?

Imagine hanging still from both hands. You want to lift your right hand to reach the next grip. **How can the left arm start pulling harder while its wrist and shoulder are still in the same places?**

The model mimics muscle contraction by shortening the **rest length of the supporting arm's spring**. With the wrist and shoulder still the same distance apart, the spring is now stretched farther beyond its rest length. That extra tension starts the pull.

### Two ways to increase tension

[Inside `FArmSupport::ComputeForces()`](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L55), `Delta.Size()` is the actual distance from the simulated shoulder to the live wrist. [`ArmLength()`](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L7) returns `Length`, the spring's desired rest length for this phase of the stride. The difference is the spring's extension.

| Example | Actual distance | Spring rest length | Extension |
| --- | ---: | ---: | ---: |
| Hanging still | 56 cm | 54 cm | 2 cm |
| Passive stretch as the shoulder moves away from the grip | 60 cm | 54 cm | 6 cm |
| Active contraction before the shoulder moves | 56 cm | 50 cm | 6 cm |

These illustrative values hold stiffness constant and ignore damping. Both changes produce the same spring tension. A fixed rest length would allow passive stretch, but the climber would need another way to initiate a pull from a stationary hang.

Even at idle, the spring already carries tension. [The solver subtracts a small preload](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L73) from the reference shoulder-to-wrist distance so each arm can support roughly half the body's weight. `Arm.RestWrist` helps measure that reference distance. `Arm.Span` sets the hard reach limit.

### From a left-arm pull to a right-hand reach

1. **Prepare.** With `ArmContraction = 1`, [the sequencer shortens the left spring's target by up to 4 cm](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L12) while relaxing the right arm. The left arm takes more of the load.
2. **Pull at the shoulder.** [The solver applies tension toward the planted wrist](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L80). The arm can pull but cannot push. Because the shoulder sits off-center, the pull can both move and rotate the chest.
3. **Reach.** Once the right hand releases, [only the left arm supplies support](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.h#L214). The right hand follows its animated arc while the hip swings beneath the moving chest.

When tuning the motion, **Arm Contraction** controls how much the spring shortens. **Arm Stiffness** controls how strongly it pulls for each centimeter of extension.

### How the spring rest length changes during a stride

Follow a stride led by the **right hand**. The curves show how much [`ArmLength()`](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L7) adds to or subtracts from each supporting arm's baseline, `Rest`. The baseline already includes preload and can change as the pose changes. If `Rest` is 54 cm and the blue curve reads −4 cm, the left spring wants to be 50 cm long. The shoulder may still be 56 cm from the wrist.

![Spring rest length targets for a right-hand lead. On a forward step the left spring stays shortened until the right hand lands. On a sideways or diagonal step it lengthens through the pull before releasing.](images/swing-body-physics-arm-lengths.png)

**Read the gap at 0.40 s.** The right hand has just landed. In the forward stride, the blue curve ends immediately because the left hand releases. In the sideways stride, the blue curve continues through Pull because the left hand stays planted. A gap means [the solver skips that arm's spring](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L49). A value of zero means the spring is at its usual preloaded target.

| Phase | Left arm, initially supporting | Right arm, leading |
| --- | --- | --- |
| Prepare | Shortens by 4 cm to take more weight. | Lengthens by 5.5 cm to unload before release. |
| Reach | Shortens to −5.6 cm halfway through. Holds there for forward travel or eases back to −2 cm for sideways travel. | Swings freely toward the new grip. |
| Pull | Releases on a forward step. On a sideways step, lengthens from −2 cm to +6 cm before release. | Starts at the catch length and moves toward −4.4 cm. |
| Follow | Swings to the matching grip. | Eases from −4.4 cm to −3.8 cm while carrying the body. |
| Settle | Lands and returns from its catch length to baseline. | Returns to baseline. Both targets then stay there for the rest of the phase. |

**Why are the catch markers open?** [`Advance()` measures the arm at contact](../../Source/ActionRoguelike/Player/Movement/RogueHangSwing.cpp#L496), so the starting target depends on the landing pose. The diagram assumes a 60 cm catch and a 58 cm baseline. That gives +2 cm at an ordinary catch. For the [forward handoff](../../Source/ActionRoguelike/Player/Movement/RogueHangArmSupport.cpp#L76), the solver subtracts twice the preload so the new arm takes the load immediately. With 2 cm of preload, the target starts at 56 cm, or −2 cm on the chart.

The chart uses the [default phase durations](../../Source/ActionRoguelike/Player/Movement/ClimbSettings/RogueClimbLocomotionSettings.h#L216), [eased phase progress](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangTraverse.cpp#L372) and `ArmContraction = 1`. Halving `ArmContraction` turns the −5.6 cm reach target into −2.8 cm. The +5.5 cm and +6 cm unloading offsets keep their full values.
