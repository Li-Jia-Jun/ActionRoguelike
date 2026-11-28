# Climbing

Design decisions for the Mover-based climbing system, agreed before implementation.
Following Vitor Cantão's tutorial *in concept*, translated from CMC to Mover.
The code lives in `Source/ActionRoguelike/Player/Movement/` (the climb, mantle and corner modes, `URogueCharacterMoverComponent`, the limb solver and its Control Rig node).

## Docs

| Doc | Covers |
|---|---|
| [Enter detection & wall contact](climb-enter-detection.md) | the forward sweep, the 3×5 grid and its gates, the wall-vs-walk rule, the dominant plane, enter / exit, the standoff controller |
| [Surface map & warp](surface-warp.md) | the marched surface map, the warp formula, per-joint, reach rule, pins + leash through the map |
| [Hang](hang.md) | hang states, a hanging foot letting go, the procedural dead hang, the hang anim recipe, hang-move experiments, the planned tuck |
| [Limb IK](limb-ik.md) | pins (where + how much: predictive placement, IK follow, corner pins, foot probes) and the Climb Limb IK swivel solver |
| [Stopping well: the idle retreat](idle-retreat.md) | bad-segment skip, sequenced retreat, re-grip swing, weight shift, reach leash + cap, clip-switch blend |
| [Climb locomotion](climb-locomotion.md) | the body follows the clip: the ClimbDistance curve, speed blending (the math), the 8-direction input settle, the ring-walk blendspace input, round → square, scalar vs full root motion |
| [Mantle up & down](mantle.md) | the shared skeleton, the top-out probe + lip scan + steep tilts, the always-succeed mantle down, the retarget fix, the start- and end-pose seams |
| [Corner turns](corner-turns.md) | the corner probe, the input-driven turn, the custom playhead warp |

## Architecture

### Design stance: forgiving + snapping
- Thresholds lean lenient; the character snaps to the dominant plane rather than conforming exactly. Tighten only if players climb things they shouldn't.

### Target pipeline (Mover-native)
`Climb mode (state + GetPredictedTrajectory)` → `PoseSearch / Motion Matching picks clip` → `Motion Warping aligns root to target` → `Control Rig IK refines limbs` → `procedural tuck fallback`.

### Traversals: mantle & corner turns (hybrid)
- Sustained climb stays **procedural** (grid → dominant plane → orient + IK, BOTW-like); mantle and corner turns are **authored, motion-warped root-motion clips** (AC/Uncharted style, matching the anim packs). BOTW-style tutorials only cover sustained climb + a basic top-out, not these authored clips.
- All three share one **skeleton**: grid boundary flag → directed probe finds the target transform → pick clip (chooser or Pose Search) → Motion Warp to target → play as an `AnimRootMotionLayeredMove` (input locked, lip collision relaxed) → hand off to climb/walk.
- **Mantle:** top rows miss → up-and-over probe finds lip + landing → warp + root motion up and over.
- **Corner turns:** a side column misses → side probe classifies **inner** (concave, perpendicular wall also hits) vs **outer** (convex, face wraps away) → matching clip warped to the new face → resume climb on the new dominant normal.
- **Hand-offs fade every published signal.** When a traversal's montage takes over the pose, the component's outputs for the old pose (the blendspace input, the limb IK weights, the weight shift, the flags the AnimBP reads) must stay continuous until the montage is fully in: fade them at its blend-in rate or freeze them. A step in any of them pops, because the montage is still near weight 0 when it happens. See [Mantle: start pose](mantle.md#start-pose-climb--montage).
- Reference: UE5 **Game Animation Sample** traversal system (chooser + Motion Warping), not a BOTW tutorial.

### Mode tags — `Mover.Climb.*`
- Every climb-family mode carries **one child of `Mover.Climb`** in its constructor (`GameplayTags.AddTag`), the same mechanism as Mover's own `Mover.IsOnGround` / `Mover.IsInAir`: `Mover.Climb.Sustained` (sustained climb), `.MantleUp`, `.MantleDown`, `.CornerTurn`. Declared in `RogueSharedGameplayTags`.
- **Queries:** `IsInClimbState()` = `HasGameplayTag(Mover.Climb, non-exact)` — the parent matches any child, so a future climb mode joins by adding its own child tag and no caller changes. `IsClimbing()` / `IsMantling()` / `IsMantlingDown()` / `IsCornerTurning()` = their child tag, exact. Same sync-state buffer as `GetMovementModeName()`, so no tick of disagreement. (Mode *names* still key registration and transitions.)
- **Scope decision: tags for MODE only.** Discussed tagging everything (lower-body / IK states) for a fully tag-driven AnimBP; rejected for now. Tags are booleans that don't enforce exclusivity; per-limb IK flags must travel with their data (the world-origin grip bug was a flag/data split); continuous values (alphas, intent, playhead) can't be tags. Coarse body states (e.g. `Mover.Climb.Hanging` as a Mover external tag) get a tag only once a *gameplay* consumer needs one (stamina, ability blocking). Note `UMoverComponent::HasGameplayTag` is not `BlueprintThreadSafe`; if the AnimBP moves to thread-safe update, feed it a game-thread snapshot (a tag container + plain data — container `HasTag` *is* thread-safe), Lyra-style.

### Data split: sim vs anim
- **Sim** (climb mode / sync state): minimal — dominant normal + point only.
- **Anim** (component, game-thread, like `CurrentWallHits`): full per-sample grid + the `IsLowerBodyHanging()` / `CanMoveWhileClimbing()` bools, the per-foot `LeftFootProbe`/`RightFootProbe` (`bHanging` + foothold `TargetLocation`/`TargetNormal`), the limb pins + weight shift + `ClimbLimbIKPlanes` for the Control Rig, and the legacy `LowerBodySupport`/Upper/Left/Right scalars.

## Tuning knobs
`MinHorizontalDegreesToStartClimbing`, grid dimensions & footprint (width/height/reach), `ClimbTopRowMinHits` (grab/cling) + `ClimbTopRowMinHitsToMove` (traverse), `ClimbLowerBodyRowCount` (leg-footing band), normal-consistency angle, per-foot IK search radius + interp/hysteresis, tuck offset. (Hang-blend smoothing lives in the AnimBP now, not a C++ knob.)

## Debug draw legend

**Switches:**
- `game.climbing.DebugDraw` (on by default): detection, pins, corners, mantles.
- `game.climbing.DebugSurfaceMap` (on by default): the surface map.
- The Control Rig nodes' `DebugSettings`: in PIE they need `ControlRig.EnableDrawInterfaceInGame 1`.
- `game.climbing.DebugLeash` only logs; it draws nothing.

**Rule of thumb** (a few draws differ; the tables are exact):
- **Probes:** green = valid · orange = hit something, but it doesn't qualify · red = miss or blocked · silver = a side trace for information.
- **Limbs and body:** orange = an adjustment in progress, not an error · yellow = the part a limb can't reach · red = a limit the system couldn't satisfy.

### `game.climbing.DebugDraw`

**Detection** ([Enter detection](climb-enter-detection.md))
| Draw | Colors |
|---|---|
| Sweep capsule | green = something ahead · white = nothing |
| Sweep hits | blue points, cyan normals |
| Grid traces | green = valid · orange = hit, but not a wall or not facing · red = miss |
| Dominant plane arrow | green = climbable · red = failed a gate |

**Feet and pins** ([Limb IK](limb-ik.md))
| Draw | Colors |
|---|---|
| Foot probe sweep | green = foothold · red = hanging |
| Contact probe (hold traces) | magenta = contact found · silver = miss |
| Climb pin sphere | cyan = approaching · green = locked |
| Corner pin sphere | green = held · red = (re)acquired this tick |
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

**Corner turns** ([Corner turns](corner-turns.md))
| Draw | Colors |
|---|---|
| Inner probe | yellow = valid inner wall · red = obstruction or not climbable · silver = nothing there |
| Edge probe | silver = the face continues · orange = the face ends (an outer edge) |
| Wrap probe | yellow = valid outer face · red = not |
| New face's hand rows | green = valid · red = not |
| Corner line and label | white line; the label turns red when the angle is out of range |
| Mid ghost | cyan · red = blocked |
| End ghost | green = available · orange = fits, but the new face has no hand purchase · red = blocked |
| During the turn | strike targets cyan (Mid) / green (End) vs silver = where the unwarped clip would end · capsule target yellow while turning, magenta while holding |

**Mantle up** ([Mantle](mantle.md))
| Draw | Colors |
|---|---|
| Overhead ray | green = no face, so a lip · red = the face continues |
| Landing down-trace | green = walkable · orange = not walkable · cyan point = the landing hit |
| Rest capsule | green = fits and in the height window · red = not |
| Yellow arrow | the mantle is available |
| Purple sphere | landing target (`MantleForward`) |
| Spheres at commit (3 s) | cyan = precise lip (`MantleUp`) · white = raw averaged lip hit |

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
| Cells | teal points, short normals, wireframe |
| Flat-wall spot → cell | orange = the cell is behind the flat wall · blue = in front (around a curve it also slides sideways) |
| Empty cell | red dot at its flat-wall spot |
| Start cell | white ring |
| Grid outline | grey, laid flat on the plane, with a white readout of the cell count and gap range (or "no start cell") |
| Pin through the map | purple line + point: a hold's flat-wall spot → its warped spot |

### Control Rig nodes (`DebugSettings`)
| Node | Colors |
|---|---|
| Climb Limb IK | swivel circle green = allowed, red = blocked · white = chosen spoke · yellow spoke = the preferred one, when moved off it · yellow line = the clamped part of the target · grey = colliders |
| Climb Surface Warp | cyan = flat → warped hand / foot · orange = the reach rule moved it · fades toward grey as the warp fades past the wall's edge · teal points = the map (`bDrawSurfaceMap`) |


## TODO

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
