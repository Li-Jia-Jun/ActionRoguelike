# Climbing — Hang

The lower body hangs when the feet find nothing to stand on. Each foot decides for itself (its own probe), and the whole lower body counts as hanging only when **both** do. A hanging foot lets go of its IK and its surface warp. When both hang and the player stops, the **procedural dead hang** lowers the body from the pinned hands, moving it as one piece by `T` to the lowest spot inside both arms' limits that keeps the shoulders off the wall:

```
T* = the lowest T with  |Sᵢ + T − Hᵢ| ≤ Lᵢ  (both hands)   and   (Sᵢ + T − P)·N ≥ clearance
```

Here `Sᵢ` is a shoulder, `Hᵢ` its hand pin, `Lᵢ` the hand's leash limit at the dead-hang angle, and `P`, `N` the wall the hands are on. Part of the [Climbing docs](README.md).

## Hang states
- **Per foot:** `ProbeFoot` sphere-sweeps toward the climb frame's plane, within `FootProbeReach`. A touchable same-face hit (not a ceiling, facing the frame) = a foothold; none = that foot hangs (`LeftFootProbe` / `RightFootProbe.bHanging`, `IsLeftFootHanging()` / `IsRightFootHanging()`).
  - **Moving**, it starts at the **animated foot**, so plant and hang change during motion.
  - **Idle**, it starts where the **idle clip puts the foot**: its baked landing, in the current mesh frame. Nothing animated moves that point, so the decision can't chase the pose it drives. A foot still blending into the brace pose on climb entry can't fake a hang either.
  - Steadying it: a planted foot searches wider (`FootProbeReleaseHysteresis`), and a flip holds for `FootHangCooldownSeconds`. Details in [Limb IK](limb-ik.md#foot-probes-hang-detection).
- **Gross hang:** `IsLowerBodyHanging()` = **both** feet hanging.
  - It used to be "either foot" from the old coverage grid's leg rows. That over-fired: one foot over a void made both legs hang off a good foothold. The single-foot case is now handled per foot.
- **Through a corner turn**, the probes and the gross hang freeze at their pre-turn values, so one smoothed alpha spans climb ↔ corner ([Corner turns](corner-turns.md)).
- The feet row of the [surface map](climb-enter-detection.md#1-seed-rows-the-hands-first) also reads braced / hanging, but only for the map's build, the frame's strip and its debug label: the hang states above come from the foot probes.

## A hanging foot lets go
- **IK:** its pin releases (no approach, no lock), and its weight fades out at `FootHangBlendSpeed`. Once a foothold is back, the stance curve takes over and the weight eases in at the IK follow rate.
- **Warp:** each pin publishes `WarpWeight` = `ClimbSurfaceWarpWeight × (1 − HangAlpha)`. Wire each Climb Surface Warp node's `Weight` to it, so a dangling leg keeps the hang pose.
- **`HangAlpha`** on each foot pin = that foot's `bHanging`, eased at `FootHangBlendSpeed`. Drive each per-leg hang blend with it (instead of the bool) and the pose, the IK release and the warp fade on one curve.
- **No idle-retreat step** for a hanging foot, and the leash skips it ([Stopping well](idle-retreat.md)).
- **Weight shift:** at idle a hanging foot counts as **swinging** (unloaded), so the body leans onto the other three holds.
- Separately, the surface warp never hunts for wall across a void: past the wall's edge it only looks about a cell around ([Surface map & warp](surface-warp.md#past-the-walls-edge-snap-then-fade)).

## Dead hang (procedural)

![Dead hang: side view, the shoulder swings in toward the wall and sinks to the bottom of the arm's limit, stopping at the shoulder clearance; front view, the body moves to the lowest spot inside both arms' limits](images/dead-hang.svg)

### When
- Both feet hanging, no input for `DeadHangDelaySeconds`, and **both hands holding** (pinned, landed, at full weight).
- `DeadHangAlpha` eases in at `DeadHangBlendInSpeed` and out at `DeadHangBlendOutSpeed` (faster, so input pulls the body back up promptly). It's published for the AnimBP / rig.
- **The hands, from the moment the full hang goes idle:**
  - a gripping hand keeps its grip;
  - a hand caught mid-swing goes back to its **last grip** (a hold it really had), not the idle clip's grip;
  - the idle retreat is off: the full hang is its own kind of retreat.

### Where the body goes
- **Every arm within its limit = a ball around each hand.** The body offset `T` must keep each shoulder inside the ball of radius `L` around its hand pin.
  - `L` = the hand's leash limit at `DeadHangLeashMaxMidAngle` (164°, ~16° of elbow bend, ~99% of the reach; see [Reach limits are angles](limb-ik.md#reach-limits-are-angles)).
  - The span is measured exactly as the leash measures it: shoulder to the pin pushed out by the lip standoff.
- **The wall:** the shoulders stay `DeadHangShoulderClearance` in front of the face the hands are on, so the chest rests against it instead of entering it.
- **The lowest such `T` wins:** the body swings in under the hands and sinks until an arm straightens, which is where a hanging body settles.
  - It also slides sideways, often until **both** arms reach their limits. It then hangs under the higher hand, with the other arm angling across.
  - When the lowest spot is one ball's bottom inside the other, the second arm stays a little short. There's no chest roll yet.
- **Solve:** closed form. The lowest point of two balls and a half-space is one of a few candidates: each ball's bottom, the bottom of the circle where the two spheres meet, the bottom of each sphere's circle on the wall plane, or where the spheres' circle crosses the plane. All are tried; the lowest that satisfies every limit wins (`LowestInTwoBallsAndHalfSpace`).
- **Why not straight down:** the climb pose holds the shoulders ~50 cm out from the hands and only ~15 cm below them. On their own vertical line they're already at the limit, so a straight drop found 0 cm.

### How it's applied
- **Presentation only:** `T × DeadHangAlpha` is added to `ClimbBodyShift`, the rig's existing pelvis offset. The capsule and the climb frame never move, so detection and the camera are unaffected.
- **No feedback:** the solve reads last frame's shoulders with last frame's whole published shift taken back off, so it doesn't compound. While held, `T` follows the solve smoothly (the pose breathes).
- **One limit, raised:** while the dead hang holds a hand, its leash limit eases from `LimbLeashMaxMidAngle` toward `DeadHangLeashMaxMidAngle`, so the leash, the pins and the warp all read the raised limit.
- **The leash and the reach cap leave held hands alone:** the solve already keeps the arms within their limit, and re-checking against the lowered shoulder would creep the holds down the wall.
- **The weight shift is off in a full hang:** shifting the body toward the hands would read as a pull-up.

### Settings (`Mover|Climbing|DeadHang`)
| Setting | Default | Meaning |
|---|---|---|
| `bDeadHang` | on | Off = no dead hang, and the idle retreat runs in a full hang |
| `DeadHangDelaySeconds` | 0.3 s | Idle time in the full hang before the body sinks |
| `DeadHangBlendInSpeed` / `OutSpeed` | 4 / 10 /s | `DeadHangAlpha` ease (exponential: ~95% in 3/speed s) |
| `DeadHangLeashMaxMidAngle` | 164° | The hands' leash while hanging (180° = straight) |
| `DeadHangShoulderClearance` | 15 cm | Shoulders in front of the wall |

Also in `Mover|Climbing|FootIK`: `FootHangBlendSpeed` (10 /s), the hanging foot's release, `HangAlpha` and `WarpWeight`.

### Debug (`game.climbing.DebugClimbMove`)
- **Orange** line + sphere from the capsule centre = the body offset (the weight shift's style; it's off in a full hang).
- Held hands draw their **green** pin sphere.
- Log: `[ClimbDeadHang] hanging | X cm down, Y toward the wall, Z sideways | LH: span a -> b cm of reach R (limit L) | RH: …`, then `released`; `LH/RH was mid-swing - back to its last grip`.

### Limits & next
- No chest roll: when the lowest spot can't straighten both arms, the arm to the lower hand stays short.
- The body doesn't swing in under an overhanging ledge: the clearance is measured against the face the hands are on (by choice; not needed).
- Next ideas: a shoulder shrug and head tilt driven by `DeadHangAlpha` (rig / AnimBP), a pendulum sway about the grip line, and leg dangle physics (AnimDynamics or a rigid-body node on the leg chains).

## Hang anim recipe (AnimBP)
- **Upper body by motion, not geometry:** inside the lower-body hang blend,
  - **idle** = arms extended. The procedural dead hang now straightens the climb idle's arms on its own, so the dead-hang idle clip is optional.
  - **moving** = the climb move blendspace's upper body ⊕ dangling legs, with the arms bent into the pull.
  - Blend by the speed fraction: `HangPose = Blend(hang_idle, climb_move ⊕ dangle_legs, GetClimbMoveSpeedFraction())`, then `Blend(braced, HangPose, smoothed IsLowerBodyHanging())`.
- **Per-leg hang** layers come before the gross hang, switched per foot (or blended by that foot pin's `HangAlpha`). The gross hang's mask can include a little torso, so a full hang adds a slight swing.
- **Why rest vs motion, not wall contact:** a *stationary* bent-arm mid-pull is the uncanny pose; a moving one reads as effort. A torso-support "full-hang" state was tried and rejected.

## Hang move (parked experiments)
- The pack has only **idle + horizontal (L/R)** hang moves. Tried for 8 directions:
  - 2 real clips + a braced upper body for the other 6: seams, and the braced upper body is the off pose.
  - A 1D blendspace of L/R: the centre (two sideways clips averaged) splays; the idle clip at the centre fixes it.
  - A 2D blendspace (hang row at Y = 0, braced climb at Y = ±1): reads better, but the half-pull shortens the vertical stride.
- **Root finding:** a vertical hang pull can't be made from horizontal clips. That's missing content, not blend setup, and 8-directional hang clips essentially don't exist off the shelf.
- **Shipping:** braced-climb upper body + hanging lower body. The hang covers idle, horizontal shimmy and down; vertical-up resolves to braced (the feet find footing) or to a mantle.

## Procedural tuck (planned)
- A single foot over a void (no gross hang) still plays the climb clip's leg in the air.
- Plan: on `bHanging`, apply a small procedural tuck (pull the foot toward the body / wall) on top of the IK release, so it reads as dangling rather than standing on air.
