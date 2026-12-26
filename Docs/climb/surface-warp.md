# Climbing — Surface map & warp

The climb clips are authored on a **flat wall**, so on a curved wall the pose floats (convex) or sinks in (concave). On a 75 cm-radius cylinder the gap grows as ~u²/2R, so a hand 60 cm out floats ~30 cm off the surface. The fix has two halves. Every climbing tick the component **marches a small grid over the real surface** (the surface map). A Control Rig pose layer, **Climb Surface Warp**, then moves each limb of the clip's flat pose onto that grid, before the stance IK:

```
warped = S(u, v) + h·n(u, v)
```

The clip's flat `(u, v)` become **distances along the surface**. Its clearance `h` is kept, measured along the local normal `n`. The map is also the climb's **single description of the wall**: the climb frame, the grab / stay / move gates, the stride check and the corner probe all read it ([Grab & hold](climb-enter-detection.md)). Part of the [Climbing docs](README.md).

## Pipeline
```
component (pre-sim):  march the surface map (hand row → feet row → flood) → climb frame (rebase) → gates, stride check
                      → pins through the map, leash on the map → corner probes (their ball from the hand seed)
rig (anim):           input pose → weight shift → Climb Surface Warp → Climb Limb IK (stance curve)
```
- The stance curve stays a pure IK weight, and the [Climb Limb IK](limb-ik.md) node is unchanged.
- The stance IK only reaches the surface ~0.2 s before contact, which is why the swing itself has to be warped.

## The surface map

![Marched surface map on a cylinder, top view: one start cell traced straight into the wall, the rest stepped one spacing along the surface; right, one march step](images/surface-map.svg)

### 1. What it records
- **Flat frame** (world space): this is how the clip's pose is read.
  - `Origin` = the capsule centre projected onto the plane.
  - `Up` = gravity flattened onto the plane; `Right` = the climber's right (`Normal × Up`); `Normal` = out of the wall.
  - Built in the frame the climb had last tick (or the grab's holds). Then **rebased** onto this tick's climb frame (`Rebase`): the cells and their `(s, t)` stay, and the small turn between the two frames moves `(s, t)` only to second order.
- **Grid:** `Columns × Rows` cells over `[Min, Max]` in **surface coordinates `(s, t)`**, in cm **along the surface**. Row 0 is the lowest.
- **Its shape while climbing** (`MakeClimbMapShape`): the base grid (`ClimbSurfaceMapHalfWidth`, `Bottom` / `Top`) set the spacing, and each tick whole cells are added or dropped round it from the stick and the limbs' holds. The map is built round the body every tick, so it only needs the next strike's holds, not a whole stride ahead:
  - **toward the stick:** `ClimbSurfaceMapMoveLead` (70 cm) past the holds it heads for (times the push's part on that axis): the hands' going up, the feet's going down, the outermost limb's sideways. Where no limb holds yet, the idle clip's hand and feet rows stand in;
  - **each side otherwise:** the corner arming, the hand window or the planted limbs, plus a cell;
  - **between the hand and foot rows and beyond them**, traces cover the body’s path plus the frame strip and one cell on either side. During braced movement with surface warp enabled, the band also covers the hand window (`ClimbHandWindowHalfWidth`) on both sides of the body. This keeps a swinging wrist from snapping between untraced cells above the hand row.
  - The corner and mantle probes trace on their own (the corner's ball only starts from the map's seed): the map doesn't reach out for them.
- **Per cell:**
  - `bValid`, plus the world `Point` and `Normal` of the surface;
  - its **class**, as data: `bTouchable` (a hand or a foot may touch it: not a ceiling) and `UpDot` (its lean);
  - `bFromFeetSeed`: marched from the feet seed, because the hands' march couldn't reach it.
- **Seeds:**
  - `HandRow` / `FeetRow` (the seed rows);
  - `StartCell` (the hand seed) and `FeetSeedCell` (none = the body hangs);
  - `HandRowDrop`: how far below the idle hands the lip search found the hold.
- **Empty cells:** a hole, past an edge or a corner, or a surface turned side-on to the frame (a ledge's top above a wall).

### 2. The map, marched over the surface
- **Two seed rows, the hands first** (`FClimbSurfaceMap::BuildFromSeedRows`; heights and the lip search in [Grab & hold](climb-enter-detection.md#1-seed-rows-the-hands-first)).
  - The grid shifts by at most half a cell so that one column runs through the body and one row through the hand height.
  - **A seed trace** runs along `−Normal`, from `FrontReach` in front of the plane to `BackReach` behind it. It tries the body's column, then ±1, and so on. It counts only on a surface a hand may touch that faces the climber (normal · plane normal > 0.3).
  - The seed keeps its plane `(u, v)` as its `(s, t)`.
- **Order:**
  1. The hand row is marched left and right.
  2. The feet row is traced, marched sideways, and set aside.
  3. Every column is marched up and down from the hand row, through the feet row to the bottom, then a sideways fill covers columns whose hand-row cell was a hole.
  4. The feet row's cells come back where the hands left them empty. They flood up and down into empty cells only, stopping where they meet the hands' cells, then get their own sideways fill.
  - Why the hands own the map: one seed sets one `(s, t)` across a continuous wall. Two marches meeting mid-wall would disagree by the extra length of a vertically curved surface.
- **Axes on the surface:** at each cell, `Right` and `Up` are turned by the minimal rotation from the plane normal to the cell's normal (`TangentsAt`). Around a vertical cylinder, `Right` wraps around it and `Up` stays up.
- **One step** (length `L` = one cell spacing):
  1. Lift `¼ L` off the surface.
  2. Step `L` along the tangent. If the surface rises into the step (a concave curve or a hold), climb onto it and carry on with what's left.
  3. Trace down along the normal. A miss means a hole or a sharp edge.
  4. On a convex curve the landing is farther than `L` (the drop adds to the chord). If the chord is over `1.05 L`, pull it back to `L` and drop again.
- **Where a march stops: geometry only.**
  - two empty cells in a row (it steps over one);
  - a cell turned past side-on to the frame (normal · plane normal ≤ 0), so the map stays a height field over its frame;
  - a turn sharper than `ClimbSurfaceMapMaxTurnPerCell`: an inner corner or a tight bend, which is the corner turn's ground.
  - A sharp outer edge is never crossed: its far side runs parallel to the down trace.
- **Not a stop: the lean.** A walkable patch, a hold's top or a band of overhang is recorded with its class, and the march carries on. Whether the climb can go there is the owner's call: the per-sample and body rules in [Grab & hold](climb-enter-detection.md#2-per-sample-vs-the-body-two-rules).
- **Turn per cell** ≈ spacing / R: about 18° for a 23 cm spacing on a 75 cm radius. So the map's own turn limit draws the line between a curve the climb follows and a corner it turns.
- **Cost:** ~2 line traces per cell per climbing tick (~130). Line traces, not spheres: a sphere's first contact on a curve is off its centre line.
  - Off the wall, the grab probe builds the **hand row only**: 1–3 traces in open air, about 13 facing a wall. The full map is built only for a grab candidate.
- **World space, not mesh space:** the movement update moves the body after the map is built, so consumers convert with the transform they actually render with.
- Mantling or turning a corner keeps the last map while the warp fades, then drops it.

### 3. Who reads it
The map **describes**; each reader decides for itself.

| Reader | Reads |
|---|---|
| Grab, stay, move ([Grab & hold](climb-enter-detection.md)) | The hand row's holds (`CountHandRowCells` in the hand window) |
| The climb frame | The body strip's coverage-weighted shape normals (`SampleShapeNormal`), the surface under the body |
| The move direction ([Locomotion](climb-locomotion.md#move-direction-along-the-surface)) | The surface's shape normal a little ahead |
| The stride check ([Locomotion](climb-locomotion.md#stride-check)) | The next hold (`FindSurface`), the destination strip |
| The corner probe ([Corner turns](corner-turns.md)) | The hand seed (`StartCell`): where its rolling ball starts; the ball rolls on its own sweeps |
| The warp, the pins, the leash (below) | `Sample`, `FindSurface`, `Locate`, the reach searches |

**Retired: the 3×5 coverage grid.** Until 2026-11-28 a separate grid of 15 traces (plus a sweep) decided the climb and produced one averaged, smoothed "dominant plane", while the map only described the surface for the pose. Making the map the single source fixed four problems:
- the plane lagged on curves (smoothed at 10/s, about six ticks behind);
- its consistency gate dropped the climb at 35–60° bends the map marches across;
- it had no lookahead for the move direction;
- two descriptions of one wall could disagree.

### 4. Querying it
- `GetClimbSurfaceMap()` on the component; `ClimbSurfaceMap` is also `BlueprintReadOnly` for the AnimBP.
- `Sample(s, t)` returns a point, a normal and a coverage value:
  - bilinear over the four surrounding cells;
  - a missing corner is extended from the valid ones along their tangents, so a point next to a hole stays at its `(s, t)`;
  - past the grid it carries on flat along the edge's tangent;
  - `coverage` = how much real surface is around. Valid cells count, and so do one-cell holes the march stepped over. It's 1 on the wall, falling to 0 one cell past the last valid cell;
  - **on the surface** = coverage ≥ 0.5 (`IsOnSurface`): the wall's edge is taken halfway between the last valid cell and the first empty one;
  - false only with no valid corner.
- `SampleShapeNormal(s, t)` returns the normal from the map's **shape**: the cross product of the points one cell up and down and one cell to either side.
  - A traced normal on a faceted mesh stays put across a facet and jumps at its edge; this one turns smoothly. On a circle, the chord's perpendicular is the true radial direction.
  - The climb frame and the move direction use it. Holds keep the traced normal.
- `FindSurface(s, t)` returns the point itself when it's on the surface. Otherwise it returns the nearest on-surface spot within `SnapRadius` (a ring of directions, refined) and its distance. None = a void.
- `Locate(world)` returns the `(s, t)` of the surface point nearest a world point: the nearest cell, then refined on the tangent plane. Use it for points **on** the surface (pins, the body). `ToUV` is only for the clip's flat pose.
- `CountHandRowCells(HalfWidth)` returns the hand row's touchable cells within `HalfWidth` of the body: the holds (and, optionally, their average point and normal).
- **Reach searches.** A spot = the surface at `(s, t)` plus a height along its normal. It qualifies when it's on the surface and within reach of a root.
  - `FindNearestInReach`: any direction (a ring of 16, then refined). Used by the warp's reach rule and the leash fallback.
  - `FindAlongLineInReach`: only along one line, either way. Used by the leash's drag along the clip's line.
- Code: `RogueClimbSurfaceMap.h/.cpp`, a plain struct with no component dependency. The owner passes the line trace and the per-sample rule (`FClimbSurfaceMapHit`).

## The warp

![The warp of one point, top view: the clip's hand P at flat (u, v, h) moves to the surface point S found u cm along the surface, then out along its normal n by h](images/surface-warp-formula.svg)

| Term | Meaning | Comes from |
|---|---|---|
| `P` | The clip's hand / foot this frame: `Origin + u·Right + v·Up + h·N` | The incoming pose |
| `u`, `v` | `P` along the flat wall from `Origin`: `(P − Origin)·Right`, `·Up` | The clip |
| `h` | `P`'s clearance off the flat wall: `(P − Origin)·N` | The clip |
| `S(u, v)` | The surface point `u` cm right and `v` cm up **along the surface** | Surface map, blended from 4 cells |
| `n(u, v)` | The surface normal there | Surface map, blended from 4 cells |

- **Result:** the clip's distances and clearance, measured on the live surface.
  - A hand 60 cm right of the body lands 60 cm around a cylinder, not 60 cm across and then dropped onto it.
  - Flat wall on the plane: `S = Origin + u·Right + v·Up` and `n = N`, so `warped = P`.
- **Rotation:** the hand / foot also turns by the minimal rotation from `N` to `n`, on top of the clip's rotation.
- **During the swing:** `u, v, h` come from the clip every frame, so the lift, arc and set-down keep the clip's timing and height, measured from the curve.

### Past the wall's edge: snap, then fade
- **On the surface:** warped fully.
- **Past the edge:** moved onto the nearest surface within `SnapRadius` (`ClimbSurfaceMapSnapCells`, 1 cell ≈ 24 cm). It's warped fully up to half that radius, then blended back toward the clip's flat pose as that surface gets farther:

```
weight = 1 − smoothstep(½·SnapRadius, SnapRadius, distance to the surface)
warped = lerp(flat, warped, weight)        (the rotation the same way)
```

- **Beyond the radius** (a foot dangling over a void): not warped at all, so the clip's or hang anim's pose stays.
- *Why:* the reach rule used to hunt a whole leg-length for surface. A dangling foot was dragged up to the wall and its knee folded: the hang cramp.

## The limb

![One limb, top view: the shoulder stays fixed, the hand is warped and turned, the elbow is solved with the same bone lengths; the reach rule slides an out-of-reach hand back along the surface](images/surface-warp-limb.svg)

| Joint | What happens |
|---|---|
| Shoulder / hip (`ItemA`) | Position fixed; only rotates to aim at the solved joint |
| Hand / foot (`EffectorItem`) | Warped by the formula, and turned from `N` to `n` |
| Elbow / knee (`ItemB`) | Solved: analytic two-bone, the skeleton's bone lengths, the clip's bend side (learned hinge, swivel 0), never tighter than `MinMidAngle` |
| Fingers / toes | Follow the hand / foot rigidly |
| Pelvis, spine, head | Untouched (the weight shift still applies) |

- **Bone lengths never change.**
- The elbow / knee isn't warped too: it sits farther off the wall, so it would move by a different amount and the bones would stretch.

## Reach rule
- **One limit for everything:** the component's leash limit, published per limb on `FClimbLimbPin::Reach`. The leash and the pins use the same number (see [Stopping well](idle-retreat.md), layer 5).
  - It's measured to the **contact point** (palm socket / ball): `Reach.ContactBone` + `Reach.ContactOffset`.
  - If the clip's own distance is farther, it's kept. Only distance the warp adds is undone, so a flat wall is never pulled in.
- A warped contact past the limit moves to the **nearest on-surface spot in reach**, keeping its clearance.
  - The search starts from the snapped spot and only crosses surface: it undoes distance the warp added and never hunts for surface. Finding surface is the snap's job, within `SnapRadius`.
  - The nearest spot, not "straight toward the shoulder": that would also pull a hold above the shoulder **down** when the extra distance came from a sideways curve.
- If nothing qualifies, the snapped spot is used and the limb straightens toward it.

## Pins and leash through the map
- **Pins:** each baked hold is warped the same way (`ResolvePlantTarget`), then confirmed by a trace along the **local** normal. The hold must be a surface a hand or foot may touch (`IsTouchableSurface`: not a ceiling).
  - Reach limit = max(the leash limit - the span at `LimbLeashMaxMidAngle` -, the clip's own hold distance).
  - Covers the climb, the idle-retreat grips and clip-switch re-grips, so the warped swing and its pin land close together.
  - A hold over a void (no surface within the snap radius) keeps the clip's flat spot, and its trace along the plane normal decides.
- **Leash:** a held pin is found on the map with `Locate`, then dragged along it (see [Stopping well](idle-retreat.md), layer 5).
  - The clip's line has the same `(s, t)` direction everywhere on the map, so a sideways line stays sideways around a cylinder.

## Rig wiring
- One **Climb Surface Warp** per limb, with the same `ItemA` / `ItemB` / `EffectorItem` and axes as that limb's Climb Limb IK.
- `SurfaceMap` ← the component's `ClimbSurfaceMap` (world space; the node converts it with this frame's transform).
- `Weight` ← that limb's pin's `WarpWeight`: the climb's warp weight, faded out while that foot hangs ([Hang](hang.md#a-hanging-foot-lets-go)). For hands it equals `ClimbSurfaceWarpWeight`.
- `Reach` ← that limb's pin's `Reach` (e.g. `LeftHandPin.Reach`).
- The Climb Limb IK reads the warped pose as its incoming pose: stance 0 = the warped pose, stance 1 = the pin.

## Settings
| Setting | Where | Default | Meaning |
|---|---|---|---|
| `ClimbSurfaceMapColumns` × `Rows` | Component | 7 × 9 | Cells |
| `ClimbSurfaceMapHalfWidth` | Component | 70 cm | Along the surface, to each side of the body |
| `ClimbSurfaceMapBottom` / `Top` | Component | −110 / +90 cm | Along the surface, the wall's up. Keep both seed rows inside (a row outside is traced at the edge row, logged once) |
| `ClimbSurfaceMapMoveLead` | Component | 70 cm | How far past the limbs' holds the map reaches toward the stick; the stride check reads no farther ahead |
| `ClimbSurfaceMapFrontReach` / `BackReach` | Component | 40 / 80 cm | Seed traces, in front of / behind the plane (the grab probe: 0 / its derived reach, [Grab](climb-enter-detection.md#4-grab-off-the-wall); the frameless probe while climbing: 0 / `ClimbSampleReach`) |
| `ClimbSurfaceMapMaxTurnPerCell` | Component | 50° | Sharper = an edge or corner: the march stops |
| `ClimbSurfaceMapSnapCells` | Component | 1 cell | Snap radius past the wall's edge; the warp fades out from half of it |
| Seed rows, the lip search, the frame | Component | | See [Grab & hold](climb-enter-detection.md#settings) |
| `bPlacePinsThroughSurfaceMap` | Component | on | Warp the pins |
| `bClimbSurfaceWarp` | Component | on | Off = `ClimbSurfaceWarpWeight` 0 |
| `ClimbSurfaceWarpBlendSpeed` | Component | 8 /s | Weight ease in / out |
| `MinMidAngle` | Node | 30° | Tightest elbow / knee fold |
| `HingeAxis`, `bLearnHingeAxis` | Node | learn | As in Climb Limb IK |

## Debug
- `game.climbing.DebugSurfaceMap` (off by default; under the master `game.climbing.DebugDraw`):
  - **Wireframe** (its colour = the seed it was marched from): **teal** = the hand seed; **olive** = the feet seed (past a ledge or a gap). The seed rows' own segments are drawn thicker.
  - **Cell dots** carry the cell's class: the wireframe colour for a wall, **sky blue** = a walkable lean, **pink** = a ceiling (not touchable). Both are recorded, not stops.
  - **Orange** / **blue** lines = a cell's flat-wall spot → the cell, when the cell sits behind / in front of the flat wall (around a curve it also slides sideways).
  - **Red** dot = an empty cell, drawn at its flat-wall spot.
  - **Grey** = the grid laid flat on the plane, plus a readout: `surface map N/M cells, gap to the flat wall …`, or `no hold at the hand row`.
  - **White rings** = the hand seed (the start cell) and the feet seed.
  - **Row labels:** `hand row (idle clip, on a lip 12 cm below): 2 hold(s)` and `feet row (idle clip): braced / hanging`. They say `fallback height` without `ClimbIdleClip` contact data.
  - **The frame:**
    - **white** strip samples (bigger = more coverage);
    - the frame arrow (white / orange / red, with its lean): see [Grab & hold](climb-enter-detection.md#debug);
    - **light yellow** = where the move direction was read (a dot ahead on the surface) and the direction moved.
  - **Purple** = a pin's flat-wall hold → its warped spot.
  - Everything but the purple pin is drawn 2 cm off the surface (`ClimbSurfaceMapDrawLift`): each cell along its own normal, the flat-wall draws along the plane normal. A line between two cells is a chord, so without the lift it passes inside a convex curve (by spacing² / 8R, ~1 cm on a 75 cm radius) or through a bump between cells. The gap readout is measured unlifted.
- Node `DebugSettings`: **cyan** = flat → warped hand / foot; **orange** = the reach rule kicked in; fading toward **grey** as the warp fades past the wall's edge. `bDrawSurfaceMap` points are lifted by `SurfaceMapLift` (2 cm) the same way. In PIE this needs `ControlRig.EnableDrawInterfaceInGame 1`.
- Node outputs: `Shift` (cm moved), `bReachLimited`, and `SurfaceWeight` (1 = on the wall, 0 = over a void, untouched).

## Limits & next
- Holds and lips smaller than a cell are invisible to the swing (the pin's trace still finds them).
- On a doubly curved surface (a sphere) the grid can't keep every spacing exact; rows and columns are exact, diagonals drift.
- The hand seed moves with the body (another seed column, the lip search), and the grid sits up to half a cell off its nominal spot to line up with the hand height. So `(s, t)` can shift slightly on a curve.
- Corners stay with the corner-turn system; the map only gives its ball the hand seed to start from.
- While the weight fades in / out, the clearance is a blend.
- Keep `LimbReachSoftStartMidAngle` ≥ `LimbLeashMaxMidAngle`, or the reach cap bends held limbs toward the shoulder.
- Holds land closer to the body on convex walls, so the body can outpace a planted limb. The leash and re-grip handle it; a curvature-aware stride is the next lever.
- **Optional:** give the [limb solver](limb-ik.md#next)'s wall check the real surface instead of the flat climb frame.
  - Only worth it if knees / elbows clip into concave or bumpy walls, or splay near a cylinder's sides.
  - The bend itself stays the clip's.
  - Cheapest form: each limb gets the map's tangent plane near its knee / elbow.
