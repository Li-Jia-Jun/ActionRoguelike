# Climbing

Design decisions for the Mover-based climbing system, agreed before implementation.
Following Vitor Cantão's tutorial *in concept*, translated from CMC to Mover.
The code lives in `Source/ActionRoguelike/Player/Movement/` (the climb, mantle and corner modes, `URogueCharacterMoverComponent`, the limb solver and its Control Rig node).

## Tuning a character

Open `/Game/ActionRougelike/Player/DA_Climb_Default` to tune the player. In `BP_PlayerCharacter`, select `MoverComp` and look under **Mover → Climbing → Climb Profile** to see the assigned asset. Duplicate the profile before tuning a separate character or style. Every character assigned the same asset shares its values.

| Profile category | What to tune |
| --- | --- |
| Surface | **Detection** checks grab eligibility. **Surface Map** samples the nearby wall and possible holds. **Climb Frame** derives the local contact plane and smoothed normal that guide the body. **Capsule** and **Rolling Ball** handle clearance. |
| Locomotion | **Entry**, **Braced Climbing**, **Ceiling** and **Turn In Place**. Braced Climbing includes the movement limits previously in `BP_ClimbMode`. See [hanging climb](hang.md#trying-it-in-testclimbangles) for ceiling strides and gaze. |
| Procedural Animation | Limb setup, hand and foot probes, IK, reach, idle retreat, re-grips, weight shift, dead hang and body swing. |
| Traversal | Mantle up and down, corner detection, corner turns and get-up. |
| Moving Surface | **Anchoring** and **Orientation** apply across surfaces. **Rigid Mover** sets the delay before adopting a spinning platform's frame. **Animated Mesh** controls when movement under a planted hold refreshes the resting map. [**Forced Hang**](hang.md#forced-hang-on-a-moving-wall) controls release thresholds, recovery and body clearance. |

For a temporary style change, call **Set Climb Profile Override** on that character's mover. Pass **None** to return to its assigned asset. **Get Active Climb Profile** resolves the override first, then the assigned asset, then native defaults. The native defaults omit the player's animation references, so start a new style by duplicating the player profile.

The mover keeps each character's live map, grips and movement state. A planned hand exchange keeps its reach, timing, gaze and swing settings through landing. Other settings are read as needed. Switch styles that change capsule dimensions, skeleton bindings or traversal assets between climbs.

## Docs

| Doc | Covers |
|---|---|
| [Grab, hold & the climb frame](climb-enter-detection.md) | two seed rows (the hands first) + the lip search, per-sample vs body rules, the climb frame from the map, the grab (detect far, fire on contact or time-to-contact), stay / move, the entry phase (approach, brace, IK arming, input dead zone), the standoff controller, the climb capsule (the torso: half height + vertical offset, growing back by the smallest push-out, the root ease), further reading on body swing |
| [Surface map & warp](surface-warp.md) | the marched surface map (seed rows, a geometry-only march, who reads it), the warp formula, per-joint, reach rule, pins + leash through the map |
| [Hang](hang.md) | foot release, wall dead hang, suspended ceiling travel, the two-mass pendulum and its tuning controls |
| [Ceiling climbing](climb-ceiling.md) | research and prototype notes on suspended idle, shared upper-body IK and human hand-over-hand travel |
| [Body swing physics](swing-body-physics.md) | how the rig finds the resting hang, simulates arm tension and hip swing, and applies the result to the skeleton |
| [Limb IK](limb-ik.md) | pins (where + how much: predictive placement, IK follow, corner pins, foot probes) and the Climb Limb IK swivel solver |
| [Stopping well: the idle retreat](idle-retreat.md) | bad-segment skip, sequenced retreat (also at a corner turn's rest, the turn's idle), re-grip swing, weight shift, reach leash + cap (a limb it drags at rest joins the re-grip queue), clip-switch blend |
| [Climb locomotion](climb-locomotion.md) | the body follows the clip: the ClimbDistance curve, speed blending (the math), the 8-direction input settle, the ring-walk blendspace input, round → square, the move direction along the surface, the stride check, scalar vs full root motion |
| [Mantle up & down](mantle.md) | the shared skeleton, the top-out's lip march + landing + rim rest, steep tilts, the upright ease (and why warp rotation can't do it), the slab get-up's design (built as [Get up](get-up.md)), the always-succeed mantle down, the retarget fix, the start- and end-pose seams |
| [Get up](get-up.md) | lying on walkable ground: one rule in the mover component for every state no fixed clip owns (the climb, a corner turn's rest) - lying within 25° for 0.2 s, until past 30°; the climb holds the ground, and any stick or jump gets up; the get-up puts the clip's first frame on the ground under the pelvis (a clip lying by its root stands the capsule up by its root motion), holds the mesh where the climb had it and eases it in with the montage's blend weight, and its floor follows a curved surface under the root; shallow tops (the face meets the top at under 30°) aren't mantled: crawl over, then get up; setup (the montage) |
| [Corner turns](corner-turns.md) | climb on, climb over, or turn (the rolling ball's curve / step / corner checks and what to tweak; the **depth bands**: climb over ≤ 25 cm, blocked 25–75 cm, turn ≥ 75 cm), the corner probe, blocked → turn, the input-driven turn, predicted pins (clip corner → real crease), the custom playhead warp |
| [Animated giant](climb-animated-giant.md) | climbing a walking giant: the giant itself, rigid per-bone pieces vs a deforming climb mesh (measured cracks and gaps), what shipped games did, the climb mesh reduction + Compare Meshes, the Climb trace channel + the giant's collision rules (camera), the engine's per-poly test and its cost (22.5 ms, broken down), our own skinned climb surface + climb query wrapper (measured 1.5–6.2 ms with brute force), per-region trees (BVH: bake, lazy refit, leaf size 4; measured 0.4–0.7 ms), skinning only the regions reached (loose boxes from the bones, why a 1 cm margin; measured 0.3–0.8 ms), proposals to make the queries cheaper |
| [Standing on a giant](climb-giant-floor.md) | walking on and around the giant: its physics bodies inside the skin block Pawn, the climber ignores the whole giant in the climb modes (switched on Mover's mode change), floor tiles (a box under each pawn tied to a skin point, the five-probe plane fit, re-placing at h = d²/2R, the two-tile hand-over Mover's based movement needs), guards, tick order, tuning |
| [Moving giant](climb-moving-giant.md) | base-relative climbing: the climb rides the skin before it climbs (the body by a point of the skin under its climb frame, each held limb by its own hold; a triangle + barycentric anchor, P′ = To + ΔR (P − From)), which point to ride and why not Mover's base, what is carried, handing the move to Mover (`CheckForExternalMovement`), tick order, the let-go's velocity; the climber's own up (rides the skin's roll instead of being stood upright under its holds, settles to gravity's while the stick moves the body; traversals wait for upright); the turn in place (the "lizard turn": n = ⌈roll / 40°⌉ even steps, each a turn about the hips, the hands first with the spine bending after them, then the feet; the limbs step as an idle-retreat plan of singles, the body moves only while a limb is in flight); the corner turn's ride (three spots - the start, the crease, the new face - carry its strikes' ends and its corner, X′ = To + ΔR (X − From); the warp lands on both carried ends; locked holds ride their own triangles; the face it ends on handed to the climb; its rest is its idle, the re-grip queue's); the mantles' anchors, next |
| [Rigid movers](climb-rigid-movers.md) | the climb rides rigid moving pieces (a fan, a platform) like a creature's skin: one anchor (`FRogueRideAnchor`) with two sources, the same motion P′ = To + ΔR (P − From); opting in (the tag `Climb.RidesMover` on the component or its actor, Movable, not simulating physics); tick order on what moves it; the capsule ignores only the ridden piece; on a spin faster than the settle the climber's up uses the mover's frame; the teleport guard |
| [Skin stretch](climb-skin-stretch.md) | how much the giant's skin deforms under its clips, measured before choosing the traversals' anchors: Measure Stretch (a button on the climb surface data, and a commandlet), between pairs of skin points along the skin: the span change, the ride drift (the error of riding another point's anchor) and the normal turn; the self-check; the giant's numbers (close to rigid at idle; in the walk, 98% of hand-span pairs change by less than 20 cm, while corner-turn spans drift 20 cm at the median); what they suggest |

## Architecture

### Design stance: forgiving + snapping
- Thresholds lean lenient. The capsule lies against one climb frame (the body strip's average) rather than conforming exactly; the pose and the limbs conform through the surface map. Tighten only if players climb things they shouldn't.

### Target pipeline (Mover-native)
`Climb mode (state + GetPredictedTrajectory)` → `PoseSearch / Motion Matching picks clip` → `Motion Warping aligns root to target` → `Control Rig IK refines limbs` → `procedural tuck fallback`.

### Traversals: mantle & corner turns (hybrid)
- Sustained climb stays **procedural** (surface map → climb frame → orient + warp + IK, BOTW-like); mantle and corner turns are **authored, motion-warped root-motion clips** (AC/Uncharted style, matching the anim packs). BOTW-style tutorials only cover sustained climb + a basic top-out, not these authored clips.
- All three share one **skeleton**: a boundary of the wall (the face ending overhead, the hand row ending to a side) → directed probe finds the target transform → pick clip (chooser or Pose Search) → Motion Warp to target → play as an `AnimRootMotionLayeredMove` (input locked, moved unswept so the lip doesn't snag it; the capsule keeps its collision, so it stays in its triggers and can be hit) → hand off to climb/walk.
- **Mantle:** the face ends overhead → up-and-over probe finds lip + landing → warp + root motion up and over.
- **Corner turns:** the surface map's hand row ends to a side → side probe classifies **inner** (concave, perpendicular wall also hits) vs **outer** (convex, face wraps away) → matching clip warped to the new face → resume the climb on the new face.
- **Hand-offs fade every published signal.** When a traversal's montage takes over the pose, the component's outputs for the old pose (the blendspace input, the limb IK weights, the weight shift, the flags the AnimBP reads) must stay continuous until the montage is fully in: fade them at its blend-in rate or freeze them. A step in any of them pops, because the montage is still near weight 0 when it happens. See [Mantle: start pose](mantle.md#start-pose-climb--montage).
- Reference: UE5 **Game Animation Sample** traversal system (chooser + Motion Warping), not a BOTW tutorial.

### Mode tags — `Mover.Climb.*`
- Every climb-family mode carries **one child of `Mover.Climb`** in its constructor (`GameplayTags.AddTag`), the same mechanism as Mover's own `Mover.IsOnGround` / `Mover.IsInAir`: `Mover.Climb.Sustained` (sustained climb), `.MantleUp`, `.MantleDown`, `.CornerTurn`. Declared in `RogueSharedGameplayTags`.
- **Queries:** `IsInClimbState()` = `HasGameplayTag(Mover.Climb, non-exact)` — the parent matches any child, so a future climb mode joins by adding its own child tag and no caller changes. `IsClimbing()` / `IsMantling()` / `IsMantlingDown()` / `IsCornerTurning()` = their child tag, exact. Same sync-state buffer as `GetMovementModeName()`, so no tick of disagreement. (Mode *names* still key registration and transitions.)
- **Scope decision: tags for MODE only.** Discussed tagging everything (lower-body / IK states) for a fully tag-driven AnimBP; rejected for now. Tags are booleans that don't enforce exclusivity; per-limb IK flags must travel with their data (the world-origin grip bug was a flag/data split); continuous values (alphas, intent, playhead) can't be tags. Coarse body states (e.g. `Mover.Climb.Hanging` as a Mover external tag) get a tag only once a *gameplay* consumer needs one (stamina, ability blocking). Note `UMoverComponent::HasGameplayTag` is not `BlueprintThreadSafe`; if the AnimBP moves to thread-safe update, feed it a game-thread snapshot (a tag container + plain data — container `HasTag` *is* thread-safe), Lyra-style.

### Data split: sim vs anim
- **Sim** (climb mode / sync state): minimal — the climb frame (normal + point), the move basis and the gates, read from the component.
- **Anim** (component, game-thread): the surface map (`ClimbSurfaceMap`) + the `IsLowerBodyHanging()` / `CanMoveWhileClimbing()` bools, the per-foot `LeftFootProbe`/`RightFootProbe` (`bHanging` + foothold `TargetLocation`/`TargetNormal`), the limb pins + weight shift + `ClimbLimbIKPlanes` for the Control Rig.

## Tuning knobs
`ClimbEntryContactGap` / `ClimbEntryLeadTime` / `ClimbEntryMaxGap` (when the grab fires), `MinHorizontalDegreesToStartClimbing`, `ClimbHandWindowHalfWidth` + `ClimbHandRowMinCells` (grab/cling) / `ClimbHandRowMinCellsToMove` (traverse), `ClimbHandRowLipSearch`, `MaxWallTiltFromVerticalDegrees` (the body's overhang) / `ClimbSurfaceCeilingDegrees` (per sample), `ClimbFitSkin`, `ClimbWallStandoff` (the body's distance from the wall) + `ClimbCapsuleRadius` / `ClimbCapsuleHalfHeight` / `ClimbCapsuleVerticalOffset` (the climb capsule), `ClimbVisualEaseHalfLife` + `bClimbCameraKeepsWalkingHeight` (the root ease), `bClimbFrameShapeNormals`, the map's extent + `ClimbSurfaceMapMoveLead` (how far past the limbs' holds it reaches toward the stick) + `ClimbSurfaceMapMaxTurnPerCell` (a curve vs a corner), `ClimbFrameNormalSmoothingSpeed`, `ClimbMoveLookahead`, the entry (`ClimbEntry*`), `CornerBlockedMaxReach`, `MantleMinLedgeHeightFromFeet` / `MantleMaxLedgeHeightFromFeet` + `MantleLipMarchStep` (when the top-out arms), `MantleMaxWalkableSlopeDegrees` (walkable vs face: the mantle's probes and landing, and the climb's hand-off to walking), per-foot IK search radius + interp/hysteresis, tuck offset. The mover blends each leg through the [foot pin’s HangAlpha](hang.md#a-hanging-foot-lets-go).

## Debug

**Switches:**
One switch per feature, **all off by default**, under one master (`RogueClimbDebug.h`):
- **`game.climbing.DebugDraw`, the master** (on by default): on leaves each switch below to itself; off turns every climb debug off at once, draws and logs, whatever its own switch says. It never turns one on.
- `game.climbing.DebugClimbMove`: the sustained climb and its limbs: the grab, the entry, the stride check, the move input, the dead hang, feet and pins, the leash, the idle retreat and the weight shift.
- `game.climbing.DebugCornerTurn`: the corner probes and their verdicts (with the blocked stride's "turn offered" label), and the turn.
- `game.climbing.DebugMantle`: the mantle up and down.
- `game.climbing.DebugGetUp`: lying and the get-up ([Get-up](get-up.md)).
- `game.climbing.DebugSurfaceMap`: the surface map, drawn 2 cm off the surface (`ClimbSurfaceMapDrawLift`) so it doesn't sink in.
- `game.climbing.DebugClimbRide`: the points a moving surface carries ([Climbing a moving giant](climb-moving-giant.md), [Rigid movers](climb-rigid-movers.md)).
- `game.climbing.DebugRollingBall`: the corner probe's rolling balls.
- `game.climbing.DebugLeash` only logs; it draws nothing.
- `game.climbing.DebugShake` only logs: one line per tick while climbing, with the body's motion in the climb frame, to find a jitter ([Grab & hold](climb-enter-detection.md#debug)).
- `game.climbing.DebugHangSwing` records the ride, physics, arm reach correction and final pose. See [measuring swing jitter and pops](swing-body-physics.md#measuring-swing-jitter-and-pops) for CSV export.
- `game.climbing.DebugHangDamping 1` shows grip-relative speeds and [live damping](swing-body-physics.md#damping-fast-swings) for the chest and pelvis on screen. It works independently of the swing log.
- The giant's own: `game.climbing.DebugClimbSurface` and `game.climbing.DebugClimbFloor` (levels).
- Not under the master: the Control Rig nodes' `DebugSettings` (in PIE they need `ControlRig.EnableDrawInterfaceInGame 1`), and the ground's `game.anim.DebugFootIK`, which isn't the climb's.

**Rule of thumb** (a few draws differ; the tables are exact):
- **Probes:** green = valid · orange = hit something, but it doesn't qualify · red = miss or blocked · silver = a side trace for information.
- **Limbs and body:** orange = an adjustment in progress, not an error · yellow = the part a limb can't reach · red = a limit the system couldn't satisfy.

### `game.climbing.DebugClimbMove`

**Grab, entry and stride** ([Grab & hold](climb-enter-detection.md), [Locomotion](climb-locomotion.md#stride-check))
| Draw | Colors |
|---|---|
| Grab predicted capsule | gray = waiting for the body · green = the grab fires · red = arrived, but it doesn't fit |
| Grab gap line and label | yellow = waiting · green = fired; `gap N / fires at M` |
| Entry label | orange, over the head: the distance to the wall, the limb IK's wait (pose curve or delay), the stick's dead zone |
| Stride ghost capsule | green = clear · red = doesn't fit · orange = fits, but the holds, lean or turn fail |
| Stride predicted holds | green = surface · red = none |
| Stride blocked label | green = a corner turn is offered · silver = no corner to turn |

Logs: `[ClimbSurface] the climb can't hold: …` (why the climb dropped), `[ClimbEntry] timed out …`, `[ClimbStride] direction … BLOCKED: …`, `[ClimbCapsule] out of the climb: … pushed out N cm …`.

**Feet and pins** ([Limb IK](limb-ik.md))
| Draw | Colors |
|---|---|
| Foot probe sweep | green = foothold · red = hanging |
| Contact probe (hold traces) | magenta = contact found · silver = miss |
| Climb pin sphere | cyan = approaching · green = locked |
| Corner pin sphere | predicted: cyan = approaching · green = locked; reactive fallback: green = held · red = (re)acquired this tick |
| IK target sent to the rig | white sphere (size = weight), white line to the pin while they differ |
| Reach cap | yellow line = the part of the target the limb can't reach |
| Leash drag | magenta = along the clip's line · orange = to the nearest spot in reach · cyan arrow = the clip's line at the pin |
| Leash failure | red line, root → target (2 s): couldn't keep the limb in reach, so it re-grips |
| Re-grip swing | orange sphere + normal = the current point on the arc |

**Idle retreat and weight shift** ([Stopping well](idle-retreat.md))
| Draw | Colors |
|---|---|
| Retreat plan | orange lines labelled `1 LH`… (3 s): move grip → idle grip, in step order |
| Weight shift | orange sphere + line from the capsule centre = where the pelvis is shifted to |
| Weight shift centroids | orange dot = holds still bearing weight · white dot = all four holds |
| Dead hang ([Hang](hang.md#dead-hang-procedural)) | orange line + sphere from the capsule centre = the body offset (the weight shift is off in a full hang) |

### `game.climbing.DebugCornerTurn`

**Corner turns** ([Corner turns](corner-turns.md))
| Draw | Colors |
|---|---|
| Hand row's end | white dot = where the probe starts (face 1 at the corner) |
| Inner probe | yellow = valid inner wall · red = obstruction or not climbable · silver = nothing there |
| Edge probe | silver = the face continues · orange = the face ends (an outer edge) |
| Wrap probe | yellow = valid outer face · red = not |
| End pose's hand row | green = a hold · red = none |
| Arm label | silver `inner/outer corner N cm away (arm M)`: a corner beyond its arm, not offered |
| Corner line and label | white line; the label turns red when the angle is out of range |
| Mid ghost | cyan · red = blocked |
| End ghost | green = available · orange = fits, but the new face has no hand purchase · red = blocked |
| During the turn | strike targets cyan (Mid) / green (End) vs silver = where the unwarped clip would end · capsule target yellow while turning, magenta while holding |
| Corner frames (3 s, as the turn starts) | orange line = the clip's own corner · white = the real crease · arrows = each face's direction away from the line |
| Predicted hold (3 s, per plant) | orange line = the clip's hold → its spot on the real face · trace magenta = its face, silver = nothing there |

### `game.climbing.DebugMantle`

**Mantle up** ([Mantle](mantle.md))
| Draw | Colors |
|---|---|
| Lip march probes | teal = the face · green = walkable (past a rounded lip) · gray = miss (past a sharp lip) |
| Yellow sphere | the lip. With none, a gray label instead: `face goes on past N` (out of reach) / `past the lip (no face from N up)` |
| Landing down-trace | green = walkable · orange = not walkable · cyan point = the landing hit |
| Rest capsule + label | green = ready · red = not. The label names every failing check (`rounded lip 172 cm (145-180)`, `no walkable top`, `starts inside X (N cm)`, `rests on N deg (max M)`), or reads `ready: sharp lip N cm` |
| Rest contact | dot + normal arrow: green = walkable · red = too steep. A green line from the centre to the ground = accepted as a rim rest |
| Magenta capsule + arrow | the fit sweep started inside something; the arrow is its push-out |
| Yellow arrow | the mantle is available |
| Purple sphere | landing target (`MantleForward`) |
| Spheres at commit (3 s) | cyan = precise lip (`MantleUp`) · white = raw averaged lip |

Log: `[MantleProbe] ledge ready: …` / `lip in reach, can't mantle: …`, with every failing check in full, once the verdict has held 0.15 s.

**Mantle down** ([Mantle](mantle.md#mantle-down))
| Draw | Colors |
|---|---|
| Arm capsule | green = empty, so an edge ahead · red = blocked (the ground continues) |
| Backward rays | green = a face · orange = hit, but not a face · red = miss |
| Clearance corridor | green = armed · red = blocked · yellow = clear, but the facing or face-height gate failed |
| Facing arrow | green = OK · magenta = facing is the blocker |
| Face-normal arrow | green = OK · orange = the face is too short |
| Targets, when armed | yellow sphere = lip target · purple sphere = hang target · purple capsule = the final hang capsule |

### `game.climbing.DebugSurfaceMap` ([Surface map & warp](surface-warp.md))
| Draw | Colors |
|---|---|
| Grab probe miss | orange line: the hand row's body-column trace out to its reach (no map drawn) |
| Wireframe | teal = marched from the hand seed · olive = from the feet seed (past a ledge or gap) · the seed rows drawn thicker |
| Cell dots | the wireframe colour = a wall · sky blue = a walkable lean · pink = a ceiling (both recorded, not stops) |
| Flat-wall spot → cell | orange = the cell is behind the flat wall · blue = in front (around a curve it also slides sideways) |
| Empty cell | red dot at its flat-wall spot |
| Seeds | white rings: the hand seed (the start cell) and the feet seed |
| Row labels | `hand row (idle clip, on a lip N cm below): N hold(s)` white / red (too few) · `feet row (idle clip): braced` white / `hanging` orange; `fallback height` without the idle clip's contacts |
| Grid outline | grey, laid flat on the plane, with a white readout of the cell count and gap range (or "no hold at the hand row") |
| Body strip | white dots, bigger = more coverage |
| Climb frame arrow | white = the surface under the body · orange = the strip's surface (nothing under the body) · red = a lean the body can't climb at; the label gives the lean |
| Move direction | light yellow: a dot where it was read (ahead on the surface), an arrow along the direction moved |
| Pin through the map | purple line + point: a hold's flat-wall spot → its warped spot |

### Control Rig nodes (`DebugSettings`)
| Node | Colors |
|---|---|
| Climb Limb IK | swivel circle green = allowed, red = blocked · white = chosen spoke · yellow spoke = the preferred one, when moved off it · yellow line = the clamped part of the target · grey = colliders |
| Climb Surface Warp | cyan = flat → warped hand / foot · orange = the reach rule moved it · fades toward grey as the warp fades past the wall's edge · teal points = the map (`bDrawSurfaceMap`) |

## TODO


- Key points
  - surface map marching
  - in-place clips
  - idle retreat from ill pose (limb schedule, bezier curve swing, body weight shift)
  - hang and dead hang

- Demo
  - climb boolean walls
  - climb thin walls, show corner turn
  - 


- More adaptive climb
  - cannot move forward for some reason
  - capsule slides on curve surface when there is no input
  - move to a hand void spot then stuck
  - mantle up/down on edges that has small bumps on surface

- Climbing + Combat
  - GAS stamina
  - Mantle takedown (on moving platform): grab ankle (IK), Enemy fall clip + Ragdoll takeover
  - On hit loose grip (L+R)
  - Warp settings into UDAtaAsset for designers to tweak

- Sync markers for diagnoal blends

- Corner turns fail cases:
  - Tilted walls
  - When climbing diagonally

- Find a better animation package have better hanging: 8 dir move + corner. Candidates:
  - https://www.fab.com/listings/d33b6e39-06fd-4530-be40-96ffcaf22f4b (8 dir move, no corner, no mantle)
  - https://www.fab.com/listings/6463c64d-8e64-43cb-832a-74566ef55198 (2 dir move, corner, air entry, mantle)

- Climb on animated surface (need in-place body swing animation).

- Climb on uneven surfaces (especially surface intersections) — milestone 8 above.

- Upper body misses but still can climb.

- Async probe.

- Camera zooming out when climbing.                     
