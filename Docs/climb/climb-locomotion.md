# Climbing — Climb locomotion

The climb clips are **in place** and move in bursts: *reach (body nearly still) → pull (body surges) → reach…*. If the capsule moves at a smooth speed against that rhythm, gripped hands and feet slide on the wall. So **the clip drives the body's speed**. Each move clip carries a `ClimbDistance` curve (cumulative travel along the wall). Because the pose blends several clips, the body blends their **speeds**: each clip's own advance this tick, weighted the way the pose weights it, the way root motion blends. The component also eases the blendspace input itself, in polar terms (direction × push), so a turn walks around the ring of clips instead of cutting through the idle.

```
v_body   = presence · Σ ŵᵢ · ΔDᵢ / dt        ΔDᵢ = Dᵢ(p·Lᵢ) − Dᵢ(p_prev·Lᵢ)    (along-wall magnitude; the direction stays the solver's)
BS input = CircleToSquare(direction · push)  (GetClimbBlendInput; the blendspace's own smoothing is off)
playrate = GetClimbMoveSpeedFraction() · scale
```

A planted contact slides back through the in-place clip exactly as far as the body advances, so they cancel at every instant, not just on average. The **direction** runs along the surface where the body is heading, and each stride is **checked at its destination** before it's taken. Part of the [Climbing docs](README.md).

![Climb locomotion: left, the ClimbDistance curve over one cycle (flat reach, steep pull, a big then a small pulse, the wrap at the loop seam); right, the round stick remapped onto the square blendspace](images/climb-locomotion.svg)

## Pipeline
```
stick → round intent ─┬─ polar ease → CircleToSquare → GetClimbBlendInput ─┬─→ blendspace AXES      (which clips, how much)
                      │                                                     └─→ the same weights ─┐  (GetSamplesFromBlendInput)
                      ├─ min(1, |round|) ──→ blendspace PLAYRATE  (how fast)                       │
                      └─ normalized ───────→ physics DIRECTION    (where: the surface ahead)       │
each clip's ClimbDistance at the clean phase ──→ speed blending ←──────────────────────────────────┘
                                                   → v_body → climb mode: velocity = direction · min(v_body, ClimbMaxSpeed)
the stride check (once per hand swing) ──→ blocked: direction 0, playrate 0 (the body holds still)
```

## The distance curve
- **Authoring:** a monotonic float curve per move clip: 0 at frame 0, rising to the stride at the end. Flat = hold / reach, steep = pull.
- **Bake:** `URogueClimbDistanceBaker` (editor Animation Modifier) builds it from the root-motion sibling's root path, then you hand-tune keys. It also stamps `ClimbMoveWeight` (see [Speed blending](#speed-blending)).
  - `AxisWeights` drops an axis before measuring (e.g. Z, so a vertical bob doesn't add distance).
  - `DistanceScale` trims for no-skate without re-baking.
- **Every move clip needs it.** A clip without it adds no advance, and a climb with no curves at all moves at plain solver speed (push × `ClimbMaxSpeed`), which is a visible tell.
- **What riding the clip buys:**
  - **phase-locked:** the body's pull lands on the clip's pull, with no separate sim phase to drift;
  - **auto-shaped:** the clip's two uneven pulls (big, then ~⅓) are already in the curve;
  - **playrate-proof:** the phase advances by playrate · dt / L, so **playrate is the climb-speed knob** (`scale` = a free multiplier, e.g. 1.5 = 50% faster).

## Speed blending

**Motive.** The obvious read (difference the *blended* `ClimbDistance` between ticks) breaks whenever a weight changes. A blend is a weighted sum, and its derivative has two terms:

```
d/dt Σ wᵢ·Dᵢ  =  Σ wᵢ·Dᵢ'   +   Σ wᵢ'·Dᵢ
                 the clips     the weights changing,
                 moving        times where each counter stands   ← an artifact
```

Speed blending keeps only the first term: each clip's own advance, weighted like the pose. A weight change is a change of **pose**, not of **place**, so it should move the body nowhere.

![Speed blending vs differencing the blend over a re-press: the presence ramps back from 0.35, the blended distance w·D climbs although the clip barely moves, so differencing it surges to ~190 cm/s while speed blending stays at w·D'](images/climb-speed-blending.svg)

### Intuition: odometers, not positions
- `D` is an **odometer**: how far this clip has travelled since its cycle began. It isn't a place on the wall.
- Averaging odometers is meaningless. Shift the weight from a clip reading 40 cm to one reading 10 cm and the average drops 30 cm, though nobody moved. Shift it back and it "travels" 30 cm.
- Root motion blends the right thing: each clip's **delta this frame** (Σ wᵢ · Δrootᵢ), never the delta of a blended position. Speed blending is that, along the wall.
- No skate, by construction: each in-place clip slides its planted contact back at its own `Dᵢ'`. Weighted like the pose, the slide is `Σ wᵢ·Dᵢ'`, which is exactly the body speed, so the two cancel.

### Where the artifact shows
- **Re-press mid-stride** (the figure). One move clip at presence `w`, the centre idle carrying no curve: `d(w·D)/dt = w·D' + D·w'`. Release, then press again before the pose is back at idle: `w` climbs 0.35 → 1 while `D` sits 38% into the stride (~39 cm), so `w·D` gains ~25 cm without the clip moving. Differencing reads that as travel: the body **surges** to ~190 cm/s, even through the reach where the clip holds still.
- **Turning between neighbours** a, b (`w_b = 1 − w_a`, same phase): the artifact is `w_a' · (D_a − D_b)`. The two-wave clips pull at different phases, so `D_a − D_b` is large mid-stride. Turning toward the clip that is further ahead **surges**. Turning toward the one behind goes negative, the `max(0, ·)` clamp stops it, and the body **hitches**.
- **Why locomotion rarely shows it:** root motion blends per-frame deltas, distance matching reads each sequence's own curve, and walk/run cycles share a cadence (sync markers), so `D_a ≈ D_b` anyway.

### The method (`RefreshClimbDistanceSpeed`)
```
p      = ClimbPhase / ClimbMoveWeight                      the clean move phase
ŵᵢ     = wᵢ / Σⱼ wⱼ   over the move clips                  the pose's own blendspace weights
ΔDᵢ    = Dᵢ(p·Lᵢ) − Dᵢ(p_prev·Lᵢ)                          clip i's own advance since last tick
v_body = presence · Σ ŵᵢ · max(0, ΔDᵢ) / dt                presence = the blended ClimbMoveWeight
```
- **Presence = how much of the final pose is move clips.** `ClimbMoveWeight` is a constant 1 on every move clip and absent everywhere else, so its blended value is that share. It covers both kinds of idle:
  - the **centre idle sample** inside the blendspace;
  - the **move → idle state** crossfade outside it, which the blendspace's weights can't see.
- **The same weights as the pose.** With the blendspace's own smoothing off, its weights are a pure function of the input. The component asks the same asset (`ClimbBlendSpace`) for the weights at the input it fed the AnimBP (`GetSamplesFromBlendInput(GetClimbBlendInput())`), so `wᵢ` is the pose's, frame for frame. Samples without `ClimbDistance` (the centre idle) are skipped; `ŵᵢ` renormalizes over the move clips, and presence puts the idle share back.
- **The clean phase.** All samples play at one normalized time `p`. Only the move clips carry `ClimbPhase`, so its blended value is `presence · p`, and dividing gives `p` back, undiluted.
  - **The idle clip must not carry `ClimbPhase`.** If it does, the blended value is `presence · p + (1 − presence) · p_idle`, and the division is wrong. The runtime spots it (the raw value exceeds the presence) and warns once: `[ClimbSpeed] 'ClimbPhase' reads above 'ClimbMoveWeight' - the idle clip still carries 'ClimbPhase'`.
  - The limb pins, the strike commit and the idle retreat plan read this clean phase too (`GetClimbMovePhase`).
- **The phase step.**
  - A drop of more than half a cycle in one tick = the **loop seam**: `ΔDᵢ = (Dᵢ(Lᵢ) − Dᵢ(p_prev·Lᵢ)) + (Dᵢ(p·Lᵢ) − Dᵢ(0))`.
  - A smaller backward step is blend noise: no advance.
  - Each clip's advance is clamped at ≥ 0.
- **Gates.** Presence ≤ 0.02 (the idle state) or push ≤ `FootPlantIdleInputDeadzone` (0.05) → invalid, and the solver's `ClimbDeceleration` brakes the body. The [strike commit](idle-retreat.md) keeps the push up while a struck pull finishes, so the clip still drives the body then.
- **Seeding.** The first tick with a move pose stores `p_prev` and moves nothing, so leaving the idle state never spikes.

### Legacy read (clips without `ClimbMoveWeight`)
The blended curve differenced across ticks, with two guards:
```
Δd = d_now − d_prev
if Δd < −½ stride:  Δd += stride      // a real loop-seam wrap (one-tick drop)
Δd = max(0, Δd)                        // a gradual dip from blending = no advance
```
- It still has the `Σ wᵢ'·Dᵢ` artifact (the re-press surge, the turn hitch). Kept only so un-baked clips still climb.

## Input settle: 8 directions
**Motive.** Two keys rarely come up on the same frame. Releasing up-right reads as up for a frame or two, then nothing. That blip used to switch the limbs' destination clip (a hand re-gripped toward the Up clip's hold, above the head), and the strike commit replayed it. Climbing is 8-directional, so the filter works on the 8 directions and needs no angle threshold of its own:

```
sector(v) = round(atan2(v.y, v.x) / 45°) mod 8
nothing settled, or the settled sector  → pass the stick through; it becomes the settled input
another sector                          → keep feeding the settled input until the new one is held ClimbDirectionSettleSeconds
released                                → drop a pending turn; the strike commit replays the settled input
```

- **One choke point.** It runs in `ResolveClimbMoveInput`, called from the player's `ProduceInput`, so every consumer reads the settled stick: the body's direction, the blendspace input, the pins' destination clip, the strike commit and the mantle's input.
- **Immediate:** a press from idle, any change inside the settled sector, and a release. It doesn't snap: inside a sector the stick passes through unchanged.
- **Delayed:** only a real turn, by `ClimbDirectionSettleSeconds` (0.08 s). That's small next to the turn itself, since one neighbouring clip takes `45 / ClimbDirectionBlendSpeed` (0.375 s).
- **A stick going back** to the settled sector before the time is up cancels the turn, so a stick wobbling across a sector boundary keeps its sector.
- **Debug** (`game.climbing.DebugClimbMove`): `[ClimbInput] ignored a N ms turn to direction D before the release` (the two-key blip) or `(back to the settled one)`. Direction 0 = up, counting toward right.

## The blendspace input: ring walk
**Motive.** The component eases the blendspace input itself and hands it over (`GetClimbBlendInput`), with the blendspace's own smoothing off. That gives two things: **stateless weights**, so speed blending can read exactly the pose's weights (above); and control over the **path** the input takes, so a turn crossfades neighbouring clips instead of cutting across the square. It's the classic polar (direction × speed) blendspace idea, applied to the input.

```
direction ← rotate toward the stick, the shorter way, by at most ClimbDirectionBlendSpeed · dt
push      ← FInterpTo(push, |stick|, dt, ClimbIdleBlendSpeed)
input     = CircleToSquare(direction · push)
```

![The blendspace input square: 8 direction clips on the edge, idle at the centre. A vector ease from up to right cuts the chord (dips toward idle); the ring walk goes up → up-right → right; a reversal past the stop-and-go angle passes through idle](images/climb-blend-input.svg)

- **Around the ring, not across it.** A unit direction lands on the square's edge, so rotating it walks the edge: up → up-right → right, two neighbours at a time.
  - Easing the input as a vector cuts the chord instead. Mid-turn it sits at (0.5, 0.5): half push, so the pose dips toward idle and 3-4 clips blend. Every turn becomes a partial stop.
- **Two knobs, two motions.**
  - The **direction** blend (`ClimbDirectionBlendSpeed`, °/s) decides *which* clip: one neighbour, 45° away, takes `45 / speed` (120 → 0.375 s).
  - The **idle** blend (`ClimbIdleBlendSpeed`, 1/s) decides *how much* of any clip: start, stop, re-press. It's exponential, ~95% in `3 / speed` (6 → 0.5 s).
  - One knob would tie the turn speed to the stop speed.
- **Stop and go.** A change bigger than `ClimbStopAndGoAngle` (135°) doesn't turn through the side clips. The push eases to the centre first; at push ≤ 0.05 the direction snaps (nothing to turn through), then the push grows again. A reversal reads as a stop, then a go.
- **Partial push** shrinks the ring; the idle share is `1 − push`.
- **Off the climb** (a mantle, a fall) the push eases to idle at `ClimbIdleBlendSpeed`, like a release, keeping the last direction. It never snaps, because the blendspace no longer smooths anything itself ([Mantle: start pose](mantle.md#start-pose-climb--montage)).
- **The limbs follow the same timing.** With the blendspace's smoothing off, the limbs' clip-switch window (`GetClimbClipSwitchBlendTime`) is `45 / ClimbDirectionBlendSpeed`. A Weight Speed or axis Interpolation Time on the blendspace still wins if set ([Stopping well](idle-retreat.md), layer 6).

## Round stick → square blendspace
- The intent is a **round** unit direction (full diagonal = `(0.707, 0.707)`), but the blendspace is a **square** with diagonal clips at `(±1, ±1)`. Without a remap, the diagonals cap at 70.7% and never fully play.
- `CircleToSquare` pushes the intent out to the square along the same ray, keeping the push amount:

```
dir = in / |in|
out = dir / max(|dir.x|, |dir.y|) · |in|     // (0.707, 0.707) → (1, 1);  (1, 0) → (1, 0);  half stays half
```

- **Keep the consumers apart.** The square input is √2 long on a diagonal; used as the playrate it would play 1.41× too fast, and since the body follows the clip, it would also *move* 1.41× too fast.

| Consumer | Reads | Shape |
|---|---|---|
| Blendspace axes | `GetClimbBlendInput()`: eased (polar), then `CircleToSquare` | Square |
| Body-speed weights | The same input → `GetSamplesFromBlendInput` on `ClimbBlendSpace` | Square |
| Blendspace playrate | `GetClimbMoveSpeedFraction()` = `min(1, \|round\|)`, raw; 0 when clinging to one hold, blocked by the stride check, or bracing in the grab's entry | Round scalar |
| Physics direction | The climb mode's `WallMoveDir` in the surface basis ahead (`GetClimbMoveBasis`), raw, normalized | Round |
| Limb pins' destination clip | `GetClimbMoveIntent()`, raw → `GetDominantClimbClip` | Square |

- *Raw* here means not eased. Every row reads the stick after the [8-direction settle](#input-settle-8-directions).
- Blendspace input order is `(Input.Y, Input.X)`: the axes are swapped relative to the intent.
- **Open:** the body's direction follows the raw stick, not the animated direction. During a turn the clip still leans the old way for up to `45 / ClimbDirectionBlendSpeed` per neighbour.

## Move direction along the surface
**Motive.** The climb frame is the body's average plane (feet row → hand row, [Grab & hold](climb-enter-detection.md#3-the-climb-frame-refreshclimbframe)). Moving along that plane round a curve heads off the surface: the body leaves a convex curve and grinds into a concave one, and the standoff drags it back every tick. So the direction comes from the **surface where the body is heading** (`GetClimbMoveBasis`):

```
ahead     = (s, t)_body + ClimbMoveLookahead · normalize(stick right, stick up)      on the map, along the surface
n_move    = lerp(frame normal, the map's shape normal ahead, coverage ahead)
up, right = the frame's up / right, turned onto n_move by the minimal rotation
direction = up · stick.x + right · stick.y
```

![Left: top view of a body on a vertical cylinder; moving along the frame plane leaves the curve, the move direction is the tangent a little ahead. Right: front view of a hand lifting off, its next plant carried by the body's travel past the wall's edge (no hold), the blocked destination capsule, and the corner probe reaching to the hand row's end](images/climb-stride-check.svg)

- **(s, t)_body** is `ClimbMoveReferenceUV`, set with the frame: the body's own spot, or the strip's covered middle where there's no surface under the body.
- **The minimal rotation:** round a vertical cylinder, right wraps round it and up stays up; up a bulge, up tips with the surface.
- **The normal ahead is the map's shape normal** (`SampleShapeNormal`), not the facet the point lands on. On a faceted mesh the direction otherwise kinked by a facet's angle at every edge.
- **No surface ahead** (past an edge, over a hole): the coverage drops to 0, giving exactly the frame's basis. After the rebase, the map's flat frame is the climb frame.
- **`ClimbMoveLookahead` (5 cm):**
  - 0 = the tangent right at the body. That follows a smooth curve exactly; the standoff fixes the tiny per-tick drift.
  - More turns into a bend early, which helps at a crease. But on a convex curve of radius R it aims about `Lookahead / R` radians into the wall, and the collision and standoff absorb that by grinding on tight curves.
- **The intent reads back in the same axes.** `ComputeRoundClimbWallIntent` (the blendspace input, the limbs' destination clip) projects the movement on the basis the mode last moved along (`GetLastClimbMoveBasis`). Read in the frame's axes, a move round a curve would shrink by the cosine of the turn between them.
- **Verified:** sideways round a 1.5-scale cylinder, and from a vertical wall onto a 2-scale cylinder tilted 30°.

## Stride check
**Motive.** The map stops at edges and corners, but the body could still be pushed onto a spot it can't hold: a hand reaching past the edge, the capsule into a side wall, an overhang past the limit. The stride check asks, **before each hand swing**, whether the stride the stick asks for has somewhere to go (`RefreshClimbStrideCheck` → `ValidateClimbStride`):

```
re-check when: a hand LIFTS OFF (its stance curve on the stick's clip drops below PredictiveLockStanceValue),
               the stick turns to another of the 8 directions, the clip changes, or from idle
pass = the lead hand's next hold is surface a hand may touch
     ∧ the destination frame overhangs no more than MaxWallTiltFromVerticalDegrees
     ∧ the capsule fits at the destination
     (∧ the frame turns no more than ClimbStrideMaxTurnDegrees: off by default)
```

- **Blocked = the body holds still,** as at a release, and never falls. The mode zeros the move and the playrate goes to 0 (`IsClimbMoveBlocked`), but the stick is untouched, so the corner turn and the mantle still read it.
- **Latched per hand swing, by the IK contact period.**
  - A verdict re-read every tick flickers within a swing.
  - Checked as a hand lets go of its hold, a blocked stride stops before that hand leaves, and it settles back on its hold.
  - The lift-off is the end of the hand's contact period: its stance curve (the source of its IK weight) drops below `PredictiveLockStanceValue` between last tick's playhead and this one. Values at the two times, so a lift-off across the loop seam counts too.
  - The `StrikeCommit` / `StrikeEnd` markers aren't used. They exist to auto-complete a released strike, not as one pair per strike.
  - A clip without hand stance curves is checked again every `ClimbStrideFallbackDistance` (40 cm) the body moves.
- **The playhead:** the clean move phase, or the **last** one at idle. The clip stands frozen where it stopped and resumes from there. Checking from phase 0 there would judge another strike: it passes, takes one strike, blocks again, and stutters.
- **The lead hand's next hold:**
  1. Take the clip the stick plays (`GetClimbClipForIntent`, the square intent) and that hand's next baked plant from the playhead, round the loop.
  2. Its landing is placed by the mesh now, then carried along by the body's travel until it plants (the clip's `ClimbDistance` advance from the playhead to the plant), **at most `ClimbSurfaceMapMoveLead`** (70 cm): the map reaches that far past the holds, and a longer stride is checked again as each hand lets go, the body closer by then.
  3. On the map, it's a hold if there's surface within half the snap radius that a hand may touch.
  - From idle or after a turn there's no lead hand: either hand's next hold will do, and the body is checked at the farther one.
- **The top edge:** striding **up**, a hold past where the wall ends (no surface at all, not a ceiling) takes the edge itself: the first holdable surface below it, down to the hand row. So the climb goes on to a wall's top, where the mantle takes over, instead of stopping a stride short of the mantle's height band.
- **The body at the destination:**
  - The strip's frame, shifted along the surface by the stride, at most the lead (`SampleClimbStrip` with an offset). Its point is the surface under the destination body where there is some.
  - The overhang limit applies to that frame. A walkable destination is fine: arriving, the body lies there and the held stick gets up ([Get up](get-up.md)).
  - The climb capsule there (`ClimbCapsuleRadius`) is moved to the standoff off that surface, facing it, and fit-tested skin-shrunk (`DoesClimbCapsuleFit`, `ClimbFitSkin`).
- **No turn limit by default.** The map already draws the climb / corner line: a bend it marches across is climbed, one it stops at is a corner. A per-stride limit would block a smooth cylinder: one ~90 cm strike round a 75 cm radius turns ~69°.
- **Blocked → turn.** A blocked stride heading sideways (the corner turn's side rule: `|stick.y| ≥ CornerTurnIntentThreshold` and dominant) lets that side's corner probe roll its ball out to `CornerBlockedMaxReach` (120 cm) instead of the arms ([Corner turns](corner-turns.md#blocked--turn)); the ball rolls on its own sweeps, past the map. So a turnable corner the climb stopped short of is offered, while a dead end (a thin wall) stays blocked.
- Stopping a stride short of a dead end is intended. The check isn't relaxed to "the hands keep some purchase at the destination".
- **Debug** (`game.climbing.DebugClimbMove`), while the stick is held:
  - **The ghost capsule at the destination:** green = clear, red = doesn't fit, orange = fits but the holds, lean or turn fail.
  - **Each predicted hold:** green = surface, red = none.
  - **The log, on a change:** `[ClimbStride] direction 2 (Stance_HandR lifts off) BLOCKED: no hold to swing to`.

## Speed caps and the deadlock
- **`ClimbMaxSpeed` (150) is only a safety cap** on a spiking curve read (an authoring error, the legacy read's artifacts).
  - It caps the *instantaneous* speed (the pull peak), so keep it above `peak ClimbDistance slope × max playrate`, or real pulls get clipped and planted limbs skate.
- **Deadlock:** playrate must come from the *steady* push (`GetClimbMoveSpeedFraction()`), never from the body speed. Otherwise a flat hold gives speed 0 → playrate 0 → the clip freezes at the reach.

## Why scalar, not full root motion
- The clip drives the along-wall **magnitude** only; the mode keeps the **direction** (along the surface) and player control. In effect, it's scalar root motion, and speed blending blends it the way root motion is blended.
- Full root-motion climbing would fight Mover (fixed tick, rollback, a looping blendspace) and arbitrary geometry, for a rhythm the curve already gives.
- Determinism is a networking concern; moot for single-player / Standalone.
- Root motion + motion warping is kept for **discrete traversals** on known geometry ([Mantle](mantle.md), [Corner turns](corner-turns.md)).

## Setup
1. **Move clips:** apply `URogueClimbDistanceBaker`. It stamps `ClimbDistance` and `ClimbMoveWeight` (constant 1, keys at 0 and the clip length). Never on the idle.
2. **Idle clip(s):** apply `URogueClimbContactBaker` with `bStampPhaseCurve` off. Re-applying reverts first, so it removes an old `ClimbPhase`.
3. **Blendspace:** Sample Smoothing's Weight Speed = 0 and each axis's Interpolation Time = 0. The component does the smoothing.
4. **AnimBP:** blendspace axes ← `GetClimbBlendInput()` (as `(Y, X)`), playrate ← `GetClimbMoveSpeedFraction()`.
5. **Component:** `ClimbBlendSpace` = the same blendspace asset (also needed by the limb IK).

## Code
| Where | What |
|---|---|
| `ResolveClimbMoveInput()` (the player's `ProduceInput`) | The 8-direction settle + the strike commit → the Mover input every consumer reads |
| `RefreshClimbBlendInput()` (pre-sim) | The polar ease (direction rotates, push eases, stop and go) → `GetClimbBlendInput()` |
| `RefreshClimbDistanceSpeed()` (pre-sim) | Speed blending (or the legacy read) + the input gate → `GetClimbAlongWallSpeed()` |
| `GetClimbMovePhase()` | The clean move phase `ClimbPhase / ClimbMoveWeight`; warns once if the idle carries `ClimbPhase` |
| `GetClimbClipSwitchBlendTime()` | The limbs' clip-switch window: blendspace Weight Speed → axis interpolation → `45 / ClimbDirectionBlendSpeed` |
| `GetClimbMoveBasis()` / `GetLastClimbMoveBasis()` | The surface's up / right `ClimbMoveLookahead` ahead in the stick's direction; the cached basis the intent reads back in |
| `RefreshClimbStrideCheck()` (pre-sim) / `ValidateClimbStride()` | The per-hand-swing latch → the lead hand's next hold, the destination frame and fit → `IsClimbMoveBlocked()`; the blocked side for the corner probe |
| `URogueClimbMode::GenerateMove` | `velocity = solverDir · min(v_body, ClimbMaxSpeed)` along the surface basis. Zero while clinging, blocked or bracing. Invalid (idle, or no curve) → the solver's own velocity (brakes with no input). The standoff correction is added on top, unscaled |
| `GetClimbMoveIntent()` | Raw round intent (`ComputeRoundClimbWallIntent`) → `CircleToSquare`: the pins' destination clip |
| `GetClimbMoveSpeedFraction()` | `min(1, \|round intent\|)` → blendspace playrate; 0 when locked |
| `URogueClimbDistanceBaker` (editor) | Bakes `ClimbDistance` from the root-motion sibling; stamps `ClimbMoveWeight` |
| `URogueClimbContactBaker` (editor) | Contact metadata + `ClimbPhase` (`bStampPhaseCurve` off for the idle) |

## Settings
| Setting | Default | Meaning |
|---|---|---|
| `ClimbDistanceCurveName` | `ClimbDistance` | Each move clip's cumulative along-wall travel |
| `ClimbMoveWeightCurveName` | `ClimbMoveWeight` | Constant 1 on move clips only; its blended value = presence. Missing = the legacy read |
| `ClimbPhaseCurveName` (LimbIK Setup) | `ClimbPhase` | 0 → 1 move phase; must match the contact baker's |
| `ClimbDirectionBlendSpeed` | 120 °/s | Direction blend: one neighbouring clip takes `45 / this` (0.375 s); also the limbs' clip-switch window. 0 = instant |
| `ClimbIdleBlendSpeed` | 6 /s | Idle blend: start, stop, re-press, the dip of a stop and go; ~95% in `3 / this` (0.5 s). 0 = instant |
| `ClimbStopAndGoAngle` | 135° | A bigger direction change goes through the centre idle |
| `ClimbDirectionSettleSeconds` | 0.08 s | A turn to another of the 8 directions counts only once held this long. 0 = off |
| `ClimbMaxSpeed` (mode) | 150 cm/s | Safety cap on the curve speed; also the solver's speed for a curveless clip |
| `ClimbAcceleration` / `ClimbDeceleration` (mode) | 512 / 1024 | Solver ramps (the deceleration brakes at idle) |
| `FootPlantIdleInputDeadzone` | 0.05 | Push below this = idle (shared with the limb IK and the stride check) |
| `ClimbMoveLookahead` | 5 cm | How far ahead along the surface the move direction is read |
| `PredictiveLockStanceValue` (LimbIK Placement) | 0.95 | A hand's stance curve dropping below this = it lifts off: the stride check runs |
| `ClimbStrideFallbackDistance` | 40 cm | Stride length when the clip can't say; re-check distance for a clip without hand stance curves |
| `ClimbStrideMaxTurnDegrees` | 0 = off | Optional per-stride limit on the frame's turn |

*History:*
- 2026-10-31: the distance curve replaced a speed-led model. The body moved at `fraction · ClimbMaxSpeed` with the playrate synced to it, plus a per-clip cadence surge curve. Three numbers had to stay consistent; the distance curve makes the clip the only source of truth.
- 2026-11-23: speed blending replaced differencing the blended curve (the re-press surge, the turn hitch), and the input easing moved from the blendspace's Weight Speed into the component (the ring walk).
- 2026-11-27: the 8-direction settle, so a two-key release no longer switches the limbs' clip or gets replayed by the strike commit.
- 2026-11-29: with the 3×5 grid gone, the direction is read from the surface map ahead (it used to lie in the grid's averaged plane), and the new stride check judges where the body may go before each hand swing.
