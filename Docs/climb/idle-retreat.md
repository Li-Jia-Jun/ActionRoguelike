# Climbing — Stopping well: the idle retreat

What the limbs and body do when the player lets go or changes direction, layer by layer. Builds on the [stance pins](limb-ik.md). Part of the [Climbing docs](README.md).

**The code:** `RogueCharacterMoverComponent_ClimbLimbSequencer.cpp` holds the limb sequencer (`RefreshClimbLimbSequencer` is its entry, called from `RefreshLimbPins`), the re-grip swing and the weight shift. The pins, their resolvers, the reach leash and the dead hang stay in `RogueCharacterMoverComponent.cpp`. On a moving giant, the same sequencer also runs the [turn in place](climb-moving-giant.md#turn-in-place).

## Stopping well — the idle retreat (showcase)

> **The problem.** The climb runs on in-place clips: the body follows each clip's `ClimbDistance` curve, and predictive IK world-pins every hand and foot on the holds the clip is reaching for. When the player lets go, the animation blends to the idle cling - but the limbs are still pinned on the last strike's holds, which rarely match the idle grips, and in the middle of a reach the torso is ahead of the root (`ClimbDistance` only credits travel during the pull). Left alone, a stop produces a run of bad poses: a relaxed torso with limbs stretched to far holds, limbs sliding or snapping back all at once ("floating"), arms locked straight, and pops whenever the targets swap.
>
> **The goal.** Let go during a reach and the body stops. Let go during a pull and the body finishes loading that grip. In either case the climber settles into rest one support at a time, using the existing four two-bone IK solvers.

*[Capture: the same mid-strike stop with every layer off, then on.]*

### The layers, in the order they act

| # | Layer | Answers | Where |
|---|---|---|---|
| 1 | Strike phases | Can the climber stop now? | Four reach and pull notifies plus `ResolveClimbMoveInput` |
| 2 | Staged, sequenced retreat | "Which limb moves, and when?" | `BuildIdleRetreatPlan` / `AdvanceIdleRetreat` |
| 3 | Re-grip swing + effector peel | "How does a limb move from one grip to another?" | `EvaluateRegripSwing` |
| 4 | Weight shift (pelvis, hip-in, chest) | "How does the body answer?" | `RefreshClimbWeightShift` → Control Rig |
| 5 | Reach leash + reach cap | "What if the body would leave a limb out of reach?" | `LeashLimbTargetsWithinReach`, `CapToLimbReach` |
| 6 | Direct clip blend | Which grip can stay planted through a turn? | `RefreshClimbStrideCheck`, `RefreshBracedClimb` and the predictive resolver |

A pin has two concerns. Its stance and the idle sequencer determine when to release. The reach leash keeps the current target within reach as the body moves.

| When | What the limb does |
|---|---|
| Direction change | Keep a planted grip while loaded. Blend the stance curves of both clips together (layer 6). |
| Idle committed (the climb's, or a corner turn held at its rest) | **Schedule**: arcs to the idle grips (the corner clip's rest holds), one support at a time (layers 2-4) - and a limb the leash drags joins the re-grip queue (layer 5) |
| Otherwise (same clip, idle→move, a corner turn's strike) | **Holds**; the clip decides when it swings and releases |
| Always, on top of the above | **Reach leash**: a pinned or fading target never sits past the limit - it's dragged along the wall by just the excess (layer 5) |

### 1. Stop on a reach or finish a pull

Releasing during `BigReach` or `SmallReach` stops travel immediately. During `BigPull` or `SmallPull`, `ResolveClimbMoveInput` keeps the last accepted input until the next reach. `RefreshBracedClimb` clamps the playhead there, even across the loop seam. The idle retreat then starts from that pose. A new press cancels the retreat and starts the requested clip at frame zero, even if the old pose is still fading out. A direction change still waiting to settle is discarded on release.

The [four phase markers](climb-locomotion.md#authoring-the-four-phases) replace the old partial release windows. `bCommitClimbStrikes` enables completing pulls on release. `IsClimbStrikeCommitting()` reports when the mover is doing so. The AnimBP reads the accepted intent so it can stay in the move state until the pull finishes.

### 2. Hold, then sequence — one support at a time
**What you see:** planted limbs keep their holds when the player stops. After a delay, the limbs re-grip toward the idle pose one diagonal at a time, the worst-placed first, and the body never hangs on fewer than two diagonal holds. Contralateral pairs (hand + opposite foot) are the point: a diagonal support resists the "barn door" swing that a same-side pair would let the body make.

- **Idle — staged, sequenced retreat.** On move→idle nothing releases: gripping limbs **hold** their move grips until the retreat or a new stride releases them, and a limb caught mid-swing — already unpinned — approaches its idle grip at once. After `IdleRetreatDelaySeconds` of committed idle the sequencer (`BuildIdleRetreatPlan` / `AdvanceIdleRetreat`) retreats the still-gripping limbs: those displaced more than `LimbRegripMinDistance` → a **contralateral pair** (LH+RF / RH+LF) when both of a diagonal must move, else singles → most-displaced step first (a pair counts its sum) → each step waits for its limbs to arrive (the arc lands; with the arc off, the follow within `RegripArrivalTolerance`). Never both hands or both feet at once, so a planted diagonal always remains. In a pair the hand leads (`bIdleRetreatPairHandLeads`) and the follower trails by `IdleRetreatPairStagger`.

**Schedule at rest.** While the character settles, the leash keeps an extended limb on the wall until its turn in the retreat. A limb the leash drags joins the queue. While moving, the incoming clip controls plant acquisition and the direction blend controls the visible stance.

- **Hanging legs and the full hang.**
  - A hanging foot has no grip, so it's never a step. A foot that starts hanging after the plan was built completes its step without a swing.
  - In a full hang (both feet) there's no retreat at all: the [dead hang](hang.md#dead-hang-procedural) holds the hands and lowers the body instead, and a hand caught mid-swing returns to its last grip.

### 3. The step — lift, travel, place, with a peel
**What you see:** a limb peels off its hold - the edge nearest the body first, fingertips/toes last - lifts, crosses and comes straight down onto the new grip, instead of sliding along the wall. Short re-grips are quick little hops; long ones are slower, higher arcs.

- **Re-grip swing — lift, travel, place.** A re-gripping limb doesn't slide along the wall: it travels a **cubic Bézier** (`EvaluateRegripSwing`) — `P0` = where it was released, `P1 = P0 + N·h`, `P2 = target + N·h`, `P3` = the target — so it peels straight off its grip, crosses, and comes straight down onto the new grip (the procedural step of spider/creature rigs). Duration = distance ÷ `RegripSwingSpeed` (≥ `RegripSwingMinDuration`); peak lift = distance × `RegripSwingLiftRatio` (≤ `RegripSwingMaxLift`; handles scaled by 4/3 since a cubic's midpoint reaches ¾ of its handle height). Timing = smoothstep, or the optional `RegripSwingProfile` curve. During a swing the arc **replaces** the IK follow (which would lag and flatten it); the follow is parked on the arc so it takes over at rest when the swing lands, and landing is the sequencer's arrival. `bRegripArc` off = the follow slides the target across instead.
  - **Effector peel.** During the swing the published normal (what the CR orients the hand/foot from) leans toward the in-plane "away from the body" direction by `RegripHandPeelAngle` / `RegripFootPeelAngle` × `4UV` — the arc's lift normalised to 1 at its peak — so it's flush on both grips and most tilted at the top. With the palm/sole laid across the normal, the edge nearest the body comes off first and the far edge (fingertips/toes) leaves last and lands first. The direction is fixed per swing from the body, not the travel, so a limb peels the same way whichever way it moves. C++ only; negative angle flips it.

**Re-gripping.** The idle sequencer and the leash's last resort both use `BeginRegripSwing`. The limb unlocks, takes a new logical hold in the same tick and swings there from its last visible target. A directional crossfade alone keeps the existing hold while the limb is loaded.

*[Capture: a close-up of one hand's retreat, arc off vs on, peel 0 vs default.]*

### 4. The body answers — weight shift
**What you see:** just before a limb lifts, the hips move onto the holds that stay (and press into the wall when a hand lets go); the chest tilts toward the supporting hand and leans back so the arms stay straight; when the limb lands the body settles back. A diagonal pair barely moves the body - the support diagonal already runs through it.

- **Weight shift — the body moves onto the remaining holds.** The CR is per-limb two-bone IK (no full-body solver), so without this nothing moves the body when a limb lets go. A limb is **unloaded** (`IsLimbUnloaded`) from its sequencer step's start until it lands — *pinned ≠ loaded*: during the lead-in it's still held, but the body has stopped leaning on it. `RefreshClimbWeightShift` (end of `RefreshLimbPins`):
  - **Shift** = (centroid of the loaded grips − centroid of all four) × `WeightShiftLateralGain` sideways / `WeightShiftVerticalGain` up-down, in the wall frame (WallUp = gravity flattened onto the wall), capped at `WeightShiftMaxDistance` (two-bone IK can't stretch). A released limb counts from where it left (its pin is already re-locked at the idle grip). Single limb → toward the other three; a diagonal pair → ≈ 0 (the support diagonal runs through the centre — the anti-"barn door" reason for contralateral pairs). All four loaded → exactly 0, recomputed every tick, so nothing accumulates.
  - **Hip-in** while a hand is unloaded: `−N · WeightShiftHipInDepth`, faded to 0 as the wall leans back into a slab (`WeightShiftHipInSlabFadeAngle`; climbers stand off a slab). Not under the along-wall cap.
  - **Timing**: the lift waits `WeightShiftLead` after the unload, so the body visibly moves first; `0` = lift at once (shift during the swing). Smoothed with `FMath::CriticallyDampedSmoothing` (`WeightShiftSmoothingTime`), no overshoot. Speed-capped at `WeightShiftMaxSpeed` (the per-tick move and the smoother's rate): crossed limbs put the load centroid far across, and the next step can swing it to the other side, which the smoothing alone would cover in a blink.
  - **Chest** (`ClimbChestRotation`), read back off the *smoothed* shift so it moves with the body: (a) tilt — the chest's top toward the sideways shift, `WeightShiftChestTiltPerCm`; (b) lean back by `atan(hip-in / WeightShiftShoulderHeight)` × `WeightShiftChestLeanScale`, which keeps the shoulders where they were so the planted arms are unaffected. Twist deliberately left out.
  - **Published** in mesh space: `ClimbBodyShift` (add to `pelvis`, global) and `ClimbChestRotation` (split across the spine chain, global), both applied in the CR **before** the limb IK so the world-locked limbs bend to absorb it. Presentation only — the pins resolve from the mesh root, not the pelvis, so the drift-free rules hold. Idle retreat only (move clips author their own weight shift). Settings are `EditAnywhere` for live PIE tuning.

*[Capture: a single-hand retreat, `bIdleWeightShift` off vs on, debug draw showing the centroids.]*

- **Hanging feet.** At idle a hanging foot counts as **unloaded** (as if swinging), so the body leans onto the other three holds. Its grip is its last hold, or the foot itself if it never held one.
- **Off in a full hang:** the hang pose owns the body, and shifting toward the hands would read as a pull-up. The [dead hang](hang.md#dead-hang-procedural) moves the body there instead, through the same `ClimbBodyShift`.

### 5. Never out of reach — the reach leash and the reach cap
**What you see:** when the body moves away from a limb that's holding on - a stop as the idle clip pulls the torso back, a direction change, the blend leaning another way - the hand or foot is dragged along the wall just enough to stay within reach, instead of locking straight or letting go; a limb fading out after a clip switch is dragged the same way, so it fades with the body. Anything else that's briefly out of reach bends softly toward its target.

- **Reach leash — a limit, not a move.** `LeashLimbTargetsWithinReach`, every climbing tick (moving, idle and the corner turn), before the idle block and the resolvers. For each **held** target - pinned, or fading out on its frozen grip after a clip switch (see layer 6); not one approaching a plant (re-resolved from the live body every tick) or on a re-grip arc - it measures root → IK target (the pin pushed out by `LimbPinSurfaceOffset`; root = `Left/RightHandRootBoneName` = upperarm, `Left/RightFootRootBoneName` = thigh, last evaluated pose, so the weight shift counts) against its **limit**. Reach = the limb's straight reach (reference-pose chain length root → contact tip - hands: `Left/RightHandSocketName`, the palm sockets; feet: `Left/RightFootReachTipName` = ball - × mesh scale, cached per mesh asset), so hands and feet stop at their own stretch.
  - **The limit, per hold.**
    - the span at `LimbLeashMaxMidAngle` (an interior elbow / knee angle - see [Reach limits are angles](limb-ik.md#reach-limits-are-angles)),
    - or, if the clip placed the hold farther (an overhead reach planted at 99%), **its distance when first held** - capped at the full reach.
    - Measured at the first leash pass after each lock (`FClimbLimbPin::LeashPlantDistance`; every lock resets it).
    - So the leash only undoes distance the body adds **after** the plant - it never drags a hold off the spot the clip put it.
  - **The drag.** Past the limit the target moves back into reach by **exactly the excess** - the first of these that works:
    - **a) Along the clip's line**, whichever way is shorter. The wall projection of `GetMovementIntent` gives the drag direction. For a sideways move this preserves the height of the hold.
    - **b) The nearest spot back in reach** - at idle (no clip line), or when no move along the line gets it back.
    - **On the surface map** when the pin is on it (same facing within ~35°, within 15 cm of the map's surface): a curve is followed - round a cylinder, sideways toward the body closes the distance far faster than on the flat plane at the pin. The map's own error at the pin (a lip smaller than a cell) is carried through the search.
    - **Else on the face's plane at the pin** (no map: a corner turn, an inner corner's second face): the clip's line on that plane, else the reachable disc's nearest point (centred on the root's projection, radius √(L² − h²)).
    - Then re-trace onto the real surface there (`ProbeContactToward`: a bumpy face is followed; past a wall's edge or into a corner there's no same-face surface, so a limb is never dragged off its face).
    - *Why the clip's line:* the disc pulls straight toward the shoulder, so a hand held above it slid **down** while climbing sideways round a cylinder. The live body travel (tried next) is near zero and noisy exactly when the clip's torso motion pulls a limb out of reach.
    - No speed, no hysteresis: the pin moves only while, and as fast as, the body pulls it.
  - **The follow moves with it.** The IK follow absorbs *jumps*; the leash is a continuous constraint, so the followed target is translated by the same delta. Otherwise the follow's lag would trail the shown limb behind the dragged target, back out of reach.
  - **Last resort.** A *pinned* limb it can't keep on its face within reach (the face has no reachable point left - the body turned away from it or pushed off - or that point is off the surface): the climb lets go and **re-grips** on the arc onto this tick's plant (the resolver re-locks it right after; out of any retreat plan, `DropLimbFromRetreatPlan`); the corner turn **holds** - a reactive re-acquire would land on the same unreachable face - and the reach cap bends it until the corner clip's stance ends.
  - **At idle** this is what fixes the classic stop: the idle clip reclaims the torso while the limbs are still on their move grips, often leaving *both hands* out of reach. The leash drags both at once - neither leaves the wall, so "never both hands off" holds - until the commit, when the retreat re-grips them one at a time. A not-yet-released limb the weight shift pulls out of reach mid-sequence is dragged, never released out of turn.
  - **At idle, a dragged limb joins the re-grip queue.** On a [moving giant](climb-moving-giant.md) the skin under a hold can keep stretching away from the skin under the body (the [skin stretch](climb-skin-stretch.md) measures it): dragging it on would skate the limb at the edge of its reach for good. One owner decides when a limb lets go - the retreat plan at idle, the clip while moving - and the leash never does; it only holds the limb in reach until its owner moves it:
    - **The flag:** each drag of a pinned hold sets `FClimbLimbPin::bLeashDragged`. A new hold clears it, so does moving, and so does every plan as it takes stock of the holds.
    - **The queue:** at committed idle with no plan running, a flagged limb starts a new plan, built by the usual rule (contralateral pairs and singles, most displaced first). A running plan isn't changed: a limb dragged after its step, or one the plan left out, joins the next plan, which follows after the usual `IdleRetreatStepGap`. A flagged limb always goes, even within `LimbRegripMinDistance` of its idle grip (an idle pose that itself sits at the limit would otherwise ask after every plan and never move).
    - **Why the drag stays as the bridge:** the plan is what keeps two hands or two feet from letting go together, so a limb waits for its step on the wall, held at its limit, never hovering off its hold.
    - **Every limb off its idle grip goes too:** a skin moves every hold relative to the body; re-gripping all of them back to the idle pose gives each the most slack, so the next re-grip is as far off as it can be.
    - **Moving, the clip owns it:** nothing joins the queue; the limb drags until the clip's next swing of it. Drags between the stop and the commit join the first plan.
    - **A corner turn's rest is its idle** (`RefreshCornerRestSequencer`, the same rule). While a strike plays, the corner clip owns the limbs and the plan is dropped. Held at the rest, the clip can't swing a limb, so once the rest is committed (`IdleRetreatDelaySeconds`) every held limb off its rest hold re-grips, then any the leash drags joins the queue.
      - **Home** is the corner clip's plant at the rest, mapped through the corner frame and traced onto its face (`BuildCornerRestRetreatPlan`): exactly where the corner resolver re-locks a released limb. On a moving skin the frame rides the crease, with the body, while each hold rides its own skin.
      - **No weight shift there:** the body straddles two faces, so there is no one wall to shift along, and a step's limb lifts at once.
      - **A limb the leash can't keep on its face** joins the queue there too: the corner clip's stance would end it, but at the rest it never does.
  - **Skipped:** a hanging foot (it holds nothing), and a hand the [dead hang](hang.md#dead-hang-procedural) holds (its offset keeps the arm within the limit; re-checking against the lowered shoulder would creep the hold down).
  - `bLimbReachLeash` off = held pins stay wherever they are (the cap still bends them).
  - Debug:
    - root → dragged target while it drags: **magenta** = along the clip's line, **orange** = to the nearest spot; **cyan** arrow = the clip's line at the pin;
    - red root → target line and `[ClimbReach] XX can't stay on its face within reach (N% of its reach) - re-grips` for the last resort;
    - `game.climbing.DebugLeash 1`: `[ClimbLeash]` per drag - which way, map or plane, the limit (leash angle or plant distance), how much was vertical, why it fell back;
    - `[ClimbRetreat] dragged by the leash at rest: XX - joins the re-grip queue` before the plan it starts.
- **Reach cap (visual, every IK target).** The leash covers held targets; the cap is the visual net for the rest - a target approaching a plant, a clip-switch ease sliding through unreachable points, the start of a re-grip arc, a corner pin the leash couldn't keep in reach, the follow's few frames of easing. `CapToLimbReach` (in the component-space conversion, after the follow): the target handed to the rig is pulled toward the limb's root so its distance never exceeds the span at `LimbReachLimitMidAngle` - untouched below the span at `LimbReachSoftStartMidAngle`, then `d' = s + (M - s)(1 - e^(-(d - s)/(M - s)))` (slope 1 at the start, asymptotic to M; M <= s = hard cap). An out-of-reach target reads as "reaching toward it, still bent" and the cap fades by itself as the target returns in reach - no weight change, no hysteresis. Purely visual: pins and the follow keep the REAL target. Keep `LimbLeashMaxMidAngle` ≤ `LimbReachSoftStartMidAngle` and the cap never touches a held pin - except a hold the clip planted past the soft start (the leash keeps its plant distance), which the cap bends a little. A re-grip swing starts from the last SHOWN point (`FClimbLimbPin::DisplayedWorld`). Angle vs span: see [Reach limits are angles](limb-ik.md#reach-limits-are-angles). The dead hang's held hands are exempt (their offset keeps them within their leash limit). Debug: yellow line = the unreachable part (shown point -> real target).
- Tune this in **Procedural Animation → Reach**.

### 6. Changing direction while moving

For W → D, [braced locomotion](climb-locomotion.md#input-and-release) switches directly from Up to Right once the input settles and the active pull finishes. During a reach, inertialization can interrupt a previous blend. A crossfade waits for the previous fade to finish.

- A loaded hand or foot keeps its hold if the incoming stance also supports it.
- If the new stance releases the limb, the old target can fade in place while the incoming clip takes over.
- A free limb approaching a new plant follows the incoming clip's baked contact. Crossfade mixes both live stance curves with the pose alpha. Inertialization eases from the current pin weights into the incoming curves with its own IK duration.
- The reach leash can still drag an unreachable target or trigger a re-grip. Changing direction alone no longer makes every loaded limb step at once.

### What didn't work (and why it shaped the rest)
- **Releasing all four limbs at once on committed idle** (the first version) - several limbs moving with nothing anchoring the body read as floating. → the sequencer (layer 2).
- **Completing an entire strike on any release** kept the climber moving even when the hand had barely left its previous grip. Only a pull now carries released input.
- **Holding the move pose until the retreat finished** (frozen blendspace) - it froze the extended torso over a capsule that hadn't caught up; worse than blending back. Removed.
- **Moving the capsule under the body on a stop** (idle settle: for ~0.5 s after a stop the capsule followed the animated pelvis, so the torso stayed put while the pose blended to idle) - physically motivated (the in-place torso leads the root mid-reach; the root is bookkeeping, the mass is where the torso is), but the capsule glide read oddly, and it was the one piece of the stop handling that changed the simulation. Removed; the reach leash (layer 5) handles the stretched limbs it was meant to fix, and the stop handling is presentation-only again.
- **Releasing a limb that went out of reach** (the over-extension release: let go and re-grip on the arc, idle and moving) - at a stop both hands often went out of reach at once, and releasing both floated; while moving it added a hop just before the clip's own swing, and "once per plant" left a limb stretched when its new plant was out of reach too. Then **sliding** it back within reach at a fixed speed (idle only) - fixed the stop, but a fixed speed can't keep up with a body that keeps moving. → the reach leash (layer 5): a limit instead of a move, the same everywhere.
- **A body-travel break distance** (`LimbPinBreakDistance`, capsule travel since the grab) - one centimetre value for hands and feet, measured from the capsule rather than the limb; hands broke far more often than feet. → the leash's per-limb reach ratio.
- **Fading the IK to the clip's own pose while a target is out of reach** - rejected at design time: the clip's limb mid-strike belongs to another motion (it would jump elsewhere, then back), and it costs two transitions plus hysteresis. → the reach cap (layer 5), which is continuous and stateless.

### Debugging and tuning
- **One switch:** `game.climbing.DebugClimbMove` (off by default; the master `game.climbing.DebugDraw` turns every climb debug off).
  - cyan / green spheres - a pin approaching / locked (the LOGICAL pin);
  - white sphere (size = IK weight) + white line to the pin - the target the rig is ACTUALLY given (after the follow, a swing and the reach cap); a green pin the limb hasn't reached yet is the weight fading in, the follow easing, a swing in flight, or the cap;
  - orange - the retreat plan (move grip → idle grip, step numbers, 3 s), the swing's arc point and peeled normal;
  - amber / white points - the load-bearing / all-four centroids; amber line + sphere - the body shift;
  - magenta / orange line - the reach leash, taut (limb root → dragged target) while it drags (along the clip's line / to the nearest spot); red line - a held limb it couldn't keep in reach (2 s on a climb re-grip; continuous while a corner pin holds); yellow line - the part of a target the reach cap is holding back;
  - The log reports retreat plans under `[ClimbRetreat]`, leash re-grips under `[ClimbReach]`, the end of a committed pull under `[ClimbStrike]` and filtered turns under `[ClimbInput]`.
- In the [climb profile](README.md#tuning-a-character), open **Procedural Animation** for Idle Retreat, Regrip, Reach and Weight Shift. **Limb IK** includes `LimbRegripMinDistance` and `LimbIKFollowSpeed`. For direction changes, see [the blend mode settings](climb-locomotion.md#comparing-the-blend-modes).

### Known limitations
- A long leash drag can read as skating. At rest a dragged limb joins the retreat queue. While moving, it can keep sliding until the incoming clip releases it.
- The leash only limits the far side. A skin that pushes a hold *toward* the body (a crease closing) folds the limb, and nothing re-grips it.
- The reach cap also bends poses that are straight on purpose (the dead hang) - special case pending.
- The leash and the reach cap read last frame's pose (one frame behind - a couple of centimetres at climb speed; the cap absorbs it).
- The weight shift runs during the idle retreat only - the move clips author their own.

### Capture checklist (showcase)
- Mid-strike stop: every layer off vs on.
- Re-grip swing: `bRegripArc` off vs on; peel angles 0 vs default.
- Weight shift: `bIdleWeightShift` off vs on, with the debug centroids visible.
- Release during a reach and each pull with `bCommitClimbStrikes` enabled and disabled.
- Try W → D in a reach and a pull with each blend mode. Also try tapping W again during the return to idle.
- A stop that strands both hands: `bLimbReachLeash` / `bCapLimbReach` off vs on (straight arms or a double release vs both hands dragged, then the one-at-a-time retreat).
- One pass with the debug draw on, to show the machinery.
