# Vehicle physics

## Setup

Create/configure a Vehicle and its required Transform, Collider and dynamic
RigidBody through the editor. Use positive uniform scale and a flat test surface.
Generate or assign wheel visuals through Inspector and tune suspension for the
body mass. Save the level before testing Play/Stop rollback.

Vehicle simulation is native. `self.GetComponent(@vehicle)` exposes validated tuning,
throttle/steering/brake/handbrake commands and read-only speed/groundedWheels.
See [the component API](components-scripting.md). Direct Transform translation is
not equivalent to native driving. Do not combine Vehicle and CharacterController
on the same owner.

## Physics model

Four rays sample the road under the chassis. Suspension compression and relative
contact velocity produce spring/damper support. Tire impulses combine lateral
grip, engine force and braking with a shared load-dependent friction budget.
All suspension impulses are applied before an eight-iteration accumulated tire
impulse solve. Point effective mass includes chassis/ground rotational inertia,
instead of treating each contact as an independent quarter of the chassis mass.
This reduces residual idle slip/yaw and interaction between successive wheels.
Impulses at contact points produce pitch/roll/yaw through the existing Jolt solver;
there is no scripted Transform movement. Dynamic ground receives the opposite
impulse. Wheel rays ignore triggers and the vehicle's own descendant colliders.

The basic model is **all-wheel drive**, **front-wheel steering**, with a
**rear-wheel handbrake** that reduces rear lateral grip. Negative throttle drives
in reverse; it does not automatically apply a transmission or service brake.
Wheel commands persist until overwritten. Suspension/traction operate only at
fixed physics steps while simulation advances, not in Edit mode or while paused.

At near-zero throttle and low relative longitudinal/lateral wheel speed (below 0.5 m/s), contact-based
idle hold uses the service-brake capacity to counter creeping. It releases on
throttle. Tire forces anticipate gravity during the upcoming fixed step, rather
than permanently lagging on slopes; relative ground velocity is still respected.
Coasting above the hold threshold has light rolling resistance. Hold remains
limited by tire grip, wheel load and brakeForce: it is not an infinite parking
constraint, and steep slopes/poor contact can still cause sliding. No airborne
velocity is forcibly zeroed. Grounded, no-throttle wheel visuals suppress roll
from speed jitter below 0.03 m/s; this is visual only, not a chassis velocity clamp.

## Inspector settings

| Setting | Default | Range / units |
| --- | --- | --- |
| `wheelBase` | 2.4 | 0.2–20 m, front/rear separation |
| `trackWidth` | 1.5 | 0.2–10 m, left/right separation |
| `mountHeight` | -0.2 | -10–10 m, mount Y relative to root |
| `wheelRadius` | 0.35 | 0.05–3 m |
| `suspensionLength` | 0.45 | 0.05–3 m, maximum downward extension |
| `springStrength` | 35000 | 100–500000 N/m, per wheel |
| `suspensionDamping` | 4500 | 0–50000 N per m/s, per wheel |
| `engineForce` | 8000 | 0–200000 N, total before grip limits |
| `brakeForce` | 12000 | 0–300000 N, total service brake capacity |
| `tireGrip` | 1.5 | 0.05–5, coefficient relative to wheel support load |
| `maxSteerAngle` | 30 | 0–70 degrees, front wheels |
| `maxSpeed` | 45 | 1–150 m/s, engine cutoff (not a hard velocity cap) |

Dimensions follow root scale; use positive unit scale for predictable tuning.
Defaults target approximately 1000 kg. Tune spring/damping if you keep a very
light/heavy existing RigidBody. Suspension support is capped for numerical safety;
this is not a solver constraint. Road material friction is not a separate tire
compound model; tire grip comes from `tireGrip` and wheel load.

## Persistence and limitations

Configuration is saved with the Vehicle component. Throttle, steering, brakes,
speed, contacts and compression are runtime state and are not serialized. New
projects use legacy text bridge version 30; older files remain readable and have
no vehicle unless one is added. Copy/duplicate preserves configuration, not live
commands. Undo tracks configuration; Play/Stop uses the normal world snapshot
so runtime edits do not leak into saved edit state.

This is a lightweight four-wheel raycast vehicle, not a full automotive simulator:
no swept/physical tire colliders, simulated wheel angular dynamics, engine RPM/gears/clutch,
differential, anti-roll bars, ABS, traction control or automatic recovery. Narrow
obstacles/curbs can be missed by wheel rays, and wheels may clip side obstacles.
No airborne steering is applied. Chassis collisions still use normal physics.
Desktop driving feel and performance have not been measured or play-tested here.

## AngelScript availability

This page describes native editor/component behavior. Typed component handles and
the supported subset of fields/commands are listed in the
[component scripting catalog](components-scripting.md). Editor tools, asset arrays
and runtime internals are not automatically reflected. See also the
[base API reference](scripting-reference.md) and [Learn AngelScript](learn-angelscript.md).
