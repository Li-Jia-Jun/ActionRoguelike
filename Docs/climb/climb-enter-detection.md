# Climbing — Grab, hold & the climb frame

Climbing needs one stable answer about the wall each tick: *can the hands hold here, and which way does the body face?* The [surface map](surface-warp.md) answers both. It grows from two **seed rows**, the hands first. The hand row's holds decide whether the climber can grab, stay on and move. The **climb frame** is a point and a normal that the capsule is held against and turned to, and it comes from the map too:

```
holds        = hand-row cells within ±ClimbHandWindowHalfWidth that a hand may touch
grab / stay  : holds ≥ ClimbHandRowMinCells       and  the frame's lean is climbable
move         : holds ≥ ClimbHandRowMinCellsToMove
frame normal = normalize( Σ coverage_i · n_i )      down the body strip, feet row → hand row; n_i from the map's shape
frame point  = the surface under the body           (the strip's surface where there's none)
v_in         = clamp((gap − standoff) / dt, ±ClimbIntoWallSpeed)
capsule      = ClimbCapsuleRadius thin in any climb mode, held one standoff (ClimbWallStandoff) off the frame's plane
```

There's no separate detection grid or sweep. The off-wall grab is a cheap **hand-row probe**, which is the map's first stage on its own. Part of the [Climbing docs](README.md).

![Grab, hold and the climb frame: side view with the idle hand height missing over a lip, the lip search stepping down until the hand row holds the edge, the feet row, the hands' march down the face, the strip samples, the frame point and normal and the standoff; front view of the map with the hand row and its hand window, the feet row, the strip down the body column and an edge where the hand row ends](images/climb-frame.svg)

## Per tick (pre-sim)
```
RefreshClimbSurface (map → frame → gates) → RefreshClimbEntry → RefreshClimbStrideCheck → … → RefreshLimbPins → RefreshCornerProbes
```

## 1. Seed rows: the hands first
- **Heights** (`GetClimbSeedRowHeights`):
  - The hand row's height is the average of `ClimbIdleClip`'s two baked hand holds; the feet row's is the average of its two foot holds.
  - Both are measured from the capsule centre along the **capsule's** up. This is static data that rides the body, not the live pose (which depends on the very decisions these rows drive).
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
| **Touchable** (`IsTouchableSurface`) | One sample: a seed, a hand or foot hold, a stride's predicted hold | Not a ceiling: `n·Up ≥ −sin(ClimbSurfaceCeilingDegrees)` (80°) |
| **Climbable lean** (`IsClimbableLean`) | The body: the climb frame, a stride's destination frame, a corner's new face | Not a walkable slab (`n·Up < MantleMinWalkableDot`, 0.7) **and** overhangs no more than `MaxWallTiltFromVerticalDegrees` (40°) |
| **Strict face** (`IsSurfaceClimbable`) | The mantle probes only | Leans ≤ 40° either way **and** isn't walkable |

- **Why split:** a steep facet, the top of a hold or a band of overhang shouldn't end a wall. The body's lean is judged once, on the frame.
  - Before the split, a scale-2 cylinder lying sideways in a wall couldn't be climbed: single cells around it lean past 40°, but the body's strip never does.
- Keep the walkable slope (0.7 ≈ 44°) above the overhang limit's sine (sin 40° ≈ 0.64). A frame that turns walkable hands off to walking rather than counting as a wall.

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
1. **Allowed:**
   - airborne, if `bRequireAirborneToGrab`;
   - not within `ClimbReentryCooldownSeconds` (0.3 s) of the last climb;
   - not in a climb-family mode (mantle, corner turn).
2. **The hand-row probe:** the map's hand row only, built in a frame facing the capsule's flattened forward. Its seed traces run from the capsule centre to `ClimbSampleReach` (70 cm) ahead. That's 1–3 traces in open air and about 13 facing a wall.
   - `ClimbSampleReach` is how far from the wall a grab starts. Too far, and the brace pose blends in while the body is still flying at the wall: 150 cm felt floaty in testing, 60 cm felt right.
3. **A candidate** needs all three:
   - holds ≥ `ClimbHandRowMinCells`;
   - the holds' wall faces the climber within `MinHorizontalDegreesToStartClimbing` (25°, horizontal);
   - the stick pushes into it: `dot(intent, −n) ≥ ClimbEnterIntoWallDot` (0.5).
4. **The full map** is built in the holds' frame and the frame is taken from it. The frame's lean must be climbable, and the holds must still pass.
5. **Fit:** the **climb capsule** (`ClimbCapsuleRadius`) at its climb pose (moved along the frame's normal to the standoff, facing the surface) must fit, shrunk by `ClimbFitSkin` (3 cm).
6. `CanClimbNow()` → `URogueClimbTransition` grabs and starts the [entry phase](#6-the-entry-phase). No grab → the caches are cleared, so a stale frame is never handed over.

## 5. Stay & move (climbing)
- **The build frame:**
  - last tick's climb frame;
  - otherwise the caches a hand-off left (a grab's frame, a corner turn's new face, the mantle down's wall);
  - otherwise a hand-row probe along the capsule's forward.
- **Then:** the full map → the frame → the gates (above).
- **One hold = cling:** the climb mode zeros the along-wall input, and `GetClimbMoveSpeedFraction()` returns 0. The anim holds, and the hang blend collapses to the relaxed dead-hang idle.
- **Can't hold → Falling:** a jump, or `CanClimbNow()` false. That means no wall at the hand row, the hand row lost its holds, or the frame overhangs past the limit. A frame that turns walkable hands off to walking. At a lip, the [mantle](mantle.md) catches it first.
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
climb capsule = ClimbCapsuleRadius (25 cm) in any climb mode    collision, and every climb fit test
walking size  = the capsule as authored                         fits that end standing (the mantle-up landing)
```

- **One standoff** (`GetClimbStandoff`) is used by:
  - the climb mode's contact;
  - the grab's pose and the entry's arrival;
  - the stride check's destination;
  - the corner probe and its poses, and the predicted pins' clip corner;
  - the mantle-down hang.

  Set it to where the clips have the wall (about 38 cm for these clips) to hold the body at its authored distance.
- **The climb capsule** (`RefreshClimbCapsuleSize`, in pre-sim) applies as soon as any climb mode starts: climbing, mantles, corner turns. Shrinking never collides.
  - It grows back to the walking radius once out of them, but **only where the walking capsule fits**. When the body lets go it may still be up against the wall. It grows as soon as the body has moved clear, and logs `[ClimbCapsule] … keeping the climb radius until it does` once meanwhile.
  - The half height stays as authored, because it places the mesh.
- **Thinner than the standoff, it sits clear of a flat wall** (20 cm with the defaults). There's no grinding or snagging, and `ClimbFitSkin` matters less.
- **Hits are unaffected.** Projectiles hit the mesh's physics asset: on the `Projectile` channel the capsule's `Pawn` profile ignores them and `CharacterMesh` blocks them. So the hit result names the bone, which is what a one-hand lose-grip reaction needs.
- **The mantle probes keep the walking size:** their distances are measured from a standing body, and the landing ends standing.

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
| `ClimbFitSkin` | 3 cm | Shrink of the climb's fit tests (the corner turn's poses test the real capsule) |
| `ClimbWallStandoff` | 0 = the walking radius | The one standoff: target gap from the capsule centre to the frame's plane (about 38 cm puts the body where these clips have the wall) |
| `ClimbCapsuleRadius` | 25 cm | The capsule's radius in any climb mode; 0 = keep the walking radius |
| `bClimbFrameShapeNormals` | on | Frame and move-direction normals from the map's shape; off = the traced normals |
| `ClimbFrameStripHalfWidth` | 0 cm | Strip width either side of the body's column |
| `ClimbFrameNormalSmoothingSpeed` | 20 /s | Frame normal smoothing; 0 = raw |
| `ClimbSampleReach` | 70 cm | How far ahead the grab probe looks (60 felt right in testing) |
| `MinHorizontalDegreesToStartClimbing` | 25° | Facing tolerance of the holds' wall at the grab |
| `ClimbEnterIntoWallDot` | 0.5 | Push into the wall needed to grab |
| `bRequireAirborneToGrab` | on | Grab only from the air |
| `ClimbReentryCooldownSeconds` | 0.3 s | No re-grab right after leaving |
| `ClimbEntryMinApproachSpeed` / `MaxApproachSpeed` | 150 / 0 cm/s | The grab's approach speed into the wall (0 = no cap) |
| `ClimbEntryArriveTolerance` | 1 cm | "At the standoff" |
| `ClimbEntryPoseCurveName` / `ClimbEntryIKPoseWeight` | `Stance_HandL` / 0.67 | The limb IK arms once the climb branch is this far blended in |
| `ClimbEntryIKDelay` | 0.2 s | Fallback wait without the pose curve |
| `ClimbEntryInputDeadZone` | 0.4 s | The stick is ignored this long after the grab |
| `ClimbEntryMaxDuration` | 1 s | Arm the IK anyway after this |
| `ClimbIntoWallSpeed` (mode) | 40 cm/s | Standoff correction speed |

## Debug
- **`game.climbing.DebugDraw`:**
  - **The grab's fit capsule:** green = fits (the grab is available), red = blocked.
  - **The entry label** (orange, over the head), for example `climb entry: 12 cm to the wall | limb IK waits: Stance_HandL 0.41 / 0.67 | stick in 0.25 s`.
  - **Logs:** `[ClimbSurface] the climb can't hold: …` (why the climb dropped), `[ClimbEntry] timed out …` and `[ClimbCapsule] … keeping the climb radius until it does`.
- **`game.climbing.DebugShake`** (off): one log line per tick while climbing.
  - It logs the body's move (toward the wall, sideways, up) and turn in the climb frame, and how far the frame turned and moved.
  - It also logs the standoff error, the clip's speed, the stick, the stride check and the map's seed column.
  - A jitter shows as a value that flips sign tick to tick. That's how the faceted cylinder was found.
- **`game.climbing.DebugSurfaceMap`:** the map itself (see [Surface warp](surface-warp.md#debug)), plus:
  - **Row labels:**
    - the hand row: `hand row (idle clip, on a lip 12 cm below): 3 hold(s)`, white or red;
    - the feet row: `feet row (idle clip): braced` (white) or `hanging` (orange).
  - **The strip's samples:** white dots, bigger = more coverage.
  - **The frame arrow**, from its point:
    - white = the surface under the body;
    - orange = the strip's surface (nothing under the body);
    - red = a lean the body can't climb at.
    - Its label gives the lean from vertical: + is a slab, − an overhang.
