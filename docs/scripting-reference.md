# Luau API reference

LegacyEngine runs unchanged Lua/Luau source through the official native Luau
compiler/VM. Script extensions are `.luau`, `.lua`, `.ls`. There are no custom
keywords, declaration annotations or source preprocessing. Definitions used by
language servers are tooling files, never executable gameplay scripts.

## Getting started

```lua
speed = 3
body = self:getComponent(RigidBody)
local elapsed = 0

function onUpdate(dt)
    elapsed = elapsed + dt
    if body then body:setVelocity(Vector3(speed, 0, 0)) end
end
```

Attach Script and select the source asset. `self` is its owning GameObject.
Methods use `:`, properties and namespace functions use `.`. Vector getters return
copies; write the complete vector back to modify a property.

## Lifecycle callbacks

Use `onStart`, `onUpdate(dt)`, `onFixedUpdate(dt)` and `onDestroy`. Native contacts,
mouse, playback, navigation and levels also use the on… callbacks listed below.
Screen/window event names use the capitalized On… spellings shown in their entries.

## Inspector declarations

Inspector fields are ordinary direct top-level global assignments: `speed = 3`,
`active = true`, `label = "Hello"`, `target = nil`, `velocity = Vector3(0,0,0)` or
`body = self:getComponent(RigidBody)`. Locals remain private. Simple constants,
vector/asset constructors and component lookups are inspected through the native
AST without execution. Functions, general tables and dynamic/conditional/nested
assignments are not field declarations. Up to 64 supported globals are exposed.

Source defaults execute normally. Only explicit Inspector overrides apply after
top-level initialization and before onStart. Read overridden fields in callbacks,
not in derived top-level initializers. Remove an override to restore source behavior.
Nil defaults expose GameObject reference slots; component lookups infer their
component type. Asset paths are ordinary strings. Drag assets/scripts onto Inspector
string fields or matching component asset slots; drop Hierarchy objects onto
reference fields. Invalid asset-root paths or mismatched slot types are rejected.

## Execution and diagnostics

Source is limited to 64 KiB per script. Cooperative tasks and waits suspend the
current task/callback, not the engine. An interrupt budget bounds runaway code;
owned tasks stop when the script stops. Do not yield during teardown. Scripts are
trusted project source, not a hostile-code isolation boundary.

`LegacyScriptCheck` compiles unchanged source from stdin without execution. It
does not provide semantic API/type checking. The [VS Code companion](vscode.md)
supplies selected engine definitions and ordinary project-global types to Luau
Language Server without rewriting scripts.

## Scope and verification

Canvas UI is a scene-persistent screen-space system authored from RML/RCSS
assets; runtime source evaluation and pre-quit interception remain excluded. See
the [Canvas UI guide](game-ui.md). The following catalog is the completion surface,
not a completed binding-parity or platform-runtime audit. The native walkthrough
covers execution, overrides, references, tasks/events and serialization; desktop
checks remain separate.

## Complete engine catalog

### 1. `Screen`

Screen.width/height/currentResolution (read-only), brightness (0..1), fullScreen; getResolutions(), getResolution(w,h), setResolution(w,h), takeScreenshot(relativePngPath).

### 2. `Game`

Game.companyName/getDataPath/isEditor/isFocused/userDataPath/engineVersion (read-only), targetFrameRate (-1 or 1..1000), openURL(httpUrl), quit().

### 3. `Game.save/load`

Game.saveString/Int/Float/Bool/Table/Vector3(key,value); Game.loadString/Int/Float/Bool/Table/Vector3(key,default). Persisted per game; replaces the former Saving namespace.

### 4. `randomFloat`

randomFloat(min:number,max:number):number - Uniform finite floating sample; min <= max.

### 5. `randomInt`

randomInt(min:integer,max:integer):integer - Inclusive uniform integer sample.

### 6. `randomBool`

randomBool():boolean - Equally likely true or false.

### 7. `randomString`

randomString(length:integer):string - 0..4096 alphanumeric characters, not cryptographic.

### 8. `castShadow`

MeshRenderer.castShadow: boolean, default true. Controls realtime and baked shadow casting; rebake static lighting after changing.

### 9. `Recoil`

Recoil - Camera > Recoil. Render-only six-axis damped spring, bounded stacking, seeded variation, timed bursts and scheduled sequences. trigger(strength=1), start(), stop(), reset(), playSequence(), setSequence(keys).

### 10. `onAnimationRestarted`

onAnimationRestarted() - Owner callback on replay or loop wrap. Animation.onRestarted is the corresponding wait token.

### 11. `Random`

Random.randomFloat(min,max), randomInt(min,max), randomBool(), randomString(length). Also available globally; non-cryptographic.

### 12. `AnimationClip`

AnimationClip(path:string):string - Checked .leanim asset path for Animation.playClip/crossFade.

### 13. `playClip`

animation:playClip(AnimationClip(path)) - Plays a selected clip; decoding is asynchronous and Stop cancels pending playback.

### 14. `Inspector globals`

Top-level globals use ordinary assignments: speed = 3, active = true, target = nil, velocity = Vector3(0, 0, 0). Simple defaults are inspected without execution; local variables remain private. Inspector overrides apply after initialization, before onStart.

### 15. `File`

File.open(relativePath,mode), read(handle,format), write(handle,text), close(handle), flush(handle), seek(handle,whence,offset), lines(handleOrPath), rename(old,new), remove(path). Sandboxed under Game.userDataPath.

### 16. `OnResolutionChanged`

OnResolutionChanged(resolution) - resolution has width, height, refreshRate. Also on(eventName, callback).

### 17. `OnFocusLost`

OnFocusLost() - native game window lost focus.

### 18. `OnFocus`

OnFocus() - native game window gained focus.

### 19. `OnUrlOpened`

OnUrlOpened(url) - OS accepted an HTTP/HTTPS launch request.

### 20. `getTextureQuality`

getTextureQuality():integer - Effective texture quality: 0 full, 1 half, 2 quarter, 3 eighth.

### 21. `setTextureQuality`

setTextureQuality(quality:integer) - Play-only override 0..3; Stop restores project default.

### 22. `Decal`

Decal - Box projection onto opaque depth. Fields: enabled, texture (project-relative image), width, height, depth, color, opacity, sortingOrder, layerMask (unsigned receiver layers). Local XY is the image plane, local Z is projector depth; Transform controls position, rotation and scale. No collider required.

### 23. `Vector3`

Vector3(x,y,z) - Construct a vector table accepted by position, rotation, destination and obstacle vector setters.

### 24. `NavMeshObstacle`

NavMeshObstacle - Dynamic conservative box avoidance for NavMeshAgent. Fields enabled, size and center (local-space Vector3, assign whole vectors). Excluded from navigation bake. No runtime carving; detours are bounded to 32 obstacles.

### 25. `NavMeshAgent`

NavMeshAgent - Transform movement over a baked Recast navmesh. Fields enabled, speed (0..100), heightOffset (-1000..1000 world units), stoppingDistance (0.01..10), stopped, destination (complete world-space vector). Methods setDestination(x,y,z or vector), resetPath(), stop(), start(), setSpeed(speed), setHeightOffset(height). stop/start preserve the route. Read-only hasPath, pathPending, distance (straight-line 3D world-unit distance from agent position to destination; zero without destination/Transform), remainingDistance (path length), velocity, status. Bake static objects/terrains in Windows > Navigation. Use heightOffset to raise centered pivots above the navigation surface (default 0 for foot pivots). No rigidbody/controller/camera movement drivers. updateRotation (default true)/angularSpeed control automatic path-facing heading; NavMeshObstacle boxes support bounded dynamic detours.

### 26. `TPSCamera`

TPSCamera - Third person target/parent follow camera. Fields: enabled, target (GameObject or nil for parent), offset (complete world-space vector), mouseLook, lockMouse (bool, default false; locks cursor only in focused Play), collision, distance/minDistance/maxDistance, yaw/pitch/minPitch/maxPitch (degrees), sensitivity, zoomSpeed, smoothing, shoulder, collisionRadius. Read-only resolvedDistance. During Play, hold right mouse or lock cursor to orbit; wheel zooms. Requires Camera+Transform, colliders for obstruction avoidance; incompatible with FPSCamera. Use Camera APIs on getComponent(Camera).

### 27. `affectEnvironment`

Skybox.affectEnvironment: boolean, opt-in sky-colored ambient illumination on lit meshes, terrain and foliage; not shadowed GI

### 28. `environmentIntensity`

Skybox.environmentIntensity: 0..5, default 1; used when affectEnvironment is true

### 29. `Water`

Water - shared River water settings on arbitrary static .mesh or built-in MeshRenderer geometry; mesh (optional asset), shaderStyle (0..7), waveHeight, waveLength, waveSpeed. Upward triangles define buoyancy and contact coverage; not a sealed fluid volume. Ignores own solid collider/rigid-body integration.

### 30. `BoneAttachment`

BoneAttachment - enabled, source (animated GameObject), node (skeleton index), offset (complete vector), rotation (Euler degrees complete vector). Drives Transform position/rotation from evaluated bone pose; errors are read-only. Avoid dynamic RigidBody and attachment dependency cycles.

### 31. `shaderStyle`

Water/River.shaderStyle: 0 Classic, 1 Clear, 2 Ocean, 3 Lake, 4 Rapids, 5 Tropical, 6 Marsh, 7 Industrial canal (screenshot-inspired approximation)

### 32. `waveHeight`

Water/River.waveHeight: 0..3 metres, geometric waves; zero disables displacement

### 33. `waveLength`

Water/River.waveLength: 0.1..100 metres

### 34. `waveSpeed`

Water/River.waveSpeed: 0..10 multiplier; Flowing and flow speed also apply

### 35. `Vehicle`

Vehicle - four-wheel raycast chassis, local -Z forward. enabled; throttle (-1..1), steering (-1..1), brake (0..1), handbrake (boolean). Read-only speed (signed m/s), groundedWheels, isGrounded, wheelCompression (copy, FL/FR/RL/RR). Settings: centerOfMassX, centerOfMassY, centerOfMassZ (local chassis offset metres, default 0; negative Y lowers COM), wheelBase, trackWidth, mountHeight, wheelRadius, suspensionLength, springStrength, suspensionDamping, engineForce, brakeForce, tireGrip, maxSteerAngle (degrees), maxSpeed (m/s). Requires dynamic primitive chassis; adding supplies missing dependencies only.

### 36. `throttle`

Vehicle.throttle: -1..1, negative reverse, commands persist until reassigned

### 37. `steering`

Vehicle.steering: -1..1, positive steers right

### 38. `brake`

Vehicle.brake: 0..1, four-wheel service brake

### 39. `handbrake`

Vehicle.handbrake: boolean, rear-wheel braking with reduced lateral grip

### 40. `groundedWheels`

Vehicle.groundedWheels: read-only count 0..4

### 41. `wheelCompression`

Vehicle.wheelCompression: read-only copied array, front-left/front-right/rear-left/rear-right, 0..1

### 42. `CloudSystem`

CloudSystem - enabled, volumetric (false=2D, true=volume), color, size, coverage, density, scale, speed, opacity, steps (4..24). Vector getters return copies; assign a complete vector table. Requires Transform.

### 43. `River`

River - enabled, color, width, opacity, speed, flowing, flowAmount (0..2), transparent, collisionEffects, collisionStrength (0..2), waveScale, waveStrength, foam, subdivisions (2..32), points (2..64 local vectors). Getters return copies; assign the complete points list to update the curve. Requires Transform; visual water, no fluid physics.

### 44. `Fog`

Fog - enabled, color (complete RGB vector), density (0..10), start (>=0), end (>start, <=1000000). Global distance fog; first enabled active entity wins. Use bracket notation for the end field (a Lua keyword).

### 45. `fadeToColor`

fadeToColor(rgb) -> ColorFade for the current active camera; RGB 0..1, e.g. Color.black. Call start(seconds=1) to fade to opaque, stop(seconds=1) to fade to transparent; 0..3600 playing seconds, 0 immediate. Controllers share camera state.

### 46. `CameraEffects`

CameraEffects - optional OpenGL camera post effects; enabled, bloom, colorGrading, vignette, depthOfField, motionBlur, filmGrain, chromaticAberration, antiAliasing, ambientOcclusion, nightVision, nausea; bloomIntensity, bloomThreshold, exposure, contrast, saturation, temperature, vignetteIntensity, focusDistance, focusRange, dofStrength, motionStrength, grainIntensity, aberrationStrength, aoIntensity, aoRadius, nightVisionMode (0 green, 1 infrared-style), nightVisionIntensity (0..1), nauseaIntensity (0..1), nauseaSpeed (0..5). All effects default off; motion blur is camera-only; antiAliasing uses FXAA-style filtering.

### 47. `LightShafts`

LightShafts - fast visual shaft; enabled, direction, height, width, endWidth, color, intensity, density, falloff, streaks, fade, nearFade, useBakedTexture and texture

### 48. `Laser`

Laser - local -Z collider-clipped beam; enabled, color, intensity, range, width, glowWidth, impactSize; hit, endPosition and hitNormal are read-only

### 49. `ParticleSystem`

ParticleSystem - billboard emitter; play(), pause(), resume(), stop(clear=true), restart(), clear(), emit(count), setPreset(Fire/Smoke/Sparkles/Blood/Explosion); configurable emission, shape, motion, color, size and opt-in sprite sheet (useSpriteSheet=false by default); particleCount/isPlaying/paused/time read-only

### 50. `Animator`

Animator - controller-backed state machine. Fields controller (.controller asset), enabled, playOnStart; read-only currentState, stateTime, isPlaying, paused, error. Methods setBool(name,value), setInt(name,value), setFloat(name,value), getBool(name), getInt(name), getFloat(name), play(state), crossFade(state,seconds=0.2), stop(), pause(), resume(), hasState(name). States reference .leanim clips with per-state loop. Ordered transitions combine typed conditions, normalized exit time and fade seconds. Edit graph in Windows > Animator. Animator owns the object's Animation backend while running.

### 51. `Animation`

Animation - keyframed component; clip, loop, playOnStart; play(), stop(), pause(), resume(), reset(), crossFade(clip, seconds=0.25), playClip(clip); onFinished/onStarted/onRestarted/onStopped/onPaused/onResumed wait tokens; isPlaying is read-only

### 52. `onAnimationFinish`

onAnimationFinish() - targeted animation lifecycle callback

### 53. `onAnimationStart`

onAnimationStart() - targeted animation lifecycle callback

### 54. `onAnimationStopped`

onAnimationStopped() - targeted animation lifecycle callback

### 55. `onAnimationPause`

onAnimationPause() - targeted animation lifecycle callback

### 56. `onAnimationResume`

onAnimationResume() - targeted animation lifecycle callback

### 57. `getComponentInParent`

getComponentInParent(Type) / getComponentInParent(object, Type) / object:getComponentInParent(Type) -> live component or nil; self first, then nearest parent

### 58. `getComponentInChildren`

getComponentInChildren(Type) / getComponentInChildren(object, Type) / object:getComponentInChildren(Type) -> live component or nil; self first, then breadth-first descendants

### 59. `findComponentInParent`

findComponentInParent(Type) / findComponentInParent(object, Type) / object:findComponentInParent(Type) -> alias of getComponentInParent

### 60. `findComponentInChildren`

findComponentInChildren(Type) / findComponentInChildren(object, Type) / object:findComponentInChildren(Type) -> alias of getComponentInChildren

### 61. `meshDetail`

Collider.meshDetail: integer 2..15 (default 8), 15 preserves source triangles; lower simplifies the static mesh

### 62. `onCollisionEnter`

onCollisionEnter(collider) - solid Rigidbody contact begins; collider exposes gameObject and transform

### 63. `onCollisionStay`

onCollisionStay(collider) - solid contact persists during a physics step

### 64. `onCollisionExit`

onCollisionExit(collider) - solid contact ends; other collider may be nil if removed

### 65. `Raycast`

Raycast - Line, adjustable LineOfSight fan, or Sphere overlap query component

### 66. `Color`

Color.red, green, blue, white, black, yellow, cyan, magenta, gray, orange, purple, pink - RGB vectors

### 67. `cast`

query:cast() -> nearest hit or nil

### 68. `castAll`

query:castAll() -> distance-sorted distinct hit objects

### 69. `setLayers`

query:setLayers({'Default','Enemies'}) - ignore other layers before finding hits

### 70. `addForce`

body:addForce(x,y,z) - world force for next fixed step; also accepts a vector table

### 71. `addImpulse`

body:addImpulse(x,y,z) - world impulse for next fixed step

### 72. `setVelocity`

body:setVelocity(x,y,z) - metres per second

### 73. `getVelocity`

body:getVelocity() -> world velocity vector

### 74. `addVelocity`

body:addVelocity(x,y,z)

### 75. `movePosition`

body:movePosition(x,y,z) - world position, teleport rather than sweep

### 76. `moveRotation`

body:moveRotation(x,y,z) - Euler degrees, or quaternion table

### 77. `onTriggerEnter`

onTriggerEnter(collider) - non-solid overlap begins

### 78. `onTriggerStay`

onTriggerStay(collider) - non-solid overlap persists

### 79. `onTriggerExit`

onTriggerExit(collider) - overlap ends; collider may be nil if destroyed

### 80. `CharacterController`

CharacterController - body-independent virtual capsule movement, grounded jumping and sprinting

### 81. `FPSCamera`

FPSCamera - Camera extension with native mouse look and optional freecam movement

### 82. `move`

controller:move(x,z) - persistent local direction; forward is negative Z, no deltaTime multiplication

### 83. `jump`

controller:jump() - request a grounded jump if canJump

### 84. `sprint`

controller:sprint(enabled=true) - request sprint if canSprint and moving

### 85. `linkToCharacter`

fps:linkToCharacter(controller, x,y,z) - parent using local position offset

### 86. `setIsFreecam`

fps:setIsFreecam(enabled) - allow unparented free movement

### 87. `getIsFreecam`

fps:getIsFreecam() -> boolean

### 88. `getForward`

object:getForward() -> world-space normalized local -Z direction

### 89. `getBackward`

object:getBackward() -> world-space normalized local +Z direction

### 90. `getRight`

object:getRight() -> world-space normalized local +X direction

### 91. `getLeft`

object:getLeft() -> world-space normalized local -X direction

### 92. `getUp`

object:getUp() -> world-space normalized local +Y direction

### 93. `getDown`

object:getDown() -> world-space normalized local -Y direction

### 94. `spawn`

spawn(prefabPathOrGameObject, position, rotation) -> new GameObject root

### 95. `destroy`

destroy(gameObject, delay=0) - destroy subtree now or after playing seconds

### 96. `setCubemap`

sky:setCubemap(projectRelativeCubemapPath) - select a .cubemap asset

### 97. `task`

task(function() ... end) - run an independent cooperative block; waits pause only that task; call inside lifecycle/object callbacks or tasks

### 98. `waitForSeconds`

waitForSeconds(seconds) - suspend this callback, not the engine

### 99. `wait`

wait(seconds) / wait(audioSource.onAudioFinished) - suspend this callback/task until time or the next audio/animation component event

### 100. `isActive`

object:isActive() -> effective activity including parents

### 101. `on`

on(eventName, callback) -> listener token; receives queued custom events

### 102. `off`

off(token) -> boolean; remove this script's listener

### 103. `emit`

emit(eventName, ...) -> boolean; queue up to eight primitive arguments

### 104. `onLevelLoaded`

onLevelLoaded(name) - destination callback after its scripts start

### 105. `onLevelFailedToLoad`

onLevelFailedToLoad(name, error) - current level stays active

### 106. `fadeSkybox`

fadeSkybox(destination, speed) or fadeSkybox(source, destination, speed) - activate destination after smooth crossfade

### 107. `fadeTo`

sky:fadeTo(destination, speed) - smooth skybox transition

### 108. `loadLevel`

loadLevel(name=nil) -> accepted, error; switch at next frame boundary

### 109. `loadLevelAsync`

loadLevelAsync(name=nil) -> accepted, error; background decoding and asset preloading

### 110. `unloadLevel`

unloadLevel(name=nil) -> accepted, error; unload current level

### 111. `restartLevel`

restartLevel() -> accepted, error; reload current level from disk

### 112. `getCurrentLevel`

getCurrentLevel() -> string or nil

### 113. `setCurrentLevel`

setCurrentLevel(name) -> accepted, error; alias for loadLevel

### 114. `nextLevel`

nextLevel() -> accepted, error; next registered level, no wrapping

### 115. `previousLevel`

previousLevel() -> accepted, error; previous registered level, no wrapping

### 116. `createAudioSource`

createAudioSource(owner=self, clipPath=nil) -> AudioSource

### 117. `AudioClip`

AudioClip(projectRelativeAudioPath) -> AudioClip path

### 118. `DirectionalLight`

DirectionalLight - dynamic directional illumination and shadows

### 119. `PointLight`

PointLight - dynamic omnidirectional light with range and six shadow faces

### 120. `SpotLight`

SpotLight - cone light with innerAngle/outerAngle in degrees; cookie is a project-relative projected RGB/alpha image, empty disables

### 121. `Texture`

Texture paths are ordinary strings, e.g. image = "Textures/albedo.png"; drag assets onto the Inspector string field.

### 122. `AudioListener`

AudioListener - receives sound at its GameObject world position; pause() disables reception, start() enables it

### 123. `spatialBlend`

audio:spatialBlend(value) -> 0 (2D) to 1 (3D)

### 124. `setSpatialBlend`

audio:setSpatialBlend(value) -> alias for spatialBlend

### 125. `AudioSource`

AudioSource - audio component type token

### 126. `play`

audio:play() - restart assigned clip

### 127. `stop`

audio:stop() - stop and rewind

### 128. `pause`

audio:pause()

### 129. `resume`

audio:resume()

### 130. `setPitch`

audio:setPitch(pitch) -> clamped 0.1 to 4

### 131. `fadeIn`

audio:fadeIn(seconds) - restart and fade from silence

### 132. `fadeOut`

audio:fadeOut(seconds) - fade then stop

### 133. `setVolume`

audio:setVolume(volume) -> clamped 0 to 1

### 134. `mute`

audio:mute()

### 135. `unmute`

audio:unmute()

### 136. `setLooping`

audio:setLooping(enabled) -> boolean

### 137. `setPan`

audio:setPan(pan) -> clamped -1 left to 1 right

### 138. `setDistance`

audio:setDistance(distance) -> maximum audible distance (3D)

### 139. `isPlaying`

audio:isPlaying() -> boolean

### 140. `playOneShot`

audio:playOneShot(AudioClip) - overlapping nonlooping clip

### 141. `lockCursor`

lockCursor() -> boolean; viewport-confined motion, cursor hidden

### 142. `unlockCursor`

unlockCursor() -> boolean

### 143. `hideCursor`

hideCursor() -> boolean

### 144. `showCursor`

showCursor() -> boolean

### 145. `isCursorVisible`

isCursorVisible() -> boolean

### 146. `isCursorLocked`

isCursorLocked() -> boolean

### 147. `isKeyPressed`

isKeyPressed(keyNameOrScancode) -> boolean

### 148. `isKeyDown`

isKeyDown(keyNameOrScancode) -> boolean

### 149. `isKeyReleased`

isKeyReleased(keyNameOrScancode) -> boolean

### 150. `isMouseButtonPressed`

isMouseButtonPressed(buttonNameOrNumber) -> boolean

### 151. `isMouseButtonDown`

isMouseButtonDown(buttonNameOrNumber) -> boolean

### 152. `isMouseButtonReleased`

isMouseButtonReleased(buttonNameOrNumber) -> boolean

### 153. `getMousePosition`

getMousePosition() -> {x,y} window pixels

### 154. `getMouseDelta`

getMouseDelta() -> {x,y} relative pixels this frame

### 155. `getMouseWheelDelta`

getMouseWheelDelta() -> {x,y} wheel units this frame

### 156. `getInputAxis`

getInputAxis(negativeButton,positiveButton) -> -1 to 1

### 157. `getInputVector`

getInputVector(leftButton,rightButton,downButton,upButton) -> normalized {x,y}

### 158. `isGamepadButtonPressed`

isGamepadButtonPressed(buttonNameOrNumber) -> boolean

### 159. `isGamepadButtonDown`

isGamepadButtonDown(buttonNameOrNumber) -> boolean

### 160. `getGamepadAxis`

getGamepadAxis(axisNameOrNumber) -> -1 to 1

### 161. `getGamepadStick`

getGamepadStick(leftOrRight) -> {x,y}

### 162. `isButtonPressed`

isButtonPressed(projectButtonName) -> boolean

### 163. `isButtonReleased`

isButtonReleased(projectButtonName) -> boolean

### 164. `isButtonDown`

isButtonDown(projectButtonName) -> boolean

### 165. `Debug`

Debug - safe logging only; no Lua debug introspection

### 166. `log`

Debug.log(...) - write a normal message

### 167. `error`

Debug.error(...) - write an error without throwing

### 168. `warning`

Debug.warning(...) - write a warning

### 169. `new`

GameObject.new(name) / Camera.new(name)

### 170. `find`

GameObject.find(name) -> GameObject or nil

### 171. `getActive`

Camera.getActive() -> Camera GameObject or nil

### 172. `setPosition`

object:setPosition(x,y,z) or object:setPosition({x,y,z})

### 173. `getPosition`

object:getPosition() -> position copy

### 174. `setRotation`

object:setRotation(x,y,z) degrees or quaternion/table

### 175. `getRotation`

object:getRotation() -> quaternion copy

### 176. `setScale`

object:setScale(x,y,z) or vector

### 177. `getScale`

object:getScale() -> scale copy

### 178. `translate`

object:translate(x,y,z) or vector

### 179. `setName`

object:setName(name)

### 180. `getName`

object:getName() -> string

### 181. `destroy`

destroy(object, delay=0) / object:destroy()

### 182. `setActive`

object:setActive(enabled=true) - activity inherited by children; Camera also selects active camera

### 183. `setTarget`

camera:setTarget(objectOrPositionOrNil)

### 184. `setShake`

camera:setShake(intensity,seconds)

### 185. `createCamera`

createCamera(name) -> Camera GameObject

### 186. `setActiveCamera`

setActiveCamera(cameraOrNil)

### 187. `getActiveCamera`

getActiveCamera() -> Camera GameObject or nil

### 188. `setCameraPosition`

setCameraPosition(camera, {x,y,z})

### 189. `setCameraRotation`

setCameraRotation(camera, Euler degrees {x,y,z} or quaternion {x,y,z,w})

### 190. `lookAt`

lookAt(camera, worldPositionOrGameObject) - one-shot aim

### 191. `setFieldOfView`

setFieldOfView(camera, degrees)

### 192. `setProjectionMode`

setProjectionMode(camera, Perspective | Orthographic)

### 193. `setNearClipPlane`

setNearClipPlane(camera, distance)

### 194. `setFarClipPlane`

setFarClipPlane(camera, distance)

### 195. `setViewport`

setViewport(camera, x,y,width,height) - normalized top-left viewport

### 196. `setCameraTarget`

setCameraTarget(camera, pointOrObjectOrNil) - continuous aim

### 197. `setFollowTarget`

setFollowTarget(camera, pointOrObjectOrNil, worldOffset)

### 198. `setCameraShake`

setCameraShake(camera, intensity, durationSeconds)

### 199. `worldToScreen`

worldToScreen(camera, worldPosition) -> normalized {x,y,zDepth}

### 200. `screenToWorld`

screenToWorld(camera, normalized {x,y,zDepth}) -> world position

### 201. `Camera`

Camera - camera component type token

### 202. `onMouseDown`

onMouseDown() - targeted GameObject callback

### 203. `onMouseUp`

onMouseUp() - targeted GameObject callback

### 204. `onNavMeshAgentStatusChanged`

onNavMeshAgentStatusChanged() - NavMeshAgent status edge callback

### 205. `onNavMeshAgentMoving`

onNavMeshAgentMoving() - NavMeshAgent status edge callback

### 206. `onNavMeshAgentArrived`

onNavMeshAgentArrived() - NavMeshAgent status edge callback

### 207. `onNavMeshAgentBlocked`

onNavMeshAgentBlocked() - NavMeshAgent status edge callback

### 208. `onNavMeshAgentUnreachable`

onNavMeshAgentUnreachable() - NavMeshAgent status edge callback

### 209. `onNavMeshAgentStopped`

onNavMeshAgentStopped() - NavMeshAgent status edge callback

### 210. `onMouseEnter`

onMouseEnter() - targeted GameObject callback

### 211. `onMouseExit`

onMouseExit() - targeted GameObject callback

### 212. `onMouseOver`

onMouseOver() - targeted GameObject callback

### 213. `onAudioStarted`

onAudioStarted() - targeted GameObject callback

### 214. `onAudioFinished`

onAudioFinished() - targeted GameObject callback

### 215. `onAudioPaused`

onAudioPaused() - targeted GameObject callback

### 216. `onAudioResumed`

onAudioResumed() - targeted GameObject callback

### 217. `onAudioStopped`

onAudioStopped() - targeted GameObject callback

### 218. `onStart`

onStart() - called when Execute succeeds

### 219. `onUpdate`

onUpdate(deltaTime) - once per frame, seconds

### 220. `onFixedUpdate`

onFixedUpdate(deltaTime) - before each 1/60 s physics step

### 221. `onDestroy`

onDestroy() - object destruction or runtime shutdown/reset

### 222. `createGameObject`

createGameObject(name) -> GameObject

### 223. `destroyGameObject`

destroyGameObject(gameObject) - immediately destroy object and all descendants

### 224. `getComponent`

getComponent(Type) / getComponent(gameObject, Type) / object.getComponent(Type) -> live component or nil

### 225. `addComponent`

addComponent(gameObject, componentType) / component:addComponent(Type) -> live component on the same owner

### 226. `removeComponent`

removeComponent(gameObject, componentType)

### 227. `findGameObjectByName`

findGameObjectByName(name) -> GameObject or nil

### 228. `findGameObjectsByComponent`

findGameObjectsByComponent(componentType) -> GameObject[]

### 229. `setParent`

setParent(child, parentOrNil) - keep world pose; reject cycles

### 230. `getParent`

getParent(child) -> GameObject or nil

### 231. `Transform`

Transform - component type token

### 232. `RigidBody`

RigidBody - component type token

### 233. `Collider`

Collider - component type token

### 234. `BoxCollider`

BoxCollider - alias of Collider

### 235. `Skybox`

Skybox - component type token; first enabled Skybox supplies scene background

### 236. `setType`

sky:setType('Textures'|'HDR') - Cubemap or HDR skybox (Textures is a legacy alias)

### 237. `setHDR`

sky:setHDR(Texture) - project .hdr panorama; nil clears

### 238. `setFace`

sky:setFace(face,Texture) - right/left/top/bottom/front/back; nil clears

### 239. `setTextures`

sky:setTextures(right,left,top,bottom,front,back)

### 240. `hdr`

Skybox.hdr: project-relative Radiance .hdr panorama

### 241. `MeshRenderer`

MeshRenderer - component type token

### 242. `material`

MeshRenderer.material: project-relative .mat asset path

### 243. `setMaterial`

mesh:setMaterial(path) - assign .mat asset, reset overrides

### 244. `setMaterialColor`

mesh:setMaterialColor(r,g,b) - instance color override

### 245. `setMaterialTexture`

mesh:setMaterialTexture(Texture) - instance albedo override; nil clears

### 246. `setMaterialNormalMap`

mesh:setMaterialNormalMap(Texture) - instance normal map override; nil clears

### 247. `setMaterialShader`

mesh:setMaterialShader('Diffuse'|'Diffuse Bumped'|'Diffuse Transparent'|'Diffuse Reflection'|'Stochastic Texture Sampling'|'Trees')

### 248. `setMaterialNormalStrength`

mesh:setMaterialNormalStrength(value) - 0..4

### 249. `setMaterialTiling`

mesh:setMaterialTiling(x,y) - nonzero UV repeat scale

### 250. `centerOfMassX`

Vehicle.centerOfMassX: -10..10 local metres, default 0. Chassis center-of-mass offset; collision geometry stays in place.

### 251. `centerOfMassY`

Vehicle.centerOfMassY: -10..10 local metres, default 0. Negative values lower the chassis center of mass without locking rotation.

### 252. `centerOfMassZ`

Vehicle.centerOfMassZ: -10..10 local metres, default 0. Chassis center-of-mass offset along local Z.

### 253. `setMaterialAlpha`

mesh:setMaterialAlpha(value) - 0..1 opacity multiplier for Diffuse Transparent; defaults to 1.

### 254. `setMaterialSpecular`

mesh:setMaterialSpecular(value) - 0..1

### 255. `resetMaterialOverrides`

mesh:resetMaterialOverrides() - restore shared asset properties

### 256. `ObjectName`

ObjectName - component type token

### 257. `LuauScript`

LuauScript - attached script component (path, enabled)

### 258. `self`

self - GameObject owning the attached Lua Script

### 259. `enabled`

LuauScript.enabled: boolean

### 260. `path`

LuauScript.path: relative asset path

### 261. `parent`

GameObject.parent: GameObject or nil

### 262. `position`

Transform.position: {x,y,z}

### 263. `rotation`

Transform.rotation: quaternion {x,y,z,w}

### 264. `scale`

Transform.scale: {x,y,z}

### 265. `mass`

RigidBody.mass: number

### 266. `useGravity`

RigidBody.useGravity: boolean

### 267. `floatOnRivers`

RigidBody.floatOnRivers: boolean, default false. Dynamic bodies with gravity and primitive non-trigger colliders receive river buoyancy, water drag and gentle bobbing.

### 268. `linearVelocity`

RigidBody.linearVelocity: {x,y,z}

### 269. `angularVelocity`

RigidBody.angularVelocity: {x,y,z}

### 270. `shape`

Collider.shape: Box | Sphere | Capsule | Cone | Mesh; Collider.model selects a static .mesh triangle source

### 271. `radius`

Collider.radius: number

### 272. `height`

Collider.height: number

### 273. `size`

Collider.size: {x,y,z}

### 274. `center`

Collider.center: {x,y,z}

### 275. `friction`

Collider.friction: number

### 276. `bounciness`

Collider.bounciness: number

### 277. `mesh`

MeshRenderer.mesh: Cube | Sphere | Capsule | Cone | Plane

### 278. `color`

MeshRenderer.color: {x,y,z}

### 279. `checkerboard`

MeshRenderer.checkerboard: boolean

### 280. `specular`

MeshRenderer.specular: number

### 281. `name`

GameObject.name: string

### 282. `value`

ObjectName.value: string

## Timer component

See [Timer fields, controls and callback](components-scripting.md#timer) and
`data/examples/luau/CreateTimer.luau` for native component creation from Lua/Luau.

## Time, DiscordRPC, Color and Debug

Engine namespace names start uppercase. Use `Color.red` and `Debug.log(...)`;
component `.color` properties and standard `math`/`string` libraries are unchanged.
The [Time and Discord reference](time-and-discord.md) documents all seventeen Time
functions, calendar constants and the project-enabled DiscordRPC service.

## Optional asset/component slots

`bigNoAnim = nil :: AnimationClip?` and `body = nil :: RigidBody?` expose empty
Inspector slots using standard Luau syntax. Supported asset aliases are Asset,
Texture, AudioClip, AnimationClip and Prefab; assigned asset values are paths.
See [empty typed slots](scripting.md#empty-typed-inspector-slots) for nil behavior,
matching filters and inference limits.
