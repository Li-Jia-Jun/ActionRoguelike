# Climbing — Limb IK

Each hand and foot is placed by two pieces. The **component** decides *where* (a world-locked **pin** per limb, predicted from the clip's baked contacts) and *how much* (the clip's **stance curve**). The **Climb Limb IK** Control Rig node decides *how the limb bends*. Once the distance to the target is fixed, the knee / elbow can only sit on a circle around the root → target axis:

```
C = Root + Axis·L1·cos α,   r = L1·sin α,   mid = C + r·(cos φ·Bend + sin φ·(Axis × Bend))
```

The node picks the **swivel φ** on that circle: the clip's own bend when it's allowed, otherwise the nearest swivel that keeps the joint out of the wall and the body. It never flips sides abruptly. Data flows one way, component → AnimBP → rig. Stopping and direction changes are in [Stopping well](idle-retreat.md); curved walls are in [Surface map & warp](surface-warp.md). Part of the [Climbing docs](README.md).

## Pipeline
```
component (pre-sim):  stance curve + baked landing → pin (where) + weight (how much) → IK follow → LocalLocation, Weight
rig (anim):           input pose → weight shift → Climb Surface Warp → Climb Limb IK (pin, Weight, Planes) → pose
```

| | Component (game thread, pre-sim) | Rig node (anim evaluation) |
|---|---|---|
| Question | *Where* may the target be? | *How* does the limb bend? |
| Pose | Last frame's | Current, after the weight shift and the warp |
| Needs | Only "is **any** swivel allowed?" (`HasAllowedSwivel`) | Preferred swivel, last frame's swivel, the best allowed |
| Acts on | Pin placement, the leash, re-grips | Bone rotations |

- **Solve twice, one-way data.** The component checks with stricter margins, so a target it accepts won't fail in the rig a frame later.
- The rig's `bAllowed` / `Strain` are debug only. Sending them back would cross threads, arrive a frame old, and drive policy from the IK'd result, which is the feedback loop the drift-free rules forbid.
- **Why not solve in the component and just apply joint transforms:** the component ticks before this frame's animation exists. The lag would move from the decision (absorbed by margins) into the pose (a planted hand swimming ~1–3 cm a frame), and C++ has no FK pose for the preferred swivel.

## Part 1 — Pins: where and how much

### What the rig reads (`FClimbLimbPin`)
- One pin per limb (`LeftFootPin`, `RightFootPin`, `LeftHandPin`, `RightHandPin`), refreshed every pre-sim tick by `RefreshLimbPins`.
- `Weight` is the visual IK strength from 0 to 1. The grip locks separately when the stance and reach tests pass.
- `LocalLocation` / `LocalNormal`: the target in **mesh-component space**. Feed these; a world position flings the rig.
- `Location` / `Normal`: the raw world pin (debug, and the break test).
- `Reach`: the limb's leash limit and contact point, for the [Climb Surface Warp](surface-warp.md#reach-rule) node.
- Each foot pin publishes `LegHangPoseWeight`, `WarpWeight` and IK `Weight`. The mover uses `LegHangBlendTime` for ordinary transitions and the [forced-hang recovery curve](hang.md#forced-hang-on-a-moving-wall) when regaining purchase after a jolt. See [A hanging foot lets go](hang.md#a-hanging-foot-lets-go).
- An unpinned pin freezes its last `Location`, so a blend-out never aims at the world origin.

### Stance curves and the contact point
- One authored float curve per limb (`Stance_FootL/R`, `Stance_HandL/R`): holding (IK on) vs swinging (follows the clip). It's also the IK blend profile.
  - A limb with no curve stays dormant, so limbs can be enabled one at a time.
- **Contact point = probe point = IK point.** Aim the baked contact bone, the socket knobs and the rig's effector tip at the real contact (a palm socket, `ball_l`), not the wrist / ankle.
  - Then `LimbPinSurfaceOffset` (the lip standoff along the normal) reads the same on every limb.
  - It's applied **once at consume** (into `LocalLocation`, from the raw pin), so it can't accumulate.

### Predictive placement (sustained climb)
- **Bake, offline:** `URogueClimbContactBaker` (an Animation Modifier) finds each plant at the stance curve's rising crossing of `PlantDetectThreshold`.
  - It stores the contact's **component-space** landing in `URogueClimbContactMetaData`: two per limb on two-strike clips, with holds that wrap the loop seam handled circularly.
  - The pose is sampled as the game plays it, with the clip's own root lock applied (`bIncorporateRootMotionIntoPose` off), so landings are root-relative. That matters for the root-locked corner clips ([predicted corner pins](corner-turns.md#predicted-pins)); in-place clips are unaffected.
  - The optional `ClimbPhase` ramp helps inspect the final pose. Braced locomotion samples each clip at its own explicit time.
- **Destination clip:**
  - Moving uses the incoming sequence selected from **Braced Climbing → Direction Clips**. A pending direction takes over when the mover accepts the turn.
  - Idle = `ClimbIdleClip`, baked the same way.
- **Per limb, per tick:**
  1. Use `BracedPlayback.ToTime` in seconds for a move and zero for the stationary idle grip.
  2. Read `W` from the incoming clip's stance curve. This determines when to lock or release. The [direction blend mode](climb-locomotion.md#comparing-the-blend-modes) controls how the visible weight follows that decision.
  3. Plant = the nearest in phase, circularly (`FindNearestPlant`).
  4. While unlocked: target = `MeshXform · Landing`, warped through the surface map and traced onto the wall (`ResolvePlantTarget`). It's re-resolved every tick, so the body's travel is folded in.
  5. `W ≥ PredictiveLockStanceValue` **and the target within the limb's full reach** → world-lock. The [reach leash](idle-retreat.md) then keeps the held pin within the limb's reach.
     - Out of reach, it keeps **approaching** instead: re-aimed from the live body each tick, the reach cap bending the limb toward it. It locks once the body brings it within reach.
     - *Why:* on a grab the idle clip's stance is 1 from its first frame. A hold locked while the body was still flying in was out of reach for good (the leash can't drag it back), and swung the hands behind the back.
  6. A trace miss (over a void) aims at the predicted anchor itself.
- **Armed with the grab's entry.** The climb's pins stay off until the [entry phase](climb-enter-detection.md#6-the-entry-phase) arms them (`bClimbPinsArmed`): the body has arrived at the standoff and the brace pose has blended in. A hand-off (corner turn, mantle down) arms at once.
- **The hold must be touchable:** a same-face hit (facing the frame, dot > 0.3) that isn't a ceiling (`IsTouchableSurface`). The body's lean is judged once, on the climb frame, so a steep facet or a hold's top still holds a hand.
- **"The transition-to decides":** code state picks the regime (moving / idle / corner); the destination clip's own curve supplies the clean signal; inertialization smooths the pose.

```mermaid
flowchart LR
    S["Swing<br/>W = 0, follows the clip<br/>(warped onto the surface)"] -->|W rises| A["Approach<br/>target re-resolved from the<br/>baked landing every tick"]
    A -->|"W ≥ PredictiveLockStanceValue"| H["Held<br/>world-locked; the leash<br/>keeps it in reach"]
    H -->|W falls| R["Release<br/>weight eases out<br/>(see Stopping well)"]
    R --> S
```

### IK follow
- **Continuous braced climb.** Each hand and foot uses its move clip’s stance curve directly, including the rise and release. Filtering that weight a second time used to leave residual IK when the pin unlocked. A four-frame release could end with over 40% IK still applied.
- **Starting and changing direction.** A braced start from full idle or a corner entry blends each current weight into the incoming live curve over one follow interval (about 67 ms at 15/s, immediate at 0). A moving crossfade mixes both live curves over `DirectionBlendTime`. Inertialization snapshots each current weight and eases into the incoming curve over `InertialIKBlendTime`. A quick re-press while fading to idle starts at frame zero and [blends from the current pin weights](climb-locomotion.md#from-input-to-animation). A foot's per-leg hang blend is applied once afterwards.
- **Targets and other poses.** `LimbIKFollowSpeed` (default 15/s, **Procedural Animation → Limb IK**) smooths target positions and controls weight easing for idle and dead-hang grips. It sets the duration of the initial handoff above. Once that ends, the clip controls the weight directly.
- **Exponential** (`VInterpTo` / `FInterpTo`): each tick closes speed × dt of the gap. That's ~63% after 1/speed and ~95% after 3/speed (0.2 s at 15). 0 = raw.
- **Frames:** a held pin is followed **in world** (it doesn't move). An approaching one is followed **in the body's frame**, so the body's own travel adds no lag.
- A limb **not shown last tick** (weight 0) starts **at** its target. A [re-grip swing](idle-retreat.md) on such a limb starts from its **animated contact** (the socket), not from its last shown target, which is a frozen grip from an earlier climb (or nothing).
- During a direction change, visible targets and stance share the IK blend alpha. Each frame covers `(alpha − previousAlpha) / (1 − previousAlpha)` of the remaining target distance. An interrupted inertial blend starts again at the last visible target.
- In `SKM_Manny_Climb_CtrlRig` the pin weight interpolates the effector target once. The solver runs on that target for weights above 0.0001. A larger cutoff can skip the last part of a release.
- During braced movement the arm reach cap uses shoulder-to-wrist length and accounts for the rotated palm socket offset. This keeps a downward grip from straightening the elbow prematurely.
- **Why it replaced the target spring:** the spring started stale on an approach's first tick and trailed body-moving targets by ~0.18 s × speed, then slid into the hold after the lock. Both came from easing in the wrong frame and resetting on the wrong tick.

### Corner turns: predicted pins, reactive fallback
- **Curve weight.** Both strikes use each limb’s stance curve at the current turn playhead. Pausing at the middle rest holds that sample. Reversing retraces the curve. Only entering the turn uses the short handoff above. During [forced-hang recovery](swing-body-physics.md#corner-commitment), the recovery curve still brings the feet back to the rest holds.
- **Predicted holds.** For each limb with baked contacts, [map the clip’s holds onto the real corner](corner-turns.md#predicted-pins). A reachable hold locks at `PredictiveLockStanceValue`.
- **Reactive fallback.** For an unbaked clip or limb, `ResolveCornerPinReactive` uses the nearest valid hit from a probe of both faces. The limb starts approaching as soon as its curve rises above zero. The target locks once the weight on the clip exceeds `LimbStanceThreshold`.
- **Release.** Both paths keep the target locked while the curve falls. The lock ends when the curve reaches zero (within 0.0001). Without a valid target the limb follows the animation.
- A locked target stays on its face. Replacing it with a fresh hit from the IK-adjusted bone would make it creep.
- The leash drags a held pin along its face; one it can't keep in reach holds (the reach cap bends it) until the stance ends.
- **Over a void:**
  - Arm: edge-search back toward the last grip; else grace-hold the last grip; else play the clip.
  - Leg: stays unpinned, and the foot probe's `bHanging` drives the hang.

### Foot probes (hang detection)
- `ProbeFoot` sphere-sweeps toward the climb frame's plane, within `FootProbeReach`, from the origin `GetFootProbeOrigin` gives. A touchable same-face hit (not a ceiling, facing the frame) = a foothold; otherwise `bHanging`.
  - **Moving:** from the **animated foot**, so plant and hang change during the swing.
  - **Idle** (push ≤ `FootPlantIdleInputDeadzone`): from where the **idle clip puts the foot**. That is its baked landing (`ClimbIdleClip`'s contact data, `Plants[0].Landing`, component space) placed by the mesh's current transform. With no baked idle foot it falls back to the animated foot.
- **Release hysteresis:** a planted foot searches wider (`FootProbeReleaseHysteresis`), so it's harder to release than to acquire.
- **Debounce:** once a foot flips, it holds for `FootHangCooldownSeconds` (0.12 s) before it may flip again.
- **Why idle probes the destination.** At idle the animated foot depends on the decision it drives. The climb pose puts the foot farther out than the hang pose, so plant → foot out → miss → hang → foot in → hit → plant, round and round. The idle origin breaks that loop by construction: nothing animated can move it. That covers the entry blend toward the brace pose, the AnimBP's leg-hang layers and the dead hang's drop.
  - It's the same data the idle pins resolve against, so the probe asks the question the idle pins act on: *will the idle foot have a hold?*
  - **Moving platforms:** compatible. The origin is recomputed every tick from the live mesh transform and nothing is cached in world space, so it rides the capsule and whatever it climbs on.
- **What it replaced: the idle latch.** At idle a hanging foot wasn't allowed to re-plant, which made hang an absorbing state. It stopped the loop, but it also froze any passing miss. On climb entry the foot is still blending into the brace pose, so the first probes missed. The latch held that miss: both feet hanging → a dead hang 0.3 s later, mid-wall too.
- **Behaviour at idle now:** a foot that stops over a void re-plants if the idle pose has a foothold (the retreat brings it to its idle grip). A foothold under the live foot but not under the idle foot reads as hanging.

### When the feet hang
- **A hanging foot** releases its lock immediately. During ordinary climbing, the remaining braced fraction scales the stance curve on both loss and regain. The foot can only acquire a new target when purchase returns. See [the per-leg weights](hang.md#a-hanging-foot-lets-go).
- **Full hang (both feet), no input:** the hands hold.
  - A gripping hand keeps its grip.
  - A hand caught mid-swing goes back to its **last grip** (`LastPinLocation`), not the idle clip's grip, and its weight eases to 1.
  - Then the [dead hang](hang.md#dead-hang-procedural) lowers the body from them. While it holds the hands, their leash limit rises to `DeadHangLeashMaxMidAngle`, and the leash and the reach cap leave them alone.

### Drift-free rules
1. Never re-probe a held pin.
2. Break off a body point, not the IK'd limb.
3. Apply the surface offset once at consume, from the raw pin.
4. Predictive targets come from the **baked anchor** resolved against the mesh root, never from the live, IK'd limb.

*History:* the sustained climb first used reactive pins with a pile of settle, relax and re-acquire rules. Predictive placement replaced all of it (2026-11-01). The reactive resolver then served the corner turns until they were predicted too (2026-11-30); it survives only as their fallback for unbaked clips.

## Part 2 — Solver: how the limb bends

### Why not Basic IK
- **Flips:** Basic IK's bend is the pole's offset projected off the *IK* line. A pole at the FK elbow is only exact while the target is near the FK end. Far from it the projection flips, and a straight FK limb (the dead hang) has no usable pole.
- **Impossible poses inside reach:** the leash only limits *max* distance. A close target folds the limb flat (the "foot above the pelvis" case), and nothing keeps knees and elbows out of the wall or the torso.

### The model

![The swivel model: the knee lies on a circle around the hip-to-foot axis, the swivel angle picks the point, and the wall blocks part of the circle](images/swivel-ik.svg)

- `d = |target − root|` fixes the knee / elbow angle θ and the upper-bone angle α (law of cosines), so the mid joint lies on the circle above.
- The only free choice is **φ**. A pole vector is just one way to encode it.
- In `TwoBoneIK.cpp` terms: `Angle` = α, `JointLineDist` = r, `ProjJointDist` = a (= `L1·cos α`), `JointBendDir` = the φ direction.
- In the picture, the clip's own bend (φ = 0) puts the knee inside the wall margin, so the solver takes the nearest allowed swivel, 43° out.

| Limit | Becomes |
|---|---|
| Knee / elbow fold (`MinMidAngle`) and straight (`MaxReachRatio`) | A range for `d`; the target is clamped into it |
| Planes, spheres, capsules the joint must stay out of | Blocked arcs of the circle |
| Preferred angle | The swivel to aim for |
| No flips | Stay on the current side of a blocked region (hysteresis), plus a swivel speed cap |

### Reach limits are angles

![Span as a share of reach against the interior elbow angle: the curve flattens near straight, so 128 degrees is already 90% of the reach and 164 degrees is 99%](images/limb-angle-span.svg)

- **The span doesn't grow linearly as the limb straightens.** For equal bones, span / reach = sin(θ / 2), and near straight that curve is flat.
  - 90% of the reach still leaves the elbow ~52° bent; the last 16° of straightening adds only 1% of reach.
  - So a distance ratio hides the bend you see on screen. An angle doesn't.
- **The component's reach limits are interior mid-joint angles** (elbow / knee, 180° = straight), like `MinMidAngle` on the folded side:

| Setting | Default | Limits |
|---|---|---|
| `LimbLeashMaxMidAngle` | 128° (~90%) | How far a held limb may open before the [leash](idle-retreat.md) drags its hold |
| `LimbReachSoftStartMidAngle` | 128° | Where the reach cap starts easing; keep it ≥ the leash angle |
| `LimbReachLimitMidAngle` | 144° (~95%) | The reach cap's hard ceiling |
| `DeadHangLeashMaxMidAngle` | 164° (~99%) | The hands' leash while the dead hang holds them |

- **Each angle becomes a distance per limb** (`GetLimbReachRatioForMidAngle`):
  - the law of cosines on that limb's own bones: `√(a² + b² − 2ab·cos θ) / (a + b)`, with `a` = upper bone and `b` = lower bone, from the reference pose;
  - that share is applied to the reach to the contact point (palm / ball), so the hand or foot counts as in line with the lower bone.
- The rig node's own straight limit, `MaxReachRatio`, stays a distance ratio: it's a solver clamp (1 = straight), not a tuning knob.

### Code
- `FRogueLimbSwivelSolver` (`RogueLimbSwivelSolver.h/.cpp`): plain C++, so the rig node and the component run the same math.
- `FRigUnit_RogueClimbLimbIK` (`RigUnit_RogueClimbLimbIK.h/.cpp`): the **Climb Limb IK** node, a drop-in for Basic IK (same items, effector, axes, stretch).
  - Bone lengths always come from the reference pose, so `EffectorItem` is required.

### φ = 0 is the clip's own bend
- The node reads the FK hinge (upper × lower) whenever the FK limb is bent (> ~5°, fully trusted > ~15°).
- It remembers the hinge in the upper bone's space for when the limb is straight (`bLearnHingeAxis`). `HingeAxis` is only the fallback before it has seen a bend.
- The hinge is carried from the FK line onto the IK line by the minimal rotation between them, and bend = axis × hinge.
  - This reproduces the FK knee exactly when the target is the FK end.
  - It can't degenerate, because it comes from the bone's orientation, not the elbow's position.
- `PreferredSwivelOffset` (degrees, right-handed about root → target) aims off it. The sign for "knee out" differs per side.

### Choosing φ (`ChooseSwivel`)
- Sample the circle (`NumSamples`), starting at the preferred swivel.
- If the preferred is allowed and the short way to it from last frame is clear, take it.
- Otherwise the candidates are the preferred (if allowed) plus every allowed / blocked **edge**, refined by bisection.
  - The best on the **current side** wins, unless another is closer to the preferred by more than `ArcHysteresis`.
  - Current side = reachable from last frame's swivel the short way without crossing a blocked region.
- **Speed cap** (`MaxSwivelSpeed`) limits swivel relative to the limb's parent. The solver saves the bend in the local space of the clavicle or pelvis, then brings it into the current rig frame before comparing angles. When the capsule rotates from wall to ceiling under a stationary pose, the previous bend still points the same way in the world.
- Nothing allowed → the least-violating swivel, with `bAllowed = false`.
- *Why per side, not per arc:* with the preferred inside a blocked region, both edges can belong to one wrap-around arc. The speed cap would then move between them the short way, through the blocked region.

```mermaid
flowchart TD
    A["Sample the circle, starting at the preferred swivel"] --> B{"Any sample blocked?"}
    B -- no --> P["Preferred swivel"]
    B -- yes --> C{"Preferred allowed, and the short way to it<br/>from last frame's swivel clear?"}
    C -- yes --> P
    C -- no --> D{"Any sample allowed?"}
    D -- no --> L["Least-violating swivel (bAllowed = false)"]
    D -- yes --> E["Candidates: the preferred (if allowed)<br/>+ every allowed/blocked edge, refined"]
    E --> F{"Best on the current side within<br/>ArcHysteresis of the best overall?"}
    F -- yes --> G["Keep the current side"]
    F -- no --> H["Best overall"]
    P --> S["Speed cap: at most MaxSwivelSpeed × dt<br/>from last frame's swivel"]
    G --> S
    H --> S
    L --> S
```

### Colliders, weight, outputs
- **Planes** test the mid joint. With the effector on the allowed side, the whole lower bone is then out of the plane.
- **Spheres and capsules** test the mid joint **and** the middle of the lower bone (not its end, which touches the wall by design), padded by `JointRadius`.
- **Body colliders:** capsules on bones (`BodyColliders`: torso, pelvis, head, the other limb), resolved each frame.
- **The wall:** `ClimbLimbIKPlanes` from the component (mesh space, `RefreshLimbIKPlanes`) → the node's `Planes` pin.
  - While climbing: the climb frame's plane.
  - Inner corner turn: both faces.
  - Outer corner, or off the wall: none (around a convex edge the old face's plane runs through open air).
  - `LimbIKWallMargin` = how far the joint's centre stays off the surface.
- **Weight:** `BlendMode = Target` (default) solves at full strength toward a target blended FK end → effector.
  - Every in-between frame is a real single-chain pose, and weight 0 is exactly FK.
  - At weight 0 the node remembers the FK bend, so the swivel eases back in from it.
  - `Rotation` = the old Basic IK slerp.
- **Outputs:** `Swivel` (degrees from the FK bend), `bAllowed`, `Strain` (cm of clamp shortfall + collider penetration).
- **Debug draw:**
  - the circle: green = allowed, red = blocked;
  - white = the chosen spoke; yellow spoke = the preferred, when moved off it;
  - yellow line = the clamped part of the target; grey = colliders.
  - In PIE this needs `ControlRig.EnableDrawInterfaceInGame 1`.

### Rig setup
1. Replace each limb's Basic IK with **Climb Limb IK**, keeping the same items, effector, axes and stretch.
2. Feed `ClimbLimbIKPlanes` (component → AnimBP → a rig variable) into `Planes`.
3. Add `BodyColliders` (start with spine_03, spine_01, pelvis and the other thigh, with radii from the physics asset), then tune `Limits`: legs `MinMidAngle` ~30, arms ~25, `JointRadius` ~6.
4. Leave `PreferredSwivelOffset` at 0 first (φ = 0 is the clip) and judge flips with the debug draw on.
5. Check each limb's `SecondaryAxis`. A mirrored axis on one limb shows up as that limb shaking with `SecondaryAxisWeight` 1.

### Next
- **Optional, world blockers:** let the wall check use the real surface instead of the flat climb frame.
  - Only worth it if knees / elbows clip into concave or bumpy walls, or splay near a cylinder's sides.
  - The preferred bend stays the clip's; only what counts as "in the wall" changes.
  - Cheapest form: each limb's `Planes` = the [surface map](surface-warp.md)'s tangent plane near its knee / elbow.
  - Fuller form: map or sweep hits published as `Spheres` (holes come free, since a knee in a hole hits nothing).
- **One source for body colliders:** the component's settings, passed to the rig like the pins, so the component evaluates the same capsules.
- **Reachability-aware leash:** project onto *reachable* points (a distance range **and** an allowed swivel), plus a **drag budget** (past N cm of drag, re-grip instead of skating). At rest there's no budget to spend: a limb the leash drags joins the idle retreat's re-grip queue (see [Stopping well](idle-retreat.md), layer 5); while moving it's still open.
- Later: a hip / shoulder swing cone, a wrist / ankle swing-twist limit, and a strain-driven weight-shift term.
