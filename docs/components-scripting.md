# Component scripting reference

Use native Luau method calls to look up a component:

```lua
function onStart()
    local body = self:getComponent(RigidBody)
    if body then body:setVelocity(Vector3(1, 0, 0)) end
end
```

Lookup returns a live component or `nil`; it does not add one. `self:addComponent(Type)`
adds a supported component. Assign complete vectors to vector properties.
See the [full reference](scripting-reference.md) for functions and method signatures.
The entries below come from the current completion catalog, with the same pending
binding-audit limitations as that reference.

## Transform

Decal - Box projection onto opaque depth. Fields: enabled, texture (project-relative image), width, height, depth, color, opacity, sortingOrder, layerMask (unsigned receiver layers). Local XY is the image plane, local Z is projector depth; Transform controls position, rotation and scale. No collider required.

NavMeshAgent - Transform movement over a baked Recast navmesh. Fields enabled, speed (0..100), heightOffset (-1000..1000 world units), stoppingDistance (0.01..10), stopped, destination (complete world-space vector). Methods setDestination(x,y,z or vector), resetPath(), stop(), start(), setSpeed(speed), setHeightOffset(height). stop/start preserve the route. Read-only hasPath, pathPending, distance (straight-line 3D world-unit distance from agent position to destination; zero without destination/Transform), remainingDistance (path length), velocity, status. Bake static objects/terrains in Windows > Navigation. Use heightOffset to raise centered pivots above the navigation surface (default 0 for foot pivots). No rigidbody/controller/camera movement drivers. updateRotation (default true)/angularSpeed control automatic path-facing heading; NavMeshObstacle boxes support bounded dynamic detours.

TPSCamera - Third person target/parent follow camera. Fields: enabled, target (GameObject or nil for parent), offset (complete world-space vector), mouseLook, lockMouse (bool, default false; locks cursor only in focused Play), collision, distance/minDistance/maxDistance, yaw/pitch/minPitch/maxPitch (degrees), sensitivity, zoomSpeed, smoothing, shoulder, collisionRadius. Read-only resolvedDistance. During Play, hold right mouse or lock cursor to orbit; wheel zooms. Requires Camera+Transform, colliders for obstruction avoidance; incompatible with FPSCamera. Use Camera APIs on getComponent(Camera).

BoneAttachment - enabled, source (animated GameObject), node (skeleton index), offset (complete vector), rotation (Euler degrees complete vector). Drives Transform position/rotation from evaluated bone pose; errors are read-only. Avoid dynamic RigidBody and attachment dependency cycles.

CloudSystem - enabled, volumetric (false=2D, true=volume), color, size, coverage, density, scale, speed, opacity, steps (4..24). Vector getters return copies; assign a complete vector table. Requires Transform.

River - enabled, color, width, opacity, speed, flowing, flowAmount (0..2), transparent, collisionEffects, collisionStrength (0..2), waveScale, waveStrength, foam, subdivisions (2..32), points (2..64 local vectors). Getters return copies; assign the complete points list to update the curve. Requires Transform; visual water, no fluid physics.

Transform - component type token

Transform.position: {x,y,z}

Transform.rotation: quaternion {x,y,z,w}

Transform.scale: {x,y,z}

## CharacterController

CharacterController - body-independent virtual capsule movement, grounded jumping and sprinting

## RigidBody

BoneAttachment - enabled, source (animated GameObject), node (skeleton index), offset (complete vector), rotation (Euler degrees complete vector). Drives Transform position/rotation from evaluated bone pose; errors are read-only. Avoid dynamic RigidBody and attachment dependency cycles.

RigidBody - component type token

RigidBody.mass: number

RigidBody.useGravity: boolean

RigidBody.floatOnRivers: boolean, default false. Dynamic bodies with gravity and primitive non-trigger colliders receive river buoyancy, water drag and gentle bobbing.

RigidBody.linearVelocity: {x,y,z}

RigidBody.angularVelocity: {x,y,z}

## Collider

Collider.meshDetail: integer 2..15 (default 8), 15 preserves source triangles; lower simplifies the static mesh

Collider - component type token

BoxCollider - alias of Collider

Collider.shape: Box | Sphere | Capsule | Cone | Mesh; Collider.model selects a static .mesh triangle source

Collider.radius: number

Collider.height: number

Collider.size: {x,y,z}

Collider.center: {x,y,z}

Collider.friction: number

Collider.bounciness: number

## Camera

Recoil - Camera > Recoil. Render-only six-axis damped spring, bounded stacking, seeded variation, timed bursts and scheduled sequences. trigger(strength=1), start(), stop(), reset(), playSequence(), setSequence(keys).

TPSCamera - Third person target/parent follow camera. Fields: enabled, target (GameObject or nil for parent), offset (complete world-space vector), mouseLook, lockMouse (bool, default false; locks cursor only in focused Play), collision, distance/minDistance/maxDistance, yaw/pitch/minPitch/maxPitch (degrees), sensitivity, zoomSpeed, smoothing, shoulder, collisionRadius. Read-only resolvedDistance. During Play, hold right mouse or lock cursor to orbit; wheel zooms. Requires Camera+Transform, colliders for obstruction avoidance; incompatible with FPSCamera. Use Camera APIs on getComponent(Camera).

CameraEffects - optional OpenGL camera post effects; enabled, bloom, colorGrading, vignette, depthOfField, motionBlur, filmGrain, chromaticAberration, antiAliasing, ambientOcclusion, nightVision, nausea; bloomIntensity, bloomThreshold, exposure, contrast, saturation, temperature, vignetteIntensity, focusDistance, focusRange, dofStrength, motionStrength, grainIntensity, aberrationStrength, aoIntensity, aoRadius, nightVisionMode (0 green, 1 infrared-style), nightVisionIntensity (0..1), nauseaIntensity (0..1), nauseaSpeed (0..5). All effects default off; motion blur is camera-only; antiAliasing uses FXAA-style filtering.

FPSCamera - Camera extension with native mouse look and optional freecam movement

GameObject.new(name) / Camera.new(name)

Camera.getActive() -> Camera GameObject or nil

object:setActive(enabled=true) - activity inherited by children; Camera also selects active camera

createCamera(name) -> Camera GameObject

setActiveCamera(cameraOrNil)

getActiveCamera() -> Camera GameObject or nil

setCameraPosition(camera, {x,y,z})

setCameraRotation(camera, Euler degrees {x,y,z} or quaternion {x,y,z,w})

setCameraTarget(camera, pointOrObjectOrNil) - continuous aim

setCameraShake(camera, intensity, durationSeconds)

Camera - camera component type token

## FPSCamera

TPSCamera - Third person target/parent follow camera. Fields: enabled, target (GameObject or nil for parent), offset (complete world-space vector), mouseLook, lockMouse (bool, default false; locks cursor only in focused Play), collision, distance/minDistance/maxDistance, yaw/pitch/minPitch/maxPitch (degrees), sensitivity, zoomSpeed, smoothing, shoulder, collisionRadius. Read-only resolvedDistance. During Play, hold right mouse or lock cursor to orbit; wheel zooms. Requires Camera+Transform, colliders for obstruction avoidance; incompatible with FPSCamera. Use Camera APIs on getComponent(Camera).

FPSCamera - Camera extension with native mouse look and optional freecam movement

## TPSCamera

TPSCamera - Third person target/parent follow camera. Fields: enabled, target (GameObject or nil for parent), offset (complete world-space vector), mouseLook, lockMouse (bool, default false; locks cursor only in focused Play), collision, distance/minDistance/maxDistance, yaw/pitch/minPitch/maxPitch (degrees), sensitivity, zoomSpeed, smoothing, shoulder, collisionRadius. Read-only resolvedDistance. During Play, hold right mouse or lock cursor to orbit; wheel zooms. Requires Camera+Transform, colliders for obstruction avoidance; incompatible with FPSCamera. Use Camera APIs on getComponent(Camera).

## AudioSource

createAudioSource(owner=self, clipPath=nil) -> AudioSource

AudioSource - audio component type token

## AudioListener

AudioListener - receives sound at its GameObject world position; pause() disables reception, start() enables it

## Animation

onAnimationRestarted() - Owner callback on replay or loop wrap. Animation.onRestarted is the corresponding wait token.

AnimationClip(path:string):string - Checked .leanim asset path for Animation.playClip/crossFade.

animation:playClip(AnimationClip(path)) - Plays a selected clip; decoding is asynchronous and Stop cancels pending playback.

Top-level globals use ordinary assignments: speed = 3, active = true, target = nil, velocity = Vector3(0, 0, 0). Simple defaults are inspected without execution; local variables remain private. Inspector overrides apply after initialization, before onStart.

Animator - controller-backed state machine. Fields controller (.controller asset), enabled, playOnStart; read-only currentState, stateTime, isPlaying, paused, error. Methods setBool(name,value), setInt(name,value), setFloat(name,value), getBool(name), getInt(name), getFloat(name), play(state), crossFade(state,seconds=0.2), stop(), pause(), resume(), hasState(name). States reference .leanim clips with per-state loop. Ordered transitions combine typed conditions, normalized exit time and fade seconds. Edit graph in Windows > Animator. Animator owns the object's Animation backend while running.

Animation - keyframed component; clip, loop, playOnStart; play(), stop(), pause(), resume(), reset(), crossFade(clip, seconds=0.25), playClip(clip); onFinished/onStarted/onRestarted/onStopped/onPaused/onResumed wait tokens; isPlaying is read-only

onAnimationFinish() - targeted animation lifecycle callback

onAnimationStart() - targeted animation lifecycle callback

onAnimationStopped() - targeted animation lifecycle callback

onAnimationPause() - targeted animation lifecycle callback

onAnimationResume() - targeted animation lifecycle callback

## Animator

Animator - controller-backed state machine. Fields controller (.controller asset), enabled, playOnStart; read-only currentState, stateTime, isPlaying, paused, error. Methods setBool(name,value), setInt(name,value), setFloat(name,value), getBool(name), getInt(name), getFloat(name), play(state), crossFade(state,seconds=0.2), stop(), pause(), resume(), hasState(name). States reference .leanim clips with per-state loop. Ordered transitions combine typed conditions, normalized exit time and fade seconds. Edit graph in Windows > Animator. Animator owns the object's Animation backend while running.

## BoneAttachment

BoneAttachment - enabled, source (animated GameObject), node (skeleton index), offset (complete vector), rotation (Euler degrees complete vector). Drives Transform position/rotation from evaluated bone pose; errors are read-only. Avoid dynamic RigidBody and attachment dependency cycles.

## MeshRenderer

MeshRenderer.castShadow: boolean, default true. Controls realtime and baked shadow casting; rebake static lighting after changing.

Water - shared River water settings on arbitrary static .mesh or built-in MeshRenderer geometry; mesh (optional asset), shaderStyle (0..7), waveHeight, waveLength, waveSpeed. Upward triangles define buoyancy and contact coverage; not a sealed fluid volume. Ignores own solid collider/rigid-body integration.

MeshRenderer - component type token

MeshRenderer.material: project-relative .mat asset path

MeshRenderer.mesh: Cube | Sphere | Capsule | Cone | Plane

MeshRenderer.color: {x,y,z}

MeshRenderer.checkerboard: boolean

MeshRenderer.specular: number

## DirectionalLight

DirectionalLight - dynamic directional illumination and shadows

## PointLight

PointLight - dynamic omnidirectional light with range and six shadow faces

## SpotLight

SpotLight - cone light with innerAngle/outerAngle in degrees; cookie is a project-relative projected RGB/alpha image, empty disables

## Skybox

Skybox.affectEnvironment: boolean, opt-in sky-colored ambient illumination on lit meshes, terrain and foliage; not shadowed GI

Skybox.environmentIntensity: 0..5, default 1; used when affectEnvironment is true

fadeSkybox(destination, speed) or fadeSkybox(source, destination, speed) - activate destination after smooth crossfade

Skybox - component type token; first enabled Skybox supplies scene background

Skybox.hdr: project-relative Radiance .hdr panorama

## Fog

Fog - enabled, color (complete RGB vector), density (0..10), start (>=0), end (>start, <=1000000). Global distance fog; first enabled active entity wins. Use bracket notation for the end field (a Lua keyword).

## CloudSystem

CloudSystem - enabled, volumetric (false=2D, true=volume), color, size, coverage, density, scale, speed, opacity, steps (4..24). Vector getters return copies; assign a complete vector table. Requires Transform.

## River

Water - shared River water settings on arbitrary static .mesh or built-in MeshRenderer geometry; mesh (optional asset), shaderStyle (0..7), waveHeight, waveLength, waveSpeed. Upward triangles define buoyancy and contact coverage; not a sealed fluid volume. Ignores own solid collider/rigid-body integration.

Water/River.shaderStyle: 0 Classic, 1 Clear, 2 Ocean, 3 Lake, 4 Rapids, 5 Tropical, 6 Marsh, 7 Industrial canal (screenshot-inspired approximation)

Water/River.waveHeight: 0..3 metres, geometric waves; zero disables displacement

Water/River.waveLength: 0.1..100 metres

Water/River.waveSpeed: 0..10 multiplier; Flowing and flow speed also apply

River - enabled, color, width, opacity, speed, flowing, flowAmount (0..2), transparent, collisionEffects, collisionStrength (0..2), waveScale, waveStrength, foam, subdivisions (2..32), points (2..64 local vectors). Getters return copies; assign the complete points list to update the curve. Requires Transform; visual water, no fluid physics.

RigidBody.floatOnRivers: boolean, default false. Dynamic bodies with gravity and primitive non-trigger colliders receive river buoyancy, water drag and gentle bobbing.

## Water

Water - shared River water settings on arbitrary static .mesh or built-in MeshRenderer geometry; mesh (optional asset), shaderStyle (0..7), waveHeight, waveLength, waveSpeed. Upward triangles define buoyancy and contact coverage; not a sealed fluid volume. Ignores own solid collider/rigid-body integration.

Water/River.shaderStyle: 0 Classic, 1 Clear, 2 Ocean, 3 Lake, 4 Rapids, 5 Tropical, 6 Marsh, 7 Industrial canal (screenshot-inspired approximation)

Water/River.waveHeight: 0..3 metres, geometric waves; zero disables displacement

Water/River.waveLength: 0.1..100 metres

Water/River.waveSpeed: 0..10 multiplier; Flowing and flow speed also apply

## Terrain

Consult the full reference and native bindings; no detailed completion entry is currently available.

## NavMeshAgent

NavMeshObstacle - Dynamic conservative box avoidance for NavMeshAgent. Fields enabled, size and center (local-space Vector3, assign whole vectors). Excluded from navigation bake. No runtime carving; detours are bounded to 32 obstacles.

NavMeshAgent - Transform movement over a baked Recast navmesh. Fields enabled, speed (0..100), heightOffset (-1000..1000 world units), stoppingDistance (0.01..10), stopped, destination (complete world-space vector). Methods setDestination(x,y,z or vector), resetPath(), stop(), start(), setSpeed(speed), setHeightOffset(height). stop/start preserve the route. Read-only hasPath, pathPending, distance (straight-line 3D world-unit distance from agent position to destination; zero without destination/Transform), remainingDistance (path length), velocity, status. Bake static objects/terrains in Windows > Navigation. Use heightOffset to raise centered pivots above the navigation surface (default 0 for foot pivots). No rigidbody/controller/camera movement drivers. updateRotation (default true)/angularSpeed control automatic path-facing heading; NavMeshObstacle boxes support bounded dynamic detours.

onNavMeshAgentStatusChanged() - NavMeshAgent status edge callback

onNavMeshAgentMoving() - NavMeshAgent status edge callback

onNavMeshAgentArrived() - NavMeshAgent status edge callback

onNavMeshAgentBlocked() - NavMeshAgent status edge callback

onNavMeshAgentUnreachable() - NavMeshAgent status edge callback

onNavMeshAgentStopped() - NavMeshAgent status edge callback

## NavMeshObstacle

NavMeshObstacle - Dynamic conservative box avoidance for NavMeshAgent. Fields enabled, size and center (local-space Vector3, assign whole vectors). Excluded from navigation bake. No runtime carving; detours are bounded to 32 obstacles.

NavMeshAgent - Transform movement over a baked Recast navmesh. Fields enabled, speed (0..100), heightOffset (-1000..1000 world units), stoppingDistance (0.01..10), stopped, destination (complete world-space vector). Methods setDestination(x,y,z or vector), resetPath(), stop(), start(), setSpeed(speed), setHeightOffset(height). stop/start preserve the route. Read-only hasPath, pathPending, distance (straight-line 3D world-unit distance from agent position to destination; zero without destination/Transform), remainingDistance (path length), velocity, status. Bake static objects/terrains in Windows > Navigation. Use heightOffset to raise centered pivots above the navigation surface (default 0 for foot pivots). No rigidbody/controller/camera movement drivers. updateRotation (default true)/angularSpeed control automatic path-facing heading; NavMeshObstacle boxes support bounded dynamic detours.

## Laser

Laser - local -Z collider-clipped beam; enabled, color, intensity, range, width, glowWidth, impactSize; hit, endPosition and hitNormal are read-only

## Decal

Decal - Box projection onto opaque depth. Fields: enabled, texture (project-relative image), width, height, depth, color, opacity, sortingOrder, layerMask (unsigned receiver layers). Local XY is the image plane, local Z is projector depth; Transform controls position, rotation and scale. No collider required.

## LightShafts

LightShafts - fast visual shaft; enabled, direction, height, width, endWidth, color, intensity, density, falloff, streaks, fade, nearFade, useBakedTexture and texture

## Recoil

Recoil - Camera > Recoil. Render-only six-axis damped spring, bounded stacking, seeded variation, timed bursts and scheduled sequences. trigger(strength=1), start(), stop(), reset(), playSequence(), setSequence(keys).

## ParticleSystem

ParticleSystem - billboard emitter; play(), pause(), resume(), stop(clear=true), restart(), clear(), emit(count), setPreset(Fire/Smoke/Sparkles/Blood/Explosion); configurable emission, shape, motion, color, size and opt-in sprite sheet (useSpriteSheet=false by default); particleCount/isPlaying/paused/time read-only

## Raycast

Raycast - Line, adjustable LineOfSight fan, or Sphere overlap query component

## Vehicle

Vehicle - four-wheel raycast chassis, local -Z forward. enabled; throttle (-1..1), steering (-1..1), brake (0..1), handbrake (boolean). Read-only speed (signed m/s), groundedWheels, isGrounded, wheelCompression (copy, FL/FR/RL/RR). Settings: centerOfMassX, centerOfMassY, centerOfMassZ (local chassis offset metres, default 0; negative Y lowers COM), wheelBase, trackWidth, mountHeight, wheelRadius, suspensionLength, springStrength, suspensionDamping, engineForce, brakeForce, tireGrip, maxSteerAngle (degrees), maxSpeed (m/s). Requires dynamic primitive chassis; adding supplies missing dependencies only.

Vehicle.throttle: -1..1, negative reverse, commands persist until reassigned

Vehicle.steering: -1..1, positive steers right

Vehicle.brake: 0..1, four-wheel service brake

Vehicle.handbrake: boolean, rear-wheel braking with reduced lateral grip

Vehicle.groundedWheels: read-only count 0..4

Vehicle.wheelCompression: read-only copied array, front-left/front-right/rear-left/rear-right, 0..1

Vehicle.centerOfMassX: -10..10 local metres, default 0. Chassis center-of-mass offset; collision geometry stays in place.

Vehicle.centerOfMassY: -10..10 local metres, default 0. Negative values lower the chassis center of mass without locking rotation.

Vehicle.centerOfMassZ: -10..10 local metres, default 0. Chassis center-of-mass offset along local Z.

## LuauScript

LuauScript - attached script component (path, enabled)

LuauScript.enabled: boolean

LuauScript.path: relative asset path

## CameraEffects

CameraEffects - optional OpenGL camera post effects; enabled, bloom, colorGrading, vignette, depthOfField, motionBlur, filmGrain, chromaticAberration, antiAliasing, ambientOcclusion, nightVision, nausea; bloomIntensity, bloomThreshold, exposure, contrast, saturation, temperature, vignetteIntensity, focusDistance, focusRange, dofStrength, motionStrength, grainIntensity, aberrationStrength, aoIntensity, aoRadius, nightVisionMode (0 green, 1 infrared-style), nightVisionIntensity (0..1), nauseaIntensity (0..1), nauseaSpeed (0..5). All effects default off; motion blur is camera-only; antiAliasing uses FXAA-style filtering.

## ObjectName

ObjectName - component type token

ObjectName.value: string

## Timer

Add **Timer** through Add Component or `self:addComponent(Timer)`. One timer can
exist per GameObject; object/global lookup and removeComponent accept the Timer token.
It does not require a Transform. A Script on the same owner receives `onTimerTimeout()`.

| Field | Meaning |
|---|---|
| `duration` | Countdown seconds, finite 0.001–1,000,000; default 1 |
| `enabled` | Advances only when enabled and owner is active; default true |
| `loop` | Restart automatically at expiry, keeping excess time; default false |
| `autoStart` | Start on the first active runtime tick; default false |
| `elapsed`, `remaining` | Read-only runtime seconds |
| `running`, `paused` | Read-only runtime state |

`start()` restarts from zero; `stop()` stops and rewinds; `pause()` freezes a running
timer; `resume()` continues it; `reset()` rewinds without changing running/paused.
Disabling the component or deactivating its owner freezes its countdown. Auto-start
is considered only on initial runtime activation; call start explicitly afterward.
Changing duration applies to the current countdown on its next tick.

Timer advances on gameplay update delta, not wall clock or editor time. Paused Play
therefore freezes it. Expiry is processed before onUpdate. Loop overruns are coalesced
to at most one timeout per frame, avoiding callback floods. A one-shot stops at its
duration before dispatch. The callback can restart, pause, remove or destroy safely.
There is no global broadcast or wait-token event; the event is the owner's callback.

Only duration/enabled/loop/autoStart persist in projects, levels and prefab assets;
runtime countdown state is not saved. Play rollback and new prefab instances start
with fresh state. Add Component supports normal reset/copy/paste/removal controls.

```lua
local timer
function onStart()
    timer = self:addComponent(Timer)
    timer.duration = 2
    timer.loop = true
    timer:start()
end
function onTimerTimeout()
    print("Two seconds elapsed")
end
```

This creates an existing **native** component from script; arbitrary new component
types cannot be declared in Lua. Keep custom behavior in the Script's globals,
locals and functions. Full example: `data/examples/luau/CreateTimer.luau`.
