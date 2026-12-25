# Climbing — Animated giant

The goal is to climb a **walking giant**, Shadow of the Colossus style: the GiantMountainTroll scaled **×15** (~27 m), driven by its own idle and walk clips. Every climb probe has to hit a surface that follows the skin through the animation, joints included. Two formulas shaped the design:

- **Rigid per-bone pieces crack at every bent joint**, by `≈ 2·r·sin(θ/2) × scale`. We measured cracks of up to 3 m (at ×16).
- **A flat triangle sinks below a curved limb** by `≈ e² / (8R)`. So the climb surface has to be a **deforming mesh** with enough triangles to follow the curves: ~14–16k, which stays within ~2 cm (P95) of the skin.

At that size, the engine's per-poly collision costs **22.5 ms per giant per frame** (measured), so we skin and query the mesh ourselves: **0.3–0.8 ms** per frame for all of a climber's queries, the giant's skinning included, anywhere on the body (measured, with a tree per body region and only the regions reached skinned; 1.5–6.2 ms with brute force inside each region). This doc records that approach and how we got there, with the measurements. Part of the [Climbing docs](README.md).

![Three panels. Rigid per-bone pieces: an upper-arm piece and a forearm piece meet at a bent joint, and a red wedge-shaped crack opens on the outer side where the real skin (dashed) curves around; crack ≈ 2·r·sin(θ/2) × scale. Deforming climb mesh: the same bend drawn as one triangulated surface wrapping around the joint. Why it can't be coarse: a limb cross-section with one triangle edge e as a chord under the skin arc, the gap s between them; s ≈ e²/(8R), forearm at ×15 R ≈ 75 cm, e = 30 cm gives 1.5 cm, e = 1.1 m gives 20 cm.](images/climb-giant-surface.svg)

## Status
| Piece | Status |
|---|---|
| The giant: scale, root motion, patrol | Done, PIE-verified |
| Climb trace channel + the giant's collision rules | Done, PIE-verified (climbing and camera) |
| Climb shell tool: Bake, Measure Gaps, Compare Meshes | Done |
| Rigid per-bone pieces | Measured and **rejected** |
| Per-poly climb mesh (engine) | Tested: the feel works, **too slow** (22.5 ms) |
| Own skinned collision (climb surface) + climb query wrapper | Built, measured in PIE: **1.5 ms** (legs) to **6.2 ms** (shoulder, diagonal moves) for all climb queries (per-poly's update alone was 22.5 ms) |
| Per-region trees (BVH, proposal B) | Built, measured in PIE: **0.4 ms** (straight moves) to **0.7 ms** (diagonal) for all climb queries, shoulder included (was up to 6.2 ms) |
| Skin only the regions reached (proposal G) | Built, measured in PIE: skin **0.15 → 0.01 ms** on a leg; all climb queries **0.3 ms** (straight) to **0.6 ms** (diagonal) on the legs, **0.7–0.8 ms** at the shoulder |
| Other query speed-ups | Not needed: E would save ~0.01 ms (see Per-region trees → Measured) |
| Standing on the giant: bodies block Pawn, climbers ignore the giant, floor tiles | Floor tiles PIE-verified; the rest of the checklist as the test scene grows: see [Standing on a giant](climb-giant-floor.md) |
| Base-relative climbing (a walking giant) | The sustained climb rides the skin: built, not PIE-tested. Corner turns and mantles next ([Moving giant](climb-moving-giant.md)) |

## Shoulder jumps in TestClimbGiants

Open `/Game/ActionRougelike/Maps/TestClimbGiants` and play from **Player Start**. The giant starts idle. Hold **W** from spawn, press **Space** at the yellow line, then release **W** as you land on the right shoulder. No sprint is needed. To try the other side, use **Play From Here** behind the arrow on `Left_Shoulder_Runway` and face the giant. Both platforms are in the **Shoulder Jump** folder. The markings have no collision and move with their platform.

| Number row | Action |
|---|---|
| **0** | Start or stop the patrol. The giant blends into idle and keeps its current destination. |
| **1–9** | Play the corresponding montage. The patrol waits during the action and resumes if enabled. Empty keys show a setup hint. |

**Reading the patrol distance.** The two side walls show signed world Y in meters. The teal mark is the start at 0 m and the amber marks are the patrol targets at ±78 m. Short ticks are 1 m apart, longer ticks mark 5 m, and the numbers repeat at climbing height. The giant starts its 3 s pause when it enters the arrival radius. The walk blends out and the next turn follows an arc, so the capsule can travel beyond the target line.

Both runways stay solid for the player. The placed giant lists them under **Giant → Climb Test → Test Platforms To Ignore** so its capsule can pass underneath on the return arc without deflecting sideways.

Select the placed **BP_Giant** and expand **Giant → Climb Test → Test Montages** to assign each key. Use montages for the giant's skeleton with a **DefaultGroup.DefaultSlot** track. In `ABP_Giant`, the slot sits between the idle/walk state machine and the output pose. The scene uses a ×20 mesh and **Anim Rate Override** of 0.2, which slows the montages too. Use in-place clips to keep the giant beside the platforms, since root motion can move it even when patrol is off.

**Enable Climb Test Controls** is per instance. Leave it off for normal automatic patrol. To inspect a landing use `game.climbing.DebugClimbFloor 1`, and to inspect holds on a moving giant use `game.climbing.DebugClimbRide 1`.

**Measuring motion.** With test controls enabled, use **0** for a walk or **1–9** for an assigned montage. The current map assigns Roar, Attack and Big Steps to **1–3**. The controller shows the current capsule speed and filtered acceleration alongside the highest values seen across the capsule and climb region bones. The fastest point and the point with the greatest acceleration can differ.

Filter the Output Log for `[GiantMotion]`. Each walk segment and active montage produces a separate report when it stops or is interrupted. Each row gives peak world speed in cm/s and peak raw and filtered acceleration in cm/s². The filter uses **Acceleration Smoothing Time** from the player's forced hang settings. Bone origins are useful for comparing actions even when the capsule stays still. For a player climbing the giant, use the extra `ClimberRide` row to see the motion carried by the surface at the climber, excluding their own input. The release check also accounts for the direction of the acceleration relative to the surface.

**Known issue on the left shoulder.** Land on the left shoulder, start patrol, stop it once before the first turn, then resume and stand still through two turns. Near the second turn (Y ≈ −4,000 cm), the rider can hang in the air while the giant walks away. At 60 Hz the movement base changed from a floor tile to `CharacterMesh0` to `None`, with the pawn still in `Walking`. This also happened with both platforms' collision disabled after landing. The right shoulder stayed attached in the same test.

## The giant
- **`ARogueGiantCharacter`** (`Source/ActionRoguelike/AI/Giant/`): an `ACharacter` where only the **mesh** is scaled (`GiantScale`). The actor stays at scale 1, because Mover's moving-base maths ignores scale. The capsule and the step height follow the scale.
- **Moves by root motion**, so the feet stay planted: `speed = clip speed × GiantScale × AnimRate`. `AnimRate` defaults to `1/√GiantScale`, which keeps the Froude number constant (stride grows with size, speed with √size). At ×15 that's 0.26.
- **`ARogueGiantAIController`** patrols with `AddMovementInput`. A point counts as reached once it's behind the giant within reach, so the wide turns don't orbit it. A single patrol point = stand still. Debug cvar: `game.giant.DebugPatrol`.
- **`URogueGiantAnimInstance`** uses acceleration (movement intent) to switch between idle and walk, and reads the root-motion mode from the owner. Keep **Loop Animation** enabled on the `Giant_Walk_Fwd` sequence player in `ABP_Giant`'s Walk state. At 0.2× speed the 2.73 s clip lasts 13.67 s. The return trip takes about 17 s, so a single playback would leave the pose and root motion frozen near −40 m with the AI still requesting movement.
- **The mesh never skips a frame**: `AlwaysTickPoseAndRefreshBones`, no update-rate optimisation. That's why the giant doesn't derive from `ARogueAICharacter`, which turns URO on.
- **`ApplyClimbCollisionRules()`**, run in the constructor and again in BeginPlay so a Blueprint preset can't undo it:
  - the capsule ignores Pawn, Camera and Climb;
  - the render mesh (its physics asset) ignores Camera and Climb. Pawn is left to the Blueprint: `BP_Giant` blocks it, with the physics asset's shapes inside the skin, to keep walkers out.

  See [The Climb channel](#5-the-climb-channel).
- **`ClimbSurface`** is what climbers grab ([below](#decision-our-own-deforming-collision)); **`ClimbFloor`** is what a pawn on the giant stands on, a floor tile riding the skin ([Standing on a giant](climb-giant-floor.md)).

## How we got here

### 1. Physics asset: rejected
- `Troll_Body_PhysicsAsset` is capsules only, and they float off the skin. Scaling by 15 multiplies every gap, and its preview mesh was even the cloth mesh.
- It stays for what it's good at: hit reactions.

### 2. Rigid per-bone pieces: measured, then rejected
- **The idea:** bake the real triangles into one static mesh per bone and attach each to its bone. This is what "per-bone collision" usually means.
- **The bake** (`URogueClimbShell` → Bake):
  1. weld the render vertices;
  2. give each triangle to the bone with the largest summed skin weight (unlisted bones fold into their nearest listed ancestor);
  3. merge small islands into a neighbour;
  4. write one complex-as-simple static mesh per bone.
- **The measurement** (Measure Gaps): every frame of the idle and walk clips (310 frames at 30 fps), each piece's rigid copy vs the real linear-blend skin, at ×16. 35,064 body triangles became 38 pieces.

| Seam | Worst crack | P95 crack |
|---|---:|---:|
| pelvis / clavicle_r | 305 cm | 251 cm |
| pelvis / spine_03 | 238 cm | 200 cm |
| pelvis / thigh_twist_01_l (hip) | 194 cm | 136 cm |
| thigh_l / calf_l (knee) | 167 cm | 70 cm |
| clavicle_r / upperarm_twist_01_r (shoulder) | 163 cm | 143 cm |
| neck_01 / head | 104 cm | 90 cm |

- **It's not only the seams.** Away from them, the torso pieces' P95 normal gap is still 38–74 cm (pelvis 74, neck_01 72, spine_03 62, spine_02 59 cm). The torso's skin appears to blend across the five spine bones, and a rigid piece can follow only one.
- **Some numbers are inflated by the split:** the finger bones were folded into the hand piece, so the hand reads −225 cm when the idle clip curls the fingers. That doesn't change the verdict.

### 3. Research: what shipped games did
- **Shadow of the Colossus** ([making-of interview](http://www.dyingduck.com/sotc/making_of_sotc.html), [PDF copy](https://www.froyok.fr/blog/2012-10-breakdown-shadow-of-the-colossus-pal-ps2/resources/making_of_sotc.pdf)) explicitly turned down per-bone cubes and spheres: "it would be very apparent when you got up close to the colossus."
  - Instead it used a **"deforming collision system"**: a collision model close to the colossus's shape, about the same triangles as the display model (around 18,000 polygons), deformed with the bones every frame and never drawn.
  - The player is **one sphere** tested point-to-polygon against it. Hanging on is a chain of pendulums plus IK, blended with authored animation ("motion addition").
  - That's why you could climb over the joints.
- **Praey for the Gods** (Unity; [80.lv interview](https://80.lv/articles/prey-for-the-gods-the-game-of-battling-bosses)): two meshes per climbable area, one to climb and one only for collision. It tracks each boss limb and blends animation with IK. The interview doesn't say whether the collision deforms.
- **Dragon's Dogma 1 and 2:** no technical source found.

### 4. The climb mesh
![The troll's body in wireframe, 45,964 triangles: the torso, upper arms and legs are moderately dense; the head, hands and feet are very dense](images/giant-body-wireframe.webp)

- **Where the triangles are** (the body slot, 35,064 triangles):

| Region | Triangles | Share |
|---|---:|---:|
| Head | 10,940 | 31% |
| Hands (2 × 5,945) | 11,890 | 34% |
| Feet + toes | ~7,100 | 20% |
| Torso, arms, legs | ~5,100 | 15% |

- **Reduced with UE's skeletal mesh reduction** on a body-only asset (`SKM_Troll_Body1`). The quadric reduction removes small triangles first, so the head, hands and feet shrink the most, and the skin weights are kept.
- **Measured** with Compare Meshes: both meshes skinned by the same poses, closest-point distance in both directions, at ×15. `SKM_Troll_Body1` LOD 1 (14,131 triangles, 7,102 welded vertices) vs `SKM_Troll_Join` LOD 0 (35,064 body triangles):

| Direction, region | P95 | Worst |
|---|---:|---:|
| Skin → climb mesh, all | 2.2 cm | −17 / +20 cm |
| … limbs, hands, feet | 1.4–4.4 cm | within ±13 cm |
| … torso (pelvis, spine_02–04, clavicles) | 4–16 cm | up to 20 cm, mostly in the walk |
| Climb mesh → skin, head | 50 cm | −76 / +83 cm |

- **The torso is a weights problem, not a shape problem.**
  - The reduction barely touched it (pelvis: 339 → 267 vertices), yet it drifts, mostly in the walk.
  - UE's reduction caps each vertex at **4 bone influences** by default (`MaxBonesPerVertex = 4`, `SkeletalMeshReductionSettings.h:199`), and the torso blends across five spine bones plus the pelvis and clavicles.
  - Fix: Max Bones Influence 8, or transfer the skin's weights at bake time. Not re-measured yet.
- **The head isn't a real gap.** `Body1`'s eye slot is `Troll_Eye` (`Join`'s is `Troll_Eye_2`), so the eyes weren't excluded. Not re-measured yet.
- **Target: under 5 cm.**
- **Asset rules:**
  - Reduce a duplicate or a LOD 1: the reduction saves into the asset.
  - Use a body-only asset: the reduction applies to a whole LOD and can't skip the hair or the cloth.

### 5. The Climb channel
- **The problem:** the giant's capsule (with the default base sizes at ×15, a pill ~13.5 m wide and ~36 m tall) answered every climb probe. It can't simply stop blocking WorldStatic: a moving capsule only hits the floor when its response to the floor's object type (WorldStatic) is Block, and a WorldStatic trace reads that same entry.
- **A trace channel, not an object channel:**
  - An object channel is what a component *is* (one per component). Queries by object type ignore collision responses.
  - A trace channel is a *question* every component answers with Block, Overlap or Ignore. "Is this climbable?" is a new question.
- **One query, not two.** `Climb` defaults to Block, so world geometry blocks it automatically. Also tracing WorldStatic would re-hit the capsule.
- **Config** (`DefaultEngine.ini`):
  - `ECC_GameTraceChannel3`, named "Climb" (`CLIMB_CHANNEL` in `RogueGameTypes.h`), default Block.
  - Overlap on OverlapAll, OverlapAllDynamic, Trigger and UI, matching their WorldStatic response. The climb code's overlap tests count overlaps too.
- **Climb code:** all 16 climb queries in `RogueCharacterMoverComponent.cpp` use it. The two capsule-fit and push-out checks keep the capsule's own Pawn channel ("can my body stand here"), so they don't see the climb surface; in a climb mode they ignore the giant's bodies too ([Standing on a giant](climb-giant-floor.md#climbers-pass-through-the-giant)).
- **The camera had the same root cause.** The boom's probe starts inside the capsule and the physics bodies (the CharacterMesh preset blocks Camera), so it hits at distance zero and collapses onto the player. `ApplyClimbCollisionRules()` fixes it. The climb mesh should block Camera, to keep the camera out of the body.

### 6. Per-poly collision test: the feel works, the cost doesn't
**Setup** (all in the editor; each trap was checked in the 5.7 source):
- **Asset:** the climb mesh is the asset's **LOD 0**. Per-poly always reads LOD 0, every section (`SkeletalMesh.cpp:5989`). Tick **Enable Per Poly Collision** on both the asset and the component.
- **Animation:** an AnimBP with **Copy Pose From Mesh**. A leader-pose follower never refreshes per-poly collision: only the component's own `PostAnimEvaluation` pushes it (`SkeletalMeshComponent.cpp:3110`).
- **Hidden:** turn **Render In Main Pass and Render In Depth Pass off**. Don't use Hidden in Game: that creates no mesh object, and per-poly skips its update without one.
- **Collision:** query only, Block Climb (and Camera), with a tick prerequisite on the giant's mesh.
- **Trace flag:** "complex as simple" is automatic for a per-poly body (`SkeletalMeshComponentPhysics.cpp:281`), so ordinary climb traces hit it.

**Result:** climbing works across the joints. The cost, for one standing giant in PIE (development editor, AI logging on), with `SKM_Giant_Simplified` at **16,087 triangles and 9,864 vertices**:

![stat anim in PIE with one giant: AnimGameThreadTime 23.61 ms, Post Anim Evaluation 22.64 ms, UpdateKinematicBonesToAnim 22.48 ms, SkinPerPolyVertices 3.09 ms, Anim Tick Time 0.42 ms](images/giant-perpoly-stat-anim.webp)

```
AnimGameThreadTime                        23.6 ms   all game-thread animation work
├─ Anim Tick Time   (TickAnimation)        0.4 ms   the AnimBP update: NOT where the cost is
├─ RefreshBoneTransforms                   0.7 ms   starts pose evaluation (mostly on workers)
└─ Post Anim Evaluation                   22.6 ms   back on the game thread, pose ready
   └─ UpdateKinematicBonesToAnim          22.5 ms   push the new pose into physics
      ├─ SkinPerPolyVertices               3.1 ms   CPU-skin 9,864 vertices      ≈ 0.31 µs / vertex
      ├─ (exclusive)                       3.2 ms   its own time, under no finer stat
      └─ stats outside the Anim group    ~16.2 ms   the triangle-mesh update: copy + rebuild + swap
```

- The 16.2 ms is `22.48 − 3.20 (exclusive) − 3.09`. Those stats sit in other groups, so `stat anim` doesn't list them; the source says they're the triangle-mesh update (below), and Unreal Insights can confirm it.

- **Why:** `UpdateKinematicBonesToAnim` (`PhysAnim.cpp:538`) has two branches.
  - The **physics-asset branch** moves a few dozen kinematic bodies, so it's tiny. That's the other 5 of the 6 calls.
  - The **per-poly branch**:
    1. skins every LOD 0 render vertex on the CPU;
    2. calls `FBodyInstance::UpdateTriMeshVertices` (`BodyInstance.cpp:495`), which **deep-copies** the Chaos triangle mesh, writes the positions, **rebuilds its bounding-volume tree from scratch** (`UpdateVertices` → `RebuildFastBVH`, `TriangleMeshImplicitObject.cpp:2095`), and **swaps** the copy into the shape (`SetGeometry`).
  - Skinning is the small part. Copying and rebuilding Chaos's search structure is the big part.
- **Game thread, every frame, whoever is near.** It runs after the pose is ready, under the physics write lock (`FPhysicsCommand::ExecuteWrite`). "Invisible" saves rendering only.
- **Watch `AnimGameThreadTime`, not Anim Tick Time.** Anim Tick Time only times the AnimBP update.
- **The budget doesn't meet the accuracy.** The whole update costs ~1.4 µs per triangle (22.5 ms / 16,087). Edges below assume ~560 m² of skin at ×15, evenly split (an estimate):

| Climb mesh | Per-poly cost | Triangle edge at ×15 | Gap on a forearm (R ≈ 75 cm) |
|---|---:|---:|---:|
| ~300 triangles | ~0.4 ms (est.) | ~2 m | the arm becomes a crude prism |
| ~1,000 triangles | ~1.4 ms (est.) | ~1.1 m | ~20 cm (est.) |
| 16,087 triangles | **22.5 ms (measured)** | ~0.3 m | ~1.3 cm (est.); the 14k mesh measured P95 2.2 cm |

- The engine's own comment agrees: per-poly is the 1% case, and skeletal meshes normally use the physics asset (`SkeletalMesh.h:1470`).

## Decision: our own deforming collision
Keep what per-poly proved (a deforming surface feels right) and drop what made it slow (the copy, the rebuild and the swap). We skin the climb mesh ourselves and answer the climb queries against it directly, the way Shadow of the Colossus tested its player sphere against the colossus's polygons.

- **No cracks, by construction.** One welded mesh: neighbouring triangles share their vertices, and each vertex is skinned once with its own blended weights. So the surface stays closed when a joint bends (the rigid pieces split because each piece followed one bone). What's left is how far the climb mesh is from the render skin: the Compare Meshes numbers above.
- **Bake** (`URogueClimbSurfaceData` → Bake, editor):
  - weld the source mesh's vertices and keep all their skin weights (the asset reports the most on one vertex);
  - wind every triangle so `(B − A) × (C − A)` points out of the body, checked against the render normals;
  - give each triangle to a **body region**: the region bone that carries most of its weight, after folding every other bone into its nearest listed ancestor (fingers → hand, twist bones → their limb). Default: 15 regions (pelvis, upper torso, head, and per side upper arm, lower arm, hand, thigh, calf, foot).
- **Runtime** (`URogueClimbSurfaceComponent`, on the giant as `ClimbSurface`):
  - skins from the giant mesh's final component-space bone transforms (linear blend, like the render skin), into world space;
  - **lazily, twice:** when a query arrives and the mesh has a new pose (the component ticks after the mesh) or has moved, it refreshes the bone transforms and each region's **loose box** (from the bones, see [Skinning only the regions reached](#skinning-only-the-regions-reached)); a region is **skinned only when a query reaches its loose box**, once per pose. A giant nobody climbs costs nothing, and a region nobody reaches isn't skinned;
  - builds a skinned **region's exact box from its skinned vertices**. That's free (skinning touches those vertices anyway), and it always contains the region's triangles, joint-blend triangles included. A box fixed to a bone would let those triangles slip out when the joint bends, and a probe would fall through.
- **Queries** (`RogueSurfaceQuery`, used by all 16 climb queries; called `RogueClimbQuery` until ground foot IK needed it on another channel):
  - the physics world on the caller's channel (`Climb` for the climb code), then the climb surfaces near the query (a world subsystem lists them; each surface's first check is the giant mesh's bounds), nearest hit wins. A surface answers every channel: it's the giant's real skin;
  - regions whose box the query misses are skipped; inside a region, the query walks the region's **tree** down to the few leaves it touches and tests only their triangles (see [Per-region trees](#per-region-trees-bvh));
  - line traces: ray–triangle (Möller–Trumbore), outside faces only;
  - sphere and capsule sweeps, capsule overlaps: Chaos's own per-triangle GJK (`GJKRaycast2`, `GJKIntersectionSimd` on a `FTriangleRegister`), the same calls Chaos's triangle mesh makes, behind cheap box, facing and plane rejects. So hits look like Chaos hits: `Time`, `ImpactNormal` = the face, `bStartPenetrating` with depth and push-out normal;
  - a hit's `Component` is the giant's mesh, `BoneName` its region, `FaceIndex` its triangle.
- **Stat counters from day one** (`stat RogueClimbSurface`): pose, skin and refit time, regions skinned and vertices skinned, regions refit, queries by type, regions tested, tree boxes tested and leaves visited, triangles visited and fully tested, and the physics world's share of the climb queries.
- **Limits** (the same as any triangle mesh): a query that starts fully inside the body touches no triangle and finds nothing; boxes aren't supported (the climb code uses lines, spheres and capsules).
- **Debug:** `game.climbing.DebugClimbSurface 1` draws:
  - **the regions the climb queries entered** since the last frame: bold boxes drawn over the giant, labelled `<bone>: <queries> queries, <triangles tested> tris (of <the region's triangles>)`. That's the per-region version of `stat RogueClimbSurface`, so you can see which region a move pays for;
  - the other regions as thin grey boxes with their triangle counts: their **loose** boxes, what a query tests before skinning the region;
  - every triangle a query hits (yellow = line, cyan = sweep, red = overlapped).

  `2` adds the whole mesh; `3` adds, instead, the tree's leaf boxes in the regions the queries entered (tight where the region moves rigidly, stretched at a bending joint).
- **`game.climbing.ClimbSurfaceBvh`:** `1` = the trees (default), `0` = brute force, `2` = both, with a warning on any difference.
- **`game.climbing.ClimbSurfaceSkinAll`:** `0` = skin a region only when a query reaches it (default), `1` = skin every region on every update, as before (for comparison).

### Measured
One standing giant, one climber on it, PIE in the development editor (AI logging on), `stat RogueClimbSurface`. The query stats were called `Climb queries: ...` then; they're `Surface queries: ...` now. First on a leg (the cheap case):

![stat RogueClimbSurface in PIE while climbing the giant: Climb queries total 1.49 ms over 210 calls, Surface line traces 1.06 ms inclusive / 0.92 ms exclusive over 185 calls, Climb queries physics world 0.27 ms, Surface skin 0.15 ms once, Surface sweeps 0.11 ms over 24 calls, overlaps 0; counters: 113,178 triangles in tested regions, 102,524 fully tested, 8,336 vertices skinned, 301 regions tested](images/giant-climb-surface-stat.webp)

```
Climb queries: total                 1.49 ms   210 queries a frame (185 line traces, 24 sweeps, ~0 overlaps)
├─ physics world                     0.27 ms   the level on Climb               ≈ 1.3 µs / query
├─ surface line traces               0.92 ms   brute force inside the regions   ≈ 5 µs / trace, ≈ 9 ns / triangle
├─ surface skin                      0.15 ms   8,336 vertices, once a frame     ≈ 18 ns / vertex
├─ surface sweeps                    0.11 ms   24 sweeps (GJK after the rejects)
└─ the wrapper itself                0.05 ms
```

- **The skin runs once a frame,** inside the first query (so `Surface: line traces` shows 1.06 ms inclusive: its own 0.92 plus the 0.15 skin).
- **Against per-poly:** keeping the surface up to date went from 22.5 ms (skin 3.1, copy + rebuild + swap ~19.4) to 0.15 ms. The giant's whole share of the climb queries (everything but the physics world) is ~1.2 ms, ~18× less than per-poly's update alone.
- **Region culling works:** 301 region tests for 210 queries (~1.4 regions each); each line trace then tests ~550 triangles.
- **Where the time is:** the brute-force line traces, 62% of the total here.

**Then the worst case: the shoulder, climbing diagonally.**

![stat RogueClimbSurface in PIE at the giant's shoulder during diagonal moves: Climb queries total 6.17 ms over 246 calls, Surface line traces 5.58 ms inclusive / 5.43 ms exclusive over 230 calls, physics world 0.39 ms, skin 0.15 ms, sweeps 0.14 ms over 17 calls; counters: 581,494 triangles in tested regions, 559,157 fully tested, 8,336 vertices skinned, 300 regions tested](images/giant-climb-surface-stat-shoulder.webp)

```
Climb queries: total                 6.17 ms   246 queries a frame (230 line traces, 17 sweeps)
├─ surface line traces               5.43 ms   ≈ 2,430 triangles / trace, ≈ 9.7 ns / triangle
├─ physics world                     0.39 ms
├─ surface skin                      0.15 ms
└─ surface sweeps                    0.14 ms
```

- **By body part, diagonal moves** (observed in PIE): arms and legs 1–2 ms, torso 2–3 ms, shoulder up to 6 ms.
- **Why the shoulder:** its traces average ~2,430 triangles, vs ~550 on the leg. The upper torso (spine_03, which takes in spine_04/05, the neck and both clavicles) is 1,256 triangles and the upper arm 414, so many shoulder traces must also enter a bigger region's box, most likely the head's (5,192 triangles, teeth and eyes included) where it reaches over the shoulders. `game.climbing.DebugClimbSurface 1` shows which. (An earlier version of this doc called the upper torso the biggest region; it isn't.)
- **Why diagonal moves:** they need a bigger surface map, so more cells and more traces (230 vs 185).
- **The cost per triangle didn't change** (9.2 vs 9.7 ns): the whole difference is how many triangles each trace sees. A trace is ~1 m long and crosses a handful of triangles, but brute force tests the whole region. That's exactly what a tree removes: a per-region BVH would test ~log₂(2,430) ≈ 11 levels of boxes plus a few triangles, so an estimated ~0.3–0.5 µs per trace, ~0.1 ms for all of them.
- **Everything runs on the game thread, in order,** inside the climber's movement tick: no task system, no ParallelFor. Cutting the work (a tree) comes before spreading it over cores.

### Making the queries cheaper (proposals, to decide)
The climb queries cost about `traces × triangles per trace × ~10 ns`. At the shoulder that's 230 × ~2,430 × 9.7 ns ≈ 5.4 ms. A smaller climb mesh would shrink the middle factor everywhere, but it also widens the gap to the skin, so we aren't counting on it. Each proposal below works on the query instead: fewer triangles per trace, fewer ns per triangle, or the same work spread over more cores. All numbers are estimates until measured.

![Three panels of one body region seen from the front, a trace going into the page. Brute force: every triangle in the region is tested. Per-region BVH: a few nested boxes are visited, root to leaf, and only the leaf's triangles are tested. Gather the map's patch: the triangles inside the surface map's box are collected once, and every map trace tests only those.](images/climb-surface-query-options.svg)

| Option | Cuts | Shoulder (line traces now 5.4 ms) | Code | Catch |
|---|---|---|---|---|
| **A. Finer regions** | triangles per trace | maybe 2–3× | none: Region Bones + re-bake | boxes overlap at joints; depends on how the torso splits |
| **B. Per-region BVH** (**built**) | triangles per trace | ~0.1–0.2 ms | bake a tree, refit, three traversals | boxes loosen where joints stretch triangles |
| **C. Gather the map's patch** | triangles per trace (map only) | ~0.3 ms | a query scope + the map's box | only the map's traces; mostly redundant with B |
| **D. Ray packets** | per-triangle setup and loads | ~1.5–2× | a batch call for the map | small on its own; little left after B |
| **E. SIMD float triangle test** | ns per triangle | ~3–4× | 4-wide Möller–Trumbore on float copies | more code to keep exact at triangle edges |
| **F. Task system** | wall time, not work | up to ~4–8× wall time | the map runs its traces in a ParallelFor | same CPU total; restructures the map's march |
| **G. Skin only the regions entered** (**built**) | skinning, not tracing | none on the traces; skin 0.15 → ~0.04 ms | per-bone bind boxes at bake, a two-step region test | looser first-step boxes; only worth it after B |

**A. Finer regions (no code).** List more bones in **Region Bones**: split `spine_03` into `spine_03`, `spine_04`, `spine_05`, `neck_01`, `clavicle_l` and `clavicle_r`, and re-bake.
- Smaller regions have tighter boxes, so a shoulder trace tests a clavicle region and a spine region instead of the whole upper torso.
- Box tests are nearly free (~10 ns each), so more regions cost almost nothing.
- The limit: a trace near a joint touches every region whose box reaches it, and regions still grow with the mesh. It's a cheap experiment that shows how much B has left to win.

**B. Per-region BVH (built: see [Per-region trees](#per-region-trees-bvh)).** A tree of boxes inside each region, so a trace visits ~log₂(triangles) boxes and tests one leaf's triangles.
- **Bake:** per region, split the triangles at the median of their centroids along the longest axis until a leaf holds ≤ 4. Store the nodes as one flat array, parents before children, and reorder the region's triangles so each leaf's are contiguous. Built in the bind pose, once.
- **Refit every frame, never rebuild:** after skinning, each leaf's box = its triangles' skinned corners, then each parent = its two children, walking the array backwards. The triangles never change, so the tree stays valid. Rebuilding is what cost per-poly ~16 ms; a refit is one pass, est. ~0.05 ms for ~16k triangles. The region box becomes the tree's root box.
- **Traverse:** rays with a stack, nearest child first, skipping boxes that start beyond the best hit so far; sweeps against boxes grown by the shape; overlaps box against box. The triangle tests stay the same (Möller–Trumbore, Chaos GJK).
- **Why it stays tight:** a region moves almost rigidly, so most leaves only move. Only the joint-blend triangles stretch their leaves' boxes. That costs a little speed, never correctness.
- Helps every query (the lip march, the mantle probes, the sweeps), and callers don't change.

**C. Gather the map's patch once per tick.** The surface map's traces all land in a ~1.5 × 2 m patch. Collect the triangles overlapping its box once (one pass over the touched regions, est. ~25 µs), then test every map trace against only those (est. ~100–200).
- Needs a query scope in `RogueSurfaceQuery` that the map opens with its box. A trace that leaves the box must fall back to the full test.
- Gives the map most of B's win, but no other query benefits. Not worth it if B is built.

**D. Ray packets.** Test several traces against each triangle while it's loaded: the corners and edges are fetched and subtracted once per packet instead of once per trace.
- The data already fits in L2 (one region ≈ 60 KB), and ~35 cycles per triangle is mostly arithmetic, so the gain is modest.
- With B, the leaves are a few triangles each, so there's little left to amortise.

**E. A faster triangle test.** Today: doubles, one triangle at a time, ~9.7 ns.
- After skinning, keep float copies of the positions relative to the giant (precise to ~0.001 cm across ±50 m) in structure-of-arrays form, and test 4 triangles per SIMD instruction.
- Multiplies with B (its leaves get faster too). Edge cases (rays through a shared edge or vertex) need care so a hit isn't missed between two triangles.

**F. The task system.** Nothing is threaded today: the skinning and every query run in order on the game thread, inside the climber's movement tick.
- The map's traces are independent and the skinned surface is read-only, so they could run in a `ParallelFor`. Chaos scene queries are safe to read from worker threads.
- It needs the map to collect its traces first and run them together, which restructures its march.
- It spreads the work instead of removing it, and it competes with other work for the cores. Do it last, if at all. Skinning (0.15 ms) isn't worth threading.

**G. Skin only the regions the queries enter** (built: see [Skinning only the regions reached](#skinning-only-the-regions-reached)). Before it, the first query of a frame skinned all 8,336 welded vertices (0.15 ms), including regions nothing touches. (A giant no climber is near skins nothing: the subsystem's coarse check uses the mesh's own bounds.)
- **The catch:** the region boxes come from the skinned vertices, and that's how a query picks its regions. To skip a region, its box has to come from somewhere else.
- **A box from the bones:** a skinned vertex is a weighted average of where each of its bones alone would put it, so it stays inside the hull of those positions. At bake, per region and per bone that influences it, store a box around the region's vertices in that bone's bind space. Per frame, move each box by its bone and merge them: a guaranteed, looser region box for a handful of box transforms instead of ~550 vertices.
- **Two steps per query:** test the loose box; on the first entry in a frame, skin that region (and refit its tree, with B) and build its exact box, then go on as now. Vertices on a region border get skinned twice, which is harmless.
- **What it saves:** a move enters maybe 2–4 of the 15 regions, so ~70–80% of the skinning, about 0.1 ms. After B, the skin was 22% of the total.

**Suggested order:** B (the structural fix, every query) is built and measured: 0.4–0.7 ms. After it, E would save ~0.01 ms (the triangle tests are ~0.015 ms in all), so it's off the list; G (~0.1 ms) was the biggest giant-side item left, and is built and measured (0.13 ms saved on a leg). F last, if ever. With trees, A (finer regions) barely matters for the traces; C and D only made sense without B.

### Per-region trees (BVH)
Brute force costs `Q × N × ~10 ns` per region per frame, where `Q` is the queries that enter the region and `N` its triangles: every query tests every triangle. A tree is built once, at bake time, and refit once per frame: `N × (a box update, ~1–3 ns) + Q × (~30 box tests + a few triangles)`. So `Q × N` becomes `Q + N`. At the shoulder: 230 × ~2,430 ray–triangle tests (5.4 ms) become one refit plus ~30 boxes and ~8 triangles per trace, an estimated ~0.1 ms.

![A region tree on a strip of eight triangles. Left top: the bake splits the triangles at the median in the bind pose into nested boxes: root 0, inner nodes 1 and 4, leaves 2, 3, 5 and 6. Left bottom: the same tree with the joint in the middle bent; every box is recomputed from the skinned corners, and the leaves at the joint grow. Right: the nodes stored flat, parents before children, the first child being the next node and the second child stored as an index; the refit walks the array backwards, so both children are done before their parent; with the numbers for the giant's upper torso.](images/climb-surface-bvh.svg)

- **Bake** (editor, in the bind pose), worked through for the upper torso (spine_03, 1,256 triangles, 705 vertices):
  - one node holds all 1,256 triangles; sort them by centre along the longest axis of the centres' box, and halve: 628 | 628;
  - repeat on each half: 628 → 314 → 157 → 78/79 → 39 → 19/20 → 9/10 → 4/5 → 2/3, and stop at **4 triangles or fewer** (a leaf);
  - result: 975 nodes, 488 leaves (232 of 2 triangles, 232 of 3, 24 of 4), 9 levels. Whole giant: 11,177 nodes, 5,596 leaves; the head is deepest (11). The bake log prints every region's nodes and depth.
- **Stored flat, parents before children** (`URogueClimbSurfaceData::Nodes`): an inner node's first child is the next node, and it stores where its second child is; a leaf stores where its triangles start and how many. 8 bytes a node (~87 KB). The bake reorders each region's triangles so a leaf's are contiguous. No boxes are stored: they only mean something in the current pose.
- **Refit, lazily** (runtime): the first query to enter a region after a re-skin rebuilds that region's boxes, walking its nodes **backwards** (children always come after their parent):
  - a leaf: min / max of its triangles' skinned corners (padded by 0.01 cm, so a ray grazing a triangle in a box face can't round its way out);
  - an inner node: the union of its two children.
  - spine_03: 1,256 × 3 = 3,768 corner reads + 487 unions, est. ~5 µs. All 15 regions would be 48,261 reads + 5,581 unions, est. ~0.05 ms; a frame usually enters 2–4.
  - Deciding entry needs no refit: the region box skinning builds is exactly the tree's root box. Regions nothing enters are never refit.
- **Refit, not rebuild.** Per-poly collision rebuilt its tree every frame (sort the triangles, allocate the nodes): most of its ~16 ms. A refit keeps the tree's shape and recomputes only the boxes, one cheap pass. It's the same trade as skinning: one pass over a region's corners per frame, so that every query can skip most of its triangles.
- **Why `Q × N` becomes `Q + N`:** brute force touches every triangle once per query; the refit touches every triangle once per frame, and the ~230 queries share it. Per triangle, a refit is also cheaper than a ray test: a min / max of three corners against cross products, a division and branches.
- **Walking the tree:**
  - line traces: at each node, test both children's boxes and go into the nearer one the ray crosses, keeping the other for later; at a leaf, test its 2–4 triangles; once there's a hit, skip any kept box the ray only enters beyond it;
  - sweeps: the same, against boxes grown by the shape's extent (as the region test already did);
  - overlaps: box against box, stopping at the first overlapping triangle;
  - the triangle tests are unchanged (Möller–Trumbore, Chaos GJK).
- **When the giant bends:** the tree's shape comes from the bind pose, but every box comes from the actual corners at every refit, so a query can never miss a triangle because of it. Triangles stretched across a joint make their leaf boxes (and the parents') bigger, so a trace goes down more branches: slower, never wrong. `game.climbing.DebugClimbSurface 3` draws the leaf boxes.
- **Checked:** a port of the bake, the refit and the ray walk, run against brute force on a deformed 3,200-triangle test mesh: 2,000 rays, 0 differences, ~38 box tests and ~10 triangle tests per ray (brute force: 3,200). In PIE, `game.climbing.ClimbSurfaceBvh 2` runs both and warns on any difference.

**Leaf size: why 4** (`Max Leaf Triangles` on the data asset). Estimated for one spine_03 trace, with a ray–box test at ~4 ns, a ray–triangle test at ~10 ns (measured 9.7), 2–3 leaves reached per trace, and leaves ~60% full (halving never divides evenly):

| Max per leaf | Depth | Avg per leaf | Box tests | Triangle tests | Per trace | × 230 traces |
|---:|---:|---:|---:|---:|---:|---:|
| **4** | 9 | 2.6 | ~26 | ~8 | ~0.18 µs | ~0.04 ms |
| 8 | 8 | 4.9 | ~24 | ~15 | ~0.24 µs | ~0.06 ms |
| 16 | 7 | 9.8 | ~20 | ~25 | ~0.33 µs | ~0.08 ms |
| 32 | 6 | 19.6 | ~16 | ~39 | ~0.46 µs | ~0.11 ms |
| 64 | 5 | 39 | ~14 | ~79 | ~0.84 µs | ~0.19 ms |
| no tree | 0 | 1,256 | 0 | 1,256 | ~12.6 µs | ~2.9 ms |

- **The curve is flat.** Doubling the leaf size removes one level (~2 box tests, ~8 ns) but doubles the triangles in each leaf reached (~25–100 ns). From 4 to 16 the whole frame moves by ~0.03 ms; only from ~32 up do the triangle tests take over. The big win is having a tree at all.
- **Why 4:** a triangle test costs 2–3× a box test, so the cheapest tree trades triangle tests for box tests (CPU ray tracers land on ~1–4 triangles per leaf for this reason); 4 matches a 4-wide SIMD triangle test (E); and sweeps want small leaves even more, since every triangle a sweep keeps goes to Chaos GJK.
- **Why not 1:** two more levels and ~2.5× the nodes, to save a couple of triangle tests per trace.
- **Refit and memory barely care:** the corner reads (3,768 for spine_03) are the same at any leaf size; only the unions shrink (487 at 4, 127 at 16).
- Every trace also pays ~1.6 µs for its physics-world query, so even 64 per leaf would cost less than that.

**Measured** (same setup as above: one standing giant, PIE, AI logging on). Observed anywhere on the body, the shoulder included: **~0.4 ms** for straight moves, **~0.7 ms** diagonal, and no more spikes at the shoulder (was 6.17 ms there). The screenshot is a diagonal climb on a leg:

![stat RogueClimbSurface in PIE with the region trees, diagonal climb on a leg: Climb queries total 0.69 ms over 246 calls, Surface line traces 0.33 ms inclusive / 0.17 ms exclusive over 226 calls, physics world 0.27 ms, skin 0.15 ms, sweeps 0.04 ms over 20 calls, refit 0.01 ms over 2 calls; counters: 5,576 tree boxes tested, 1,552 triangles visited, 1,439 fully tested, 444 tree leaves visited, 336 regions tested, 2 regions refit, 8,336 vertices skinned](images/giant-climb-surface-stat-bvh.webp)

```
Climb queries: total                 0.69 ms   246 queries a frame (226 line traces, 20 sweeps)
├─ physics world                     0.27 ms   the level on Climb             ≈ 1.1 µs / query
├─ surface line traces               0.17 ms   the tree walk                  ≈ 0.75 µs / trace (brute force: ≈ 5 µs on a leg)
├─ surface skin                      0.15 ms   8,336 vertices, once a frame
├─ surface sweeps                    0.04 ms   20 sweeps
├─ surface refit                     0.01 ms   2 regions refit
└─ the wrapper itself                0.05 ms
```

- **Per query** (246): ~1.4 regions, **~23 box tests, ~1.8 leaves, ~6 triangles** (brute force: ~550 triangles per trace on a leg, ~2,430 at the shoulder). The estimates were 20–40 box tests and 6–12 triangles.
- **Refit:** 2 regions a frame, ~5 µs each, as estimated.
- **A trace costs ~0.75 µs,** more than the ~0.2–0.5 µs estimated for the walk alone: the rest is fixed per-query cost (the 15 region boxes, the stat counters themselves, filling the hit).
- **Where the time is now:** the physics world (39%), the skin (22%), the tree walks (25%). The triangle tests themselves are ~0.015 ms (1,439 × ~10 ns), so a SIMD triangle test (E) would save ~0.01 ms: not worth it. Skinning only the regions entered (G) would save ~0.1 ms (measured: 0.13 ms on a leg, see below). The physics world's share is the surface map's trace count against the level, not the giant.

### Skinning only the regions reached
After the trees, skinning was 0.15 of 0.7 ms (22%), and most of it went into regions no query touched. A region's box used to come from its skinned vertices, so the box needed the skin. Instead, each region gets a **loose box from its bones**: if bone `i` moves bind-pose point `v` to `Mᵢ·v`, a skinned vertex is `Σ wᵢ·Mᵢ·v` with `Σ wᵢ = 1`, a point inside the hull of its `Mᵢ·v`. So each bone's box, moved by the bone, bounds every vertex it touches, and their union bounds the region. Queries test that first and skin a region only when they reach it.

![A forearm region around the elbow. Left, bind pose: one box per bone weighted to the region, in that bone's space: the forearm bone's box over the forearm vertices, the upper arm bone's box over the elbow vertices it still weights. Right, the arm bent: each bone box moved by its bone and the box around it, merged into the loose box; the exact box from the skinned vertices sits inside it. A query that misses the loose box skips the region without skinning it.](images/climb-surface-loose-box.svg)

- **Bake:** per region and per bone weighted to any of its vertices, the box around those vertices in that bone's bind space (`URogueClimbSurfaceData::BoneBoxes`, padded by 0.01 cm). The log prints each region's count.
- **Every update** (a new pose, or the giant moved): the bone transforms, then each region's loose box: each bone box moved by its bone (`center → M·center`, `extent → |M|·extent`), merged, plus 1 cm for float rounding in the weights. That's a few hundred box transforms, not 8,336 vertices.
- **Per query, per region:** the loose box (a miss skips the region, unskinned) → skin the region if not yet this pose, building its exact box → the exact box → the tree (refit on first entry) → the triangles.
- **A vertex on a region border** belongs to both regions and gets skinned by each: harmless, same result.
- **Looser, never wrong:** the loose box is guaranteed to contain the region; it's bigger than the exact box (a bone box rotated by the pose has a bigger box), so a query sometimes skins a region and then misses its exact box. That costs one region's skin, never a missed hit.
- **Why a 1 cm margin is enough:** the margin covers rounding, not motion.
  - **No motion to cover:** every update rebuilds all the loose boxes from the current bones, and a region is skinned when a query first reaches it, with that same update's matrices. A region nothing reaches keeps old positions, but nothing reads them until it's skinned again.
  - **The biggest rounding term is the weights:** the bake normalizes them in float, so with up to 8 influences they sum to 1 only within ~5e-7. A skinned vertex then sits that fraction of its distance from the world origin away from the hull: 0.05 cm at 1 km, 0.5 cm at 10 km, 1 cm at ~18 km (worst case; ~100 km typically).
  - **The rest is far smaller:** the bone boxes stored in float (~1e-4 cm) are inside the bake's 0.01 padding (0.15 cm at ×15); the double maths is ~1e-10 cm.
  - So 1 cm is safe anywhere a giant will stand. If one ever stands tens of km from the origin: renormalize the weights in double at BeginPlay (one multiply per vertex), and the hull guarantee holds to double precision anywhere.
- **Expected:** a diagonal climb on a leg reaches the thigh, calf and foot (244 + 168 + 696 = 1,108 vertices, ~0.02 ms instead of 0.15); at the shoulder, the upper torso, upper arm and maybe the head (705 + 236 + 2,913 = 3,854, ~0.07 ms). The head is the expensive one to reach.
- **Stats:** `Surface: pose` (bones + loose boxes), `Surface: skin` (one call per region skinned), `regions skinned`, `vertices skinned`. `game.climbing.ClimbSurfaceSkinAll 1` skins everything on every update, as before, to compare. A surface baked before the bone boxes skins everything (the component warns once).
- **Debug:** with `game.climbing.DebugClimbSurface 1`, the thin grey boxes are now the loose boxes.

**Measured** (same setup: one standing giant, PIE, AI logging on, re-baked). On the legs, **~0.3 ms** for straight moves (was 0.4) and **~0.6 ms** diagonal (was 0.7); at the shoulder, **~0.7–0.8 ms**. The screenshot is a diagonal climb on a leg:

![stat RogueClimbSurface in PIE with region-lazy skinning, diagonal climb on a leg: Climb queries total 0.59 ms over 248 calls, physics world 0.29 ms, Surface line traces 0.21 ms inclusive / 0.18 ms exclusive over 228 calls, sweeps 0.04 ms over 19 calls, skin 0.01 ms over 2 calls, pose (bones + loose boxes) 0.01 ms once, refit 0.01 ms over 2 calls; counters: 5,885 tree boxes tested, 1,999 triangles visited, 1,818 fully tested, 415 vertices skinned, 595 tree leaves visited, 358 regions tested, 2 regions skinned, 2 regions refit](images/giant-climb-surface-stat-region-skin.webp)

```
Climb queries: total                 0.59 ms   248 queries a frame (228 line traces, 19 sweeps)
├─ physics world                     0.29 ms   the level on Climb             ≈ 1.2 µs / query
├─ surface line traces               0.18 ms   the tree walk                  ≈ 0.8 µs / trace
├─ surface sweeps                    0.04 ms   19 sweeps
├─ surface skin                      0.01 ms   2 regions, 415 vertices (all regions: 8,336, 0.15 ms)
├─ surface pose                      0.01 ms   the bones + 15 loose boxes, once a frame
├─ surface refit                     0.01 ms   2 regions refit
└─ the wrapper itself                0.05 ms
```

- **The skin went from 0.15 to 0.01 ms,** plus 0.01 ms for the pose. The climb reached the right thigh and calf (244 + 171 = 415 vertices, 5% of the mesh); the loose boxes kept the other 13 regions unskinned. The ~0.13 ms saved is the whole difference: the tree walk (0.18 ms exclusive, was 0.17) and the refit are unchanged.
- **Less saved at the shoulder:** the regions reached there are bigger (the upper torso 705 vertices, the head 2,913), est. ~0.07 ms of skin.
- **Where the time is now:** the physics world is half of it (0.29 ms), then the tree walks (0.18 ms). Everything the giant itself costs per frame (pose, skin, refit) is ~0.03 ms. What's left to cut is the surface map's trace count against the level, not the giant.

### Setup
1. Content Browser → Miscellaneous → Data Asset → `RogueClimbSurfaceData`. Set **Source Mesh** (the climb mesh, e.g. `SKM_Giant_Simplified`), **Source LOD**, **Excluded Material Slots** (the eyes). Leave **Region Bones** empty for the default 15.
2. Click **Bake**, read the log (slots, regions with their triangle counts, tree nodes and depth, bone boxes), and save the asset. **Max Leaf Triangles** (default 4) sets the trees' leaf size. An asset baked before the trees or the bone boxes still works (brute force, or skinning every region); the component warns once until it's re-baked.
3. In `BP_Giant`, select **ClimbSurface** and set its **Surface Data**.
4. Remove the per-poly test mesh from `BP_Giant` (or turn off its per-poly collision and set it to ignore `Climb`). Otherwise the physics world still answers for it, and it still costs ~22 ms.

## Still to do
- Re-run Compare Meshes with `Troll_Eye` excluded and Max Bones Influence 8, against the 5 cm target.
- **Base-relative climbing** for the traversals: the corner turn and the mantles still head for targets kept in world space ([Moving giant](climb-moving-giant.md#which-point-to-ride)). The sustained climb rides the skin.
- The rest of the standing-on-the-giant checklist, as the test scene grows ([checklist](climb-giant-floor.md#to-check-in-pie)).
- Query cost is no longer a blocker (0.3–0.8 ms measured). Left, if it's ever needed: fewer surface-map traces (the physics world's 0.29 ms, now half the total).
- Parked, not counted on: a ~10k-triangle climb mesh at ×20. It would cut the brute force by ~40% but widen the gap (est. P95 ~4 cm); re-measure with Compare Meshes at Report Scale 20 if it comes back.

## Tools
- **`URogueClimbShell`** (a data asset; runtime side `AI/Giant/RogueClimbShell.h`, editor side `ActionRoguelikeEditor/Private/RogueClimbShellBaker.cpp`):
  - **Inputs:** Source Mesh/LOD, Excluded Material Slots, Climb Bones (empty = mannequin default), Report Animations, Report Scale, Report Sample Rate.
  - **Bake:** the rigid pieces plus the gap report.
  - **Measure Gaps:** the gap report only.
  - **Compare Meshes:** Compare Mesh/LOD vs the source; signed closest-point distances both ways, per region.
  - **Reports:** `Saved/ClimbShell/<asset>_GapReport.md` and `<asset>_CompareReport.md`. `Saved/` is git-ignored, so the numbers above are copied here.
- **Profiling:** `stat anim` (watch `AnimGameThreadTime`). Unreal Insights shows the breakdown inside `UpdateKinematicBonesToAnim`.
