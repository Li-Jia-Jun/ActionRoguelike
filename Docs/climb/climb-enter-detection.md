# Climbing — Grab, hold & the climb frame

Climbing needs one stable answer about the wall each tick: *can the hands hold here, and which way does the body face?* The [surface map](surface-warp.md) answers both. It grows from two **seed rows**, the hands first. The hand row's holds decide whether the climber can grab, stay on and move. The **climb frame** is a point and a normal that the capsule is held against and turned to, and it comes from the map too:

```
holds        = hand-row cells within ±ClimbHandWindowHalfWidth that a hand may touch
grab / stay  : holds ≥ ClimbHandRowMinCells       and  the frame's lean is climbable
move         : holds ≥ ClimbHandRowMinCellsToMove
frame normal = normalize( Σ coverage_i · n_i )      down the body strip, feet row → hand row; n_i from the map's shape
frame point  = the surface under the body           (the strip's surface where there's none)
v_in         = clamp((gap − standoff) / dt, ±ClimbIntoWallSpeed)
capsule      = the torso: ClimbCapsuleRadius × ClimbCapsuleHalfHeight in any climb mode, ClimbCapsuleVerticalOffset up its
               axis, held one standoff (ClimbWallStandoff) off the frame's plane
grab gap     = the capsule's nearer axis end → the frame's plane − radius               0 = touching, at any lean
grab fires   : gap ≤ max(ClimbEntryContactGap, min(approach · ClimbEntryLeadTime, ClimbEntryMaxGap))   and the climb pose fits
```

There's no separate detection grid or sweep. The off-wall grab is a cheap **hand-row probe**, which is the map's first stage on its own. It looks far and fires late. Part of the [Climbing docs](README.md).

![Grab, hold and the climb frame: side view with the idle hand height missing over a lip, the lip search stepping down until the hand row holds the edge, the feet row, the hands' march down the face, the strip samples, the frame point and normal and the standoff; front view of the map with the hand row and its hand window, the feet row, the strip down the body column and an edge where the hand row ends](images/climb-frame.svg)

## Per tick (pre-sim)
```
RefreshClimbSurface (map → frame → gates) → RefreshClimbEntry → RefreshClimbStrideCheck → … → RefreshLimbPins → RefreshCornerProbes
```

## 1. Seed rows: the hands first
- **Heights** (`GetClimbSeedRowHeights`):
  - The hand row's height is the average of `ClimbIdleClip`'s two baked hand holds; the feet row's is the average of its two foot holds.
  - Both are measured along the **capsule's** up from the **walking body's centre**: the capsule centre less the climb capsule's vertical offset (`GetClimbCapsuleShift`), so they keep their tuning whatever the offset. This is static data that rides the body, not the live pose (which depends on the very decisions these rows drive).
  - Without contact data the rows fall back to `ClimbHandRowFallbackHeight` / `ClimbFeetRowFallbackHeight` (+80 / −90 cm).
- **Alignment:** the map's grid shifts (by at most half a cell) so that one column runs through the body and one row through the hand height. The hand seed then traces exactly where the hands hold.
- **The seed trace** runs into the wall from the body's column first, then ±1 column, and so on up to `ClimbSurfaceMapSeedSideCells`. The hit must be a surface a hand may touch, facing the frame.
- **The lip search:**
  - If there's no wall at the idle hands' height, the hand row looks lower: half a row at a time, up to `ClimbHandRowLipSearch` (30 cm).
  - The hands then hold the highest wall below their idle height. That covers a hang at a ledge (the [mantle down's](mantle.md#mantle-down) hand-off), a grab at a wall's top, and the top of a climb held a moment longer (more time for the mantle up).
  - `HandRowDrop` records how far down the edge was found.
- **The hands own the map.**
  - The hand row is marched sideways first.
  - Then the feet row is traced: wall there means **braced**, none means **hanging**.
  - The feet row is then set aside, and the hands' march floods every column up and down from the hand row, through the feet row.
  - The feet row's cells come back only where the hands couldn't reach (past a ledge or a gap), and flood into cells still empty.
  - Why: one march gives one set of (s, t) across a continuous wall. Two marches meeting mid-wall disagree by the extra length of a vertically curved surface and leave a seam.
- How a march steps along the surface is in [Surface warp](surface-warp.md#2-the-map-marched-over-the-surface).

## 2. Per-sample vs the body: two rules
The map only **describes** the wall. Each cell records whether a hand may touch it and how it leans. A march stops only on geometry: an edge, or a turn sharper than `ClimbSurfaceMapMaxTurnPerCell` (a corner). Whether the climb can go on is judged separately:

| Rule | Applies to | Passes when |
|---|---|---|
| **Touchable** (`IsTouchableSurface`) | A seed, grip or predicted contact | `n·Up ≥ −sin(ClimbSurfaceCeilingDegrees)` (80°) for entry. Sustained ceiling climbing accepts the entire underside. |
| **Climbable lean** (`IsClimbableLean`) | The body, a stride destination or the next corner face | Steeper than the 40° walkable slope. Grabs and corner entries limit overhang to `MaxWallTiltFromVerticalDegrees` (40°). Sustained ceiling climbing removes the overhang limit. |
| **Strict face** (`IsSurfaceClimbable`) | The mantle probes only | Leans ≤ 40° either way **and** isn't walkable |

- **Why split:** a steep facet, the top of a hold or a band of overhang shouldn't end a wall. The body's lean is judged once, on the frame.
  - Before the split, a scale-2 cylinder lying sideways in a wall couldn't be climbed: single cells around it lean past 40°, but the body's strip never does.
- The two 40° limits measure different angles. `MaxWallTiltFromVerticalDegrees` measures the wall from vertical. `MantleMaxWalkableSlopeDegrees` measures the landing from horizontal. A cube tilted 40° toward the climber sits on both limits. Both checks allow 0.001° for rounding in the traced normals.
- Keep the walkable slope below 90° minus the overhang limit (40° < 50° by default). A frame that turns walkable can lead to a [get-up](get-up.md) or hand off to walking if there is no get-up clip.

## 3. The climb frame (`RefreshClimbFrame`)
- **The normal** comes from the body **strip** (`SampleClimbStrip`):
  - The strip runs down the body's column (±`ClimbFrameStripHalfWidth`, default 0), from the feet row up to the hand row. It covers the whole body, so the capsule's tilt fits both the hands and the feet.
  - It takes a sample every half cell, weighted by its coverage. A hole carries no weight, so in a hang the normal is the hands' alone.
  - The samples ride the body, so the normal moves continuously as it climbs.
  - **Each sample's normal comes from the map's shape** (`SampleShapeNormal`, `bClimbFrameShapeNormals`), not from the triangle the trace hit. It's the cross product of the map's points one cell up and down and one cell to either side.
    - *Why:* a trace on a faceted mesh returns the flat face's normal. On UE's 32-sided cylinder, that normal stayed put across a facet and jumped 11.25° at each edge.
    - Right at an edge it also flipped back and forth for a few ticks. The map is traced along last tick's frame normal, so a frame tilted toward the next facet landed the trace back on the last one.
    - The body, the map and the limbs shook. Shape normals turn smoothly, and on a flat wall they're the face's normal.
    - Holds and pins keep the traced normal: that's the real surface at the contact.
  - It's smoothed lightly (`ClimbFrameNormalSmoothingSpeed`, 20/s) for faceted meshes, and raw on the first tick. Every bit of smoothing is lag on a curve; the old coverage grid's plane ran at 10/s and lagged about six ticks.
- **The point** is the real surface **under the body** (`Locate` + `Sample`).
  - Where there's no surface under the body (a hole at the waist, a hang), it's the strip's covered surface instead, blended by the coverage under the body (smoothstep 0.25 → 0.75). So the standoff target doesn't jump as the body crosses a wall's edge.
  - An average of points would sit inside a curve, and jump in depth when a cell drops out.
- **Everyone reads it.** The frame is written into `ClimbDominantSurfaceNormalCache` / `LocationCache`. Its readers:
  - the climb mode (standoff, move basis, facing);
  - capsule alignment (`bAlignToClimbSurface`: up follows the frame's up-slope, forward faces into the wall);
  - the limb pins, the weight shift, the limb IK wall planes;
  - the mantle and corner probes.
- **Rebase:** the map's flat frame becomes this frame. It's the plane the capsule turns to this tick, so it's the plane the clip's pose is read in.
- The move direction is read off the map, not the frame: [Locomotion](climb-locomotion.md#move-direction-along-the-surface).

## 4. Grab (off the wall)
The grab **detects far and fires late**. The probe finds the wall well out, even a 40° slab at hold height, but the grab waits until the body has arrived: touching the wall, or about to. So the code-driven entry never glides in rigidly from far away.

![The grab's trigger: on a 40° slab the level hand-row probe reaches the wall at hold height where the old 70 cm reach missed; the gap runs from the capsule's bottom axis end to the frame plane; the predicted climb capsule sits at the standoff, raised by its vertical offset; under an overhang the top end is nearest](images/climb-grab-trigger.svg)

1. **Allowed:**
   - airborne, if `bRequireAirborneToGrab`;
   - not within `ClimbReentryCooldownSeconds` (0.3 s) of the last climb;
   - not in a climb-family mode (mantle, corner turn).
2. **The hand-row probe:** the map's hand row only, built in a frame facing the capsule's flattened forward. Its seed traces run level, at the hand row's height, from the capsule's axis out to `GetClimbEntryProbeReach`:
   ```
   reach = (max(ClimbEntryMaxGap, ClimbEntryContactGap) + 10 + r) / cos θ  +  (hand row height + half axis) · tan θ
   θ = MaxWallTiltFromVerticalDegrees (40°), r = the capsule's radius, half axis = half height − r
   ```
   - *Why so far:* on a slab the wall at hold height is far ahead of a body whose feet already touch it: `r / cos θ + (half axis + hand height) · tan θ`, about 160 cm on a 40° slab. The old fixed 70 cm (`ClimbSampleReach`) only reached slabs up to about 10°. A wall leaning toward the climber is never short of reach.
   - About 210–220 cm with the defaults. It's derived from the settings, not a setting of its own.
   - That's 1–3 traces in open air and about 13 facing a wall. The full map is only built for a candidate (next steps).
3. **A candidate** needs all three:
   - holds ≥ `ClimbHandRowMinCells`;
   - the holds' wall faces the climber within `MinHorizontalDegreesToStartClimbing` (25°, horizontal);
   - the stick pushes into it: `dot(intent, −n) ≥ ClimbEnterIntoWallDot` (0.5).
4. **The full map** is built in the holds' frame and the frame is taken from it. The frame's lean must be climbable, and the holds must still pass.
5. **The trigger: has the body arrived?**
   - **The gap** (`ComputeClimbEntryGap`): from the nearer end of the capsule's axis to the frame's plane, less the radius. It reads 0 when touching, at any lean: the bottom touches a slab first, the top an overhang.
   - **It fires when** `gap ≤ max(ClimbEntryContactGap, min(approach · ClimbEntryLeadTime, ClimbEntryMaxGap))`. The approach is the body's speed into the frame's plane.
     - Drifting in, or jumping straight up beside a wall (no approach speed): at 10 cm.
     - Flying in: 0.15 s before contact (150 cm/s → 22 cm), never more than 40 cm out. The entry's approach covers the rest.
   - *Why not the distance to the predicted capsule:* the predicted capsule sits at the standoff, which overlaps the current body until it's about 59 cm out. That distance reads "touching" far too early.
   - *Why not the probe's hit distance:* it's measured level, at hold height, from the axis. On a slab it's long while the body is already close.
   - This only decides **when**. How the body enters is the [entry phase](#6-the-entry-phase)'s job, which is where a swing entry would go ([Further reading](#further-reading-body-swing-for-the-planned-pendulum-entry)).
6. **Fit:** the **climb capsule** at its climb pose must fit, shrunk by `ClimbFitSkin` (3 cm). The pose: moved along the frame's normal to the body's standoff, facing the surface, and raised up the surface's up-slope by its vertical offset, which the climb applies on the grab's first tick.
7. `CanClimbNow()` → `URogueClimbTransition` grabs and starts the [entry phase](#6-the-entry-phase). No grab → the caches are cleared, so a stale frame is never handed over.

## 5. Stay & move (climbing)
- **The build frame:**
  - last tick's climb frame;
  - otherwise the caches a hand-off left (a grab's frame, a corner turn's new face, the mantle down's wall);
  - otherwise a hand-row probe along the capsule's forward, out to `ClimbSampleReach` (70 cm).
- **Then:** the full map → the frame → the gates (above).
- **One hold = cling:** the climb mode zeros the along-wall input, and `GetClimbMoveSpeedFraction()` returns 0. The anim holds, and the hang blend collapses to the relaxed dead-hang idle.
- **Can't hold → Falling:** a jump, or `CanClimbNow()` false. That means no wall at the hand row, the hand row lost its holds, or the frame overhangs past the limit. A frame that turns walkable holds when there's a get-up clip: the body lies there until the next input gets up ([Get up](get-up.md)); without one it hands off to walking. At a lip, the [mantle](mantle.md) catches it first.
- **Traversals** (mantle, corner turn) own the pose meanwhile. The frame is invalid and the gate stays **open**: a traversal only hands back onto a face it validated, and the climb's exit check can run on the hand-off tick itself.
- The stride the stick asks for is checked at its destination before it's taken: [Locomotion](climb-locomotion.md#stride-check).

## 6. The entry phase
The grab from the air gets its own phase (`BeginClimbEntry`, started by the climb transition's `Trigger` when it enters from outside the climb). It has three parts: **approach**, **brace**, and **arm**.
- **Why:**
  - The jump's momentum used to slam the body into the wall.
  - Pinning the limbs before the body arrived swung the hands behind the back.
  - A forward key held through the jump reads as "up" on the wall, so the body climbed the instant it landed.
- **Approach:**
  - **Into the wall:** the jump's own speed carries on, but at least `ClimbEntryMinApproachSpeed` (150 cm/s) and at most `ClimbEntryMaxApproachSpeed` (0 = no cap). It lands exactly on the standoff, never past it.
  - **Along the wall:** the jump's rise, fall and sideways speed are capped at `ClimbMaxSpeed`, and the brace brakes the rest.
  - The climb mode never hands the into-wall velocity to its solver; contact sets it fresh every tick.
- **Brace:** no along-wall move (`IsClimbEntryActive`), and a speed fraction of 0.
- **Arm the limb IK** (`bClimbPinsArmed`) when the body has **arrived** (within `ClimbEntryArriveTolerance`, 1 cm, of the standoff) **and** the **pose is ready**:
  - **Pose ready:** the `ClimbEntryPoseCurveName` curve (default `Stance_HandL`) reaches `ClimbEntryIKPoseWeight` (0.67 = 0.2 s into a linear 0.3 s blend). The curve must be 1 on what the climb plays while it braces and absent from everything else. Its value in the final pose is then the climb branch's blend weight, whatever blends it in (a Blend Poses by Bool, a state machine).
  - **Fallback:** if the curve isn't on the pose, the IK waits `ClimbEntryIKDelay` (0.2 s).
  - **Safety:** the IK arms anyway after `ClimbEntryMaxDuration` (1 s).
- **End:** once armed **and** `ClimbEntryInputDeadZone` (0.4 s) has passed. The climb takes the stick from the next tick.
- **Hand-offs** (corner turn, mantle down) have no entry: the pins arm at once.

## 7. Wall contact: standoff, not a press
- Each tick the climb mode measures the perpendicular gap from the capsule centre to the climb frame's **plane**. It moves toward the **standoff** (`ClimbWallStandoff` on the mover component, read through `GetClimbStandoff`; 0 = the walking capsule radius), clamped to `ClimbIntoWallSpeed` (40 cm/s).
  - It eases to a stop on arrival, and nudges back **out** if the capsule sank past the standoff.
  - It isn't scaled by the climb's surge: contact shouldn't pulse with the anim.
- **Why (the hang bug):** a constant press had nothing to brace against in a hang (the body over a void, only the hands on the wall).
  - It crept the capsule **into** the surface, so the traces started inside the wall, read empty, and the climber gradually fell.
  - It also slid the body down.
  - `ClimbIntoWallSpeed = 0` stopped the fall but left a gap: the press had been doing two jobs.
- Measuring to the **infinite plane** keeps the standoff valid even when the wall only exists up at the hands.
- **Watch item:** on a vertically **concave** wall, a standoff from the surface under the waist can pull the capsule's ends into the wall. One fix idea is a standoff from the most protruding strip sample.

### The climb capsule and the standoff
The walking capsule used to do two jobs on the wall: it was the collision volume, and through "standoff 0 = its radius" it also set the body's distance from the wall. The two want different sizes.
- The clips put the wall about 37–40 cm from the capsule centre: the corner turn's baked holds sat 5–9 cm in front of a 45 cm plane.
- Collision only needs the torso.
- At 45 cm the one capsule ground against the wall. A corner turn's end pose, tested with a 3 cm skin, could also leave the real capsule inside the wall, and the climb's first sweep stuck.

So the two are split:

```
standoff      = ClimbWallStandoff (0 = the walking radius)      every place the climb puts the body against a wall
climb capsule = the torso, in any climb mode                     collision, and every climb fit test
                (ClimbCapsuleRadius × ClimbCapsuleHalfHeight, ClimbCapsuleVerticalOffset up its axis)
walking size  = the capsule as authored                         fits that end standing (the mantle-up landing)
```

- **One standoff** (`GetClimbStandoff`) is used by:
  - the climb mode's contact;
  - the grab's pose and the entry's arrival;
  - the stride check's destination;
  - the corner probe and its poses, and the predicted pins' clip corner;
  - the mantle-down hang.

  Set it to where the clips have the wall (about 38 cm for these clips) to hold the body at its authored distance.
- **The climb capsule** (`RefreshClimbCapsuleSize`, in pre-sim) applies as soon as any climb mode starts: climbing, mantles, corner turns. Shrinking never collides. It grows back once out of them: [Growing back](#growing-back-the-smallest-push-out).
- **Thinner than the standoff, it sits clear of a flat wall** (20 cm with the defaults). There's no grinding or snagging, and `ClimbFitSkin` matters less.
- **Hits are unaffected.** Projectiles hit the mesh's physics asset: on the `Projectile` channel the capsule's `Pawn` profile ignores them and `CharacterMesh` blocks them. So the hit result names the bone, which is what a one-hand lose-grip reaction needs.
- **The mantle probes keep the walking size:** their distances are measured from a standing body, and the landing ends standing.

### The torso capsule: half height and vertical offset
The climb capsule stands for the **torso** only. It's the rigid part, and the braced climb poses fold the arms and legs round it, so the limbs are the IK's job, not collision's. Legs dipping into a floor below it are expected, not a bug.
- **`ClimbCapsuleHalfHeight`** shortens it, round its centre: both ends come in, and the body and the mesh stay put. 0 = the walking half height.
- **`ClimbCapsuleVerticalOffset`** moves it up its own axis onto the torso: the walking capsule is centred at the pelvis.
  - It's clamped inside the walking capsule's span, ±(walking half height − climb half height), so taking it never collides. That also means it needs a shorter half height to have any room.
  - **The capsule moves, the mesh doesn't** (Mover's crouch pattern): a teleport effect queued in pre-sim moves the capsule in that sim tick, and `SetBaseVisualComponentTransform` hangs the mesh as much lower. Mover re-applies that every frame.
  - The change lands in that sim tick, so `ClimbCapsuleShift` (what the capsule carries now) is promoted from pending at the next pre-sim.
- **Distances from the body stay measured from the walking body's centre:** the map's rows, its seed-row fallbacks and the mantle probes' feet. Anything that turns the capsule centre into a body point by a fixed amount subtracts `GetClimbCapsuleShift()`. Code that reads the live mesh needs nothing.
- **The camera boom** hangs off the capsule. It rises with the offset, eased by the [root ease](#the-root-ease). `bClimbCameraKeepsWalkingHeight` keeps it at the walking body's centre instead.

### Growing back: the smallest push-out
Out of the climb, the walking capsule is longer and wider than the climb one. Where the mesh stands, it can overlap what the climb capsule cleared: a floor the legs dipped into, a slab's foot, a mantle's landing a hair low.
- **First where the mesh stands:** the walking body's centre (the capsule centre less the offset it carries). The mesh doesn't move.
- **Else the smallest push-out** (`FindCapsulePushOut`):
  - Each round moves the capsule out of its deepest overlap, by that primitive's penetration (`ComputePenetration`), plus half a cm. Up to four rounds.
  - Never farther than the walking capsule reaches past the climb one: the half height it gains plus the offset, or the radius it gains (plus 2 cm).
  - The root ease hides the move. Logged as `[ClimbCapsule] out of the climb: … pushed out N cm (up +N), eased`.
- **Upright:** letting go of a slab or an overhang, the capsule is tested upright (with `bShouldRemainVertical`), and stood upright in the same teleport. The walking capsule never starts a move tilted into a slab's foot.
- **Boxed in:** only when neither works does it keep the climb size, logged once, and grow as soon as the body has moved clear.
- **Why (the enter/exit pops):**
  - The old fallback kept the climb capsule's **bottom**. With the offset, that bottom sits around hip height, so the body jumped up by `(walking half height − climb half height) + offset`, not by the few cm the feet were in the floor.
  - Keeping the climb size while walking or falling stood the torso capsule's bottom on the floor. The legs sank until that fallback popped the body back up.

### The root ease
A jump of the capsule that the body shouldn't show is added to an offset on the **mesh** and the **camera boom**, then eased out by half-life (Holden's damper, the root's inertialization). Collision is unaffected.

```
offset ← offset · 0.5^(dt / ClimbVisualEaseHalfLife)        ClimbVisualEaseHalfLife = 0.08 s (0 = off: they jump with the capsule)
```

- **What it hides:**
  - **The orientation snap on the grab:** the climb mode turns the capsule onto the wall's frame in one tick, up to the lean limit on a slab or an overhang and the yaw the facing tolerance allows.
  - **The snap on letting go:** Mover's `FallingMode` (with `bShouldRemainVertical`) stands the capsule upright in one tick.
  - **A push-out** on growing back.
  - **The camera's share of the vertical offset** (the mesh already takes it back).
- **The mesh's offset** is in the capsule's local space, after its base visual transform. A turn pivots on the capsule's centre, so the feet sweep through it instead of popping.
- **The camera's offset** is in world space, on the boom's origin. The boom's rotation already follows the control rotation.
- **When:** every frame on Mover's `OnPostFinalize` (`HandlePostFinalize`). Mover puts the mesh back on its base each finalize, then the offset is laid over it.
- **Only these two switches** are caught: the climb turns smoothly otherwise, and the traversals blend their own rotation.
- **Cleared under a traversal** (mantle, corner turn): their motion warping reads the mesh's relative transform. Mantling down right after letting go clears what's left, as a small pop.

## Settings
| Setting | Default | Meaning |
|---|---|---|
| `ClimbHandRowFallbackHeight` / `ClimbFeetRowFallbackHeight` | +80 / −90 cm | Seed row heights without `ClimbIdleClip` contact data |
| `ClimbSurfaceMapSeedSideCells` | 1 | Columns either side a seed may try |
| `ClimbHandRowLipSearch` | 30 cm | How far below the idle hands the hand row looks for an edge |
| `ClimbHandWindowHalfWidth` | 35 cm | The hand row's cells within this of the body count as holds |
| `ClimbHandRowMinCells` / `…ToMove` | 1 / 2 | Grab and stay / move |
| `MaxWallTiltFromVerticalDegrees` | 40° | The body's overhang limit (and the mantle's strict face rule) |
| `ClimbSurfaceCeilingDegrees` | 80° | A sample facing down more than this is no hold |
| `ClimbFitSkin` | 3 cm | Shrinks grab, stride and mantle-up fit tests and reserves clearance over protrusions. [Mantle down](mantle.md#mantle-down) uses its own corridor radius. |
| `ClimbWallStandoff` | 0 = the walking radius | The one standoff: target gap from the capsule centre to the frame's plane (about 38 cm puts the body where these clips have the wall) |
| `ClimbCapsuleRadius` | 25 cm | The capsule's radius in any climb mode; 0 = keep the walking radius |
| `ClimbCapsuleHalfHeight` | 0 = the walking half height | The capsule's half height in any climb mode (the torso) |
| `ClimbCapsuleVerticalOffset` | 0 cm | Moves the climb capsule up its axis onto the torso; clamped inside the walking capsule's span |
| `ClimbVisualEaseHalfLife` | 0.08 s | Root ease: how fast the mesh and the camera catch up with a hidden capsule jump; 0 = off |
| `bClimbCameraKeepsWalkingHeight` | off | On = the camera boom stays at the walking body's centre while the capsule carries its offset |
| `bClimbFrameShapeNormals` | on | Frame and move-direction normals from the map's shape; off = the traced normals |
| `ClimbFrameStripHalfWidth` | 0 cm | Strip width either side of the body's column |
| `ClimbFrameNormalSmoothingSpeed` | 20 /s | Frame normal smoothing; 0 = raw |
| `ClimbSampleReach` | 70 cm | The hand-row probe's reach while climbing with no frame to build in. The grab's probe uses the derived reach (§4) |
| `MinHorizontalDegreesToStartClimbing` | 25° | Facing tolerance of the holds' wall at the grab |
| `ClimbEnterIntoWallDot` | 0.5 | Push into the wall needed to grab |
| `bRequireAirborneToGrab` | on | Grab only from the air |
| `ClimbReentryCooldownSeconds` | 0.3 s | No re-grab right after leaving |
| `ClimbEntryContactGap` | 10 cm | The grab fires inside this gap, whatever the approach speed |
| `ClimbEntryLeadTime` | 0.15 s | …or this long before contact at the approach speed |
| `ClimbEntryMaxGap` | 40 cm | …but never farther out than this |
| `ClimbEntryMinApproachSpeed` / `MaxApproachSpeed` | 150 / 0 cm/s | The grab's approach speed into the wall (0 = no cap) |
| `ClimbEntryArriveTolerance` | 1 cm | "At the standoff" |
| `ClimbEntryPoseCurveName` / `ClimbEntryIKPoseWeight` | `Stance_HandL` / 0.67 | The limb IK arms once the climb branch is this far blended in |
| `ClimbEntryIKDelay` | 0.2 s | Fallback wait without the pose curve |
| `ClimbEntryInputDeadZone` | 0.4 s | The stick is ignored this long after the grab |
| `ClimbEntryMaxDuration` | 1 s | Arm the IK anyway after this |
| `ClimbIntoWallSpeed` (mode) | 40 cm/s | Standoff correction speed |

## Debug
- **`game.climbing.DebugClimbMove`:**
  - **The grab's predicted capsule** (at the climb pose): gray = waiting for the body, green = the grab fires, red = arrived but it doesn't fit.
  - **The grab's gap:** a line from the capsule's nearer axis end to the frame's plane, yellow while waiting and green once fired, labelled `gap 31 / fires at 22`.
  - **The entry label** (orange, over the head), for example `climb entry: 12 cm to the wall | limb IK waits: Stance_HandL 0.41 / 0.67 | stick in 0.25 s`.
  - **Logs:** `[ClimbSurface] the climb can't hold: …` (why the climb dropped), `[ClimbEntry] timed out …`, `[ClimbCapsule] out of the climb: … pushed out N cm (up +N), eased` and `[ClimbCapsule] … keeping the climb size until it does`.
- **`game.climbing.DebugShake`** (off): one log line per tick while climbing.
  - It logs the body's move (toward the wall, sideways, up) and turn in the climb frame, and how far the frame turned and moved.
  - It also logs the standoff error, the clip's speed, the stick, the stride check and the map's seed column.
  - A jitter shows as a value that flips sign tick to tick. That's how the faceted cylinder was found.
- **`game.climbing.DebugSurfaceMap`:** the map itself (see [Surface warp](surface-warp.md#debug)), plus:
  - **The grab probe's miss:** an orange line, the body column's trace at hold height out to its reach. The map isn't drawn when nothing is found.
  - **Row labels:**
    - the hand row: `hand row (idle clip, on a lip 12 cm below): 3 hold(s)`, white or red;
    - the feet row: `feet row (idle clip): braced` (white) or `hanging` (orange).
  - **The strip's samples:** white dots, bigger = more coverage.
  - **The frame arrow**, from its point:
    - white = the surface under the body;
    - orange = the strip's surface (nothing under the body);
    - red = a lean the body can't climb at.
    - Its label gives the lean from vertical: + is a slab, − an overhang.

## Further reading: body swing (for the planned pendulum entry)

For the existing ceiling implementation, see [Body swing physics](swing-body-physics.md). The notes below explore how a swing could work during a fast grab.

A fast grab will catch with the **hands first**. The lower body hangs and swings about the hands, and the legs grab once the swing settles: sideways at a high sideways speed, or at a ledge, where the legs stay hanging. Physically the body is a pendulum pivoting at the hands, so a natural settle is slow:

```
T = 2π·√(L / g)                       L ≈ hands → centre of mass ≈ 1 m   →   T ≈ 2 s per swing
θ(t) ≈ θ₀ · e^(−ζ·ω·t) · cos(ω·t)     ω = √(g / L), ζ = damping ratio (< 1 swings, 1 = no overshoot)
```

- **The time problem:** a few undamped swings take several seconds, which is long for gameplay. Games damp hard or cheat; Marvel's Spider-Man shortens the web near the ground to keep momentum.
- **The cheap, controllable version:** an under-damped spring on the swing angle, tuned by a half-life instead of real mass and length (Holden's spring article, below).
- **Where it plugs in:** the grab's trigger only decides *when* (contact or time-to-contact). The swing is a *how*: it belongs to the entry phase (§6), keyed off the incoming velocity, which the climb mode already splits into into-wall and along-wall parts.
  - The along-wall clamp and brake at entry is the part a swing replaces.
  - The hand-row probe is hands-only, and the frame falls back to the hand row's surface where the feet row misses, so a ledge still triggers.
  - The grab's fit test checks the brace pose; a swing entry would test a hang pose (the body below the hands) at that one call site.

**Swinging in games**
- [Concrete Jungle Gym: Building Traversal in Marvel's Spider-Man](https://gdcvault.com/play/1026422/Concrete-Jungle-Gym-Building-Traversal) (GDC 2019), and its sequel talk [Higher, Faster, Farther](https://gdcvault.com/play/1034327/Higher-Faster-Farther-Evolving-Traversal) (GDC 2024).
- [Classic Game Design Postmortem: Swinging](https://gdcvault.com/play/1025725/Classic-Game-Design-Postmortem-Swinging) (Spider-Man 2, Jamie Fristrom).
- [How Marvel's Spider-Man twists physics](https://www.popsci.com/marvels-spider-man-ps4-playstation-swinging-physics/): the team started from textbook pendulum motion; the sideways force was the hard part.
- [Deep dive: physics-based animation in Gibbon: Beyond the Trees](https://www.gamedeveloper.com/programming/deep-dive-physics-based-animation-in-gibbon-beyond-the-trees): a body swinging under its hands, the closest match to this entry.

**Climbing systems**
- [Animation and Player Control in Uncharted 1 and 2](https://gdcvault.com/play/1012451/Animation-and-Player-Control-in) (GDC Vault).
- [Naughty Dog on Uncharted 4's climbing evolution](https://blog.playstation.com/2022/10/18/naughty-dog-breaks-down-uncharted-4s-climbing-evolution-as-uncharted-legacy-of-thieves-collection-launches-on-pc-this-week/).
- [Player traversal in Horizon Zero Dawn](https://www2.slideshare.net/guerrillagames/player-traversal-mechanics-in-the-vast-world-of-horizon-zero-dawn) (slides).
- [Computational climbing for physics-based characters](https://www.cs.mcgill.ca/~sandre17/climbing/) (McGill).

**Techniques (Unreal and code)**
- [Using kinematic bodies with simulated parents](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-kinematic-bodies-with-simulated-parents-in-unreal-engine): arms stay animated while the body reacts to physics, e.g. a hanging idle.
- [Spring-It-On: the game developer's spring-roll-call](https://theorangeduck.com/page/spring-roll-call) (Daniel Holden): damping ratio, half-life, under-damped springs.
- [Grappling hook as a pendulum in Unreal](https://coolasjake.github.io/projects/unreal-engine-grappling-hook.html).

**Animation craft**
- [Animation Mentor: hang and climb](https://www.animationmentor.com/?p=101165): the starting hang and the leg swing that builds momentum.
- [Blender Studio: drag and follow-through on a pendulum rig](https://studio.blender.org/training/animation-fundamentals/5d69abe2bdd59b8da08f9f89).

**Real climbers**
- [Idiosyncratic control of the centre of mass in expert climbers](https://pubmed.ncbi.nlm.nih.gov/21917019/): experts showed larger, systematic centre-of-mass oscillations than controls.
- [Two-handed dyno kinematics on an overhanging wall](https://dc.ewu.edu/theses/719) (thesis).
