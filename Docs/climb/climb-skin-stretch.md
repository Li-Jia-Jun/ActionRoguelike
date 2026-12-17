# Climbing — Skin stretch

On a [moving giant](climb-moving-giant.md) every anchor rides one point of the skin. Anything that rides a *different* point's anchor is off by how much the skin between the two points deforms. Before deciding how many anchors a corner turn or a mantle needs, we measure that deformation. **Measure Stretch** skins the giant's climb surface over its clips exactly as the game does. It draws pairs of skin points A and B along the skin, and measures them between any two frames t₀ and t₁ at most a window apart:
- **span change:** |d(t₁) − d(t₀)|, where d is the distance from A to B;
- **ride drift:** |L(t₁) − L(t₀)|, where L(t) = R_A(t)ᵀ (P_B(t) − P_A(t)) is B in A's frame;
- **normal turn:** |θ(t₁) − θ(t₀)|, where θ is the angle between their normals.

The ride drift is exactly the error of carrying B with A's anchor from t₀ to t₁. Each tick's motion is A's frame now times its frame last tick inverted, so the ticks multiply out to A's whole motion. Part of the [Climbing docs](README.md); the surface is the climb mesh from [Animated giant](climb-animated-giant.md).

![Three panels: what Measure Stretch measures for a pair of skin points A and B, between two frames of a clip. 1, span change: the skin at the first frame (dashed) and at a later one (solid, stretched); the distance between A and B goes from d1 to d2; the change is the difference. 2, ride drift: the skin bends at a joint between A and B; A and its frame (normal and edge) stay; a point carried by A's anchor would still be where B was (a grey ring), but B is now on the bent part; the gap is the ride drift, and its part along A's normal is how far a pose riding A would float or sink. 3, normal turn: a corner whose faces' normals are 90 degrees apart opens until they are 30 degrees apart, a 60 degree turn; near 180 degrees the skin folds inside a crease.](images/climb-skin-stretch.svg)

## Status
| Piece | Status |
|---|---|
| Measure Stretch: the button on the climb surface data, the commandlet, the report and CSV, the self-check | Built 2026-12-16; run headless on the giant (the self-check passes) |
| The giant measured: five clips at ×15 | Done: [below](#the-giant-measured) |

## How to run it
- **In the editor:** open `DA_GiantClimbSurfaceData`, fill its **Stretch** section, then click **Measure Stretch**.
  - **Stretch Animations:** the giant's clips (`Giant_Idle`, `Giant_Walk_Fwd`, `Giant_BigStepsRM`, `Giant_Attack`, `AS_Roar`).
  - **Stretch Pose Mesh:** `SKM_Troll_Join`, the mesh `BP_Giant` animates.
  - **Stretch Scale:** 15, the giant's `GiantScale`.
  - **Stretch Window Seconds:** optional.

  The report path goes to Stretch Report File and the Output Log.
- **From a terminal,** without opening the editor. Nothing is saved; the arguments override the asset's Stretch settings for this run:

  ```powershell
  & 'C:\Program Files\Epic Games\UE_5.7\Engine\Binaries\Win64\UnrealEditor-Cmd.exe' "$PWD\ActionRoguelike.uproject" -run=RogueClimbStretch -Surface=/Game/ActionRougelike/Giants/DA_GiantClimbSurfaceData "-Clips=/Game/ActionRougelike/Giants/Animations/Giant_Idle+/Game/ActionRougelike/Giants/Animations/Giant_Walk_Fwd" -PoseMesh=/Game/GiantMountainTroll/Mesh/SKM_Troll_Join -Scale=15 -Window=1 -unattended -nosplash -NullRHI -stdout
  ```

  Run it from PowerShell: Git Bash rewrites `/Game/...` into a Windows path.
- **The output** goes to `Saved/ClimbSurface/<asset>_StretchReport.md` and `<asset>_StretchPairs.csv`. The report holds three tables: by distance, by body region, by clip. The CSV has every pair with its triangles and weights, so the points can be found again. Five clips take about 3 s.

## What it measures
- **The same skin as the game.** Each clip frame is evaluated on the animated mesh. The climb mesh is skinned with its own bind and linear blend, as `URogueClimbSurfaceComponent::UpdatePose` does, then scaled to the creature.
- **Pairs along the skin, in the bind pose.** A is drawn by area, so every square metre of skin is as likely.
  - **Finding B:** a walk over the triangles from A finds those the walk reaches about as directly as a straight line would: at most 1.5 times the straight distance, plus two triangles' size.
  - **No gaps:** this skips pairs across a gap, such as a hand and the thigh it hangs beside.
  - **Bands:** one B per distance band (Stretch Band Edges, in world cm):
    - 25–50 cm: hand to hand;
    - 50–100 cm: the body to a hold;
    - 100–200 cm: a corner turn's start to its end.

    4,000 pairs per band, with a fixed seed, so two runs compare.
- **Turned pairs:** pairs whose normals start 30° or more apart are reported apart, as two faces like across a corner.
- **The window:** every change is measured between two frames at most Stretch Window Seconds apart, i.e. how much the skin changes during one move that holds an anchor that long. 0 means anywhere in the clip, for a climber hanging on throughout.
- **Per pair:**
  - **Span change:** the most its distance changes. Held limbs ride their own holds, so the reach leash and a traversal's warp take this up.
  - **Fastest:** the quickest the distance changes between two frames, in cm/s.
  - **Ride drift:** how far B moves in A's frame, i.e. the error if B rode A's anchor. Bending and stretching both add to it.
  - **Along the normal:** the drift's part off A's plane. A pose riding A floats or sinks by this much.
  - **Normal turn:** how much the angle between the normals changes. A corner opening flat shows here, and so does a crease folding (near 180°).
- **Each pair's worst over all clips,** with where it happened: the clip, the two times, the two body regions. Scrub the clip there to see it.
- **The self-check:** pairs whose six corners are skinned wholly to one bone move rigidly, so they must read about 0. On the giant, 345 such pairs drift at most 0.28 cm, which is float noise at ×15. If the pose evaluation or the skinning is ever wrong, this check fails loudly in the log.

## The giant, measured
On 2026-12-16 the tool measured `DA_GiantClimbSurfaceData` posed on `SKM_Troll_Join` at ×15, at 30 frames/s, with a 1 s window. The window barely matters: a whole-clip window reads within about 10% of it, because the skin's big changes happen within one step. The surface has 16,087 triangles, about 32 cm a side at this scale. Each cell below is the median / 95th percentile, in cm, with the share of pairs under 20 cm in brackets.

| Clips | Distance | Span change | Ride drift |
|---|---|---|---|
| Idle | 25–50 cm | 0.1 / 1.3 (100%) | 0.3 / 2.1 (100%) |
| | 50–100 cm | 0.3 / 2.6 (100%) | 0.6 / 4.6 (100%) |
| | 100–200 cm | 0.7 / 5.3 (100%) | 1.5 / 10.4 (100%) |
| Walk | 25–50 cm | 2.0 / 12.8 (98%) | 3.6 / 19.6 (95%) |
| | 50–100 cm | 4.3 / 25.2 (92%) | 8.2 / 42.2 (81%) |
| | 100–200 cm | 9.1 / 51.6 (76%) | 20.0 / 100.0 (50%) |
| All five: idle, walk, big steps, attack, roar | 25–50 cm | 4.8 / 25.5 (90%) | 8.1 / 37.3 (80%) |
| | 50–100 cm | 10.2 / 53.0 (70%) | 18.3 / 80.8 (53%) |
| | 100–200 cm | 20.6 / 102.5 (49%) | 43.1 / 174.2 (28%) |

In the walk, by body region, at 50–100 cm (median / 95th percentile in cm, and the share with both measures under 20 cm):

| Region | Span change | Ride drift | Both under 20 cm |
|---|---|---|---|
| Hands | 0.9–1.5 / 8–11 | 3.5–3.8 / 16–27 | 89–98% |
| Head | 0.0 / 6.0 | 0.0 / 9.7 | 99% |
| Feet | 2.3–3.2 / 17–22 | 5.0–6.3 / 33–40 | 79–87% |
| Forearms, upper arms | 2.4–4.2 / 13–21 | 6.3–8.9 / 23–39 | 84–88% |
| Upper torso (`spine_03`) | 5.8 / 18.5 | 9.0 / 29.2 | 88% |
| Calves | 6.3–7.3 / 25–33 | 14.0–14.1 / 41–45 | 66–69% |
| Thighs | 6.4–6.5 / 39–50 | 12.4–12.5 / 57–66 | 65–67% |
| Hips (`pelvis`) | 9.5 / 41.0 | 16.7 / 64.7 | 63% |

What it shows:
- **At idle, the giant is close to rigid.** At body-to-hold distances, 95% of pairs change by less than 5 cm.
- **The walk is moderate where the hands go, and worst on the legs and hips.**
  - Hand-to-hand pairs: 98% change their span by less than 20 cm.
  - The legs and hips, where a climber hangs while the giant walks, are the worst: their creases open and close with every step.
- **The attack, the big steps and the roar are violent:**
  - **Shoulders, upper back and hips:** they deform by metres. The worst 100–200 cm pair stretches 3.3 m within one second in `Giant_Attack`.
  - **Normals:** they turn by up to 180°, which means triangles fold inside a crease. Linear blend skinning pinches there, more so on 32 cm triangles.
- **Creases dominate the 95th percentiles.** The medians are a fifth of them or less.

## What it suggests (not decided)
- **The sustained climb:** your rule of thumb, that under 20 cm is absorbed by blending and warping, holds for distance changes at hand and body distances in the walk. That matches what PIE shows: each held limb rides its own hold, and the leash absorbs the rest.
- **A corner turn needs an anchor per spot, not one for the whole turn.** At 100–200 cm in the walk, the ride drift is 20 cm at the median and 1 m at the 95th percentile. That is the error of carrying the End, the Mid or a predicted hold by one shared anchor. With each spot on its own triangle, as the sustained climb's body and limbs already are, only the span change is left, and the warp absorbs it because it re-fits every tick.
- **Re-checking the End while holding at the corner rest** guards the rare spot that folds into a crease: its fit, hand purchase and lean, read again before strike 2.
- **The violent clips belong to the swing** (phase 3: the feet let go), not to finer anchoring.

## Limits
- **Raw clips:** no AnimBP blend between clips, no IK, no montage blend-in or blend-out. `SKM_Troll_Join` has no post-process AnimBP, so the twist bones are as the clips key them.
- **The window doesn't wrap a looping clip's end** onto its start.
- **The skin is the climb mesh,** not the render skin. Where they differ, see Compare Meshes in [Animated giant](climb-animated-giant.md).
- **No live view yet:** nothing draws a pair in PIE. The CSV's triangle and weights are enough to add a debug draw later.

## Code
- **`URogueClimbSurfaceData`** (`AI/Giant/RogueClimbSurfaceData.h`): the Stretch settings and the Measure Stretch button. The settings are editor-only data, so nothing of them ships.
- **`RogueClimbSurfaceStretch::Measure`** (`ActionRoguelikeEditor/Private/RogueClimbSurfaceStretch.cpp`): the measurement, the report and the CSV.
- **`URogueClimbStretchCommandlet`** (`ActionRoguelikeEditor/Private/RogueClimbStretchCommandlet.cpp`): `-run=RogueClimbStretch`.
