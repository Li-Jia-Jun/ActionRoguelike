# Ground foot IK

On a slope or a step the player's feet sank in or floated, though the AnimBP runs a Leg IK node with its alpha at 1. That node bends each leg toward the `ik_foot_l/r` bones, and the clips key those bones on the flat plane through the root. So the target is where the foot already is, and nothing moves. `URogueFootIKComponent` finds the ground under each foot, and the AnimBP adds it to those bones before Leg IK:

- **foot += h · up**, tilted from up onto the ground's normal;
- **pelvis += min(h_left, h_right, 0) · up**;

where h is the ground's height above the root plane under that foot. The traces go through `RogueSurfaceQuery` on Visibility, so the feet land on the visible ground, the giant's skin included.

![Two panels. 1, ground foot IK on a slope, side view: the clip puts both feet on the flat plane through the root (the capsule's bottom), so the uphill foot sinks into the slope and the downhill foot floats. A trace straight down under each foot finds the ground; its height above the root plane, h, is added to that foot's IK bone (up for the uphill foot, down for the downhill one), and the foot is tilted onto the ground's normal. The pelvis drops by the lower foot's h so the downhill leg can reach. 2, the AnimBP: after Local To Component, three Transform (Modify) Bone nodes add the offsets to the pelvis, ik_foot_l and ik_foot_r in component space, then the existing Leg IK node bends the legs to the moved IK bones.](images/ground-foot-ik.svg)

## Status
| Piece | Status |
|---|---|
| `RogueClimbQuery` renamed `RogueSurfaceQuery`, with a channel argument | Built, compiles |
| `URogueFootIKComponent`, on the player as `FootIKComp` | PIE-verified on static slopes and on the giant |
| AnimBP wiring | Done: three Transform (Modify) Bone nodes, [below](#wiring-the-animbp) |

## Why Leg IK did nothing on slopes
- **What the node reads:**
  - `FAnimNode_LegIK` is Epic's. Per leg, `IKFootBone` is the target, and `FKFootBone` + `NumBonesInLimb` is the chain (foot → calf → thigh).
  - It reads the target bone's component-space transform from the incoming pose (`AnimNode_LegIK.cpp:82`) and copies its rotation onto the foot (`:127–131`).
  - It has no world input and no target pins. You feed it by moving its target bones before it.
- **What the clips give it:** the Gideon clips carry `ik_foot_root/l/r` tracks, keyed where the feet are in the clip: on the flat plane of the root. So the target is where the foot already is, and the solver doesn't even run (`:421`).
- **Where the node came from:** Epic's Paragon `Gideon_AnimBlueprint` (the same "Foot IK controls" box). There it keeps the legs on the clips' own contacts after retargeting, and "Leg IK Value" fades it out in the air.
- **What was searched:** no committed version of the AnimBP moved the IK bones to the ground. Nor did the mesh's post-process AnimBP (`ABP_Manny_PostProcess`: pose drivers and `CR_Mannequin_Procedural`) or the C++.

## The query: `RogueSurfaceQuery`
- **Renamed from `RogueClimbQuery`,** because nothing in it is about climbing. It queries the physics world on a channel, plus the creatures' skinned surfaces; the nearest hit wins. It's now at the module root.
- **The channel is an argument,** in the same place as in `UWorld`'s `...ByChannel` calls. The climb code passes `CLIMB_CHANNEL` at all 16 sites. A skinned surface answers every channel: it's the creature's real skin.
- **Why the feet don't ask on Climb:** Climb asks "is this climbable?", and the feet ask "where's the ground?". Today the answers match, since everything blocks Climb by default. They'd split in two cases:
  - **a floor set to ignore Climb to make it unclimbable:** feet tracing on Climb would sink through it;
  - **stairs with an invisible ramp:** the capsule walks the ramp, but the feet should land on the steps.
- **Why Visibility:**
  - The engine's Pawn, CharacterMesh and InvisibleWall presets ignore it. So the traces pass capsules, character meshes (the giant's inset physics asset too) and invisible ramps.
  - The giant's floor tiles block Pawn only, so they pass those too, and on the giant the feet land on the skin itself.
- **The stats** are now `Surface queries: ...` (they were `Climb queries: ...`, as in the measurements in [Animated giant](../climb/climb-animated-giant.md)).
- **Kept as they are:**
  - **The Climb channel:** its question still fits the climb code.
  - **The `URogueClimbSurface*` classes:** they're reflected, with saved assets, so a rename needs class redirects. Renaming `BP_Giant`'s `ClimbSurface` subobject would also lose its data-asset assignment.

## The component
`URogueFootIKComponent` (`Source/ActionRoguelike/Animation/`). The player gets it as `FootIKComp`; any character with a skeletal mesh can take one.

### Per foot, every frame
- **Where to look:** last frame's foot bone (`foot_l`, `foot_r`), moved onto the root plane. Only its horizontal position counts.
- **The trace:** one line trace straight down, from `TraceAbove` (50 cm) above the root plane to `TraceBelow` (60 cm) under it.
- **h:** the hit's height above the root plane, clamped to that range. With no hit, or a trace that started inside something, h = 0 and the clip's foot stays.
- **The tilt:** the rotation from up to the hit's normal, at most `MaxFootTiltDegrees` (35°). A face that doesn't face up gives no tilt.
- **No feedback:** the trace's height doesn't depend on where the foot is vertically, so the IK can't feed into its own input.
- **Last frame's pose is fine:**
  - On an even slope, the ground under a foot stays at the same height relative to the root wherever the body moves.
  - Only a change in the ground (a step's edge) shows a frame late, and the easing hides that.

### The pelvis
- **It drops by the lower foot's h, and never rises,** by at most `MaxPelvisDrop` (50 cm).
- **Why drop:** at contact a walk clip's legs are nearly straight. The downhill foot is h lower, out of reach from the hip unless the hip comes down. A raised foot only needs a more bent knee.
- **Why even flat ground gives a small drop:**
  - Mover's walking mode keeps the capsule 1.9–2.4 cm above the floor (`FloorQueryUtils.cpp:15–16`), so on flat ground h ≈ −2 cm. The feet and pelvis come down by that much, onto the floor.
  - On a slope of angle θ, the capsule's bottom sphere touches the slope uphill of its axis. So the root (the capsule's bottom) stands r(1/cosθ − 1) above the ground under the axis, where r is the capsule radius: ~4 cm for a 40 cm capsule on 25°. The pelvis takes that too.

### Easing and fading
- **Exponential and frame-rate independent:** `FootInterpSpeed` 15/s (95% in 0.2 s), `PelvisInterpSpeed` 10/s (0.3 s). The pelvis is slower, so a foot stepping off an edge doesn't jolt the body.
- **Off the ground, the targets are zero,** so everything eases back to the clip. "Off the ground" means Mover doesn't report `Mover.IsOnGround`: falling, and every climb and mantle mode. Without a Mover, the character movement's `IsMovingOnGround` decides.
- **The eased tilt stays in world terms** and is converted at the end, so turning in place doesn't swing the feet.

### Outputs and order
- **In the mesh's component space:** `LeftFootOffset`, `LeftFootRotation`, `RightFootOffset`, `RightFootRotation`, `PelvisOffset`, plus `bGrounded`.
- **The conversion:** offsets through the mesh's inverse transform (scale included); rotations as mesh⁻¹ · tilt · mesh.
- **Order:** it ticks before physics, and the mesh waits for it (`AddTickPrerequisiteComponent`), so the AnimBP reads this frame's values. Its order against Mover's ticks doesn't matter, for the same reason last frame's pose is fine.

### Cost (estimated)
Two line traces per grounded character per frame, counted in `Surface queries: line traces`, plus two socket reads. Near a giant, each trace also tests the skin regions under the foot.

## Wiring the AnimBP
1. **Event Graph:** get the component once, with Try Get Pawn Owner → Get Component by Class (`RogueFootIKComponent`), next to where the AnimBP already finds the mover component. Then each update, copy its five outputs into AnimBP variables (or read them with Property Access).
2. **Anim Graph,** in "Foot IK controls", between Local To Component and Leg IK, add three **Transform (Modify) Bone** nodes:

| Bone to Modify | Translation | Rotation | Scale |
|---|---|---|---|
| `pelvis` | Add to Existing, Component Space ← `PelvisOffset` | Ignore | Ignore |
| `ik_foot_l` | Add to Existing, Component Space ← `LeftFootOffset` | Add to Existing, Component Space ← `LeftFootRotation` | Ignore |
| `ik_foot_r` | Add to Existing, Component Space ← `RightFootOffset` | Add to Existing, Component Space ← `RightFootRotation` | Ignore |

3. **Alpha** on all three = `Leg IK Value Current`, the same as Leg IK. Otherwise the pelvis would drop in the air while the legs don't follow.
4. **Leg IK** stays as it is. It bends the legs to the moved IK bones and copies their tilt onto the feet.

## Tuning
| Property (`FootIKComp`) | Default | What it sets |
|---|---:|---|
| `LeftFootBone`, `RightFootBone` | `foot_l`, `foot_r` | where each foot's ground is looked for (horizontally) |
| `TraceChannel` | Visibility | the physics world's channel; the skinned surfaces answer any |
| `TraceAbove` | 50 cm | the highest a foot is raised (a step up) |
| `TraceBelow` | 60 cm | the lowest a foot is lowered (a step down, the downhill foot) |
| `MaxPelvisDrop` | 50 cm | the most the pelvis comes down |
| `MaxFootTiltDegrees` | 35° | the most a foot tilts onto the ground |
| `FootInterpSpeed` | 15 /s | how fast the feet follow the ground |
| `PelvisInterpSpeed` | 10 /s | how fast the pelvis follows |

## Debug
`game.anim.DebugFootIK 1` draws:
- each foot's trace (green = ground found, red = none), the hit, and the ground's normal (blue);
- the eased foot height (a yellow tick on the trace) and the pelvis drop (magenta, up from the root);
- the numbers over the character (`foot IK on  L +3.2  R -5.1  pelvis -5.1 cm`).

## Limits
- **One trace at the ankle:** a foot half over a step's edge lands by its ankle, so the toes may hang over or dip into the riser. A heel-and-toe pair, or a sphere trace, would fix it.
- **The giant's skin is flat-shaded:** the normal jumps between triangles, so a foot walking across them tilts in small steps. The easing softens that; the floor tile's fitted plane could replace it.
- **No foot locking:** the clip's foot timing is trusted, and nothing detects or stops sliding.
- **The pelvis only drops:** on a ridge (both feet above the root plane) the legs bend instead.
- **On a walking giant, the eased feet trail the moving skin by about a fifteenth of a second.**

## To check in PIE
Verified: static slopes and the giant. Still to try:
- Turning on a slope: no pop.
- Flat ground: offsets of about −2 cm (Mover's floor gap) and no jitter.
- Stairs, especially ones with an invisible ramp: the feet on the steps.
- Jump, climb and mantle: the IK fades out and back in without a pop.
