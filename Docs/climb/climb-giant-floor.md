# Climbing — Standing on a giant

Off the climb, the giant has to act like ground: you can't walk into it, and after a mantle onto its shoulder you stand there and ride it as it walks. Its climb surface can't do either. It isn't in the physics world, and Mover's floor test only sees the physics world. So there are two pieces:

- **A blocker:** the giant's physics bodies, kept inside the skin, block Pawn. The climber ignores the whole giant while it climbs.
- **A floor:** under each pawn on the giant lies a **floor tile**, a thin box on the skin under its feet, which Mover stands on and rides like a moving platform.

A flat tile on a curved skin drifts off it as you walk: by **h = d² / (2R)** at a distance d on a curve of radius R. So two tiles take turns, and the floor is re-placed every **√(2·R·h)** of walking: 25 cm on a 1.5 m shoulder at h = 2 cm. Part of the [Climbing docs](README.md); the climb surface it reads is in [Animated giant](climb-animated-giant.md).

![Three panels. 1, a tile rides a point of the skin: a cross-section of the giant's shoulder (the skin, with the physics asset's bodies drawn dashed inside it), a thin box laid on the skin under a standing capsule, and at the skin point under the capsule an anchor (a triangle and barycentric weights) with its frame: Z = the normal, X = the edge A to B. Every frame the tile is the anchor's frame times the stored offset. 2, re-placing as the pawn walks: the old tile, tangent where it was placed, now stands off the skin under the pawn's axis by h = d squared over 2R at a distance d; past 2 cm, a 5 degree turn or the tile's edge, a new tile goes down on the skin there. 3, the hand-over over two frames: frame N the floor places tile B and turns A's collision off, but A keeps riding its point while Mover's based tick still moves the pawn by A; frame N+1 the floor test finds B, the base becomes B with no move, and A is freed.](images/climb-giant-floor-tile.svg)

## Status
| Piece | Status |
|---|---|
| The giant's bodies block Pawn, inside the skin | Done in the Blueprint and the physics asset |
| Climbers ignore the giant in the climb modes | Built, not PIE-tested |
| Floor tiles | PIE-verified: standing on the giant, feet on its skin with the [ground foot IK](../anim/ground-foot-ik.md) |
| Crouch on a giant | PIE-verified in `TestClimbGiants` with the giant idle |

## Crouching on tagged surfaces

Add `Movement.CrouchSurface` to **Actor → Tags** to force crouch across an actor's walkable surfaces. For a single floor, put it in **Component Tags** on the collision component instead. This is a regular Unreal name tag. In C++, use `URogueCharacterMoverComponent::CrouchSurfaceTag`.

`ARogueGiantCharacter` adds the tag in its constructor, covering both the animated mesh and the floor tiles it owns. `URogueCharacterMoverComponent::IsOnCrouchSurface()` checks the tag on the supporting component and its owner while grounded. It uses the movement base for moving floors and Mover's cached floor hit for static ones. A nearby tile alone never triggers crouch. A mantle and a jump onto the surface both use the same landing rule.

- Mover keeps its walking mode and full capsule. `CanActorJump()` blocks ground jumps on tagged floors. The climb jump-off and get-up inputs still work independently.
- `ASPlayerCharacter` checks for changes after Mover finalizes the base. It stops sprint, blocks sprint starts and caps movement at **110 cm/s** through `RefreshMaxSpeed()`. A lower speed from an effect still wins. Leaving the tagged surface restores the speed allowed by current effects.
- `Manny_AnimBlueprint` reads `IsCrouching()` into the existing `OnCrouchSurface` variable. This includes Mover's stance and the surface requirement. The same stance drives the speed cap and [mantle down](mantle.md#standing-and-crouched-variants). A 0.2 s blend selects `BS_GiantCrouch` or the original Ground Locomotion before the `Ground_Loco` cache. Foot IK runs after the blend.
- Mantle up checks the future landing component. On the giant, keep the tag on the owner so both the skin hit and newly created walking tiles share the rule.
- To retune speed, change **Crouch Surface Max Speed** in the player defaults and match the **Speed** axis, forward sample position and playback rate in `/Game/ActionRougelike/Animation/BS_GiantCrouch`. The source stride travels about 160 cm in 1.3 s, so the rate is approximately `speed / 123`.

### Restoring the animations on another machine

The purchased pack and both derived Manny clips stay local under `Content/CrouchAnimationPack`. Install **Advance Crouch Animation Pack** from Fab into this project and build the editor target. With the editor closed, run the following from the project root in PowerShell.

```powershell
& "C:\Program Files\Epic Games\UE_5.7\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\ActionRoguelike.uproject" -run=GiantCrouchSetup -unattended -nop4 -nullrhi -nosound
```

This creates missing `Player/A_GiantCrouch_Idle` and `Player/A_GiantCrouch_Walk` from `anim_Crouch_Idle_L_01` and `anim_Crouch_Fwd_Loop`. The commandlet removes root translation and retains foot IK tracks. The forward source has three steps. Frames 12–51 at 30 fps give one stride, with the last six frames blended into the matching lead-in. Existing files are left alone.

In `TestClimbGiants`, land on the giant and release movement. Check that the player crouches, then hold movement and sprint and tap jump. The player should walk slowly and stay grounded while supported. Back on the runway, verify normal speed and jumping.

## The problem
- **You walked into the giant.** The mesh's preset (CharacterMesh) ignores Pawn, and the climb surface isn't in the physics world: only our own queries (`RogueSurfaceQuery`) see it. So nothing stopped a walking capsule.
- **After a mantle onto the shoulder, you fell.** The mantle's landing check is a climb query and sees the climb surface. The walking mode's floor test sweeps on the capsule's object type (Pawn) and sees nothing there.

## Blocking walkers: the physics asset, inside the skin
- **Setup:** `BP_Giant`'s mesh blocks Pawn, and `Troll_Body_PhysicsAsset`'s shapes were moved mostly inside the render mesh. `ApplyClimbCollisionRules()` leaves Pawn to the Blueprint; it still sets Camera and Climb.
- **Why inside, not a looser shell outside:** the grab fires on contact with the climb surface (`ClimbEntryContactGap` 10 cm). A body more than ~10 cm outside the skin (0.7 cm on the native mesh at ×15) would stop the walking capsule before the grab could fire.
- **What it isn't:** a floor. Capsules and boxes inside a curved skin leave you standing a little inside it. The tiles below are the floor.

## Climbers pass through the giant
- **Why:**
  - In a climb mode (climb, corner turn, mantle up, mantle down), the capsule hugs the skin.
  - Bodies poke out on the inside of bent joints (behind the knee, at the armpit), and a tile stands off a curve. Either would shove the climber.
  - The climb modes move the capsule with sweeps on its own object type (`TrySafeMoveUpdatedComponent`), and the capsule's fit and push-out checks use that type too.
- **How:**
  - On Mover's mode switch (`OnMovementModeChanged`), entering any mode tagged `Mover.Climb` adds every creature with a climb surface to the capsule's `MoveIgnoreActors`. The creatures come from `URogueClimbSurfaceSubsystem`.
  - Leaving takes them out again, only the ones it added (`URogueCharacterMoverComponent::UpdateClimbCreatureIgnore`).
- **The capsule's own queries agree with its moves.** `MakeCapsuleQueryParams()` adds the capsule's ignore lists to the fit check and the push-out (`RefreshClimbCapsuleSize`, `FindCapsulePushOut`):
  - in a climb mode, they don't see the giant;
  - out of it, they do. Letting go next to a body pushes the walking capsule out of it, and landing a hair into a tile pushes it up (eased, like any push-out).
- **The climb queries are untouched.**
  - `ClimbQueryParams` doesn't carry the capsule's ignore lists, so the climb surface still answers them.
  - The ignore can't go on `ClimbQueryParams`: the surface subsystem skips a surface whose owner the query params ignore.
- **Why the mode-switch event, not the pre-sim tick:**
  - Mover fires it between the old mode's `Deactivate` and the new mode's first move, inside the same sim tick (`MovementModeStateMachine.cpp`, `AdvanceToNextMode`).
  - Switching in the next pre-sim tick would be one sim tick late: right after a mantle, the walking mode's first floor test would still ignore the tile, and start a fall.
  - The new mode is read from its own tags (`UBaseMovementMode::HasGameplayTag`), because the sync state only carries the switch once the sim tick ends.

## Floor tiles
`URogueClimbFloorComponent`, on the giant as `ClimbFloor`, next to `ClimbSurface`.

### Why a collider
- **Mover has no floor hook.** Every floor check goes through `UFloorQueryUtils::FindFloor`, a static function called from three places in the walking mode (`WalkingMode.cpp:147, 236, 259`), from step-up (`GroundMovementUtils.cpp:311`) and from the falling mode's landing (`FallingMode.cpp:190`). It only sees the physics world.
- **The alternative is copying Mover's modes,** to call our own query instead.
- **A collider where our query says the skin is avoids that.** Mover's floor, slope limit, step-up, landing and moving base then all work on it unchanged.
- **The giant owns the tiles, not the pawn.** `FindFloor` skips the pawn's own actor (`FloorQueryUtils.cpp:38`), so a tile on the player would never be found. The giant's own movement skips its own components, so the giant never bumps its tiles.

### What a tile is
- A `UBoxComponent` 150 × 150 × 20 cm (`TileHalfSize` 75, `TileHalfThickness` 10). Its top face is the floor.
- **Collision:** a WorldDynamic object that blocks Pawn only. Players and AI stand on it (the Pawn preset blocks WorldDynamic). Camera, Climb, projectiles and visibility pass through. It never affects navigation, and it's hidden.
- **Movable,** because Mover only rides a movable base (`IsADynamicBase`).
- **World-space transform.** It's attached to the giant's root only to be listed under it; moving the giant doesn't move it, its skin point does.
- **A pool:** created on demand, reused, one active and at most one retiring per pawn.

### Tied to a point of the skin
- **How Mover carries a pawn** (`UBasedMovementUtils::UpdateSimpleBasedMovement`, `BasedMovementUtils.cpp:381–406`):
  - after the base has ticked, it moves the pawn by how far the base moved the **contact point** under its feet (a sweep);
  - it turns the pawn by the yaw part of the base's rotation only.
- **The rule this gives us:** the tile must move exactly as the skin under the feet does, and must never slide along to follow the pawn. A sliding tile moves the contact point, which drags the pawn with it.
- **The anchor:** when a tile is placed, it keeps the triangle under the capsule's axis, the hit point's barycentric weights on it, and its own transform in that point's frame (Z = the face's normal, X = the edge A → B).
- **Every frame:** `URogueClimbSurfaceComponent::GetSurfaceFrame` skins just those three corners (~50 ns, no region skinned) and rebuilds the frame; then tile = offset × frame.
- **Why not attach it to a bone:** near a joint, the skin follows a blend of bones. Tied to the skin, the tile follows bending and deformation too.

### The fit: five probes
- **Every frame, per pawn:** five line traces down through the **climb surface alone**, from the capsule's top to `ProbeReach` (150 cm) below its bottom. Rays skip back faces, so one starting inside the body (a head in the giant's chin) passes out of it and on down.
- **Under the axis:** the point the plane passes through and the new tile's anchor. If it misses, the other four aren't traced.
- **Four round the footprint,** at the capsule's radius (`ProbeSpread` 0) to the front, back, right and left:
  - **both pairs hit:** the normal is (front − back) × (right − left);
  - **one pair hits:** its line, with the face under the axis turned about it;
  - **neither:** the face under the axis.
- **Why not the face under the axis alone:** on a curve, one face's normal jumps ~10° from the next, which would re-place on every triangle.
- **An outer hit more than 45° off the face under the axis** is another part of the body (the neck beside a shoulder) and is skipped.
- **The plane faces up at most `MaxTileSlopeDegrees` (75°) from flat,** or there is no tile: a wall is no floor. A slope steeper than walkable still gets one, and Mover slides the pawn off it.

### Re-placing
- **When:** the skin under the axis is more than `HeightTolerance` (2 cm) off the tile's plane, or the plane has turned more than `AngleTolerance` (5°), or the axis is closer than its radius + `EdgeMargin` (10 cm) to the tile's edge (31 cm from the centre for a 34 cm capsule).
- **How often:** a tangent plane drifts off a curve by h = d² / (2R), so it is re-placed every d = √(2·R·h) of walking. Whichever comes first, this or the 31 cm edge rule:

| Skin under the feet | h = 2 cm | h = 5 cm |
|---|---:|---:|
| R = 1.5 m (a guess for the shoulder) | 25 cm | 39 cm |
| R = 5 m (broad back) | 45 cm | 71 cm |

- **The hand-over** (panel 3 above):
  1. The floor ticks: tile B goes down on the new plane with its collision on. Tile A's collision goes off, but it keeps riding its skin point.
  2. Mover's based tick (after the giant's ticks): the pawn's base is still A, so it moves the pawn as A moves.
  3. The pawn's next floor test finds B. A new base starts fresh, with no move (`BasedMovementUtils.cpp:349–352`).
  4. The floor ticks: the pawn's base isn't A any more, so A is freed. A retiring tile is freed after 1 s in any case.
- **Why A has to keep riding:** parked or frozen while it's still the base, it would move away from under the contact point, and Mover would drag the pawn after it.
- **Either tick order works.** The pawn's sim and the floor's tick both run before physics, in no fixed order:
  - sim first: the floor test captures the new tile before it moves this frame, and the based tick applies the move;
  - sim second: it captures the tile already moved, and there's nothing left to apply.
- **What a re-place costs the pawn:** a height step of up to the tolerance. Mover's floor snapping absorbs it, and the [ground foot IK](../anim/ground-foot-ik.md) should hide the rest; that's the thing to watch in PIE.

### Guards
- **`MaxStepUp` (25 cm):** a tile never goes down cutting deeper than this into the capsule's bottom sphere.
  - So the most a tile lifts a pawn is a step up, as walking onto a toe from the ground.
  - A re-place whose plane would cut deeper (a ridge rose under the axis) keeps the old tile.
  - A pawn that ended up inside the body, standing on the physics asset, gets no tile until it is out (a jump).
- **No skin under the axis:**
  - the tile stays while the pawn is over it, so walking off its edge, Mover drops the pawn on its own;
  - it is retired once the pawn is off it, or more than `ProbeReach` above it.

### Who gets one
- **Every frame, one broad-phase overlap** for Pawn-type components in the giant's bounds + `RiderSearchMargin` (200 cm). A rider is an actor's root component that its `UMoverComponent` moves (a character's mesh is a Pawn-type component too; it's skipped).
- **Modes:**
  - **Out of the climb modes** (walking, and falling, so a jump or a drop onto the giant lands; the tile goes down up to `ProbeReach` before the landing).
  - **Mantling up.** The tile is then already there on the tick the mantle hands off to walking. The mantle itself ignores the giant, tiles included, so the tile can't block it.
  - **The other climb modes:** no tile, they climb the skin.

### Update order
- `ClimbFloor` ticks after `ClimbSurface`, which ticks after the giant's mesh.
- Mover's based-movement tick waits for every ticking component of its base's owner (`UBasedMovementUtils::AddTickDependency`, `BasedMovementUtils.cpp:265`). `ClimbFloor` is one, so the pawn rides this frame's pose.
- The climb's ride on the skin needs the same order, and adds it for the climber's sim ([Moving giant](climb-moving-giant.md#tick-order)).

### Cost (estimated)
- **Per pawn near the giant:** one surface line trace when nothing is under it; five when it's on the giant (~0.8 µs each, ~4 µs). Plus a 3-vertex skin per tile in use and one or two box moves.
- **Per giant:** one broad-phase overlap.
- **Stats** (`stat RogueClimbSurface`): `Floor tiles: update (probes included)`, `Floor tiles: riders`, `Floor tiles: placed`. The probes are also counted in `Surface: line traces`.

### Tuning
| Property (`ClimbFloor`) | Default | What it sets |
|---|---:|---|
| `TileHalfSize` | 75 cm | half the tile's width; wider = fewer edge re-places, but it stands off a curve by d²/2R at its edge (19 cm on a 1.5 m shoulder) |
| `TileHalfThickness` | 10 cm | below the floor |
| `HeightTolerance` | 2 cm | the most the feet float or sink before a re-place |
| `AngleTolerance` | 5° | the most the plane turns before a re-place |
| `EdgeMargin` | 10 cm | re-place once the axis is within the radius + this of the edge |
| `ProbeReach` | 150 cm | how far below the capsule the skin is looked for (a fall's warning) |
| `ProbeSpread` | 0 (= the radius) | the outer probes' distance from the axis |
| `MaxTileSlopeDegrees` | 75° | no tile on steeper skin |
| `MaxStepUp` | 25 cm | the most a tile may cut into the capsule |
| `RiderSearchMargin` | 200 cm | how far outside the giant's bounds pawns are looked at |

### Debug
`game.climbing.DebugClimbFloor 1`:
- **draws** the tiles (green = a floor, orange = retiring) with the skin point each rides (white dot and line), the probe hits (yellow, the one under the axis bigger) and the fitted normal (cyan);
- **logs** each placement and re-place with its reason (`height`, `angle`, `edge`) and the numbers.

## Limits
- **Walls while walking on the giant** are only the physics asset, which is inset, so you sink into the skin a little before it stops you. Or a grab.
- **Ridges and creases** (the spine, between the neck and the shoulder): the plane is fitted, so it floats or sinks up to the tolerance.
- **A flat tile stands off a convex skin at its edge** (19 cm at 75 cm on a 1.5 m shoulder). The pawn is re-placed long before it gets there, but another pawn could stand on the overhang.
- **The giant's moving bodies don't push a pawn** (query-only); Mover moves it out on its next move.
- **Climbing handles movement separately.** The [ride system](climb-moving-giant.md) follows the skin beneath the climb, the three corner rests or the mantle lip. Walking takes over the floor after mantle up.

## To check in PIE
Verified: standing on the giant. The rest is checked as the test scene grows:
- Walk into a leg: stopped at the skin, and the grab still fires.
- Climb past a bent knee or the armpit: no shove.
- Mantle onto the shoulder: you stand, no fall. Walk around, then let the giant walk: you ride it.
- With `game.climbing.DebugClimbFloor 1`: how often it re-places, and the height steps (does the foot IK hide them?).
- Jump or drop onto the back: you land.
- Walk off the shoulder: slide or fall, and the grab fires on contact.
- `stat RogueClimbSurface`: the `Floor tiles` lines.
