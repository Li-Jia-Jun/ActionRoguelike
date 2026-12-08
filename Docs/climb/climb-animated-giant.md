# Climbing — Animated giant

The goal is to climb a **walking giant**, Shadow of the Colossus style: the GiantMountainTroll scaled **×15** (~27 m), driven by its own idle and walk clips. Every climb probe has to hit a surface that follows the skin through the animation, joints included. Two formulas shaped the design:

- **Rigid per-bone pieces crack at every bent joint**, by `≈ 2·r·sin(θ/2) × scale`. We measured cracks of up to 3 m (at ×16).
- **A flat triangle sinks below a curved limb** by `≈ e² / (8R)`. So the climb surface has to be a **deforming mesh** with enough triangles to follow the curves: ~14–16k, which stays within ~2 cm (P95) of the skin.

At that size, the engine's per-poly collision costs **22.5 ms per giant per frame** (measured), so we skin and query the mesh ourselves: **1.5–6.2 ms** per frame for all of a climber's queries, the giant's skinning included, depending on where on the body (measured; brute force inside each body region so far). This doc records that approach and how we got there, with the measurements. Part of the [Climbing docs](README.md).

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
| Query speed-ups | Proposals written (see Making the queries cheaper), **to decide**: brute-force line traces are 62–88% of the cost |
| Base-relative climbing (a walking giant) | Not started; climb a standing giant until then |

## The giant
- **`ARogueGiantCharacter`** (`Source/ActionRoguelike/AI/Giant/`): an `ACharacter` where only the **mesh** is scaled (`GiantScale`). The actor stays at scale 1, because Mover's moving-base maths ignores scale. The capsule and the step height follow the scale.
- **Moves by root motion**, so the feet stay planted: `speed = clip speed × GiantScale × AnimRate`. `AnimRate` defaults to `1/√GiantScale`, which keeps the Froude number constant (stride grows with size, speed with √size). At ×15 that's 0.26.
- **`ARogueGiantAIController`** patrols with `AddMovementInput`. A point counts as reached once it's behind the giant within reach, so the wide turns don't orbit it. A single patrol point = stand still. Debug cvar: `game.giant.DebugPatrol`.
- **`URogueGiantAnimInstance`**: idle ↔ walk from the acceleration (the intent), and the root-motion mode from the owner.
- **The mesh never skips a frame**: `AlwaysTickPoseAndRefreshBones`, no update-rate optimisation. That's why the giant doesn't derive from `ARogueAICharacter`, which turns URO on.
- **`ApplyClimbCollisionRules()`**, run in the constructor and again in BeginPlay so a Blueprint preset can't undo it:
  - the capsule ignores Pawn, Camera and Climb;
  - the render mesh (its physics asset) ignores Camera and Climb.

  See [The Climb channel](#5-the-climb-channel).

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
- **Climb code:** all 16 climb queries in `RogueCharacterMoverComponent.cpp` use it. The two capsule-fit and push-out checks keep the capsule's own Pawn channel ("can my body stand here"), so they don't see the giant yet.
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
  - **lazily:** only when a query arrives and the mesh has a new pose (the component ticks after the mesh) or has moved. A giant nobody climbs costs nothing;
  - rebuilds each **region's box from its skinned vertices** on every update. That's free (skinning touches every vertex anyway), and it always contains the region's triangles, joint-blend triangles included. A box fixed to a bone would let those triangles slip out when the joint bends, and a probe would fall through.
- **Queries** (`RogueClimbQuery`, used by all 16 climb queries):
  - the physics world on `Climb`, then the climb surfaces near the query (a world subsystem lists them; each surface's first check is the giant mesh's bounds), nearest hit wins;
  - regions whose box the query misses are skipped; inside a region, every triangle is tested (**brute force for now**);
  - line traces: ray–triangle (Möller–Trumbore), outside faces only;
  - sphere and capsule sweeps, capsule overlaps: Chaos's own per-triangle GJK (`GJKRaycast2`, `GJKIntersectionSimd` on a `FTriangleRegister`), the same calls Chaos's triangle mesh makes, behind cheap box, facing and plane rejects. So hits look like Chaos hits: `Time`, `ImpactNormal` = the face, `bStartPenetrating` with depth and push-out normal;
  - a hit's `Component` is the giant's mesh, `BoneName` its region, `FaceIndex` its triangle.
- **Stat counters from day one** (`stat RogueClimbSurface`): skin time and vertices, queries by type, regions tested, triangles visited and fully tested, and the physics world's share of the climb queries.
- **A per-region BVH** (built at bake, refit per frame, never rebuilt) slots in behind "test this region's triangles" if the counters show the brute force costs too much. My estimate: the surface map alone fires ~126 short line traces per climbing tick (7 × 9 cells × ~2), so ~0.6–2.5 ms brute force vs ~0.1 ms with a tree. To be measured.
- **Limits** (the same as any triangle mesh): a query that starts fully inside the body touches no triangle and finds nothing; boxes aren't supported (the climb code uses lines, spheres and capsules).
- **Debug:** `game.climbing.DebugClimbSurface 1` draws the region boxes (with their triangle counts) and every triangle a query hits (yellow = line, cyan = sweep, red = overlapped); `2` adds the whole mesh.

### Measured
One standing giant, one climber on it, PIE in the development editor (AI logging on), `stat RogueClimbSurface`. First on a leg (the cheap case):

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
- **Why the shoulder:** its traces land in the upper-torso region, the biggest one (spine_03 takes in spine_04/05, the neck and both clavicles), and often in the upper arm's too. Each trace tests ~2,430 triangles there, vs ~550 on the leg.
- **Why diagonal moves:** they need a bigger surface map, so more cells and more traces (230 vs 185).
- **The cost per triangle didn't change** (9.2 vs 9.7 ns): the whole difference is how many triangles each trace sees. A trace is ~1 m long and crosses a handful of triangles, but brute force tests the whole region. That's exactly what a tree removes: a per-region BVH would test ~log₂(2,430) ≈ 11 levels of boxes plus a few triangles, so an estimated ~0.3–0.5 µs per trace, ~0.1 ms for all of them.
- **Everything runs on the game thread, in order,** inside the climber's movement tick: no task system, no ParallelFor. Cutting the work (a tree) comes before spreading it over cores.

### Making the queries cheaper (proposals, to decide)
The climb queries cost about `traces × triangles per trace × ~10 ns`. At the shoulder that's 230 × ~2,430 × 9.7 ns ≈ 5.4 ms. A smaller climb mesh would shrink the middle factor everywhere, but it also widens the gap to the skin, so we aren't counting on it. Each proposal below works on the query instead: fewer triangles per trace, fewer ns per triangle, or the same work spread over more cores. All numbers are estimates until measured.

![Three panels of one body region seen from the front, a trace going into the page. Brute force: every triangle in the region is tested. Per-region BVH: a few nested boxes are visited, root to leaf, and only the leaf's triangles are tested. Gather the map's patch: the triangles inside the surface map's box are collected once, and every map trace tests only those.](images/climb-surface-query-options.svg)

| Option | Cuts | Shoulder (line traces now 5.4 ms) | Code | Catch |
|---|---|---|---|---|
| **A. Finer regions** | triangles per trace | maybe 2–3× | none: Region Bones + re-bake | boxes overlap at joints; depends on how the torso splits |
| **B. Per-region BVH** | triangles per trace | ~0.1–0.2 ms | bake a tree, refit, three traversals | boxes loosen where joints stretch triangles |
| **C. Gather the map's patch** | triangles per trace (map only) | ~0.3 ms | a query scope + the map's box | only the map's traces; mostly redundant with B |
| **D. Ray packets** | per-triangle setup and loads | ~1.5–2× | a batch call for the map | small on its own; little left after B |
| **E. SIMD float triangle test** | ns per triangle | ~3–4× | 4-wide Möller–Trumbore on float copies | more code to keep exact at triangle edges |
| **F. Task system** | wall time, not work | up to ~4–8× wall time | the map runs its traces in a ParallelFor | same CPU total; restructures the map's march |

**A. Finer regions (no code).** List more bones in **Region Bones**: split `spine_03` into `spine_03`, `spine_04`, `spine_05`, `neck_01`, `clavicle_l` and `clavicle_r`, and re-bake.
- Smaller regions have tighter boxes, so a shoulder trace tests a clavicle region and a spine region instead of the whole upper torso.
- Box tests are nearly free (~10 ns each), so more regions cost almost nothing.
- The limit: a trace near a joint touches every region whose box reaches it, and regions still grow with the mesh. It's a cheap experiment that shows how much B has left to win.

**B. Per-region BVH (recommended).** A tree of boxes inside each region, so a trace visits ~log₂(triangles) boxes and tests one leaf's triangles.
- **Bake:** per region, split the triangles at the median of their centroids along the longest axis until a leaf holds ≤ 4. Store the nodes as one flat array, parents before children, and reorder the region's triangles so each leaf's are contiguous. Built in the bind pose, once.
- **Refit every frame, never rebuild:** after skinning, each leaf's box = its triangles' skinned corners, then each parent = its two children, walking the array backwards. The triangles never change, so the tree stays valid. Rebuilding is what cost per-poly ~16 ms; a refit is one pass, est. ~0.05 ms for ~16k triangles. The region box becomes the tree's root box.
- **Traverse:** rays with a stack, nearest child first, skipping boxes that start beyond the best hit so far; sweeps against boxes grown by the shape; overlaps box against box. The triangle tests stay the same (Möller–Trumbore, Chaos GJK).
- **Why it stays tight:** a region moves almost rigidly, so most leaves only move. Only the joint-blend triangles stretch their leaves' boxes. That costs a little speed, never correctness.
- Helps every query (the lip march, the mantle probes, the sweeps), and callers don't change.

**C. Gather the map's patch once per tick.** The surface map's traces all land in a ~1.5 × 2 m patch. Collect the triangles overlapping its box once (one pass over the touched regions, est. ~25 µs), then test every map trace against only those (est. ~100–200).
- Needs a query scope in `RogueClimbQuery` that the map opens with its box. A trace that leaves the box must fall back to the full test.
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

**Suggested order:** A (free, and it measures the problem) → B (the structural fix, every query) → E if the numbers still ask → F last. C and D only make sense without B.

### Setup
1. Content Browser → Miscellaneous → Data Asset → `RogueClimbSurfaceData`. Set **Source Mesh** (the climb mesh, e.g. `SKM_Giant_Simplified`), **Source LOD**, **Excluded Material Slots** (the eyes). Leave **Region Bones** empty for the default 15.
2. Click **Bake**, read the log (slots, regions with their triangle counts), and save the asset.
3. In `BP_Giant`, select **ClimbSurface** and set its **Surface Data**.
4. Remove the per-poly test mesh from `BP_Giant` (or turn off its per-poly collision and set it to ignore `Climb`). Otherwise the physics world still answers for it, and it still costs ~22 ms.

## Still to do
- Re-run Compare Meshes with `Troll_Eye` excluded and Max Bones Influence 8, against the 5 cm target.
- **Base-relative climbing,** for a walking giant:
  - Mover's `FRelativeBaseInfo` supports a bone name; the limb pins and warp targets are world-space today.
  - The climber must tick after the giant: `AddTickDependency(GiantMesh, Before, SimulateMovement)`.
- The capsule-fit and push-out checks don't see the giant (they're on the Pawn channel).
- **Pick the query speed-ups** (see Making the queries cheaper): the shoulder spends 5.4 of 6.2 ms in brute-force line traces.
- Parked, not counted on: a ~10k-triangle climb mesh at ×20. It would cut the brute force by ~40% but widen the gap (est. P95 ~4 cm); re-measure with Compare Meshes at Report Scale 20 if it comes back.
- Holds as triangle + barycentric coordinates (`FaceIndex` is already in the hit), for base-relative climbing.

## Tools
- **`URogueClimbShell`** (a data asset; runtime side `AI/Giant/RogueClimbShell.h`, editor side `ActionRoguelikeEditor/Private/RogueClimbShellBaker.cpp`):
  - **Inputs:** Source Mesh/LOD, Excluded Material Slots, Climb Bones (empty = mannequin default), Report Animations, Report Scale, Report Sample Rate.
  - **Bake:** the rigid pieces plus the gap report.
  - **Measure Gaps:** the gap report only.
  - **Compare Meshes:** Compare Mesh/LOD vs the source; signed closest-point distances both ways, per region.
  - **Reports:** `Saved/ClimbShell/<asset>_GapReport.md` and `<asset>_CompareReport.md`. `Saved/` is git-ignored, so the numbers above are copied here.
- **Profiling:** `stat anim` (watch `AnimGameThreadTime`). Unreal Insights shows the breakdown inside `UpdateKinematicBonesToAnim`.
