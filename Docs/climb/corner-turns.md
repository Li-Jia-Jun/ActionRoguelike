# Climbing — Corner turns

Turning around inner (concave) and outer (convex) corners: the probe that finds the corner and the two turn poses, the input-driven turn that scrubs the clip with the stick, and why it uses its own warp instead of Motion Warping. Part of the [Climbing docs](README.md).

## Climb on, climb over, or turn?

**Motive.** On the side the stick heads, the climb must tell apart a **curve** it climbs on, a **step** it climbs over (a block, a ledge, a recess, a bevel) and a **corner** it turns round. The **rolling ball** reads the surface ahead: a sphere the size of the climb capsule, swept along the [surface map](surface-warp.md)'s hand row from your hands toward the stick. It bridges anything narrower than itself and follows the outer surface of whatever is there. A corner turns away from you and stays turned; a step turns and comes back. Three checks, in order, on the first bend it finds:

```
bend   = the first stretch, starting within reach, that turns ≥ min turn within CornerBodyWindow (of the ball's path)
         min turn = min(CornerMinTurnDegrees, ClimbSurfaceMapMaxTurnPerCell − CornerTurnMapMargin)      40° by default
step   = past the bend, the surface turns back by more than ½·bend within CornerBodyWindow
         before its contacts are CornerLandingDepth (75 cm) off the face you're on
      or the new face is less than ½·bend from the face you're on (the climb frame's normal), the bend's way
         step depth ≤ ClimbStepOverMaxDepth (25 cm) → climb over (verdict 3)
         deeper                                     → blocked, the dead band (verdict 14)
corner = a bend that isn't a step, with the ball seen CornerLandingDepth past it (otherwise no turn: verdict 13)
```

> [!IMPORTANT]
> **The depth bands: a known limit.** How far a block, ledge or recess sticks out of (or into) the face you're on decides what the climb does with it, measured straight off your face:
>
> | Depth | What happens | Boundary setting |
> |---|---|---|
> | **≤ 25 cm** | climbed over in stride (verdict 3) | `ClimbStepOverMaxDepth` = 25 |
> | **25–75 cm** | **blocked: the dead band** (verdict 14). Too deep to climb over, too shallow to turn round. You can still climb up or down past it. | between the two |
> | **≥ 75 cm** | a corner: the turn lands on its side face | `CornerLandingDepth` = 75 |
>
> Where the numbers come from: 25 cm is as deep as the climb-over still looks right; 75 cm is the room the inner 90° turn needs on the new face to land its End (`CornerInnerEndOffset` 50 + the capsule radius 20 + a margin). Neither hand-authored step-around clips nor runtime blends between corner clips were worth it, so the band is accepted, as traversal metrics usually are. **Level design:** keep sideways climbing routes clear of 25–75 cm protrusions and recesses, or make the step past them climbable (up or down).

![Top view of the three checks with the setting behind each. One, curve or bend: a gentle 2 m curve turning 14 degrees in 50 cm is climbed on; a 40 cm rounded corner turning 72 degrees in 50 cm and a square corner are bends. Two, step or corner: a surface that turns back before it's CornerLandingDepth, 75 cm, off your face is a step, and its depth picks the band: up to ClimbStepOverMaxDepth, 25 cm, climb over; 25 to 75 cm, blocked, the dead band; from 75 cm, turn. A 20 cm block and a bevel under you are climbed over, a 50 cm block is blocked, an 80 cm block and a wall that ends are corners to turn. Three, the turn is then offered if it starts within reach, isn't too sharp, the new face doesn't overhang too far, the stick pushes that way, the ball saw far enough and Mid fits](images/climb-over-or-turn.svg)

- **Curve or bend.** The window is measured on the ball's centre path, so where the line falls depends on the ball's radius r (`ClimbCapsuleRadius`). A round wall of radius R becomes a bend once `R ± r < CornerBodyWindow / min turn (radians)` (+ convex, − concave): below about 52 cm convex and 92 cm concave at r = 20.
- **Step depth: straight off your face.** A step's depth is how far its contacts get from face 1's plane before the surface turns back, so a bevel counts by how far it sticks out, not by the length of its slope. Round the far edge of a riser the contacts stay on that edge while the ball pivots, so the whole pivot counts at the riser's depth. To see it, the ball rolls past the corner: to `b1 + CornerLandingDepth / sin(bend) + |bend|·r + one step` of its path.
- **Turning back means within a body window.** A new face that only curves gently back (a big cylinder past a crease) never adds up to a step's far edge, however far the ball follows it.
- **Back to your face.** This catches the second half of a step whose first half is behind the ball (you're already on its bevel; the log says "the bend starts 0 cm away") or whose first half turned less than the min turn (a shallow bevel the bend scan skipped).
- **No proof, no corner.** A ball that stops before its contacts are `CornerLandingDepth` off your face past the bend can't tell a corner from a step, so nothing is offered (verdict 13).
- **Only the first bend is read.** A corner beyond a step is for the stride to reach first.
- **A step offers no turn.** A turn offered into the dead band would stop at its Mid with nowhere to land (verdict 11), so it isn't offered at all. Climbing over steps up to 25 cm is the stride's job (in progress); until then that side stays blocked too.

**What to tweak.** Defaults shown; your Blueprint may override some (the arms, for one).

| To… | Setting | Default |
|---|---|---|
| turn round rounder walls (climb on fewer curves) | raise `CornerBodyWindow`, or lower the min turn (`CornerMinTurnDegrees`, or the map's `ClimbSurfaceMapMaxTurnPerCell − CornerTurnMapMargin`) | 50 cm / 40° |
| climb over deeper steps (the dead band's low edge; only if the climb-over still looks right) | raise `ClimbStepOverMaxDepth` | 25 cm |
| turn round shallower blocks (the dead band's high edge; only if the turn still lands) | lower `CornerLandingDepth`, with `CornerInnerEndOffset` / `CornerOuterEndOffset` | 75 cm |
| be offered a corner from farther away | raise `CornerInnerArmDistance` (on top of the standoff) / `CornerOuterArmDistance` | 20 / 30 cm |
| look farther for a corner once a stride is blocked | `CornerBlockedMaxReach` (0 = off) | 120 cm |
| allow sharper turns | raise `CornerMaxTurnDegrees` | 120° |
| turn onto steeper overhangs | raise `MaxWallTiltFromVerticalDegrees` | 40° |
| start a turn with less stick | lower `CornerTurnIntentThreshold` | 0.5 |

**Debug.** `game.climbing.DebugCornerTurn 1` logs each side's verdict when it changes (`[CornerTurn] left side: blocked: a step too deep to climb over, too shallow to turn round - the ball turns +90 deg 18 cm away, then back 86, 48 cm deep`). An offered turn's line ends with what the reading saw past the bend. `game.climbing.DebugRollingBall 1` draws the ball and logs its cost every 2 s.

> **Outdated below.** The probe sections that follow ("The map draws the line", "Probing from the hand row's end", "Blocked → turn") still describe the old probe: the hand row's end (`GetClimbHandRowRunLength`) plus rays. The rolling ball above has replaced it. Those sections will be rewritten once the ball is verified in PIE.

## Corner turns — probe (C++ done; turn itself pending)

Detection + the two turn transforms, published per side (`LeftCorner`/`RightCorner`, `GetClimbCorner(bRight)`), mode-agnostic so either turn design can consume it. `RefreshCornerProbes` runs both sides every pre-sim tick while climbing (stick-independent, like the mantle-down affordance).

**The map draws the line.** A side is probed only where the [surface map](surface-warp.md)'s hand row **ends** within the arms (`GetClimbHandRowRunLength`, searched to `max(CornerOuterArmDistance, standoff + CornerInnerArmDistance)`). The row ends at an edge, or at a turn sharper than `ClimbSurfaceMapMaxTurnPerCell`. A side whose hand row runs on is a surface the climb follows (a cylinder's curve), not a corner. *Why:* climbing sideways round a thin cylinder used to trigger the corner turn.

### Probing from the hand row's end

**Motive.** The probe used to measure from the body. Its face-1 normal was the climb frame, and its rays ran along the body's tangent plane. On a flat face that's the same as measuring at the corner. On a curved face it isn't: the frame has turned away from the corner by `distance / R`, and the rays drift off the surface. Two 3 m cylinders crossing at a ~70° crease read under 50°, so no turn was offered, and the corner line sat off the real crease. The map already knows where face 1 ends, so the probe now starts there:

```
end        = GetClimbHandRowRunLength(side, search)       the last on-surface spot along the hand row
N1, P1     = the map's normal and point at the end          face 1 at the corner
origin     = P1 + N1·standoff                               at the hand row's height, where the body is held
inner ray  = from origin − side·standoff, reaching ½ cell + standoff / tan(min turn) + 10 cm past the end
edge test  = ½ cell + 10 cm past the end;   wrap ray back to ½ cell short of the end
arms       : end ≤ standoff + CornerInnerArmDistance (inner) / CornerOuterArmDistance (outer), along the hand row
```

![Top view of two overlapping cylinders meeting at a 70 degree crease. Before: the body's frame normal and the side ray's hit normal read 49 degrees, under the 50 degree minimum. Now: face 1's normal from the map where the hand row ends, and face 2's at the crease, read about 70 degrees](images/corner-probe-row-end.svg)

- **Both normals are now taken at the crease.** Face 1's comes from the map at the end, and face 2's from a ray hit just past it. So the turn angle `acos(N1·N2)` and the corner line (the two tangent planes' intersection) land on the real crease.
- **Half a cell:** the hand row's end is where coverage drops to 0.5, within about half a cell of the crease.
- **The inner ray starts one standoff back.** An acute corner's face 2 leans over face 1, so right at the end it may already be behind the ray's start. It reaches past the end far enough to meet face 2 one standoff off face 1, for any turn down to the minimum.
- **The arms are measured along the hand row,** from the body to the end, so a curve doesn't stretch them. A corner found beyond its arm isn't offered (debug: silver `inner corner 70 cm away (arm 54)`). On a [blocked stride](#blocked--turn)'s side there's no arm limit.
- **Fallback:** with no map spot at the end (no hand row), the body's frame and hand row are used, with the arms from the body, as before.
- The corner turn still takes the **old face** from the climb frame at the body when it starts: it's what a turn settled back to R0 returns to.
- The probe also keeps face 1's normal and point at the corner (`OldWallNormalAtCorner` / `LocationAtCorner`) for the [predicted pins](#predicted-pins).

**Hand row only.** The probe runs at **one height: the surface map's hand row** (its height along the wall from the capsule centre; `ClimbHandRowFallbackHeight` without a map). There's no separate height knob, so probe and climb always agree on where the hands are. *Why:* a valid climb only needs the hand row (the hand-purchase gate), so a valid turn doesn't need more either. The first version also probed the torso and required both heights to agree (notch rejection); that **failed every corner while hanging**, where both faces exist only up at the hands — the lower rays found nothing, the edge test read the void as "face ended", the wrap ray missed. It also covers the opposite case (old face braced, new face only has the hand band). Trade-off accepted: no multi-height notch rejection; the End-pose hand-row replay (below) still rejects a side face too small to climb.

**Classification is the ray, not a later test.** From the hand row's end, at the hand row's height:
- **Inner** — a side ray along face 1's `±WallRight` at the end, in front of the face. A hit facing back at us at a lean the body can climb (`IsClimbableLean`) = concave corner; any other hit = obstruction (also rules out an outer corner on that side).
- **Outer** — edge test: a ray into face 1 just past the end; if the *same* face is still there (within `MaxClimbNormalDeviationDegrees`, 35°, of face 1 at the end), the hand row only ended at a hole: no corner. Otherwise a **wrap ray** (the mantle-down backward-ray trick turned 90°): start past the edge and `CornerOuterWrapDepth` *behind* the face plane, fire back toward the body; the hit at a climbable lean is the side face, normal pointing the way we were moving.
- Turn angle `acos(N1·N2)` must sit in `[min(CornerMinTurnDegrees, ClimbSurfaceMapMaxTurnPerCell − CornerTurnMapMargin), CornerMaxTurnDegrees]` (40–120 with the defaults; `GetCornerMinTurnDegrees`). The probe only runs where the map stopped at a sharp turn, so a turn the map won't march across must be one the corner can take: no band where neither does (the old grid left 35–60° open).
  - **The margin** (`CornerTurnMapMargin`, 10°): the map and the probe measure a crease in different places. The map's step runs from a cell just before the crease to a hit right at it. The probe runs from the hand row's end (up to half a cell before) to its ray's hit (past it). On convex faces the normals turn away from the crease, so the probe reads a few degrees lower. Without the margin, a crease just over 50° stopped the map but read just under 50° in the probe, and was neither climbed nor turned. That happened on two overlapping 3 m cylinders, depending on where the body stood.
  - It's safe: the probe never runs where the map marches on, so a curve can't become a corner this way.
- A [blocked stride](#blocked--turn) toward a side searches that side's hand row up to `CornerBlockedMaxReach`, with no arm limit.

**Corner frame — no edge scan.** The corner is the exact intersection line of the two planes (`FMath::IntersectPlanes2`), oriented up and slid to the character's height. Both poses are built off it, same formula for both types:
```
Away2 = ⊥ to the line, in face 2, pointing away from the corner   (toward +N1 inner, −N1 outer)
End   = C + N2·standoff + Away2·EndOffset,   rot = MakeFromZX(L, −N2)         // L = the corner line, pointing up
Mid   = C + Bisector·r,   r = inner ? standoff / cos(θ/2) : standoff,   rot = MakeFromZX(L, −Bisector)   // inner: off BOTH faces; outer: orbit the edge
```
Mid = strike 1 (round the corner), End = strike 2 (onto the new face) — matching the clips' two strikes, and the two warp targets later. `standoff` = the climb's one standoff (`GetClimbStandoff`, `ClimbWallStandoff`), so the End pose is what the climb holds.

**Validation (always-succeed):** both poses fit the **real** climb capsule, with no skin. Where something pokes in (a curved or uneven face: the poses are placed against tangent planes), the pose is pushed out along its face normal by up to 10 cm: End along the new face's normal, Mid along the bisector. Beyond that, the turn isn't offered. *Why:* the turn moves unswept, so a pose left overlapping by the skin handed the climb a capsule already inside the wall, and its first sweep stuck. Then the surface map's **hand-row probe** (the grab's own test) is built **from the End pose** against face 2, requiring the **move** threshold — so the climb is guaranteed to hold the face at hand-off and a turn never strands you in a cling.

**Debug (`game.climbing.DebugCornerTurn`):** a white dot where the hand row ends (the probe's spot), inner ray yellow/red, edge test orange (edge) / silver (face continues), wrap ray yellow/red, a silver `inner/outer corner N cm away (arm M)` when it's beyond the arm, white corner line, Mid ghost cyan, End ghost green (available) / orange (new face lacks hands) / red (blocked), the End pose's hand row green (a hold) / red (none), label `R OUTER 90 deg`.

**Why the turn will be its own movement mode** (whatever its input model): mid-turn the body straddles two faces, so the climb's frame and gates mean nothing *by construction* — read as a climb, it would fail and the climb transition's exit-to-Falling would fire. Same reason the mantle is a distinct mode; in a traversal the climb surface pass keeps no frame and leaves the gate open ([Grab & hold](climb-enter-detection.md#5-stay--move-climbing)). A mode can still read input every tick, so "mode" does not mean "non-interactive".

## Blocked → turn

**Motive.** The [stride check](climb-locomotion.md#stride-check) stops the climb a stride short of where it can't go, at a distance set by where the clip plants its hands — often beyond the probe's arms, so a turnable corner was never offered and the climb just stalled. A fixed extra reach (the stride's own travel) wasn't enough either: on a thick wall, with one hand's hold before the corner and the other's past it, the corner lay farther. Only the map knows where the corner is: **where its hand row ends**.

```
blocked side = the stride check blocks AND |stick.y| ≥ CornerTurnIntentThreshold AND |stick.y| > |stick.x|
search       = CornerBlockedMaxReach on the blocked side (the arms on the others)
run          = GetClimbHandRowRunLength(side, search)       how far the hand row runs on, along the surface
probe        = only if run < search: from the hand row's end, with no arm limit
```

- The probe itself is the [usual one, from the hand row's end](#probing-from-the-hand-rows-end); only the distance to that end changes.
- A side with nothing to turn onto (a thin wall, a narrow gap) still finds no valid corner and **stays blocked** — stopping short of a dead end is intended.
- `CornerBlockedMaxReach` (120 cm; 0 = off) caps the search. The farther the corner, the more the turn clip's warp stretches its path — a watch item.
- **Debug** (`game.climbing.DebugCornerTurn`), a label beside the body on the blocked side: `stride blocked: the hand row ends 85 cm away -> turn offered` (green) / `-> no corner to turn` (silver), or `the hand row runs on past 120 cm - no corner in reach`.

## Corner turns — input-driven turn (C++ done; clips + AnimBP pending)

**Why not BOTW-style.** BOTW (as far as footage shows) has no corner clips: the corner is just a sharp bend in the sustained climb — an *in-place, smooth-paced* cycle, so the body can follow any procedural path and the facing simply turns. Our climb clips are *impulse*-paced (timing baked in → the `ClimbDistance` curve), and the corner clips are **root motion** — they encode the *path* (the arc round the edge) as well as the timing. Swap the path for a procedural one and the hands slide. So an input-driven turn must keep the clip's path and timing coupled.

**The stick drives the clip's PLAYHEAD.** `t += push · CornerTurnPlayRate · dt`; the capsule goes to `Warped(t)` (the clip's own root path) and the AnimBP evaluates the pose at the same `t`. One parameter drives both, so the hands stay phase-locked at **any** push — stopped or reversing included. (This is what Steps A+B approximate for the in-place climb; with root motion it's exact.)

**Settle by commitment.** The three rests are `R0` (idle on the old face), `R1` (the four-limb corner rest at the `CornerTurnRestNotifyName` notify, default `CornerRest`) and `R2` (idle on the new face). Releasing the stick at or beyond the current strike's commit point settles forward. Releasing earlier settles back. The two fractions are `CornerTurnStrike1CommitFraction` and `CornerTurnStrike2CommitFraction`. Only `R1` holds the turn and enables the breathing additive. The [forced-hang catch](swing-body-physics.md#corner-commitment) uses that same decision to choose the old face, crease or new face.

**Warp = a pure function of `t` (not UE Motion Warping).** The modifier in `RootMotionModifier.cpp` is incremental and forward-only (distributes the remaining correction from `PreviousPosition` to the window end, marks windows done on exit) — it breaks under reverse/settle-back (pausing alone is fine). Instead, per strike (`R0→R1` onto the probe's **Mid**, `R1→R2` onto **End**):
```
Clip(t)  = MeshRel⁻¹ · RootMotion(strikeStart → t) · MeshRel · StrikeStart     // root motion is mesh-space; conjugate by the mesh offset/yaw
loc(t)   = S + d(t) + (Dtarget − Dclip) · α(t),   α = d(t)·Dclip / |Dclip|²      // rank-one skew: corrects in proportion to the clip's own progress
rot(t)   = Slerp(I, Target·ClipEnd⁻¹, β(t)) · Clip(t).rot,   β = clip rotation so far / total
```
Exact at both ends, zero correction while the clip body is still (reach phases), deterministic under scrubbing. No layered move / montage for this traversal.

**The turn in the corner line's frame.** The turn starts with the climber upright to gravity (`IsClimbUpUpright`), but its poses stand along the **corner line L** (pointing up), not along gravity's up. Mid faces the bisector with L as its up, and slides along L from the ball's hand-row height to the body's place on the line. Strike 2's End is searched only as the playhead passes the corner rest (`FindCornerTurnEnd`; until the new face takes it, the turn holds at the rest), and it's built in the **turn's own up** (`FRogueCornerTurnState::TurnUp`): L as the turn began, carried with the crease on a moving surface.
- **A leaning edge leans the body with it,** as the clip's holds already did (they're mapped through the corner frame, whose up is L). Gravity's up flattened onto the bisector crossed the edge by its lean, and sliding Mid along it moved Mid off the edge, by about the drop × tan(lean). On an upright edge L is gravity's up: as before.
- **Strike 1 rolls the body onto the line,** and the turn hands the climb a body rolled with the edge. The climb keeps it (the climber's own up starts as the capsule's) and settles it back toward gravity's as the stick moves; at rest the turn in place re-grips it upright.
- **No cap on the edge's lean yet:** a nearly horizontal edge would warp the sideways clip round what's really a ledge. Add a cap if a case looks awkward.
- A mover that rolls the climber while it rests at the corner rolls the line too: the ball rolls straight away from the edge on the new face, End faces the face and keeps Mid's height along the line.
- In the turn the climber's frame on a face is that up as well (`GetClimbWallUp`), so the End's hand-row check reads the face in it.
- **No gravity check on the new face:** the climb judges it as it takes over. Rolled 90° on a spinning slab, the side face is now the slab's top: strike 2 ends lying on it and the next input gets up ([Get-up](get-up.md)). Its underside, a ceiling, has no touchable cells for the hand-row check (gravity still judges each cell), so the turn holds at the rest until ceiling climbing exists.

**Hand-off.** `FinishCornerTurn` **seeds the climb frame** with the face we end on: no frame carries through a traversal, so the first climbing tick builds its surface map in that frame (on a stale plane it would read the new face badly → false exit-to-Falling). The limb pins arm at once — a hand-off has no [entry phase](climb-enter-detection.md#6-the-entry-phase). The mode's move is unswept (both poses fit-tested), with the capsule's collision kept: it stays in its triggers (a level's trigger box still sees the climber mid-turn) and can be hit. `ProduceInput` keeps sending raw stick while turning; "right" stays right relative to the character all the way round, so holding the entry direction keeps going. The climb transition's re-grab is guarded by `!IsCornerTurning()`.

**Clip requirements:** real root motion incl. the ~90° root **yaw** (retarget recipe in [the mantle's *Root motion* note](mantle.md#root-motion-the-retarget-fix)); **Force Root Lock ON** (played in a Sequence Evaluator — only that flag keeps the mesh on the capsule outside montages); Root Motion Root Lock = Ref Pose (the default — the capsule math assumes it); the `CornerRest` notify on the 4-limb frame.

**Animation pose.** The `ClimbIsCornerTurning` variable in `Manny_AnimBlueprint` reads `ShouldUseCornerPose()`. It selects the corner Sequence Evaluator with `GetCornerTurnAnimation()` and `GetCornerTurnPlayhead()`. The pose, limb pins and knee/elbow clearance planes switch together when [forced hang recovers at R1](swing-body-physics.md#choosing-a-recovery-pose). The turn stays frozen until `IsCornerTurning()` reports that Mover has returned control. `IsCornerTurnHolding()` then eases in the breathing additive.

**Hang state through the turn — freeze, don't latch.** The foot probes self-gate on `IsClimbing()`, so in the turn's own mode they reset `IsLowerBodyHanging()` to false → the AnimBP's smoothed hang alpha decayed mid-turn and re-rose on hand-off. A separate latched `IsCornerTurnLowerBodyHanging()` was the first fix, but two hang bools means two smoothed alphas that reset on every climb↔corner switch. Now `RefreshFootProbes` simply **returns early while corner-turning**, freezing the per-foot results and the gross hang at their pre-turn values (the probes can't run meaningfully mid-turn anyway: one target plane while the body straddles two, from swinging foot bones). So `IsLowerBodyHanging()` is the single hang source for climb **and** corner; `IsCornerTurnLowerBodyHanging()` remains only as an equivalent for existing AnimBP nodes. Corollary: the idle foot latch carries over the hand-off — a turn that *settles* onto the new face (stick released) keeps hanging feet hanging until the player moves, even if the new face has footholds.

**Debug (`game.climbing.DebugCornerTurn`) during the turn:** cyan Mid / green End targets, silver = where the *unwarped* clip would end each strike (the silver→target gap is the warp correction — tune `CornerInner/OuterEndOffset` and Mid to shrink it), yellow = current capsule target (magenta while holding at the rest).

## Predicted pins

**Motive.** The turn used to place hands and feet *reactively*. Each limb grabbed the nearest face from wherever its bone was when its stance curve crossed 0.5, then locked. At that moment a limb is often still mid-swing over the start face, and near a 60° crease either face passes the same-face test. So between two overlapping cylinders, all four limbs could end up on one. The turn's body path is a pure function of the playhead, so every hold can be predicted exactly, as in the climb walk. Each hold is carried in the **corner's** coordinates, not the character's: from the corner the clip was authored on to the real one.

```
clip corner = the walls the clip's start and end poses face (one standoff ahead), played from the live start
real corner = the probe's crease: face 1 at the hand row's end, face 2 at the probe's hit
each plant  → the clip's hold: its baked landing, placed by the UNWARPED clip at the plant time
            → its face: the nearer FACE (a half-plane ending at the corner line), not the nearer plane
            → (u, v, h): along that face from the line, along the line from the middle pose's height, off the face
real hold   = C + L·v + A_face·u, line-traced into that face along its normal; only a hit on that face counts
```

![Top: the clip's own 90 degree corner, the middle pose on its bisector with a hand and a foot on each face, mapped onto the real 56 degree crease between curved faces, each hold keeping its face and distances. Bottom: at an outer corner a hold just round the edge reads nearer the start face's plane (13 cm vs 14) but is nearer the new face (19 cm to where the start face ends vs 14)](images/corner-pins-mapping.svg)

- **Why the corner's coordinates.**
  - The character's coordinates bake in the clip's 90° corner and its starting distance; the corner's don't.
  - A wider or narrower corner turns each face about the line, and that face's holds turn with it.
  - The middle hold gets exactly the clip's own split: one hand and one foot on each face.
- **The clip's corner comes from the clip itself** (`SetupCornerTurnContactFrame`, as the turn starts). It's built from `ComputeCornerClipCapsule(0, t)`, the clip's own root path played from where you are. So a clip authored at 85°, or with its start pose not quite square to its wall, still maps.
- **Face, not plane.** At an inner corner the two agree: holds sit in front of both faces. At an outer corner, a hold just round the edge sits behind the start face's plane and close to it, yet off that face (bottom row of the figure). The distance to a face is the hold's clearance if it lies out over the face; if it's short of the face, it's the distance to the corner line.
- **Curved faces:** the rebuilt spot lies on the face's tangent plane at the crease. The trace lands it on the surface, which is about `u²/2R` behind.
- **Once per plant:** on a still corner both corners are fixed for the turn, so each hold is mapped and traced once, then cached. On a moving skin the corner rides it, and a hold not locked yet is mapped again every tick ([Climbing a moving giant: Corner turn](climb-moving-giant.md#corner-turn)).
- **Returning from [forced hang](swing-body-physics.md#corner-commitment).** The turn can pause for the entire ride. Before resuming at the middle rest, trace both foot plants on the current faces and replace their cached world positions and normals. Each foot regains IK weight along the same recovery curve as a braced wall catch.
- **Both strikes share the same IK timing.** When the turn starts, each limb blends from its previous weight to the live stance curve over one `LimbIKFollowSpeed` interval (about 67 ms by default). This handles a planted limb entering a clip that starts in swing.
  - From then on, the clip’s stance curve at the playhead gives the IK weight directly, through a middle hold or a reversal. The lock threshold only decides when to fix the target in place.
  - each limb aims at the plant nearest the playhead (no wrap, so scrubbing back resolves to the earlier one). At the corner rest, where every limb is planted, it's the last plant made by then: the nearest in time could be the next strike's (`FindCornerTurnPlant`);
  - `ResolveCornerPinPredicted` locks a reachable hold at `PredictiveLockStanceValue` and releases it when the curve reaches zero.
  - the target is followed in world space; it doesn't ride with the body.
- **Holds the climb hands over** stay where they are until their stance lets go.
- **The corner rest is the turn's idle:** held there, the limbs re-grip to their rest holds one support at a time, and a limb the leash drags joins the re-grip queue ([Stopping well](idle-retreat.md), layer 5).
- **Over a void:** a hand searches back toward its last grip; a foot stays unpinned and hangs.
- **Fallback:** a clip or limb without baked holds keeps the reactive pins ([Limb IK](limb-ik.md#corner-turns-predicted-pins-reactive-fallback)). A baked clip that isn't root-locked logs a warning and stays reactive too.
- **Setup:** bake each corner clip with `URogueClimbContactBaker`, with the same limb entries as the climb clips. Turn `bStampPhaseCurve` **off**: corner clips mustn't carry `ClimbPhase`. Force Root Lock stays on.
  - The baker samples the pose with the clip's own root lock applied (`bIncorporateRootMotionIntoPose` off). AnimPose's default ignores the lock. That baked the root's travel and turn into every hold, the turn then applied them a second time, and holds drifted off by up to ~75 cm late in the clip.
- **Debug** (`game.climbing.DebugCornerTurn`):
  - **As the turn starts (3 s):** an orange line for the clip's corner and a white line for the real crease, each with its two faces' away arrows. Logs: `[CornerTurn] predicted holds: the clip's corner turns 90 deg, the real one 56 deg`, then where the start, middle and end capsules sit against each corner.
  - **Per plant (3 s):** an orange line from the clip's hold to its spot on the real face, then the trace (magenta = its face, silver = nothing there). Log, e.g. `[CornerTurn] LH plant 0.93s: clip hold off face1 +8 / face2 -20 cm -> face 1, u 20 v +80 h +8 -> trace: its face`.
  - **Spheres:** cyan = approaching, green = locked. A line is logged on each lock and each fallback.

## Why writing a custom warping instead of using the built-in motion-warp?

UE's Motion Warping is a per-tick correction. Every tick, SkewWarp re-solves from two things: the clip motion remaining from the previous playhead position to the window end, and where the character actually is now. It then skews that tick's slice so the remaining motion lands on the window's single end target (RootMotionModifier_SkewWarp.cpp:152/153/169). That design suits forward-played montages that can be bumped by collision, network corrections or moving targets. But it could fail in reverse because the warp keeps stepping toward the end target with a freshly solved skew, and the path drifts. The built-in code also don't have mid-reverse handling so a warp window will always skew to its end. 

The corner turn needs the stick to scrub the playhead freely, including pausing, reversing and settling back to rest poses. So it uses a warp that's a fixed function of the playhead instead: pose(t) = clip path(t) + Error · Alpha(t), with Error fixed when the turn starts and Alpha the progress along the clip's own motion. The same t always gives the same pose, so every in-between pose retraces exactly. The correction still only happens while the clip is moving, and the endpoints still land exactly on the targets. What we give up is ad-hoc robustness (reacting to bumps and moving targets) and editor-authored warp windows. Neither matters for a static corner with an unswept move in single-player. On a moving surface the function stays the same, with its ends carried by the skin: see [Climbing a moving giant: Corner turn](climb-moving-giant.md#corner-turn).

The custom warp works better in replication. It is still a step function with minimal state (easier to correct), and since the character position is fully determined by `t`, remote character will follow the real path.


| | Built-in Motion Warping | Custom playhead warp |
|---|---|---|
| **Model** | Correction re-solved every tick: remaining clip motion → (target − current position) | Fixed function of the playhead: `pose = Warped(t)` |
| **Authoring** | Notify-state windows in the clip, a modifier type + settings per window, named targets | Strike boundaries from the `CornerRest` notify; skew + slerp in code; correction spread over the whole strike |
| **Playing forward** | ✅ | ✅ |
| **Pausing** | ✅ (zero delta → no motion, no correction) | ✅ |
| **Reversing / settling back** | ❌ Windows only work forward: a window activates only while the previous position is inside it, is removed once past its end or on a jump in position, and records its start position on activation (`RootMotionModifier.cpp:245-276, 313-317`). Scrubbing back into a finished window recreates it from wherever you are → the path drifts | ✅ Retraces exactly |
| **Moving target / bumps** | ✅ Adapts (reads the actual position) | ❌ Ignores them (fine: static corner, unswept move) |
| **Mover integration** | Through `FLayeredMove_AnimRootMotion`, which runs on the montage's own clock (forward only) | Direct, in the corner mode |
| **Debug** | `a.MotionWarping.Debug` | Silver "unwarped clip end" ghosts under `game.climbing.DebugCornerTurn` |

**Splitting each clip into two strike clips doesn't change this:** each half is still forward-only under the built-in warp. Splitting only enables the fully built-in pipeline for a *strike-gated* turn (each strike a forward-played montage, no scrubbing or settle-back). With the custom warp, one continuous clip is simpler: a single Sequence Evaluator, and the rest pose is just a time.

**Possible middle ground (not done):** author standard `MotionWarping` notify-state windows on the clips (targets `CornerMid`/`CornerEnd`, SkewWarp settings), and have the code read their times, targets and flags while still evaluating them with the playhead warp. That gives standard authoring plus control over *where* in each strike the correction happens, and the same clips would also work with the built-in warp if played forward as montages.
