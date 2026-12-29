# Braced climb locomotion

A braced climb has eight looping, in-place sequences. Each loop contains a big strike and a small strike. **A reach can change direction or stop. A pull finishes before either happens.** The next reach begins the instant the previous pull ends. Ceiling steps, corner turns and mantle montages have their own playback rules.

Part of the [Climbing docs](README.md). See also [limb IK](limb-ik.md) and [returning to idle](idle-retreat.md).

## Why we switched from the blendspace to direct clips

Consider pressing W, then D. The old blendspace put idle in the centre. Moving the sample around the perimeter kept the climber out of idle, but a turn from Up to Right also played Up-Right. At the old default of 120°/s, that path took 0.75 s. Meanwhile the hand predictor could already be choosing Right's holds. The pose, grip targets and travel could disagree for much of the turn.

The bigger problem is **which hand is carrying the body**. Equal fractions of two loops can describe different actions. Up starts with its big reach. Down starts with its small reach. Even among the big-first clips the hands plant at different times. Shortening interpolation alone still blends through unwanted neighbours and can mix a loaded pull with a free reach.

The braced state now switches directly to frame zero of the requested clip. The [blend mode](#comparing-the-blend-modes) determines how much of the previous motion carries over. The old [blendspace layout](images/climb-locomotion.svg) and `BS_Climb` asset remain for reference. Braced playback no longer samples them.

## Input and release

`ResolveClimbMoveInput` runs during input production. Wall-relative X is up and Y is right. The nearest 45° sector selects the clip. An analog stick retains its heading within the sector and its magnitude scales play rate.

| Situation | Result |
|---|---|
| Start from idle | Accept immediately and play from frame zero, including a quick re-press of the same key. |
| Turn during either reach | Once the input settles, blend directly to frame zero of the requested clip. |
| Turn during either pull | Continue the current pull. The settle timer runs during the wait. Take the latest held request at the next reach if ready. |
| Change again during a blend | Inertialization can redirect during a reach as soon as input settles. Crossfade also waits for the current blend to finish. Returning to the active direction cancels the request. |
| Release during either reach | Cancel queued input and stop travel immediately. The animation can still blend to idle and the limbs can settle. |
| Release during either pull | Keep the last accepted input until the next reach, including across frame zero. Stop exactly at the boundary. |
| Press again before the released pull finishes | Finish the pull. If the key is still down, blend into a new playhead at zero, even for the same sequence. |
| Keep holding the direction | Advance through both strikes and loop continuously. |

Settling filters a brief cardinal input as two diagonal keys come up on different frames. A release discards an unaccepted turn. `IsClimbStrikeCommitting()` reports the extra travel after release. A blocked stride interrupts it. Disabling `bCommitClimbStrikes` only disables carrying **released** input through a pull.

For example, Up's first pull spans 0.633–1.100 s. A Right request at 0.750 s has time to settle during that pull. At 1.100 s it can start blending. Releasing there instead stops at the same boundary. A release at 0.350 s stops at 0.350 s.

## Authoring the four phases

On each in-place sequence under `Animation/Climb/Walk`, use four single-frame named notifies on **Climb Phases**. Each marks the **start** of the named interval, inclusive. The next marker ends it. Times come from the notify positions, so the logic works with explicit evaluation, paused playheads and frames that cross a boundary. No notify event handler is needed.

| Clip | BigReach | BigPull | SmallReach | SmallPull |
|---|---:|---:|---:|---:|
| U | 0 | 19 | 33 | 43 |
| UR | 0 | 18 | 29 | 47 |
| R (Var1) | 0 | 15 | 31 | 43 |
| DR | 22 | 42 | 0 | 16 |
| D | 25 | 40 | 0 | 12 |
| DL | 27 | 45 | 0 | 18 |
| L (Var1) | 0 | 15 | 30 | 45 |
| UL | 0 | 18 | 29 | 45 |

These are zero-based source frame indices for the initial pass. The descents have slightly different sample rates. Scrub each clip alongside the hand stance curves, baked plants and `ClimbDistance`. Place each pull where the new grip takes load and each reach where the next strike can redirect. Retiming a boundary changes both release and turning. The old `StrikeCommit` and `StrikeEnd` windows have been removed.

Keep exactly one of each name in cyclic order. The loop begins at the first reach of the authored motion. Missing, duplicate or out-of-order markers disable the pull hold for that clip. This avoids trapping input on a broken loop.

## From input to animation

1. **Pick the entry time.** Only uninterrupted travel in the current clip keeps its playhead. Every new press and accepted direction change starts at zero. This gives the incoming hand its full first reach. Carrying the previous reach's progress could send a new direction straight into a pull while the pose was still blending. Repeated taps can therefore produce little travel on an opening reach, especially Up.
2. **Check the destination.** `RefreshClimbStrideCheck` probes the chosen sequence at that time. A failed probe holds the body still. A restart checks the first plant from zero and discards the previous lift-off sample. The first simulation tick then advances from zero by one tick of clip time.
3. **Advance the clocks.** `RefreshBracedClimb` advances the incoming clip in seconds. Only a moving crossfade also advances the outgoing clip. The incoming playhead owns phase decisions from the switch onward. A pending turn or committed release clamps the end of a pull to the next reach.
4. **Blend the pose.** `GetClimbPlayback()` supplies the sequences, times and blend controls to **Manny_AnimBlueprint → Brace Climb State Machine → Climb**. Both paths evaluate the pose before Control Rig. The separate idle state handles starts and stops.
5. **Resolve contacts.** The incoming clip selects the next plant and controls lock and release. A supporting limb holds its existing point while loaded. A released target can fade there. Per-leg hang then attenuates each foot once. The reach leash can still intervene on an overextended limb.

**Quick re-press during the fade to idle.** The new clip starts at zero immediately. Only the new clip advances and drives capsule speed. Both modes blend from the current pin weights. The mover scales the selected blend durations by the remaining `ClimbMoveWeight`, sampled once at restart. At full idle the AnimBP handles the start on its own.

The baked `ClimbMoveWeight` curve is one on the moving clips and absent on idle. Without it the extra restart blend is skipped. `ClimbPhase` is useful for inspecting pose timing. The mover owns the playheads.

## Comparing the blend modes

In **DA_Climb_Default → Locomotion → Braced Climbing → Direction Blend Mode**, select a mode and try W → D at the same point in Up's first reach. The setting applies on the next accepted switch or restart. Both choices keep the same strike markers and input settle time. No rebake is needed.

| | Crossfade | Inertialization |
|---|---|---|
| Body pose | Two Sequence Evaluators feed a Two Way Blend over 0.40 s. | Unreal decays the previous pose offset and velocity into the new pose over 0.30 s. |
| Wall travel | Blend both clips' travel vectors with the pose. | Use only the new clip's travel from its first tick. A flat reach can briefly pause travel. |
| IK weights and targets | Mix live stance curves and move the targets with the pose alpha. | Ease from the current weights and targets toward the new contacts over 0.15 s. |
| Rapid W → D → A | The second change waits for the first fade to finish. | The next settled reach can interrupt the blend. |

The times above are the saved profile values. Inertialization uses **Blend Poses by Bool** followed by **Inertialization** inside the Climb state. A third Sequence Evaluator reads the same incoming clip and time as the two-way blend at full alpha. Flipping `bAlternatePose` switches between these equivalent inputs to request a fresh blend, even when restarting the same sequence. Continuous loops leave the bit alone. Crossfade stays on the two-way branch. The inertial node excludes travel, phase, move weight and stance curves so pose smoothing cannot change those signals.

## The distance curve

`URogueClimbDistanceBaker` accumulates the root path from each root-motion sibling onto its in-place sequence as `ClimbDistance` in cm. `AxisWeights` can exclude an axis before measuring. `DistanceScale` trims the result. Flat sections mean little body travel during a reach. Steep sections move the capsule with a pull.

```text
clip seconds = simulation dt × ClimbPlayRate × stick magnitude
advance      = D(new time) − D(previous time) + laps × (D(end) − D(0))
crossfade    = (1 − alpha) × advance_A × heading_A + alpha × advance_B × heading_B
inertial     = advance_B × heading_B
travel       = selected displacement above
velocity     = travel / simulation dt
```

Each sequence contributes its own distance difference. Subtracting successive values of a *blended* cumulative curve would count a change of blend weight as travel. A blend between readings of 80 cm and 10 cm could move the capsule even with both clips paused. Blending the two displacement vectors also accounts for a change in heading, including a reversal.

Use play rate to change pace. Driving the clock from capsule speed would freeze a flat reach. Keep `ClimbMaxSpeed` above expected peak pull speed or the capsule can fall behind the hands. A clip missing its distance curve uses the free-move solver. Root motion and motion warping remain useful for discrete traversals such as [mantles](mantle.md).

## Move direction along the surface

The climb frame averages the wall between the feet and hands. Travelling along that plane can pull the body away from a convex surface or drive it into a concave one. `GetClimbMoveBasis` samples the surface a little ahead along the blended travel vector.

```text
ahead     = ClimbMoveReferenceUV + ClimbMoveLookahead × normalize(travel.right, travel.up)
normal    = lerp(frame normal, surface shape normal ahead, coverage ahead)
up, right = frame axes rotated onto the new normal by the shortest rotation
world velocity = up × velocity.x + right × velocity.y
```

![Travel along a cylinder and a stride checked against a wall edge](images/climb-stride-check.svg)

- The map coordinates run right then up. The reference is the body's own position or the covered middle of the strip when there is no surface directly under the body.
- The shape normal smooths out changes at facet edges. Beyond the surface, coverage tends to zero and the frame takes over.
- `ClimbMoveLookahead` defaults to 5 cm. Zero gives the local tangent. A little lookahead helps at a crease. Too much aims into a convex wall by about `lookahead / radius` radians, making the capsule grind against it.

## Stride check

The phase markers decide **when** a direction may change. The hand contacts and surface map decide **whether the next stride fits**. `RefreshClimbStrideCheck` checks a new direction, a new clip, a restart from idle and each hand lift-off. It compares the previous and current stance samples against `PredictiveLockStanceValue`, including across the loop seam. Holding the verdict between those events prevents flicker. Without hand stance curves it probes again after `ClimbStrideFallbackDistance` (40 cm).

`ValidateClimbStride` checks the destination in three steps.

1. **Predict the hold.** Find the lifting hand's next baked plant, wrapping the loop as needed. Transform the landing through the live mesh, then add the travel between the entry time and that plant. Limit the prediction to `ClimbSurfaceMapMoveLead` (70 cm). On a restart or turn either hand can supply a hold, and the farther plant determines the body check.
2. **Find support.** Look within half the snap radius for a surface the hand can touch. An upward reach into empty space above the wall can use the highest holdable point down to the hand row, keeping the top edge reachable for [mantle](mantle.md).
3. **Fit the body.** Shift the sampled strip along the surface to the destination, check overhang and fit the climb capsule at the standoff with `ClimbFitSkin` clearance. A walkable destination can lead to [get up](get-up.md). `ClimbStrideMaxTurnDegrees` defaults to zero, leaving the map to distinguish curves from corners. A 90 cm stride around a 75 cm radius turns about 69°, even on a smooth cylinder.

A blocked stride stops the playhead and capsule. The intent remains available for mantle and corner probes. For a blocked sideways move past `CornerTurnIntentThreshold`, the [corner probe](corner-turns.md#blocked--turn) can extend to `CornerBlockedMaxReach` (120 cm). With `game.climbing.DebugClimbMove` enabled, green indicates a valid destination, red indicates a failed fit or missing hold, and orange indicates a fit with a failed lean, turn or hold check. Look for `[ClimbStride]` in the log.

## Tuning and verification

Open **DA_Climb_Default → Locomotion → Braced Climbing**.

| Setting | C++ default | What to adjust |
|---|---:|---|
| Direction Clips | 8 sequences | Assign each in-place loop with its notifies, baked contacts and travel curve. |
| Climb Idle Clip | Stationary sequence | Supplies grip targets for idle retreat. |
| Climb Direction Settle Seconds | 0.08 s | Shorter accepts turns sooner. Zero disables filtering. |
| Direction Blend Mode | Crossfade | The player profile selects Inertialization for comparison. |
| Direction Blend Time | 0.16 s | Crossfade duration. The player profile retains 0.40 s. Zero cuts. |
| Inertialization Time | 0.18 s | How long the previous pose influences the incoming pose. The player profile uses 0.30 s. |
| Inertial IK Blend Time | 0.15 s | How long the previous grip weights and targets influence the new contacts. |
| Climb Play Rate | 1.0 | Change the pace of both reach and pull. |
| Commit Climb Strikes | On | Carry released input to the end of either pull. |

The main implementation is in `RogueCharacterMoverComponent_ClimbLocomotion.cpp`. Input filtering, stride checks and predictive pins live in `RogueCharacterMoverComponent.cpp`. `RogueClimbMode.cpp` applies the resulting velocity and surface contact correction.

Run `Automation RunTests ActionRoguelike.Climb.BracedDirections` to check both release rules, quick re-presses, held loops and every ordered direction pair from both reaches. For a visual check, try W → D early in a reach and again mid-pull, then W → S and a diagonal release. In slow motion watch which hand stays planted, whether the hips move with the pull and whether a released reach causes any extra capsule travel.
