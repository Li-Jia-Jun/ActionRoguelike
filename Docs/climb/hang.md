# Climbing — Hang

The lower body hangs when the feet find nothing to stand on. Each foot decides for itself (its own probe), and the whole lower body counts as hanging only when **both** do. A hanging foot lets go of its IK and its surface warp. When both hang and the player stops, the **procedural dead hang** lowers the body from the pinned hands, moving it as one piece by `T` to the lowest spot inside both arms' limits that keeps the shoulders off the wall:

```
T* = the lowest T with  |Sᵢ + T − Hᵢ| ≤ Lᵢ  (both hands)   and   (Sᵢ + T − P)·N ≥ clearance
```

Here `Sᵢ` is a shoulder, `Hᵢ` its hand pin, `Lᵢ` the hand's leash limit at the dead-hang angle, and `P`, `N` the wall the hands are on. Part of the [Climbing docs](README.md).

## Suspended idle and travel in TestClimbAngles

With `bClimbCeilings` and surface alignment enabled, sustained climbing follows a smooth overhang across the underside. Within 30° of a downward normal the climber carries its own up along the surface. The band ends past 35° to avoid toggling near the boundary. Entering by a grab and turning a sharp corner still use the regular wall limits.

- On **02 / Loop**, climb up the inside with **W**. With `bClimbSuspendedIdle` and `bDeadHang` enabled the feet release on ceiling entry. The climber still faces the entry wall. Release **W**, let the feet drop, then tap **S** to turn around and hold **W** to continue across the loop.
- While hanging, **W** moves forward and **A/D** move left/right relative to the shoulders. Tap for one step or hold to repeat. **S** alone requests one [turn in place](#turning-in-place-on-the-ceiling). Diagonals remain travel inputs.
- On either exit, let the transfer finish. Release **W** and press **S** to descend the wall. A held direction is consumed until you release it or change direction.
- On **03 / Sharp 90**, jump onto the **left wall** from inside the station and hold **W**. The climber reaches overhead and ends hanging, facing that wall. Release and press **W** again to return to the wall, or tap **S** and then hold **W** to travel away. You can also climb the curved right wall and approach the sharp junction from the ceiling. A direct grab from below the roof remains unsupported.

### Moving between a wall and a ceiling

[`HangTraverse`](../../Source/ActionRoguelike/Player/Movement/RogueHangTraverseMode.cpp) shares the sustained climb tag, collision and surface attachment with `Climbing`. It drives travel from the planned hand pull. The [transition](../../Source/ActionRoguelike/Player/Movement/RogueHangTraverseTransition.cpp) reads the result of pre-simulation. Jump, loss of support and a [forced catch](swing-body-physics.md) take priority.

The [transfer planner](../../Source/ActionRoguelike/Player/Movement/RogueCharacterMoverComponent_HangTransfer.cpp) gives a continuous surface priority. When a probe finds a potential inside corner, it marches a narrow strip toward the junction using the climbing map's cell spacing, turn limit, step and gap rules. This lets the probe look beyond the idle grid. If the march follows the bend or continues past the predicted crease, regular traversal continues. If it stops, the planner still needs a valid starting surface, two faces meeting at the crease, reachable grips and room for the capsule. A missing trace alone cannot trigger a transfer.

**Smooth entry.** When the climb frame enters the ceiling band and both hands have grips, keep the surface frame and the two hand targets. Ease the feet off the surface and lower the body into suspension. A leg already in mid-stride eases from its current pose with foot IK released. Hanging idle then aligns staggered hands one at a time. Input stays locked during the transfer.

**Smooth exit.** Once the current exchange finishes outside the ceiling band, use the midpoint of the two grips and project gravity up onto the wall. Place the braced idle using its baked hand offsets, check the capsule and a fresh hand row, then blend in the leg pose and foot IK. A missing foothold leaves that leg hanging. Locomotion resumes only after the brace is ready.

**When a rotating ceiling becomes a wall behind the climber**, keep both grips and [turn to face the wall](swing-body-physics.md#turning-back-to-the-wall) before planting the feet. To try it in `TestClimbAngles`, climb the narrow side of **01 / Spin Wall** that rotates underneath. Start the wall with **G** and let it carry the climber through the ceiling band. Repeat with an **S** turn while hanging near horizontal. The climber should already face the approaching wall and use the ordinary smooth exit.

**Sharp entry and exit.** On a wall the probe starts at the braced idle hand height, so a trailing hand during a stride cannot delay detection. Reach is checked from the shoulders at the planned brace. On a ceiling the probe starts at the actual grip midpoint. The wall capsule stays active throughout the mixed pose. The horizontal capsule switches in or out while fully suspended, when the hands and gravity determine the visible body pose.

1. Going up, look toward the ceiling and keep the feet braced. The body rises under the supporting hand by the midpoint of the first reach to keep that elbow bent. Each palm arcs out to its own side using **Hang Climb → Reach Lift** for clearance. If staggered grips briefly prevent the rig from finding a suspended pose, the neck and head keep tracking the gaze from the braced torso.
2. Pause with both palms overhead and both feet on the wall. The rig poses the body kinematically during this exchange.
3. Release the feet, lower the pelvis and resume the hanging swing.
4. Coming back, keep the actual ceiling grips. Bring one foot and then the other onto the wall before moving the hands down one at a time.

Tune **Locomotion → Ceiling → Surface Transfer** on the climb profile.

| Setting | Default | Effect |
|---|---|---|
| Smooth Entry Time | 0.8 s | Ease into suspension on a bend |
| Smooth Exit Time | 0.8 s | Return to the upright wall pose on a bend |
| Junction Reach | 60 cm | Probe distance from the hand row toward a sharp junction |
| Ceiling Grip Offset, Wall Grip Offset | 20 cm each | Distance from the crease along each face |
| Look Up Time | 0.4 s | Time to raise the gaze during sharp entry. The hands can start reaching while the head turns. The gaze peaks by the start of foot release |
| Look Up Pitch | 38° | Target angle above horizontal during sharp entry. As the body lowers, the gaze returns to **Hang Climb → Head Look → Upward Pitch** |
| Hand Time | 0.29 s | Each hand crossing a sharp junction |
| Four Contact Hold | 0.13 s | Pause with both feet and both hands planted |
| Sharp Body Time | 0.45 s | Release or recover the lower body at a sharp junction |

Use `game.climbing.DebugHangTransfer 1` during a transfer to see the wall contacts in green, overhead grips in cyan and moving targets in white.

The `Climb Suspended Idle` node in `SKM_Manny_Climb_CtrlRig` runs after weight shift and before surface warp and limb IK. The hand pins supply mesh-space target positions, gravity up and the shared hang alpha. The rig aligns the pelvis-to-shoulders axis with gravity, lifts the clavicles, accounts for the rotated wrist-to-palm offsets, and finds the lowest position within both arm spans. The wall dead hang's translation stays off during this solve. The final limb IK still owns both palm contacts.

### Turning in place on the ceiling

Press **S** once to turn 180° to the left. Holding S ends in a two-hand hang. Release and press again to turn back. A turn requested during a stride waits for both hands to land and align. Tapping **W** during the turn queues one forward step in the new direction. Holding W continues travel.

The [shared turn action](swing-body-physics.md#turning-back-to-the-wall) takes about 1.1 seconds on a ceiling. The climber loads the left hand, reaches the right hand beside it while turning 90°, then transfers weight. The left hand sweeps around the other side of the head to the former right grip as the torso finishes turning. The right hand then moves onto the original left grip. The pelvis and legs follow the shoulders through a torsional spring.

Mover checks for a temporary hold 11 cm ahead of the left palm, then toward the other palm if the roof ends there. If neither spot works, both hands stay planted. The capsule and surface map keep their orientation while the rig turns around gravity. After the final grip lands, both input axes and the leading-hand choice follow the new facing. On exit the wall frame inherits the new hand order.

Jumping off the ceiling carries the shoulders’ current facing into Falling, even partway through a turn. Mover applies that heading once to the upright capsule and its saved orientation. Normal air and ground steering take over from there.

### Hand-over-hand movement

The surface frame keeps its heading throughout suspended travel. The shoulders start aligned with the surface frame’s right axis projected onto the horizontal plane. Each hand keeps its own moving-surface anchor and smoothing history through entry and exit. The capsule and free camera keep their original frames.

The head looks along the planned step from preparation through landing, then eases back to facing forward at rest. The rig shares the rotation across `neck_01`, `neck_02` and `head`, using the reference pose to remove the idle clip's wandering gaze. Tune it in [Hang Climb → Head Look](#trying-it-in-testclimbangles).

On entry, a wall stride can leave one hand farther forward than the other. At rest, a gap over 1.5 cm triggers a short correction. The trailing hand reaches first, then the other hand follows. They meet on the row halfway between the original grips, keeping their lateral spacing. The capsule stays put. Each hand can correct up to one reach per exchange. The climber keeps the existing holds if either new grip fails its surface or reach check.

`RogueCharacterMoverComponent_HangTraverse.cpp` plans both destinations from the same row on the surface map. A stride absorbs up to half a reach of stagger. Larger gaps trigger the in-place correction first, and a tap during that adjustment carries through to the first step. The outside hand leads on lateral and diagonal pushes. W starts with the right hand. Each landing is traced against the actual roof, and the capsule must fit through the pull.

| Phase | Target time | Motion |
| --- | --- | --- |
| Prepare | 0.10 s | Shorten and stiffen the supporting arm, unload the reaching arm |
| Reach | 0.30 s | Lead hand moves 30 cm forward or 33 cm sideways along a cubic Bézier arc with 7 cm clearance |
| Pull | 0.20 s | Mover sweeps the capsule one step, adjusting for the bend on a curved roof. Forward steps load the new hand alone. Sideways and diagonal steps keep both grips. |
| Follow | 0.18 s | Trailing hand catches up with 4 cm clearance. The torso eases up as needed to reach the landing grip. |
| Settle | 0.20 s | Relax onto both hands and damp the remaining swing before the next stride |

For **forward travel**, the rear arm stays loaded during the reach. The chest stays closer to that grip and the leading elbow keeps a little bend at contact. As soon as the front hand lands, the rear hand releases. Its continuous Bézier arc spans **Pull Time + Follow Time**. The new hand takes the weight and pulls the torso forward, with the hips trailing behind.

For **sideways and diagonal travel**, the shoulders approach the lowest position both arms can reach as the support elbow opens. The rear hand releases after the capsule finishes pulling and swings for **Follow Time**.

In both cases the pendulum adopts the catch pose once and keeps its velocity. A traveling hand keeps full IK weight but only locks on landing. After the capsule moves, the held targets are converted into the final mesh frame again to prevent sliding.

Ceiling traversal keeps the authored wrist orientation with a fixed tilt toward the roof. The dangling legs remain outside the original surface-aligned capsule. See [Forced Hang](swing-body-physics.md) for large swings on moving surfaces.

### Body swing during hanging climbs

Open the [hanging climb demo](hanging-climb.html) in a browser to step left or right, release a hand or nudge the pendulum. This offline prototype uses the original combined Stabilization control. The current Blueprint settings are listed [below](#trying-it-in-testclimbangles).

**The first sway should be small. The pull and follow should produce the larger swing.** Before releasing a hand, the climber lifts the body a little with the supporting arm and braces against rotation. After the new grip lands, the climber pulls across and lets momentum carry the hips through the exchange. Use the existing stride timing above. Mirror this rightward example for a leftward step.

| Phase | Grip and muscle action | Expected motion |
| --- | --- | --- |
| Prepare | Keep both palms fixed. Shorten the left arm’s target length, increase its stiffness and stabilize the torso. Unload the right hand. | The left elbow bends and the body rises slightly toward the left grip. |
| Reach | Release the right constraint. Keep the left arm engaged. The right palm follows its Bézier arc at full IK weight with zero support. | Brace against leftward roll. Bring the shoulders between the grips before contact so a wide reach needs only a small lift. |
| Pull | Attach the right hand on contact. Ramp up its load, shorten its target length and ease angular stabilization. Both grips stay planted through the capsule pull. | The chest accelerates right. The pelvis trails behind. |
| Follow | Release the left constraint. The right arm carries the load while the left hand catches up. | The hips continue right with a more visible swing. The legs follow slightly later. |
| Settle | Restore two-hand support, ease the arms toward resting length and damp residual motion. | The body lowers into idle or carries its remaining momentum into the next step. |

#### Two linked pendulums

The ceiling prototype suspends a rigid chest from **two independent grip-to-shoulder constraints** and a pelvis mass from the chest. The legs trail the pelvis. Each attached hand acts on its own shoulder. Releasing one leaves the other as the sole anchor. Positions and velocities carry through grip changes and consecutive strides. Fast catches, loss of footholds and violent giant motion are future uses of the solver.

Tune arm contraction (desired length), stiffness (resistance to extension) and angular stabilization separately. A stiff arm can still swing freely. Enforce anatomical maximum reach while allowing elbow flexion. Let support changes and gravity generate the sway. Avoid adding a scripted sideways impulse each stride.

#### Implementation

[Body swing physics](swing-body-physics.md) walks through the code and diagrams the resting pose, the simulation loop and [how each arm takes the load during a stride](swing-body-physics.md#how-the-spring-rest-length-changes-during-a-stride).

1. **Mover** owns grip planning, the sequencer, moving anchors and swept capsule travel. `PublishHangPose()` publishes both palm targets, their resting offsets and the shared `HangDrive` on the left grip. The phase and lead side identify the supporting hands independently of IK weight. The pendulum also runs during initial grip alignment.
2. **Control Rig** builds an `FRogueHangPhysicsModelFrame` from the incoming pose and Mover's `FRogueHangPhysicsModelDrive` on each evaluation. Each suspended pose node keeps its own `FRogueHangPhysicsState` between evaluations. `RogueHangSwing.cpp` advances it in world space using equal substeps of at most 1/240 s that cover the full frame. A gap over 0.1 s or an unexplained wrist jump over 55 cm reseeds from the suspended pose. A [fast forced swing](swing-body-physics.md#fast-grip-travel) can exceed that distance while maintaining continuous support. The hands carry the masses once. `CarryClimbWithSkin()` never moves the simulation history.
3. **Pose and IK** apply the difference from the moving rest pose. During a reach, `GetReachPose()` uses the same two-arm geometry as idle with the simulated shoulder rotation. The planned grip guides the chest while the free wrist adds no force. The pelvis tilts toward the chest, `spine_05` follows the shoulder bar and both thighs follow hip acceleration. A final reach check keeps both wrists in range before hand IK. Swing is cosmetic and leaves the capsule, camera and grip planning unchanged.

#### Trying it in TestClimbAngles

Use the flat part of **03 / Sharp 90** for a clean view. Let both hands settle before nudging, then hold D for several steps and reverse with A.

Open [the player profile](README.md#tuning-a-character) `DA_Climb_Default`. Use **Locomotion → Ceiling → Hang Climb** for reach, timing, palm lift and head look. Suspended travel requires **Procedural Animation → Dead Hang**. Swing is always active during suspended travel.

Under **Procedural Animation**, tune **Ceiling Body Swing** for ordinary hanging, travel and turns. Tune **Forced Hang Body Swing** for a jolt on a wall or ceiling. The two [swing profiles](swing-body-physics.md#swing-profiles) can be edited independently. Use Body Swing Damping for general sideways motion, Arm Damping Scale for bouncing along the rod and Spine Stiffness for hip lag.

To calm only the fastest swings, adjust [High Speed Damping Strength](swing-body-physics.md#damping-fast-swings). Set it to **0** to compare against the original response. Lower **Swing Speed Damping Threshold** to start resisting smaller swings. The threshold applies to motion around the hands. The speed displayed by the giant's ClimberRide readout measures surface travel and can be high even when the body hangs still relative to the hands.

A planned stride keeps its settings through landing. The next stride reads the profile again. The table lists the native defaults. The player's saved profile has its own tuning.

| Profile setting | Native default | Effect |
| --- | --- | --- |
| Side Reach Distance | 33 cm | Step length for A/D. |
| Forward Reach Distance | 30 cm | Step length for W, including after a turn. Shorten it to reduce forward arm travel. |
| Chest Mass, Hip Mass | 31 kg, 42 kg | Effective masses of the upper body and lower body. Both contribute to the load on the grips. |
| Body Swing Damping | 0.30 | 0 to 1. Higher values slow horizontal swing relative to the grips. |
| Swing Speed Damping Threshold | 300 cm/s | Extra resistance begins at this tangential speed and reaches full strength at twice this speed. |
| High Speed Damping Strength | 60 per second | Maximum extra damping rate along the swing arc. Zero disables the extra resistance. |
| Arm Contraction | 1.0× | 0 to 2×. Lower values reduce how far the loaded arm actively pulls the torso up. |
| Arm Stiffness | 1.0× | 0.25 to 2×. Higher values make the loaded arm respond faster to changes in its target length. |
| Arm Damping Scale | 1.0× | 0 to 2×. Resists changes in arm or rod length. |
| Torso Angular Stiffness | 0.30 | 0 to 1. Higher values keep the shoulders more level during one-handed support. |
| Spine Stiffness | 0.30 | 0 to 1. Higher values keep the hips closer under the chest as it moves. |
| Prepare, Reach, Pull and Follow Time | 0.10, 0.30, 0.20 and 0.18 s | Durations of the phases above. |
| Settle Time | 0.20 s | Time on both hands between strides. Compare 0.08 with 0.34. |
| Reach Lift and Follow Lift | 7 and 4 cm | Peak palm clearance during each hand's arc. |
| Match Time | 0.16 s | Time per hand to align staggered grips. |
| Head Look → Upward Pitch | 20° | Angle above horizontal during idle and travel, from 0° to 40°. During a forced wall or ceiling swing, the same pitch is relative to the tilted torso. |
| Head Look → Max Yaw | 70° | Maximum look to either side, from 0° to 90°. Also limits turn lead. |
| Head Look → Turn Lead | 25° | How far the head leads the shoulders during ceiling turns and forced reorientation. Set to 0° to turn together. |
| Head Look → Smoothing Time | 0.14 s | Higher values slow side glances and the return to center. Zero snaps to the target. |

Diagonals blend the two distances while keeping the input direction. At 45° the step is their average. Both hands and the capsule use the same planned distance, subject to grip and clearance checks.

For less sway, increase **Body Swing Damping** first. For less torso rise during a reach, lower **Arm Contraction**. **Reach Lift** and **Follow Lift** control the free palm's path. Even at zero contraction the rig still raises the shoulders and pelvis as needed to put both wrists within arm's reach. Shorten the reach distance for the affected direction if the torso still rises too far at contact.

While suspended, use `game.climbing.HangNudge 1` to nudge right or `game.climbing.HangNudge -1` to nudge left. Each new nonzero integer triggers once.

**First checks** — With fixed grips, apply one sideways impulse and watch the pelvis lag and settle. Tap W and D separately and compare the trailing shoulder as the second hand lands. Check for planted palm drift, pops on hand exchange and doubled travel. On a moving surface, constant linear speed should settle to a quiet hang, while sudden acceleration or braking should produce a larger swing with the same solver.

See [the original Shadow of the Colossus developer interview](https://game.watch.impress.co.jp/docs/20051207/3dwa.htm) and [UpRoom’s two-mass climbing prototype](https://www.uproomgames.com/dev-log/procedural-climbing) for related approaches.

#### Wall clearance during giant swings

Open the [wall contact demo](wall-contact.html) in a browser to compare free swing, spring correction and the spring with a penetration limit.

During a forced swing, the [contact map](swing-body-physics.md#34-the-surface-map-as-a-new-input) extends 150 cm in each direction from the grip midpoint by default. Adjust **Forced Hang → Contact Map Half Extent** on the climb profile. Ordinary ceiling travel keeps the [climb map](surface-warp.md). Each map supplies separate tangent planes at the chest, abdomen and pelvis for both wall and ceiling hangs. The [sphere tests](swing-body-physics.md#testing-the-body-spheres-against-the-surface-map) act on the simulation itself. They slow inward movement over the last 3 cm and allow up to 1 cm of overlap before projecting outward. Only motion into the surface is removed. The hips and shoulders can keep swinging along it.

A forced wall hang also eases the displayed chest and pelvis outward with a small spring. The rig checks the knees against the pelvis plane and rechecks arm reach after rotating the palms. These final adjustments do not feed back into the simulation. At an edge, a sphere without a reliable sample loses its physical constraint. Some clipping is possible on sharp bends and between samples.

Open **BP_PlayerCharacter → Viewport** and select **Hang Constraints** in the component tree. **Body Proxies** sets the three radii. The shoulder and pelvis cones control [relative bending](swing-body-physics.md#angular-limits-at-the-shoulders-and-pelvis). Change **Preview Swing Direction** and the two bend sliders to inspect the limits. The climb profile still controls damping, stiffness, release thresholds and recovery timing.

## Forced hang on a moving wall

Wall and lower-body catches enter `ForcedHang` from `Climbing`. Ceiling catches enter from `HangTraverse`. A corner turn can also enter this mode and resume at its middle rest. See the [mode lifecycle](swing-body-physics.md#mode-lifecycle) for the five phases and recovery rules.

In `TestClimbAngles`, turn around at Player Start to face **04 / SWING** on its own row. Climb near the middle of the broad face. Try **1** at rest, then repeat while climbing up, down and sideways. Trigger it partway through a reach. Travel along the wall should stop on the jolt even if you hold the stick.

Facing the station from the spawn side, the **left ledge** has a hand band above open space. Jump toward it, release **W** once attached and press **1** with both feet dangling. The **right block** has two outside corners. Climb to the middle, hold **D** toward the right edge and press **1** during either strike. Release **D** as the swing starts. A [catch at the crease](swing-body-physics.md#corner-commitment) should return to a held turn. Continue with **D** or reverse with **A**. Early and late catches return to the adjacent face.

For the **moving ceiling**, walk around either side of the wall and under the roof. Face the back of the wall, jump toward it and hold **W** up the curve. Once the feet release, let go of **W**, tap **S** to turn, then hold **W** to move out onto the flat underside. The same keys move the whole station. A jolt interrupts a step and [blends support to the virtual rod](swing-body-physics.md#switching-support-under-a-moving-ceiling). The climber keeps the roof facing. After the quiet period the live surface decides whether to restore arm support or return to the wall.

Select **Swing Wall → Details → Swing Test → Speed** to set the speed scale for each key independently. The times below use **1.0**. A scale of **0.5** doubles the duration and **2.0** halves it. Both endpoints stay fixed. Peak speed scales with this value and peak acceleration with its square, so changing the speed can change which release threshold fires.

On the placed `BP_Swing_Wall`, expand **Swing Test → Peak Speed and Acceleration** to see calculated peaks for all twelve moves. Select the playing instance during PIE to see **Swing Test → Live Motion**. These read-only vectors measure world velocity (cm/s) and acceleration (cm/s²) at the wall origin, excluding teleports. The measured peaks can be slightly lower because each sample spans a frame. Yaw and roll also list angular peaks. Linear speed depends on distance from the hinge, so the placed wall, the Blueprint defaults and a grip near the edge can give different readings.

| Key | Wall motion | Expected response with native thresholds |
| --- | --- | --- |
| **1** | Sideways 12 m in 2.28 s | The hips trail the wall during acceleration. Watch for a second swing as it brakes. |
| **2** | Away 12 m in 2.28 s | The hands follow the receding wall. The torso swings outward, then eases against the wall. |
| **3** | Away 36 m in 5.6 s, cruising at 9 m/s | Speed alone triggers a release. This models loss of footing in wind. There is no continuous wind force. |
| **4** | Yaw 90° in 1.1 s around the right edge | The wall swings away like a door. Try the center, then climb closer to the hinge to reduce the acceleration. |
| **5** | Roll 45° in 0.7 s around the bottom left corner | The holds tilt and lift. The body swings under gravity. Try a higher grip for a wider arc. |
| **6** | Up 12 m in 1.61 s | The grips lift the climber. Watch how the elbows bend as the wall brakes. |
| **7** | Teleport up 12 m, wait 1 s, then descend to the origin in 1.61 s | The rider travels with the teleport. Watch the arms unload on descent and catch the body during braking. |
| **8** | Pitch the front face down 90° in 1 s | From the middle of the wall, settle into ceiling hang. |
| **9** | Pitch the front face up 90° in 1.75 s | Lie on the new floor. Release the stick and tap a direction to get up. |
| **I** | Roll 180° in 2.05 s | The grip midpoint travels with the wall. The new idle ends upright under it. |
| **O** | Two horizontal orbits of radius 113 cm in 2.56 s, with the wall facing the same way throughout | The body twists away from the wall. Watch the hand exchange and the hips following the chest as the climber turns back. |
| **B** | Pitch the front face up 90° around a longer arm in 1.9 s | From the middle of the front face, release movement and watch the hips swing past the hands. Both hands stay on the grip while the climber rests on their back. Press a direction or jump to [get up](get-up.md#choosing-the-landing-pose). |

To test **back-to-wall recovery**, climb the broad front face, release movement and press **O** at **O Orbit Speed Scale** = **1.0**. Let the body settle after the wall stops. The orbit moves only the station. The swing simulation determines how far the body twists and whether reorientation is needed.

Adjust **Swing Test → Timing → 7 Down Start Delay** on `BP_Swing_Wall` to change the pause. **7 Down Speed Scale** affects only the descent. Press **0** during the pause to cancel and return immediately.

The station holds its final pose until you press **0**. Keys **1–9**, **I**, **O** and **B** stay locked until reset, even after **7** or **O** returns to the origin. You can also press **0** during a move to return early. A climber attached to the station returns with the station. The reset clears ride velocity and acceleration. A player who let go stays where they landed.

Use **Moving Surface → Forced Hang** in the climb profile. `game.climbing.DebugClimbRide 1` shows measured speed and acceleration beside their thresholds, a state label and the apparent gravity vector. `game.climbing.DebugDraw` must be enabled. The arrow includes the full acceleration. The release threshold ignores the part that presses the climber into the wall.

- **Entry** requires **Dead Hang** and a braced climb, lower-body hang, suspended ceiling climb or corner turn. Native thresholds are 800 cm/s or 1450 cm/s² after acceleration smoothing. Set either threshold to zero to disable that trigger. A new anchor source, a hitch or a rejected teleport clears the motion history.
- **Inversion Release Degrees** and **Inversion Release Delay** handle a slow roll during braced idle. Measure from gravity's up projected onto the wall in either direction. Sideways is 90°. At 105° or more for 0.15 s continuously, both hands catch and the feet let go. Drifting back below the angle or leaving idle resets the timer. Move input still requests the usual turn. Set the angle to zero to disable this trigger or set the delay to zero for immediate release. With ride debugging enabled, look for `[ForcedHang] idle inversion` in the log.
- **Mid-stride catch** uses the same pair of holds as a release from rest. The mover projects both hand contacts from the braced idle clip onto the wall at the current capsule position. If one falls over a gap, that hand tries a nearby hold or its last reachable grip. Once both targets are valid, the mover stops the stride, releases the feet and loads the two grips immediately. If either hand has no hold, both pins keep their previous state.
- **Grip Spacing** sets the maximum spacing between palm targets along the surface. The default is 8 cm. The hands rotate around the pivot with the shoulders. They draw closer as the shoulder line points into the surface. At 0 cm they share one point on the grip plane, so the hand meshes can overlap.
- **Rest Grip Blend Time** eases the visible palms out of the interrupted pose. The default is 0.12 s. Zero snaps the palms to the current targets. On a ceiling, the spacing also follows the 0.15 s transfer to rod support. Neither motion enters the estimated anchor speed.
- **Grip Palm Inward Degrees** turns the palms toward one another in the swinging shoulder frame. Try 0° for forward-facing palms, 65° for the default grasp or 90° for palms directly facing each other. The fingers keep their animated curl.
- **Grip Penetration Depth** seats the outer edge of the hand into the surface by 2 cm by default. The rig estimates this edge from Manny's wrist and knuckles. The setting replaces the usual **Limb Pin Surface Offset** for the displayed catch. The true anchors continue carrying the swing throughout.
- **Suspension** starts the [world-space solver](swing-body-physics.md#moving-wall-entry) on the release frame. The capsule and camera follow the surface. Climb input, turns and traversal pause. **Dead Hang Blend In Speed** controls how quickly the body drops. The ceiling hand sequencer stays idle.
- **Support** switches immediately to a [virtual rod](swing-body-physics.md#virtual-rod-for-forced-hangs) between the wrist and shoulder midpoints. The shoulder line stays perpendicular to the rod at full support. The first arm to straighten limits its length. If the pose reaches that limit, the body moves closer to the grips along its swing direction. Ceiling travel keeps its separate arm springs.
- **Recovery Delay** sets the quiet time before choosing a [recovery pose](swing-body-physics.md#choosing-a-recovery-pose). By default, speed and acceleration must both stay at or below 55% of their release thresholds for 0.55 s. **Recovery Gap** allows 30 cm by default beyond the pelvis radius on a vertical wall. Under an overhang, measure from the natural hanging distance if it exceeds that radius. A return to dangling legs needs no nearby wall at the hips.
- **Recovery Swing Speed** limits tangential chest and hip speed relative to the grips. The default is 120 cm/s. Both bodies need 0.08 s below the limit. Set it to zero to ignore swing speed.
- **Moving Surface → Forced Hang → Reorientation** controls [turning back toward the wall](swing-body-physics.md#turning-back-to-the-wall). Beyond **Facing Tolerance** (25°), the climber turns the full remaining angle in a single effort. Corrections above 45° exchange hands, using the ceiling **Reach Lift** and **Follow Lift**. **Push Speed** (45 cm/s) gives the chest clearance. **Pull Distance** (3 cm) shortens the arm spring and **Arm Stiffness Scale** (1.4) tightens it.
- **Effort Duration** (1.1 s) sets the recovery exchange time. The arms lower as the shoulders finish turning and reach rest at 1.2 times that duration. **Relax Time** (0.5 s) adds a pause before limb recovery. These timings apply to forced recovery only. The original **S** turn keeps its own timing.
- **Use Limb Recovery** is on by default. The nearest available foot lands first. The same-side hand and opposite foot move as a staggered pair, then the last hand re-grips. Skip missing footholds. Without footholds, the hands move one at a time. See [limb recovery](swing-body-physics.md#limb-recovery) for the support order and how a jolt interrupts it.
- **Procedural Animation → Idle Retreat, Regrip and Weight Shift** control this sequence. The step gap, pair stagger, step timeout, re-grip speed and minimum swing duration also affect regular idle retreat. Weight shift uses the usual lead and strength where a foot can land. The torso follows the completed travel. A ceiling returns to arm support over 0.15 s after both hands land.
- **Recovery Duration** and **Recovery Curve** control the simultaneous blend. This applies on the ground when face down and, with Use Limb Recovery off, on a wall or corner. The default duration is 1.0 s. Zero snaps to the destination. Curve X runs from 0 to 1 over the duration and Y is the fraction of the pose restored. An empty curve uses the default easing. During this blend a returning leg follows its curve progress `p` while its IK takes up `p²` of the change to its stance weight.
- **Hand placement** starts from the visible compact grip. Each wrist turns back toward the destination during its own reach. The two underlying anchors ride the surface throughout. Another jolt brings the hands back together and resumes the swing. Regular wall dead hangs still use **Dead Hang Blend Out Speed**.

The same detector accepts rigid and animated anchors. A catch secures two hands on the wall or ceiling. One-hand catches and inverted recovery are separate work.

## Hang states
- **Per foot:** `ProbeFoot` sphere-sweeps toward the climb frame's plane, within `FootProbeReach`. A touchable same-face hit (not a ceiling, facing the frame) = a foothold; none = that foot hangs (`LeftFootProbe` / `RightFootProbe.bHanging`, `IsLeftFootHanging()` / `IsRightFootHanging()`).
  - **Moving**, it starts at the **animated foot**, so plant and hang change during motion.
  - **Idle**, it starts where the **idle clip puts the foot**: its baked landing, in the current mesh frame. Nothing animated moves that point, so the decision can't chase the pose it drives. A foot still blending into the brace pose on climb entry can't fake a hang either.
  - Steadying it: a planted foot searches wider (`FootProbeReleaseHysteresis`), and a flip holds for `FootHangCooldownSeconds`. Details in [Limb IK](limb-ik.md#foot-probes-hang-detection).
- **Gross hang:** `IsLowerBodyHanging()` = **both** feet hanging.
  - It used to be "either foot" from the old coverage grid's leg rows. That over-fired: one foot over a void made both legs hang off a good foothold. The single-foot case is now handled per foot.
- **Through a corner turn**, the probes and the gross hang freeze at their pre-turn values, so one smoothed alpha spans climb ↔ corner ([Corner turns](corner-turns.md)).
- The feet row of the [surface map](climb-enter-detection.md#1-seed-rows-the-hands-first) also reads braced / hanging, but only for the map's build, the frame's strip and its debug label: the hang states above come from the foot probes.

## A hanging foot lets go
Each foot has its own `HangAlpha`, from 0 (braced) to 1 (dangling). On a regular climb, **Foot IK → Leg Hang Blend Time** sets the duration in either direction. Reversing halfway takes half as long. The mover computes three final weights from that one transition.

| Foot pin output | Regular climb | Consumer |
| --- | --- | --- |
| `LegHangPoseWeight` | `0.7 × HangAlpha` | AnimBP leg layer |
| `WarpWeight` | `ClimbSurfaceWarpWeight × (1 − HangAlpha)` | Surface warp |
| `Weight` | `StanceWeight × (1 − HangAlpha)` | Foot IK |

On loss, the foot unlocks immediately. The old target fades with the leg, and a falling stance curve can release it earlier. A new plant waits for purchase. If the foot finds a hold with 80% hang remaining, even a fully planted clip gets only 20% IK. The mover keeps the unscaled stance for idle interpolation and direction changes so the fade applies once.

Forced hangs still release at `FootHangBlendSpeed`. The return follows the [selected recovery strategy](swing-body-physics.md#limb-recovery). Ordinary corner turns and ceiling transfers keep their own pin timing.

- **No idle-retreat step** for a hanging foot, and the leash skips it ([Stopping well](idle-retreat.md)).
- **Weight shift:** at idle a hanging foot counts as **swinging** (unloaded), so the body leans onto the other three holds.
- Separately, the surface warp never hunts for wall across a void: past the wall's edge it only looks about a cell around ([Surface map & warp](surface-warp.md#past-the-walls-edge-snap-then-fade)).

## Dead hang (procedural)

![Dead hang: side view, the shoulder swings in toward the wall and sinks to the bottom of the arm's limit, stopping at the shoulder clearance; front view, the body moves to the lowest spot inside both arms' limits](images/dead-hang.svg)

### When
These rules cover an ordinary hang when the feet lose purchase. A [forced hang on a moving wall](#forced-hang-on-a-moving-wall) skips the delay and blends both hands to the rest grips.

- Both feet hanging, no input for `DeadHangDelaySeconds`, and **both hands holding** (pinned, landed, at full weight).
- `DeadHangAlpha` eases in at `DeadHangBlendInSpeed` and out at `DeadHangBlendOutSpeed` (faster, so input pulls the body back up promptly). It's published for the AnimBP / rig.
- **The hands, from the moment the full hang goes idle:**
  - a gripping hand keeps its grip;
  - a hand caught mid-swing goes back to its **last grip** (a hold it really had), not the idle clip's grip;
  - the idle retreat is off: the full hang is its own kind of retreat.

### Where the body goes
- **Every arm within its limit = a ball around each hand.** The body offset `T` must keep each shoulder inside the ball of radius `L` around its hand pin.
  - `L` = the hand's leash limit at `DeadHangLeashMaxMidAngle` (164°, ~16° of elbow bend, ~99% of the reach; see [Reach limits are angles](limb-ik.md#reach-limits-are-angles)).
  - The span is measured exactly as the leash measures it: shoulder to the pin pushed out by the lip standoff.
- **The wall:** the shoulders stay `DeadHangShoulderClearance` in front of the face the hands are on, so the chest rests against it instead of entering it.
- **The lowest such `T` wins:** the body swings in under the hands and sinks until an arm straightens, which is where a hanging body settles.
  - It also slides sideways, often until **both** arms reach their limits. It then hangs under the higher hand, with the other arm angling across.
  - When the lowest spot is one ball's bottom inside the other, the second arm stays a little short. There's no chest roll yet.
- **Solve:** closed form. The lowest point of two balls and a half-space is one of a few candidates: each ball's bottom, the bottom of the circle where the two spheres meet, the bottom of each sphere's circle on the wall plane, or where the spheres' circle crosses the plane. All are tried; the lowest that satisfies every limit wins (`LowestInTwoBallsAndHalfSpace`).
- **Why not straight down:** the climb pose holds the shoulders ~50 cm out from the hands and only ~15 cm below them. On their own vertical line they're already at the limit, so a straight drop found 0 cm.

### How it's applied
- **Presentation only:** `T × DeadHangAlpha` is added to `ClimbBodyShift`, the rig's existing pelvis offset. The capsule and the climb frame never move, so detection and the camera are unaffected.
- **No feedback:** the solve reads last frame's shoulders with last frame's whole published shift taken back off, so it doesn't compound. While held, `T` follows the solve smoothly (the pose breathes).
- **One limit, raised:** while the dead hang holds a hand, its leash limit eases from `LimbLeashMaxMidAngle` toward `DeadHangLeashMaxMidAngle`, so the leash, the pins and the warp all read the raised limit.
- **The leash and the reach cap leave held hands alone:** the solve already keeps the arms within their limit, and re-checking against the lowered shoulder would creep the holds down the wall.
- **The weight shift is off in a full hang:** shifting the body toward the hands would read as a pull-up.

### Settings (`Procedural Animation → Dead Hang`)
| Setting | Default | Meaning |
|---|---|---|
| `bDeadHang` | on | Off = no dead hang, and the idle retreat runs in a full hang |
| `DeadHangDelaySeconds` | 0.3 s | Idle time after losing both footholds on a wall. Ceiling transfers skip this delay |
| `DeadHangBlendInSpeed` / `OutSpeed` | 4 / 10 /s | Wall dead hang easing. Ceiling transfers use [Surface Transfer](#moving-between-a-wall-and-a-ceiling) |
| `DeadHangLeashMaxMidAngle` | 164° | The hands' leash while hanging (180° = straight) |
| `DeadHangShoulderClearance` | 15 cm | Shoulders in front of the wall |

Under **Procedural Animation → Foot IK**, **Leg Hang Blend Time** defaults to 0.5 s for the regular leg pose and surface warp. **Foot Hang Blend Speed** controls IK release and the forced-hang drop. Its native default is 10/s.

### Debug (`game.climbing.DebugClimbMove`)
- **Orange** line + sphere from the capsule centre = the body offset (the weight shift's style; it's off in a full hang).
- Held hands draw their **green** pin sphere.
- Log: `[ClimbDeadHang] hanging | X cm down, Y toward the wall, Z sideways | LH: span a -> b cm of reach R (limit L) | RH: …`, then `released`; `LH/RH was mid-swing - back to its last grip`.

### Limits & next
- No chest roll: when the lowest spot can't straighten both arms, the arm to the lower hand stays short.
- The body doesn't swing in under an overhanging ledge: the clearance is measured against the face the hands are on (by choice; not needed).
- Next ideas: a shoulder shrug and head tilt driven by `DeadHangAlpha` (rig / AnimBP), a pendulum sway about the grip line, and leg dangle physics (AnimDynamics or a rigid-body node on the leg chains).

## Hang anim recipe (AnimBP)
- **Upper body by motion, not geometry:** inside the lower-body hang blend,
  - **idle** = arms extended. The procedural dead hang now straightens the climb idle's arms on its own, so the dead-hang idle clip is optional.
  - **moving** = the braced move clips' upper body ⊕ dangling legs, with the arms bent into the pull.
  - Blend by the speed fraction: `HangPose = Blend(hang_idle, climb_move ⊕ dangle_legs, GetClimbMoveSpeedFraction())`, then `Blend(braced, HangPose, smoothed IsLowerBodyHanging())`.
- **Per-leg hang** layers in `Manny_AnimBlueprint` read `LegHangPoseWeight` directly from `ClimbLeftFootPin` and `ClimbRightFootPin` before Control Rig. The full-body hang blend stays separate.
- **Why rest vs motion, not wall contact:** a *stationary* bent-arm mid-pull is the uncanny pose; a moving one reads as effort. A torso-support "full-hang" state was tried and rejected.

## Hang move (parked experiments)
- The pack has only **idle + horizontal (L/R)** hang moves. Tried for 8 directions:
  - 2 real clips + a braced upper body for the other 6: seams, and the braced upper body is the off pose.
  - A 1D blendspace of L/R: the centre (two sideways clips averaged) splays; the idle clip at the centre fixes it.
  - A 2D blendspace (hang row at Y = 0, braced climb at Y = ±1): reads better, but the half-pull shortens the vertical stride.
- **Root finding:** a vertical hang pull can't be made from horizontal clips. That's missing content, not blend setup, and 8-directional hang clips essentially don't exist off the shelf.
- **Shipping:** braced-climb upper body + hanging lower body. The hang covers idle, horizontal shimmy and down; vertical-up resolves to braced (the feet find footing) or to a mantle.

## Procedural tuck (planned)
- A single foot over a void (no gross hang) still plays the climb clip's leg in the air.
- Plan: on `bHanging`, apply a small procedural tuck (pull the foot toward the body / wall) on top of the IK release, so it reads as dangling rather than standing on air.
