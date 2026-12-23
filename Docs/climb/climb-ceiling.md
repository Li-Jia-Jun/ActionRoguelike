# Climbing — Ceiling climbing

**Research and prototype notes.** The first question is whether a human climber can look convincingly suspended from two fixed grips using the existing hanging idle and procedural posing. Start on a flat ceiling with no travel. The torso hangs under gravity, both feet are free, and the hands stay on their holds.

Part of the [climbing docs](README.md). See [Hang](hang.md) for the existing dead hang and [Limb IK](limb-ik.md) for hand pins and elbow swivel.

For the current implementation, [Body swing physics](swing-body-physics.md) follows a ceiling stride from the two wrist targets through the simulation to the final hand IK.

## Reading guide

### Suspended idle

- **[Neuromechanics of finger hangs with arm lock-offs](https://www.frontiersin.org/journals/sports-and-active-living/articles/10.3389/fspor.2023.1251089/full)** — Exel et al. (2023). Start with **Figure 2**. The same task is shown with elbows at 180°, 135° and 90°. Compare the height of the chest relative to the grips and the space between the head and shoulders. These are experimental poses. The rig can keep a little elbow bend at rest.
- **[One-arm passive and active hang](https://www.youtube.com/watch?v=hJGpzsR8LE4)** — MoveMore [video notes](https://www.movemorevrl.com/shoulder-mobility-development/videos/1-arm-passive-active-hang). Watch the distance from the supporting shoulder to the ear, then the ribs and pelvis. Look for how much the torso can rise while the elbow stays nearly straight. This is a useful way to isolate shoulder engagement from a bent-arm pull.

### Coordinating the spine and both arms

- **[An Automated Technique for Real-Time Production of Lifelike Animations of American Sign Language](https://asl.cs.depaul.edu/papers/2015McDonaldWolfeSchneppEtAl.pdf)** — McDonald et al., **§§3.1–3.3**. The authors combine both hand targets to estimate torso bend and twist, distribute the rotation over the spine, and adjust each shoulder before arm IK. The equations show which contributions reinforce or cancel each other. The study concerns gestures. For hanging, we also need to know which hand carries weight.
- **[Data-driven Shoulder Inverse Kinematics](https://arxiv.org/abs/1612.07353)** — Kim et al. (2016). The authors use measured motion to relate upper-arm orientation to movement of the shoulder complex. Use this as a reference for coordinating clavicle elevation and forward motion with an overhead reach. A loaded shoulder may need a different pose at the same arm angle.

### Human hand-over-hand travel

The research term is **brachiation**. For a controlled roof traverse, look for **continuous contact**. At least one hand always holds on, and both can share the load during an exchange.

- **[Kinematic and EMG analysis of horizontal bimanual climbing in humans](https://www.sciencedirect.com/science/article/pii/S0021929019303550)** — MacLean and Dickerson (2019). The researchers compared 15 experienced climbers with 15 inexperienced participants. Experienced climbers showed more elbow flexion and less upper-arm elevation relative to the torso. For the animation, try a modest supporting-arm pull during a reach and let the arm lengthen again at rest.
- **[How Pendular Is Human Brachiation? When Form Does Not Follow Function](https://www.mdpi.com/2076-2615/13/9/1438)** (2023). **Figure 2** compares human and siamang energy profiles. The human traces suggest a slowdown around mid-stride. **Figure 3** shows hand contact timing and variation in how the center of mass travels. The nine participants had no climbing experience, so use the traces to explore timing and avoid prescribing a pause on every reach.

## Suspended idle prototype

Keep the [surface frame](surface-warp.md) for navigation, input and grip anchors. Let the **body frame** orient the torso and legs under gravity. For the visual trial, apply translation and rotation to the pelvis in Control Rig. Mover keeps ownership of the character root and capsule. Check collision coverage and camera framing separately once the silhouette works.

The [procedural dead hang](hang.md#dead-hang-procedural) already finds the lowest translation allowed by both arm reaches and shoulder clearance. Rotating the pelvis, spine or clavicles moves the shoulders. Evaluate reach from the posed shoulders and check it again after the shared upper-body adjustment, before solving the elbows. A hand slipping off its grip can be a torso placement problem.

| Pose test | What to look for |
|---|---|
| Two hands, resting | Both grips stay fixed. Arms are long, shoulders sit high, legs hang freely. The pelvis settles without creeping over repeated frames. |
| Two hands, active | With the same grips, draw the shoulders down relative to the ribs. The chest rises slightly. Test this with nearly straight elbows before adding a pull. |
| Shift toward one hand | Keep both hands planted while transferring load. The torso shifts toward the support side. Unload and briefly release the other hand, then reverse sides. Watch for shoulder pops, elbow flips and grip drift. |

Try equal-height grips first, then stagger one forward or lower. Compare front and side views. The first two tests can be evaluated entirely in place. The third is a follow-up experiment before building a stride.

## From idle to a reach

The proposed reach uses three independent controls so a hand can follow a target while carrying no weight.

| Control | What it drives |
|---|---|
| Hand IK weight, per hand | How closely the hand follows its current target, including a moving reach target |
| Support share, per hand | How much of the body load is assigned to that grip |
| Hang engagement | How actively the shoulders and arms lift the body from its resting position |

For a right-hand reach, start with equal support, shift toward the left hand, unload the right, then release it. The right hand can follow its procedural trajectory at full IK weight with zero support. Once the new grip is secure, transfer load onto it and let the body follow. This lets the player stop in a stable two-hand hang.

After idle, explore progressive foot release on overhangs, then short reaches in different directions. Leave large pendulum swings and sharp wall-to-ceiling transitions for later.
