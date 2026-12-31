# Climbing — Mantle up & down

A mantle uses a **root-motion montage** warped onto probed targets. **Mantle up** carries the climber over a ledge into Walking. **Mantle down** takes a standing or crouched character over an edge into Climbing.

```
probe → two warp targets (trace the corner, don't cut it) → root motion in its own mode → hand off
```

Both work on walls tilted up to ±40°. The one rule to remember for the top-out: **it reads the lip, not the landing**. Probes march up the wall until they stop hitting the face, and the mantle arms when `Min ≤ lip rise ≤ Max`: the lip's height along the wall from the feet. The same rule finds a sharp edge and a rounded top. Part of the [Climbing docs](README.md).

![Mantle side views: up and over with the lip march up the face, the landing down-trace and capsule sweep, and two warp targets; down with the arm capsule, backward rays, clearance corridor and two warp targets](images/mantle.svg)

## Up vs down
| | Mantle up (top-out) | Mantle down |
|---|---|---|
| Trigger | Push **up** at a ledge (contextual) | Tap **R**, only when already validated |
| From → to | Climbing → **Walking** | Walking → **Climbing** |
| Mode / transition | `URogueMantleMode` / `URogueMantleTransition` | `URogueMantleDownMode` / `URogueMantleDownTransition` |
| Warp windows | `MantleUp` → the lip, then `MantleForward` → the landing | `MantleDownForward` → the lip pivot, then `MantleDownDown` → the hang |
| Capsule rotation | Wall tilt → upright, on `MantleUprightBlendEventTag` | Rotation warp aligns the approach at the lip, then tilts into the hang |
| Status | Done | Done |

## Standing and crouched variants

`DA_Climb_Default` assigns `Mantle_Up_Crouch_Montage` to **Mantle Crouch Montage** and `Mantle_Down_Crouch_Montage` to **Mantle Down Crouch Montage**. Each optional clip uses the play rate and warp names for its direction. Leaving one empty falls back to the corresponding standing clip.

- **Up** uses `ShouldCrouchOnLanding` on the supporting component from the landing sweep. If the capsule catches a steep rim, the accepted centre-line ground hit supplies that component. The lip still anchors the traversal.
- **Down** reads `IsCrouching()` while the character is grounded. It includes both Mover's stance and the [floor tag](climb-giant-floor.md#crouching-on-tagged-surfaces).
- **During the move** the chosen montage drives the mesh, root motion, warp windows and forced-hang checks. A stance or support change cannot swap it mid-move. Walking reads the actual floor again on landing.

To check this in `TestClimbGiants`, climb onto the shoulder, release movement, then walk to a valid edge and press **R**. Repeat with **W** held through the landing. Check the standing pair on an untagged ledge. For an interruption, jolt the support before and after the first warp ends and check the catch locations below.

## Shared rules
- **Motion:** a `FLayeredMove_AnimRootMotion` (`OverrideAll`) that ends itself when the montage stops.
  - Completion is read from the sync state: `!LayeredMoves.HasMove<FLayeredMove_AnimRootMotion>()` → the next mode.
- **Own mode** (and `Mover.Climb.*` tag), so `IsClimbing()` is false during it and the climb-exit-to-Falling fling can't fire.
- **Motion Warping without CMC:** `UMoverComponent` auto-wires a `UMotionWarpingMoverAdapter` when the actor owns a `UMotionWarpingComponent`.
- **Two SkewWarp windows**, because one landing target cuts a diagonal through the wall corner.
  - SkewWarp warps the **endpoint, not the path**: the in-between is the clip's own root motion, skewed. An early enough window split is the main lever.
  - A very short window with no speed clamp overshoots (all remaining travel crammed into little time). Fix: a longer window or a clamp.
- **Face and landing angles.** A slope up to `MantleMaxWalkableSlopeDegrees` (40° from horizontal) counts as walkable. The mantle-up probe uses that threshold to find the lip and validate the landing. Mantle-down probes also check the face against `MaxWallTiltFromVerticalDegrees` (40° from vertical). Both limits include a 0.001° tolerance for rounding. See [Grab & hold](climb-enter-detection.md#2-per-sample-vs-the-body-two-rules).
- **Capsule clearance** depends on the direction of travel.
  - Mantle up tests the **walking capsule** at the landing, reduced by `ClimbFitSkin` to allow small overlaps.
  - Mantle down uses its own **Mantle Down Corridor Radius**. The [climb capsule](climb-enter-detection.md#the-climb-capsule-and-the-standoff) keeps its usual size at the handoff.
- **Probe the face wall-relative, the landing world-space:**
  - rays into the face go along `−WallNormal`, with origins at the tilted body's real bottom (`center − WallUp·(CapHH + ClimbCapsuleShift)`);
  - the landing and the capsule fit stay world-vertical, because the character stands upright on top.
- **Mantle up** uses an event to start the upright blend. The movement mode controls the capsule’s up axis.
  - A configured gameplay event holds the entry tilt until the authored frame. The capsule then eases toward the destination tilt.
  - Apply the eased rotation every tick, including frames with a planted root. Otherwise the ease freezes in the clip's tail and the next mode snaps through the remaining angle.
  - **Finish before the blend-out.** The mode hands off when the montage *starts* blending out (`Montage_IsPlaying` turns false, so the root-motion move ends), not at its last frame. `QInterpTo` is ~95% done `3 / speed` seconds after the event (0.37 s at 8), so fire the event at least that long before the blend-out starts.
  - The montage's Blend In / Out can't hide a turn that's left over: they blend the pose inside the mesh's frame, never the frame itself.
  - Send the mantle-up notify through `URogueActionSystemBlueprintLibrary::SendGameplayEventToActor` so the custom action system receives it.
- **Mantle down** takes both translation and rotation from the warped root motion. The second warp window controls how quickly the body leans toward the wall.

## Moving ledges

Both directions follow **one point on the lip** for the whole montage. On a [rigid mover](climb-rigid-movers.md), tag the actor or the moving component `Climb.RidesMover`, set Mobility to Movable and leave Simulate Physics off. A static ledge keeps its world-space targets.

1. **Probe the face.** Mantle up keeps the highest face hit from the central lip search. Mantle down keeps the top face hit and refines it up the wall. The hit identifies the surface even when an authored hand or foot offset moves a warp target away from it.
2. **Commit once.** After the montage starts, `AnchorMantleAtLip` replaces the previous climb anchors with the lip hit. The precise mantle-up edge still comes from the wider scan at commit.
3. **Carry before root motion.** Each pre-simulation tick moves the capsule and republishes both warp targets from the same lip motion. The montage supplies travel relative to the ledge. Mantle down follows the full ledge rotation through both windows. Mantle up follows the full rotation until the upright blend starts, then carries the feet and inherits only yaw.
4. **Hand off.** After mantle down the lip carries the first climbing tick until the climb refreshes its anchors. After mantle up Walking takes over floor movement.

### Forced hang during a mantle

The lip carries the catch targets. `SampleClimbRide` measures the speed and filtered acceleration of that contact before applying root motion. The [forced-hang thresholds](swing-body-physics.md#mode-lifecycle) use the carried surface motion, so climbing over a stationary ledge cannot shake the climber loose.

| Interrupted move | Before the first warp ends | From the first warp's end onward |
|---|---|---|
| Mantle up | Original wall pose | Landing on the top |
| Mantle down | Grip the lip from the wall side | Same lip grip |

**Mantle up** places the hands from the chosen rest pose. Save the wall start and the landing when the montage starts. On top, project the standing feet onto the floor and point the head inland. The switch uses the first named warp window's end in montage time, including equality. Any gap between windows belongs to the landing. If the first window is absent, keep the start throughout.

**Mantle down** places the body from the grips. Carry the highest wall hit from the lip scan in the hanging orientation. At any montage time, trace the two hands across that point using **Forced Hang → Grip Spacing**. A probe just inside the lip finds the top normal. The cross product `WallNormal × TopNormal` points along the edge toward the right hand, so the hands can sit at different heights on a sloping lip. If the probe misses, use the carried wall frame's right axis.

Subtract the idle clip's mean hand offset from the grip midpoint to place the capsule below the edge, facing the wall. The two warp offsets (`MantleDownEdgeBackward` and `MantleDownHangDrop`) still control the uninterrupted animation. Neither shifts this catch.

1. On a jolt, check both grips on the moving component. A missing grip leaves the montage running. A successful catch stops the montage before its next root-motion delta. The capsule moves to the selected frame immediately.
2. Ease the visible body with `ClimbVisualEaseHalfLife` and blend the montage and grips with `RestGripBlendTime`. The solver inherits the chest and pelvis motion from before the catch. Only the moving lip's transform contributes to grip travel. Large corrections can carry limbs through the edge during the blend.
3. Use [ordinary forced-hang recovery](swing-body-physics.md#choosing-a-recovery-pose) on the current surface. On a vertical wall, a lip catch widens the hands into climb idle just below the edge. A prone ground recovery waits for fresh input to get up.

Enable `game.climbing.DebugDraw 1` and `game.climbing.DebugClimbRide 1`. Look for `[ClimbRide] mantle lip` at entry and `[ForcedHang] mantle` at the catch. The latter reports montage time and capsule displacement, plus the switch time and selected surface for mantle up or the carried lip position for mantle down. This assumes the wall, lip and landing move together on one component.

## Mantle up

### Arming probe (`RefreshMantleProbe`, every climbing tick)
The probe first asks one question: have the hands reached the lip? It marches short probes up the wall, and the lip is where they stop reading the face. Above a sharp edge they miss; over a rounded top they hit a slope gentle enough to walk on. Only then does it look for somewhere to stand:

```
lip       = above the highest probe that still hits the face   (face = steeper than MantleMaxWalkableSlopeDegrees)
mantle if   MantleMinLedgeHeightFromFeet ≤ lip rise ≤ MantleMaxLedgeHeightFromFeet   (along WallUp, from the feet)
      and   a walkable top MantleForwardReach inland of the lip
      and   the walking capsule rests on it
```

![Three side views. Sharp lip on a wall: perpendicular probes hit the face (teal), one hits a hold's walkable top lower down (green), the face resumes, then probes miss (gray dashed); the lip sits above the highest face hit, and its rise from the feet is measured against the Min–Max band. Rounded top on a 40° slab: the probes stay teal while the curve is steeper than 40° and turn green where it's walkable; the lip is between them, and its rise is measured along WallUp; the landing is found ForwardReach inland of the lip by a world-down trace. Rim rest: the landing capsule rests on a steep rock rim off its axis, but a line down from its centre finds walkable ground within FloorSweepDistance, so it's accepted.](images/mantle-lip-march.svg)

- **The lip march (`FindMantleLip`):**
  - Probes go **perpendicular into the face** (`−WallNormal`) from `Feet + WallUp·H`, every `MantleLipMarchStep` (10 cm), from one step under Min up to Max. Each reaches `CapR + MantleForwardReach`.
  - Each probe reads one of three things: a steep hit is still the face; a walkable hit is past a rounded lip; a miss is past a sharp lip.
  - The lip sits above the **highest** face hit. A hold's walkable top lower down doesn't end the face, and a face that resumes higher up (a taller wall behind a shelf) means the face goes on.
  - Two bisections between that hit and the probe above it place the lip, to about ±1 cm.
  - The face still hit at the top probe means **the face goes on**: the lip is out of reach. No face hit at all means **past the lip**: it's below the band.
  - Perpendicular, not horizontal: the probes start one standoff off the face at any tilt, so they hit a flat face at the same short range on a wall, a slab or an overhang. A horizontal ray drifts away from a slab and passes under an overhang.
  - Cost: `(Max − Min) / step + 2` traces a tick, plus the two bisections, the landing trace and the sweep.
- **Why the lip, not the landing.** The old gate read the landing's rise along the wall.
  - On a tilt, that rise includes how far inland the landing is (`Reach·sin(tilt)` along the wall), which needed two corrections (below).
  - On a rounded top it never settled at all: the landing trace hit just under its own start, so its reading rode up with the body (228–247 cm against a 180 cm max). The climb crawled on until the slope handed it to walking.
  - The lip is fixed in the world, so its rise falls steadily as the body climbs, on a wall and a slab alike.
- **The landing:** `MantleForwardReach` inland of the lip (horizontally), found by a world-down trace.
  - It starts `MantleForwardReach·tan(max walkable slope) + 10 cm` above the lip, which clears a top rising inland as steeply as is still walkable. It reaches `MantleDownReach` below the lip, for a top that falls away.
  - A trace that starts inside something (a roof low over the top) is no landing.
  - On a rounded top it lands on the crown.
- **The fit:** a **downward capsule sweep** (FindFloor-style) of the walking capsule takes where it rests.
  - It starts `MantleFitSweepClearance` above the landing hit, in free space, so a start-penetration can't read as a blocker.
  - It settles onto a sloped top without a static overlap's false self-hit, and still stops on real obstacles.
  - The sweep's capsule is shrunk by `ClimbFitSkin`; it settles `Skin` lower than the real one would, so the real capsule rests `Skin` above where it stops.
- **Rim rest:** on bumpy, rounded rock the sweep's bottom sphere often rests on a steep facet off its axis. That alone would reject a landing that walking would stand on fine.
  - So it copies Mover's floor query, where either the sweep contact or a line down from the centre may be walkable.
  - A steep contact still fits if a line down from the rest centre hits walkable ground within the walking settings' `FloorSweepDistance` below the feet.
- **Shared walkable threshold.** `MantleMaxWalkableSlopeDegrees` (40°) controls the lip search, the landing trace, the capsule's resting contact and the slope where the climber stops [lying on the ground](get-up.md).
  - A stricter value moves a rounded top's lip higher, since the slope must flatten more before a probe reads walkable.
  - It also makes the climb hold on to flatter slopes.
- **Height display.** With `game.climbing.DebugMantle` enabled, the visible probes span the configured minimum and maximum. The search still samples one step below the minimum so it can find a lip right at the boundary. That extra probe and any refinements below the minimum stay hidden.
- **Reading the result.** The label beside the yellow lip marker shows the estimated rise, the allowed range and the probe verdict. Green means the ledge is ready. Red lists the failed checks. For example, `Lip 121.2 cm  [130-180]  too low` means the landing can be clear while the lip is below the minimum. Search the log for `[MantleProbe]` to see full details once a verdict holds for 0.15 s.

### Precise lip at commit (`ComputePreciseMantleEdge`)
- The same lip march on `MantleLipLateralSamples` (3) columns across `±MantleLipScanHalfWidth`. Each column is refined with `MantleLipScanIterations` (6) bisections (error `step / 2ⁿ`), and the lips are averaged; a column with no lip is dropped. Run once, at commit.
- **The `MantleUp` feet target** uses the same wall frame as the climb. Both the fallback and precise scans use `Lip + WallUp * MantleEdgeUp + WallNormal * MantleEdgeBackward`. This preserves clearance as the wall tilts. A horizontal 20 cm pullback at 40° gives only 15.3 cm of clearance and shifts the target 12.9 cm along the wall.
  - The arming probe writes the same target from its own lip as a fallback; the commit overrides it.
- Independent of the landing, so a lip **higher** than the walk surface works.
- Uses the same `Feet` origin as the arming probe (with `GetClimbSampleUpBias`), or the columns' lips don't line up with the one that armed.

### Steep tilts
On 30–40° walls leaning away, world-up assumptions break: the probes started behind the face and the character mantled into the air. Each fix is a no-op on a vertical wall.
- **Feet along the wall:** `Feet = center − WallUp·(CapHH + ClimbCapsuleShift) + UpBias`, not `Up·CapHH`.
  - With world-up, probe origins sit `CapR − CapHH·sin(tilt)` off the face. That crosses 0 near 40°, so the probes started behind the face.
  - Applied in both the arming probe and the commit scan.
  - It lowers `Feet` by `CapHH·(1 − cos tilt)` (~16 cm at 40°), so a lip reads that much higher on a steep slab. Nudge the band if arming shifts.
- **The band is along the wall:** the lip's rise is measured along `WallUp`, so the trigger window is the same span at any tilt.
- **Gone with the lip gate:** widening the lip scan by `Reach·sin(tilt)`, and subtracting it from the fallback edge. Both corrected for measuring at the landing; the march measures at the lip.
- **The upright ease on a tilt:** the capsule turns by the frame's tilt (0° on a vertical wall, up to 60° on the gentlest climbable slab), in the same time at any angle (`QInterpTo` closes a fixed fraction of the gap each tick).
  - Before the 2026-12-13 fix the ease froze in the clip's tail (see Shared rules), so a slab top-out stood up still leaning toward the slope and popped upright on the hand-off to walking. PIE-verified fine with the fix.
- **Warp rotation doesn't reach the capsule:** the mode drops the warp's rotation, all of it before the upright event and all but the heading after (`MakeFromZX(Up, forward)`). That's why warping the clip's rotation to the slope made no visible difference.
  - Leave Warp Rotation off on both windows: the landing faces the climb's heading anyway.
- **Watch:** the landing capsule centre still assumes the upright blend has finished before the forward warp pins the feet. Tune `MantleUprightBlendSpeed` and the event timing if steep top-outs sit high or sink into the ground.

### [Climb profile](README.md#tuning-a-character) → Traversal → Mantle Up
| Setting | Default | What it does |
|---|---|---|
| `MantleMinLedgeHeightFromFeet` / `MantleMaxLedgeHeightFromFeet` | 170 / 220 cm | Inclusive range of lip heights measured up the wall from the feet. The visible probes cover this range. The search starts one step below it. |
| `MantleLipMarchStep` | 10 cm | The march's step. Smaller finds a thin lip more surely; the bisections set the precision either way |
| `MantleForwardReach` | 55 cm | How far inland of the lip the landing is searched. The probes reach this plus the walking capsule radius |
| `MantleDownReach` | 100 cm | How far below the lip the landing may be |
| `MantleMaxWalkableSlopeDegrees` | 40° | Maximum landing slope from horizontal. Also controls when the climber stops [lying on the ground](get-up.md) |
| `MantleGetUpMaxBendDegrees` | 30° | With a get-up clip, a top the face meets at less than this (the face vs the landing's top) isn't mantled: the climb crawls over the crest and gets up ([Get up: shallow tops](get-up.md#shallow-tops-no-mantle)) |
| `MantleFitSweepClearance` | 40 cm | How far above the landing the fit sweep starts (and how far below it reaches) |
| `MantleLipScanIterations` / `MantleLipLateralSamples` / `MantleLipScanHalfWidth` | 6 / 3 / 20 cm | The commit scan: bisections per column, columns, their spread |
| `MantleEdgeUp` / `MantleEdgeBackward` | 10 / 10 cm | Distance up the wall and outward along its normal. `DA_Climb_Default` uses 5 / 20 cm |
| `MantleUprightBlendEventTag` | unset | The montage's gameplay event that starts the upright ease. Unset = ease from the first frame |
| `MantleUprightBlendSpeed` | 8 | The ease's `QInterpTo` speed: ~95% done `3 / speed` seconds after the event. 0 = snap |

### Capsule tilt
- While climbing, the capsule lies against the wall (`MakeFromZX(WallUp, −WallNormal)`, `bAlignToClimbSurface`, from the climb frame), and the mantle probes shift **along the wall** (`OnClimbAdditionalOffset` through `GetClimbSampleUpBias`).
- The mantle inherits the climb's tilt. An empty `MantleUprightBlendEventTag` starts the upright blend on the first frame. On an overhang this swings the head through the face while the capsule centre is still below the lip. A vertical wall hides the problem because the capsule starts upright.
- `DA_Climb_Default` listens for `GameplayEvent.Player.AnimMantleStartUprightBlending`. The gameplay notify in `Climb_To_MantleUp_RootMotion_Montage` fires at **1.00 s** after the head clears the edge. The pull-up warp ends at 1.497 s and the forward warp starts at 1.503 s. The upright blend overlaps the end of the pull-up so speed 4 has time to settle before the handoff around 1.95 s.
- When tuning another clip, compare a vertical wall with `TestClimbing` Cube13 (30° overhang) and Cube14 (40°). Check the head and upper spine relative to the face and top during the pull, then check the residual capsule tilt on the last mantle frame.

### A get-up for slabs
Considered on 2026-12-13 for slab top-outs, where the wall clip's fold over a 90° corner is too much for a shallow one. Deferred once the upright fix made the wall clip read fine. Built on 2026-12-17 as its own rule, [Get up](get-up.md): it fires when the body lies on walkable ground, not at a lip, so a steep top still mantles. A shallow one, which the face meets at under `MantleGetUpMaxBendDegrees` (30°), isn't mantled at all: the climb crawls over the crest and gets up there ([Get up: shallow tops](get-up.md#shallow-tops-no-mantle)). The design it started from (the built get-up handles the frame gap in code instead: it holds the mesh where the climb had it and eases it in with the montage's blend weight, and a clip that lies down by its root needs no 90° turn):
- **A 90° frame gap no blend can hide.** The climb clips are authored against a wall (body along the mesh's Z), a get-up on the floor (body along X, face down).
  - Re-frame the capsule at commit: Z = the slab normal, X = up the slab.
  - Counter it on the outgoing climb pose's **pelvis** before `DefaultSlot` (`MeshOld.GetRelativeTransform(MeshNew)`), so the two poses share a frame and only the limbs blend. On the root instead, the pelvis bulges ~30 cm off the slab mid-blend.
  - Crossfade in, not inertialization: inertialization blends from last frame's pose, which is in the old frame.
- **Distance.** A get-up rises roughly in place (30–60 cm of travel) where the lip band asks for ~2 m. Fire it at the climb's walkable hand-off instead, with the body already lying on near-walkable ground (what the get-up rule does; the lip march isn't gated off).
- **The clip:** face-down, hands planted forward, quick, some forward root travel, real root motion (the [retarget fix](#root-motion-the-retarget-fix)).

## Mantle down

### Detection: always-succeed (`RefreshMantleDownProbe`, every grounded tick)
- The affordance is gated, not the commit: full validation runs continuously and publishes `IsMantleDownAvailable()`, so a press only fires when the drop is already guaranteed. There are no dead presses.
- **Stage 1, arm (cheap):** a capsule at the lower front of the character. Collision-free = the ground ended ahead. This early-out keeps the per-tick cost low.
- **Stage 2, validate:** from points out in front and **below the lip**, fire rays **back toward the wall**.
  - The first near-vertical hit (`IsSurfaceClimbable`) is the face; its normal points back at us, which is the plane the climb hand-off is seeded with.
  - Averaged samples give the wall plane; the topmost hit ≈ the lip; the top-to-bottom span confirms a hangable face.
- **Extra gates:**
  - **Min face height**, measured along `WallUp`.
  - **Clearance corridor.** A capsule runs parallel to the wall at `ClimbWallStandoff`, from the hang feet to `MantleDownSwingClearanceUp` above the lip. Set **Traversal → Mantle Down → Mantle Down Corridor Radius** (`MantleDownCorridorRadius`, default 15 cm) to control its width. A larger radius rejects tighter spaces. Keep it below the standoff so the wall itself stays clear. The debug outline uses the tested radius and turns red when blocked. The edge gate uses its own `MantleDownGateRadius`.
  - **Loose facing:** within ~25°; the warp snaps the rest.
- Walking off an edge still just falls; mantle down is button-only.

### Motion
Enable **Warp to Feet Location** and **Warp Rotation** in both windows of `MantleDown_To_Climb_L_RootMotion_Montage`.

1. **Approach the lip.** `MantleDownForward` ends at 1.065 s. Keep **Warp Rotation Time Multiplier** at **1.0**. `BeginMantleDown` adds the clip's partial turn at the end of this window to the heading out over the edge. This corrects an angled approach while preserving the turn in the pose.
2. **Drop into the hang.** `MantleDownDown` runs from 1.102 s to 2.472 s. Its target puts the feet at the hang position with the capsule parallel to the wall and facing into it. Set **Warp Rotation Time Multiplier** to **0.15** on this window so the tilt happens early, while the lead hand is still at the lip.
3. **Apply the motion.** Mover converts the warped root motion into a capsule displacement and rotation. `URogueMantleDownMode` applies both directly. No gameplay event is needed for the drop.

**Why timing matters.** A correct final hang can still take the wrist through the wall on the way down. At a multiplier of 1.0 the body stays upright too long on overhangs. Reducing the multiplier brings the rotation forward without shortening the translation window.

When tuning, watch the lead wrist relative to the lip on Cube14 in `TestClimbing`, then check the facing direction at the handoff. The clip drives the hands during the drop. Climb pins resume afterward.

- **Input:** `FRogueTraversalInputs::bWantsToMantleDown`. It's one unified traversal input struct, so a future dash or corner input adds a bool, not a class.

### Hand-off to the climb
To Climbing **unconditionally**: the probe already guaranteed a face. Three things make the climb actually hold it, with no stick held:

```
hands above the lip by   = hand-row height − MantleDownHangDrop      (along the wall, from the hang's capsule centre)
the climb holds the lip  ⇐ that ≤ ClimbHandRowLipSearch              (or ≤ 0: the hands are on the face already)
```

- **Seeded frame.** `BeginMantleDown` takes the outward wall normal from the hang target’s negative X axis and locates the face one standoff behind the target. The lip carries that plane along with the hang target so the first climbing tick builds its surface map on the same face.
- **The gate stays open through the traversal.** The climb's exit check can run on the hand-off tick itself, before the climb's own surface pass judges the face. Read as "can't hold", it dropped the body the instant the mantle down handed over.
- **The lip search.** `MantleDownHangDrop` is how far below the lip, along the wall, the hang capsule centre lands (the "down" warp target). If that leaves the idle hands' height above the lip, the hand row finds no wall there. It then steps down to the lip's edge, up to `ClimbHandRowLipSearch` (30 cm), and the hands hold it ([Grab & hold](climb-enter-detection.md#1-seed-rows-the-hands-first)).
- **No entry phase:** the limb pins arm at once.
- **Debug:** the hand row's label reads `on a lip N cm below` while it holds the lip (`game.climbing.DebugSurfaceMap`).

### Setup for another character
- Assign the montage and the two window names in the climb profile's **Traversal → Mantle Down** section.
- `IMC_DefaultPlayer` binds **R** to `IA_MantleDown`. Assign that action to the player Blueprint's `Input_MantleDown`.
- Enable feet and rotation warping on both windows. Tune the second window’s rotation timing to the clip.
- Check the transition from the montage into the hanging idle on a vertical wall and an overhang.
- Verify the clip has real root motion using the checks below.
## Root motion: the retarget fix
- **Symptom:** while warping, the mesh drifts out of the capsule, even though `HasRootMotion()` is true and the capsule lands on target.
- **Cause:** the pack is UE4 Manny retargeted to UE5 Manny, and a misconfigured root-motion op left the target root flat. The capsule only moved because **SkewWarp adds translation when the anim supplies none**.
- **Tell:** the IK Retargeter's **dotted line** (root trajectory) is missing.
- **Fix:** default ops, then on **Root Motion Op → Motion Source**: **Root Motion Source = "Copy from Source Root"**, **Target Pelvis = "root"**.
  - This replaces the earlier "Generate from Target Pelvis" advice. The flat line came from Target Pelvis not being `root`.
  - Confirmed on the mantle-down clip; re-check the top-out clip if its mesh ever drifts.
- **The root lock is an anim-system step, not CMC:** `FRootMotionReset` in `DecompressPose`, gated by `Montage->HasRootMotion()` and the Root Motion Mode.
  - A CMC-less Mover character keeps the lock for free, if the clip has real root motion.
  - That's why `ForceRootLock`, `IgnoreRootMotion` and `RootMotionAttribute` all failed: there was nothing to lock.

## Start pose: climb → montage
The montage crossfades the climb pose out over its own **Blend In**, but the climb's outputs used to stop on the tick the mode changed. The blend can't hide a step in them. Some feed the pose under the montage (the outgoing climb clips, the hang flags); others sit on top of it in the Control Rig (the limb IK, the weight shift). On that frame the montage is still near weight 0, so for one frame the climb clip's FK reach showed (over the edge), and then the montage's first frame (below it) blended in. The fix is that every climb output eases out at one rate, so it is gone exactly when the montage is fully in:

```
fade rate = 3 / montage Blend In        (FInterpTo: ~95% done by the end of the blend-in)     GetClimbExitFadeSpeed
```

| Climb output | On the hand-off |
|---|---|
| Limb IK weights | Fade. Each limb stays aimed at its last hold; the reach cap bends it as the body rises |
| `ClimbBodyShift` / `ClimbChestRotation` (the dead-hang drop included) | Fade |
| IK wall plane | The last climb wall, kept while any pin is still shown |
| Braced playback | Hold the outgoing clip times and blend weight as the montage takes over. Clear stride continuity so a new climb starts fresh. |
| Foot hang flags | Frozen through the mantle, as in a corner turn; the walk clears them |
| Surface warp weight | Eases out at `ClimbSurfaceWarpBlendSpeed` on the last map (already did) |

- **The rule:** when another system takes over the pose, every signal the component publishes for the old pose stays continuous until the new pose is fully in. Either fade it at the receiver's blend-in rate, or freeze it.
- **Only into a mantle up.** A fall or a jump-off still drops at once: the body leaves the wall, and a held hand would stretch after it.
- **Keep the outgoing pose available.** [Direct clip playback](climb-locomotion.md#from-input-to-animation) can stop advancing the playheads without resetting the pose under the montage.
- **AnimBP:** keep the Control Rig evaluated while the weights fade. Gate it on the pin weights, not on "is climbing".
- **Tune** with the montage's Blend In: the IK and the weight shift follow it.

## End pose: montage → locomotion

`RefreshClimbCapsuleSize` requests the walking capsule on the mantle-up exit tick using the same check as `URogueMantleTransition`. The starting sync state must have no active or queued animation root-motion move. A move can expire a tick before Mover removes it. Restoring at expiry can change the capsule twice, while waiting for Walking can leave its first floor check using the short climbing capsule. The normal fit and push-out checks still apply.

- **Problem:** the mantle ends in a tall arms-down stand far from the aim idle, so handing back to locomotion popped.
- **Fix: three levers together**, each closing a different gap:
  - **cut the montage tail** to shrink the pose distance at the source;
  - **Inertialization** (a node after `DefaultSlot` + the montage's Blend Out = Inertialization) so the remaining blend is velocity-continuous;
  - **ease foot IK in and out** to pin contacts across the hand-off (inertialization blends the whole pose, not contacts).
- **Extra levers:** an earlier Blend Out Trigger Time, or a per-bone Blend Profile.
- This is the reusable montage → locomotion recipe for every authored traversal (corner turns too).
