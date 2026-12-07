-- LegacyEngine definitions for JohnnyMorganz.luau-lsp (standard platform).
-- Tooling declarations only. Never execute or require this file.
-- Explicit typed subset; see README for coverage and runtime-validation limits.
export type Vector2 = { x: number, y: number }
export type Vector3 = { x: number, y: number, z: number }
export type Quaternion = { x: number, y: number, z: number, w: number }
-- Asset handles are project-relative path strings at runtime.
export type Asset = string
export type Texture = string
export type AudioClip = string
export type AnimationClip = string
export type Prefab = string
type Resolution = { width: number, height: number, refreshRate: number }
declare extern type EventToken with
end
declare extern type TransformToken with
end
declare Transform: TransformToken
declare extern type RigidBodyToken with
end
declare RigidBody: RigidBodyToken
declare extern type ColliderToken with
end
declare Collider: ColliderToken
declare extern type MeshRendererToken with
end
declare MeshRenderer: MeshRendererToken
declare extern type ObjectNameToken with
end
declare ObjectName: ObjectNameToken
declare extern type LuauScriptToken with
end
declare LuauScript: LuauScriptToken
declare extern type CameraToken with
    new: (name: string) -> GameObject
    getActive: () -> GameObject?
end
declare Camera: CameraToken
declare extern type AudioSourceToken with
end
declare AudioSource: AudioSourceToken
declare extern type AudioListenerToken with
end
declare AudioListener: AudioListenerToken
declare extern type DirectionalLightToken with
end
declare DirectionalLight: DirectionalLightToken
declare extern type PointLightToken with
end
declare PointLight: PointLightToken
declare extern type SpotLightToken with
end
declare SpotLight: SpotLightToken
declare extern type SkyboxToken with
end
declare Skybox: SkyboxToken
declare extern type CharacterControllerToken with
end
declare CharacterController: CharacterControllerToken
declare extern type NavMeshObstacleToken with
end
declare NavMeshObstacle: NavMeshObstacleToken
declare extern type NavMeshAgentToken with
end
declare NavMeshAgent: NavMeshAgentToken
declare extern type TPSCameraToken with
end
declare TPSCamera: TPSCameraToken
declare extern type FPSCameraToken with
end
declare FPSCamera: FPSCameraToken
declare extern type RaycastToken with
    Line: number
    LineOfSight: number
    Sphere: number
end
declare Raycast: RaycastToken
declare extern type AnimationToken with
end
declare Animation: AnimationToken
declare extern type AnimatorToken with
end
declare Animator: AnimatorToken
declare extern type ParticleSystemToken with
    Fire: number
    Smoke: number
    Sparkles: number
    Point: number
    Box: number
    Sphere: number
    Cone: number
    Alpha: number
    Additive: number
end
declare ParticleSystem: ParticleSystemToken
declare extern type LaserToken with
end
declare Laser: LaserToken
declare extern type LightShaftsToken with
end
declare LightShafts: LightShaftsToken
declare extern type WaterToken with
end
declare Water: WaterToken
declare extern type BoneAttachmentToken with
end
declare BoneAttachment: BoneAttachmentToken
declare extern type VehicleToken with
end
declare Vehicle: VehicleToken
declare extern type CloudSystemToken with
end
declare CloudSystem: CloudSystemToken
declare extern type RiverToken with
end
declare River: RiverToken
declare extern type FogToken with
end
declare Fog: FogToken
declare extern type CameraEffectsToken with
end
declare CameraEffects: CameraEffectsToken
declare extern type RecoilToken with
end
declare Recoil: RecoilToken
declare extern type DecalToken with
end
declare Decal: DecalToken
declare BoxCollider: ColliderToken
declare extern type GameObject with
    name: string
    parent: GameObject?
    layer: string
    tag: string
    function getTag(self): string
    function setTag(self, tag: string): ()
    function compareTag(self, tag: string): boolean
    function getScript(self, name: string): any
    function getName(self): string
    function setName(self, name: string): ()
    function isActive(self): boolean
    function setActive(self, active: boolean?): ()
    function destroy(self): ()
    function getPosition(self): Vector3
    function setPosition(self, x: number | Vector3, y: number?, z: number?): ()
    function getRotation(self): Quaternion
    function setRotation(self, x: number | Vector3 | Quaternion, y: number?, z: number?): ()
    function getScale(self): Vector3
    function setScale(self, x: number | Vector3, y: number?, z: number?): ()
    function translate(self, x: number | Vector3, y: number?, z: number?): ()
    function setParent(self, parent: GameObject?): ()
    function getParent(self): GameObject?
    function getForward(self): Vector3
    function getBackward(self): Vector3
    function getRight(self): Vector3
    function getLeft(self): Vector3
    function getUp(self): Vector3
    function getDown(self): Vector3
    function getComponent(self, token: TransformToken): Transform?
    function getComponent(self, token: RigidBodyToken): RigidBody?
    function getComponent(self, token: ColliderToken): Collider?
    function getComponent(self, token: MeshRendererToken): MeshRenderer?
    function getComponent(self, token: ObjectNameToken): ObjectName?
    function getComponent(self, token: LuauScriptToken): LuauScript?
    function getComponent(self, token: CameraToken): Camera?
    function getComponent(self, token: AudioSourceToken): AudioSource?
    function getComponent(self, token: AudioListenerToken): AudioListener?
    function getComponent(self, token: DirectionalLightToken): DirectionalLight?
    function getComponent(self, token: PointLightToken): PointLight?
    function getComponent(self, token: SpotLightToken): SpotLight?
    function getComponent(self, token: SkyboxToken): Skybox?
    function getComponent(self, token: CharacterControllerToken): CharacterController?
    function getComponent(self, token: NavMeshObstacleToken): NavMeshObstacle?
    function getComponent(self, token: NavMeshAgentToken): NavMeshAgent?
    function getComponent(self, token: TPSCameraToken): TPSCamera?
    function getComponent(self, token: FPSCameraToken): FPSCamera?
    function getComponent(self, token: RaycastToken): Raycast?
    function getComponent(self, token: AnimationToken): Animation?
    function getComponent(self, token: AnimatorToken): Animator?
    function getComponent(self, token: ParticleSystemToken): ParticleSystem?
    function getComponent(self, token: LaserToken): Laser?
    function getComponent(self, token: LightShaftsToken): LightShafts?
    function getComponent(self, token: WaterToken): Water?
    function getComponent(self, token: BoneAttachmentToken): BoneAttachment?
    function getComponent(self, token: VehicleToken): Vehicle?
    function getComponent(self, token: CloudSystemToken): CloudSystem?
    function getComponent(self, token: RiverToken): River?
    function getComponent(self, token: FogToken): Fog?
    function getComponent(self, token: CameraEffectsToken): CameraEffects?
    function getComponent(self, token: RecoilToken): Recoil?
    function getComponent(self, token: TimerToken): Timer?
    function getComponent(self, token: DecalToken): Decal?
    function addComponent(self, token: TransformToken): Transform?
    function addComponent(self, token: RigidBodyToken): RigidBody?
    function addComponent(self, token: ColliderToken): Collider?
    function addComponent(self, token: MeshRendererToken): MeshRenderer?
    function addComponent(self, token: ObjectNameToken): ObjectName?
    function addComponent(self, token: LuauScriptToken): LuauScript?
    function addComponent(self, token: CameraToken): Camera?
    function addComponent(self, token: AudioSourceToken): AudioSource?
    function addComponent(self, token: AudioListenerToken): AudioListener?
    function addComponent(self, token: DirectionalLightToken): DirectionalLight?
    function addComponent(self, token: PointLightToken): PointLight?
    function addComponent(self, token: SpotLightToken): SpotLight?
    function addComponent(self, token: SkyboxToken): Skybox?
    function addComponent(self, token: CharacterControllerToken): CharacterController?
    function addComponent(self, token: NavMeshObstacleToken): NavMeshObstacle?
    function addComponent(self, token: NavMeshAgentToken): NavMeshAgent?
    function addComponent(self, token: TPSCameraToken): TPSCamera?
    function addComponent(self, token: FPSCameraToken): FPSCamera?
    function addComponent(self, token: RaycastToken): Raycast?
    function addComponent(self, token: AnimationToken): Animation?
    function addComponent(self, token: AnimatorToken): Animator?
    function addComponent(self, token: ParticleSystemToken): ParticleSystem?
    function addComponent(self, token: LaserToken): Laser?
    function addComponent(self, token: LightShaftsToken): LightShafts?
    function addComponent(self, token: WaterToken): Water?
    function addComponent(self, token: BoneAttachmentToken): BoneAttachment?
    function addComponent(self, token: VehicleToken): Vehicle?
    function addComponent(self, token: CloudSystemToken): CloudSystem?
    function addComponent(self, token: RiverToken): River?
    function addComponent(self, token: FogToken): Fog?
    function addComponent(self, token: CameraEffectsToken): CameraEffects?
    function addComponent(self, token: RecoilToken): Recoil?
    function addComponent(self, token: TimerToken): Timer?
    function addComponent(self, token: DecalToken): Decal?
    function getComponentInParent(self, token: TransformToken): Transform?
    function getComponentInParent(self, token: RigidBodyToken): RigidBody?
    function getComponentInParent(self, token: ColliderToken): Collider?
    function getComponentInParent(self, token: MeshRendererToken): MeshRenderer?
    function getComponentInParent(self, token: ObjectNameToken): ObjectName?
    function getComponentInParent(self, token: LuauScriptToken): LuauScript?
    function getComponentInParent(self, token: CameraToken): Camera?
    function getComponentInParent(self, token: AudioSourceToken): AudioSource?
    function getComponentInParent(self, token: AudioListenerToken): AudioListener?
    function getComponentInParent(self, token: DirectionalLightToken): DirectionalLight?
    function getComponentInParent(self, token: PointLightToken): PointLight?
    function getComponentInParent(self, token: SpotLightToken): SpotLight?
    function getComponentInParent(self, token: SkyboxToken): Skybox?
    function getComponentInParent(self, token: CharacterControllerToken): CharacterController?
    function getComponentInParent(self, token: NavMeshObstacleToken): NavMeshObstacle?
    function getComponentInParent(self, token: NavMeshAgentToken): NavMeshAgent?
    function getComponentInParent(self, token: TPSCameraToken): TPSCamera?
    function getComponentInParent(self, token: FPSCameraToken): FPSCamera?
    function getComponentInParent(self, token: RaycastToken): Raycast?
    function getComponentInParent(self, token: AnimationToken): Animation?
    function getComponentInParent(self, token: AnimatorToken): Animator?
    function getComponentInParent(self, token: ParticleSystemToken): ParticleSystem?
    function getComponentInParent(self, token: LaserToken): Laser?
    function getComponentInParent(self, token: LightShaftsToken): LightShafts?
    function getComponentInParent(self, token: WaterToken): Water?
    function getComponentInParent(self, token: BoneAttachmentToken): BoneAttachment?
    function getComponentInParent(self, token: VehicleToken): Vehicle?
    function getComponentInParent(self, token: CloudSystemToken): CloudSystem?
    function getComponentInParent(self, token: RiverToken): River?
    function getComponentInParent(self, token: FogToken): Fog?
    function getComponentInParent(self, token: CameraEffectsToken): CameraEffects?
    function getComponentInParent(self, token: RecoilToken): Recoil?
    function getComponentInParent(self, token: TimerToken): Timer?
    function getComponentInParent(self, token: DecalToken): Decal?
    function getComponentInChildren(self, token: TransformToken): Transform?
    function getComponentInChildren(self, token: RigidBodyToken): RigidBody?
    function getComponentInChildren(self, token: ColliderToken): Collider?
    function getComponentInChildren(self, token: MeshRendererToken): MeshRenderer?
    function getComponentInChildren(self, token: ObjectNameToken): ObjectName?
    function getComponentInChildren(self, token: LuauScriptToken): LuauScript?
    function getComponentInChildren(self, token: CameraToken): Camera?
    function getComponentInChildren(self, token: AudioSourceToken): AudioSource?
    function getComponentInChildren(self, token: AudioListenerToken): AudioListener?
    function getComponentInChildren(self, token: DirectionalLightToken): DirectionalLight?
    function getComponentInChildren(self, token: PointLightToken): PointLight?
    function getComponentInChildren(self, token: SpotLightToken): SpotLight?
    function getComponentInChildren(self, token: SkyboxToken): Skybox?
    function getComponentInChildren(self, token: CharacterControllerToken): CharacterController?
    function getComponentInChildren(self, token: NavMeshObstacleToken): NavMeshObstacle?
    function getComponentInChildren(self, token: NavMeshAgentToken): NavMeshAgent?
    function getComponentInChildren(self, token: TPSCameraToken): TPSCamera?
    function getComponentInChildren(self, token: FPSCameraToken): FPSCamera?
    function getComponentInChildren(self, token: RaycastToken): Raycast?
    function getComponentInChildren(self, token: AnimationToken): Animation?
    function getComponentInChildren(self, token: AnimatorToken): Animator?
    function getComponentInChildren(self, token: ParticleSystemToken): ParticleSystem?
    function getComponentInChildren(self, token: LaserToken): Laser?
    function getComponentInChildren(self, token: LightShaftsToken): LightShafts?
    function getComponentInChildren(self, token: WaterToken): Water?
    function getComponentInChildren(self, token: BoneAttachmentToken): BoneAttachment?
    function getComponentInChildren(self, token: VehicleToken): Vehicle?
    function getComponentInChildren(self, token: CloudSystemToken): CloudSystem?
    function getComponentInChildren(self, token: RiverToken): River?
    function getComponentInChildren(self, token: FogToken): Fog?
    function getComponentInChildren(self, token: CameraEffectsToken): CameraEffects?
    function getComponentInChildren(self, token: RecoilToken): Recoil?
    function getComponentInChildren(self, token: TimerToken): Timer?
    function getComponentInChildren(self, token: DecalToken): Decal?
    function findComponentInParent(self, token: TransformToken): Transform?
    function findComponentInParent(self, token: RigidBodyToken): RigidBody?
    function findComponentInParent(self, token: ColliderToken): Collider?
    function findComponentInParent(self, token: MeshRendererToken): MeshRenderer?
    function findComponentInParent(self, token: ObjectNameToken): ObjectName?
    function findComponentInParent(self, token: LuauScriptToken): LuauScript?
    function findComponentInParent(self, token: CameraToken): Camera?
    function findComponentInParent(self, token: AudioSourceToken): AudioSource?
    function findComponentInParent(self, token: AudioListenerToken): AudioListener?
    function findComponentInParent(self, token: DirectionalLightToken): DirectionalLight?
    function findComponentInParent(self, token: PointLightToken): PointLight?
    function findComponentInParent(self, token: SpotLightToken): SpotLight?
    function findComponentInParent(self, token: SkyboxToken): Skybox?
    function findComponentInParent(self, token: CharacterControllerToken): CharacterController?
    function findComponentInParent(self, token: NavMeshObstacleToken): NavMeshObstacle?
    function findComponentInParent(self, token: NavMeshAgentToken): NavMeshAgent?
    function findComponentInParent(self, token: TPSCameraToken): TPSCamera?
    function findComponentInParent(self, token: FPSCameraToken): FPSCamera?
    function findComponentInParent(self, token: RaycastToken): Raycast?
    function findComponentInParent(self, token: AnimationToken): Animation?
    function findComponentInParent(self, token: AnimatorToken): Animator?
    function findComponentInParent(self, token: ParticleSystemToken): ParticleSystem?
    function findComponentInParent(self, token: LaserToken): Laser?
    function findComponentInParent(self, token: LightShaftsToken): LightShafts?
    function findComponentInParent(self, token: WaterToken): Water?
    function findComponentInParent(self, token: BoneAttachmentToken): BoneAttachment?
    function findComponentInParent(self, token: VehicleToken): Vehicle?
    function findComponentInParent(self, token: CloudSystemToken): CloudSystem?
    function findComponentInParent(self, token: RiverToken): River?
    function findComponentInParent(self, token: FogToken): Fog?
    function findComponentInParent(self, token: CameraEffectsToken): CameraEffects?
    function findComponentInParent(self, token: RecoilToken): Recoil?
    function findComponentInParent(self, token: TimerToken): Timer?
    function findComponentInParent(self, token: DecalToken): Decal?
    function findComponentInChildren(self, token: TransformToken): Transform?
    function findComponentInChildren(self, token: RigidBodyToken): RigidBody?
    function findComponentInChildren(self, token: ColliderToken): Collider?
    function findComponentInChildren(self, token: MeshRendererToken): MeshRenderer?
    function findComponentInChildren(self, token: ObjectNameToken): ObjectName?
    function findComponentInChildren(self, token: LuauScriptToken): LuauScript?
    function findComponentInChildren(self, token: CameraToken): Camera?
    function findComponentInChildren(self, token: AudioSourceToken): AudioSource?
    function findComponentInChildren(self, token: AudioListenerToken): AudioListener?
    function findComponentInChildren(self, token: DirectionalLightToken): DirectionalLight?
    function findComponentInChildren(self, token: PointLightToken): PointLight?
    function findComponentInChildren(self, token: SpotLightToken): SpotLight?
    function findComponentInChildren(self, token: SkyboxToken): Skybox?
    function findComponentInChildren(self, token: CharacterControllerToken): CharacterController?
    function findComponentInChildren(self, token: NavMeshObstacleToken): NavMeshObstacle?
    function findComponentInChildren(self, token: NavMeshAgentToken): NavMeshAgent?
    function findComponentInChildren(self, token: TPSCameraToken): TPSCamera?
    function findComponentInChildren(self, token: FPSCameraToken): FPSCamera?
    function findComponentInChildren(self, token: RaycastToken): Raycast?
    function findComponentInChildren(self, token: AnimationToken): Animation?
    function findComponentInChildren(self, token: AnimatorToken): Animator?
    function findComponentInChildren(self, token: ParticleSystemToken): ParticleSystem?
    function findComponentInChildren(self, token: LaserToken): Laser?
    function findComponentInChildren(self, token: LightShaftsToken): LightShafts?
    function findComponentInChildren(self, token: WaterToken): Water?
    function findComponentInChildren(self, token: BoneAttachmentToken): BoneAttachment?
    function findComponentInChildren(self, token: VehicleToken): Vehicle?
    function findComponentInChildren(self, token: CloudSystemToken): CloudSystem?
    function findComponentInChildren(self, token: RiverToken): River?
    function findComponentInChildren(self, token: FogToken): Fog?
    function findComponentInChildren(self, token: CameraEffectsToken): CameraEffects?
    function findComponentInChildren(self, token: RecoilToken): Recoil?
    function findComponentInChildren(self, token: TimerToken): Timer?
    function findComponentInChildren(self, token: DecalToken): Decal?
end
declare self: GameObject
declare extern type Transform with
    enabled: boolean
    position: Vector3
    rotation: Quaternion
    scale: Vector3
end
declare extern type RigidBody with
    enabled: boolean
    mass: number
    useGravity: boolean
    floatOnRivers: boolean
    linearVelocity: Vector3
    angularVelocity: Vector3
    function setVelocity(self, value: Vector3): ()
    function getVelocity(self): Vector3
    function addVelocity(self, value: Vector3): ()
    function addForce(self, x: Vector3 | number, y: number?, z: number?): ()
    function addImpulse(self, x: Vector3 | number, y: number?, z: number?): ()
end
declare extern type Collider with
    enabled: boolean
    shape: string
    radius: number
    height: number
    size: Vector3
    center: Vector3
    friction: number
    bounciness: number
    model: string
end
declare extern type MeshRenderer with
    enabled: boolean
    mesh: string
    material: string
    color: Vector3
    checkerboard: boolean
    specular: number
    castShadow: boolean
    function setMaterial(self, path: string): ()
    function setMaterialColor(self, r: number, g: number, b: number): ()
    function setMaterialTexture(self, path: string?): ()
    function setMaterialNormalMap(self, path: string?): ()
    function setMaterialShader(self, shader: string): ()
    function setMaterialNormalStrength(self, value: number): ()
    function setMaterialTiling(self, x: number, y: number): ()
    function setMaterialAlpha(self, value: number): ()
    function setMaterialSpecular(self, value: number): ()
    function resetMaterialOverrides(self): ()
end
declare extern type ObjectName with
    enabled: boolean
    value: string
end
declare extern type LuauScript with
    enabled: boolean
    path: string
end
declare extern type Camera with
    enabled: boolean
end
declare extern type AudioSource with
    enabled: boolean
    function play(self): ()
    function stop(self): ()
    function pause(self): ()
    function resume(self): ()
    function setPitch(self, pitch: number): ()
    function fadeIn(self, seconds: number): ()
    function fadeOut(self, seconds: number): ()
    function setVolume(self, volume: number): ()
    function mute(self): ()
    function unmute(self): ()
    function setLooping(self, enabled: boolean): boolean
    function setPan(self, pan: number): ()
    function setDistance(self, distance: number): ()
    function isPlaying(self): boolean
    function playOneShot(self, clip: string): ()
    function spatialBlend(self, value: number): ()
    function setSpatialBlend(self, value: number): ()
end
declare extern type AudioListener with
    enabled: boolean
    function pause(self): ()
    function start(self): ()
end
declare extern type DirectionalLight with
    enabled: boolean
end
declare extern type PointLight with
    enabled: boolean
end
declare extern type SpotLight with
    enabled: boolean
end
declare extern type Skybox with
    enabled: boolean
    affectEnvironment: boolean
    environmentIntensity: number
    hdr: string
    function setCubemap(self, path: string): ()
    function setType(self, kind: string): ()
    function setHDR(self, path: string?): ()
    function setFace(self, face: string, path: string?): ()
    function setTextures(self, right: string, left: string, top: string, bottom: string, front: string, back: string): ()
    function fadeTo(self, destination: Skybox, speed: number): ()
end
declare extern type CharacterController with
    enabled: boolean
    speed: number
    sprintMultiplier: number
    jumpSpeed: number
    canMove: boolean
    canJump: boolean
    canSprint: boolean
    isGrounded: boolean
    isJumping: boolean
    isMoving: boolean
    isSprinting: boolean
    function move(self, x: number, z: number): ()
    function jump(self): ()
    function sprint(self, enabled: boolean?): ()
end
declare extern type NavMeshObstacle with
    enabled: boolean
    size: Vector3
    center: Vector3
end
declare extern type NavMeshAgent with
    enabled: boolean
    speed: number
    heightOffset: number
    stoppingDistance: number
    stopped: boolean
    destination: Vector3
    hasPath: boolean
    pathPending: boolean
    distance: number
    remainingDistance: number
    velocity: Vector3
    status: string
    updateRotation: boolean
    angularSpeed: number
    function setDestination(self, position: Vector3): ()
    function resetPath(self): ()
    function stop(self): ()
    function start(self): ()
    function setSpeed(self, speed: number): ()
    function setHeightOffset(self, height: number): ()
end
declare extern type TPSCamera with
    enabled: boolean
    target: GameObject?
    offset: Vector3
    mouseLook: boolean
    lockMouse: boolean
    collision: boolean
    distance: number
    minDistance: number
    maxDistance: number
    yaw: number
    pitch: number
    sensitivity: number
    smoothing: number
    resolvedDistance: number
end
declare extern type FPSCamera with
    enabled: boolean
    isFreecam: boolean
    function linkToCharacter(self, controller: CharacterController, x: number, y: number, z: number): ()
    function setIsFreecam(self, enabled: boolean): ()
    function getIsFreecam(self): boolean
end
declare extern type Raycast with
    enabled: boolean
end
declare extern type Animation with
    enabled: boolean
    clip: string
    loop: boolean
    playOnStart: boolean
    isPlaying: boolean
    error: string
    onFinished: EventToken
    onStarted: EventToken
    onRestarted: EventToken
    onStopped: EventToken
    onPaused: EventToken
    onResumed: EventToken
    function play(self): ()
    function stop(self): ()
    function pause(self): ()
    function resume(self): ()
    function reset(self): ()
    function playClip(self, clip: string): ()
    function crossFade(self, clip: string, seconds: number?): ()
end
declare extern type Animator with
    enabled: boolean
    controller: string
    playOnStart: boolean
    currentState: string
    stateTime: number
    isPlaying: boolean
    paused: boolean
    error: string
    function setBool(self, name: string, value: boolean): ()
    function setInt(self, name: string, value: number): ()
    function setFloat(self, name: string, value: number): ()
    function getBool(self, name: string): boolean
    function getInt(self, name: string): number
    function getFloat(self, name: string): number
    function play(self, state: string): ()
    function crossFade(self, state: string, seconds: number?): ()
    function stop(self): ()
    function pause(self): ()
    function resume(self): ()
    function hasState(self, name: string): boolean
end
declare extern type ParticleSystem with
    enabled: boolean
    particleCount: number
    isPlaying: boolean
    paused: boolean
    time: number
    useSpriteSheet: boolean
    function play(self): ()
    function pause(self): ()
    function resume(self): ()
    function stop(self, clear: boolean?): ()
    function restart(self): ()
    function clear(self): ()
    function emit(self, count: number): ()
    function setPreset(self, preset: number): ()
end
declare extern type Laser with
    enabled: boolean
    color: Vector3
    intensity: number
    range: number
    width: number
    glowWidth: number
    impactSize: number
    hit: boolean
    endPosition: Vector3
    hitNormal: Vector3
end
declare extern type LightShafts with
    enabled: boolean
    direction: Vector3
    height: number
    width: number
    endWidth: number
    color: Vector3
    intensity: number
    density: number
    falloff: number
    streaks: number
    fade: number
    nearFade: number
    useBakedTexture: boolean
    texture: string
end
declare extern type Water with
    enabled: boolean
    mesh: string
    shaderStyle: number
    waveHeight: number
    waveLength: number
    waveSpeed: number
end
declare extern type BoneAttachment with
    enabled: boolean
    source: GameObject?
    node: number
    offset: Vector3
    rotation: Vector3
end
declare extern type Vehicle with
    enabled: boolean
    throttle: number
    steering: number
    brake: number
    handbrake: boolean
    speed: number
    groundedWheels: number
    isGrounded: boolean
    wheelCompression: {number}
    centerOfMassX: number
    centerOfMassY: number
    centerOfMassZ: number
    wheelBase: number
    trackWidth: number
    mountHeight: number
    wheelRadius: number
    suspensionLength: number
    springStrength: number
    suspensionDamping: number
    engineForce: number
    brakeForce: number
    tireGrip: number
    maxSteerAngle: number
    maxSpeed: number
end
declare extern type CloudSystem with
    enabled: boolean
    volumetric: boolean
    color: Vector3
    size: number
    coverage: number
    density: number
    scale: number
    speed: number
    opacity: number
    steps: number
end
declare extern type River with
    enabled: boolean
    color: Vector3
    width: number
    opacity: number
    speed: number
    flowing: boolean
    flowAmount: number
    transparent: boolean
    collisionEffects: boolean
    collisionStrength: number
    waveScale: number
    waveStrength: number
    foam: number
    subdivisions: number
    points: {Vector3}
end
declare extern type Fog with
    enabled: boolean
    color: Vector3
    density: number
    start: number
end
declare extern type CameraEffects with
    enabled: boolean
end
declare extern type Recoil with
    enabled: boolean
    pitch: number
    yaw: number
    roll: number
    back: number
    frequency: number
    damping: number
    positionFrequency: number
    positionDamping: number
    maxAngle: number
    maxDistance: number
    interval: number
    burstCount: number
    sequenceLoop: boolean
    function trigger(self, strength: number?): ()
    function start(self): ()
    function stop(self): ()
    function reset(self): ()
    function playSequence(self): ()
    function setSequence(self, keys: {{time: number, strength: number}}): ()
end
declare extern type Decal with
    enabled: boolean
    texture: string
    width: number
    height: number
    depth: number
    color: Vector3
    opacity: number
    sortingOrder: number
    layerMask: number
end
declare function Vector3(x: number?, y: number?, z: number?): Vector3
declare function createGameObject(name: string): GameObject
declare function findGameObjectByName(name: string): GameObject?
declare function destroy(object: GameObject, delay: number?): ()
declare function destroyGameObject(object: GameObject): ()
declare function setParent(child: GameObject, parent: GameObject?): ()
declare function getParent(child: GameObject): GameObject?
declare function spawn(source: string | GameObject, position: Vector3, rotation: Vector3 | Quaternion): GameObject
declare function AudioClip(path: string): string
declare function AnimationClip(path: string): string
declare function task(callback: () -> ()): ()
declare function wait(secondsOrEvent: number | EventToken): ()
declare function waitForSeconds(seconds: number): ()
declare function on(eventName: string, callback: (...any) -> ()): number
declare function off(token: number): boolean
declare function emit(eventName: string, ...: any): boolean
declare function randomFloat(min: number, max: number): number
declare function randomInt(min: number, max: number): number
declare function randomBool(): boolean
declare function randomString(length: number): string
declare Random: {randomFloat: (number, number) -> number, randomInt: (number, number) -> number, randomBool: () -> boolean, randomString: (number) -> string}
declare function getTextureQuality(): number
declare function setTextureQuality(quality: number): ()
declare function isKeyPressed(key: string | number): boolean
declare function isKeyDown(key: string | number): boolean
declare function isKeyReleased(key: string | number): boolean
declare function isMouseButtonPressed(key: string | number): boolean
declare function isMouseButtonDown(key: string | number): boolean
declare function isMouseButtonReleased(key: string | number): boolean
declare function isGamepadButtonPressed(key: string | number): boolean
declare function isGamepadButtonDown(key: string | number): boolean
declare function isButtonPressed(name: string): boolean
declare function isButtonDown(name: string): boolean
declare function isButtonReleased(name: string): boolean
declare function lockCursor(): boolean
declare function unlockCursor(): boolean
declare function hideCursor(): boolean
declare function showCursor(): boolean
declare function isCursorVisible(): boolean
declare function isCursorLocked(): boolean
declare function getMousePosition(): Vector2
declare function getMouseDelta(): Vector2
declare function getMouseWheelDelta(): Vector2
declare function getInputAxis(negative: string, positive: string): number
declare function getInputVector(left: string, right: string, down: string, up: string): Vector2
declare function getGamepadAxis(axis: string | number): number
declare function getGamepadStick(stick: string): Vector2
declare function getCurrentLevel(): string?
declare function loadLevel(name: string?): (boolean, string?)
declare function loadLevelAsync(name: string?): (boolean, string?)
declare function unloadLevel(name: string?): (boolean, string?)
declare function restartLevel(): (boolean, string?)
declare function setCurrentLevel(name: string): (boolean, string?)
declare function nextLevel(): (boolean, string?)
declare function previousLevel(): (boolean, string?)
declare function fadeSkybox(destination: Skybox, speed: number): ()
declare Debug: {log: (...any) -> (), warning: (...any) -> (), error: (...any) -> ()}
declare Screen: {
    width: number, height: number, currentResolution: Resolution,
    brightness: number, fullScreen: boolean,
    getResolutions: () -> {Resolution}, getResolution: (number, number) -> Resolution?,
    setResolution: (number, number) -> boolean, takeScreenshot: (string) -> ()
}
declare Game: {
    companyName: string, getDataPath: string, isEditor: boolean, isFocused: boolean,
    userDataPath: string, engineVersion: string, targetFrameRate: number,
    openURL: (string) -> boolean, quit: () -> (),
    saveString: (string, string) -> (), loadString: (string, string) -> string,
    saveInt: (string, number) -> (), loadInt: (string, number) -> number,
    saveFloat: (string, number) -> (), loadFloat: (string, number) -> number,
    saveBool: (string, boolean) -> (), loadBool: (string, boolean) -> boolean,
    saveTable: (string, {[string]: any}) -> (), loadTable: (string, {[string]: any}) -> {[string]: any},
    saveVector3: (string, Vector3) -> (), loadVector3: (string, Vector3) -> Vector3,
}
declare function removeComponent(owner: GameObject, token: unknown): ()
declare function createCamera(name: string): GameObject
declare function getActiveCamera(): GameObject?
declare function setActiveCamera(camera: GameObject?): ()
declare function setCameraPosition(camera: GameObject, position: Vector3): ()
declare function setCameraRotation(camera: GameObject, rotation: Vector3 | Quaternion): ()
declare function lookAt(camera: GameObject, target: Vector3 | GameObject): ()
declare function setFieldOfView(camera: GameObject, degrees: number): ()
declare function setProjectionMode(camera: GameObject, mode: string): ()
declare function setNearClipPlane(camera: GameObject, distance: number): ()
declare function setFarClipPlane(camera: GameObject, distance: number): ()
declare function setViewport(camera: GameObject, x: number, y: number, width: number, height: number): ()
declare function setCameraTarget(camera: GameObject, target: Vector3 | GameObject?): ()
declare function setFollowTarget(camera: GameObject, target: Vector3 | GameObject?, offset: Vector3): ()
declare function setCameraShake(camera: GameObject, intensity: number, duration: number): ()
declare function worldToScreen(camera: GameObject, position: Vector3): Vector3
declare function screenToWorld(camera: GameObject, position: Vector3): Vector3
declare function createAudioSource(owner: GameObject?, clip: string?): AudioSource
declare extern type GameFile with
end
declare File: {
    open: (string, string?) -> GameFile?,
    read: (GameFile, string?) -> (string | number)?,
    write: (GameFile, string) -> (), close: (GameFile) -> (),
    flush: (GameFile) -> (), seek: (GameFile, string?, number?) -> number,
    lines: (GameFile | string) -> (() -> string?),
    rename: (string, string) -> (), remove: (string) -> ()
}
-- Global one/two-argument helpers stay dynamic; use self:getComponent(Type)
-- or object:getComponent(Type) for type-specific inference.
declare function getComponent(ownerOrToken: unknown, token: unknown?): any
declare function addComponent(ownerOrToken: unknown, token: unknown?): any
declare GameObject: {new: (string) -> GameObject, find: (string) -> GameObject?}

-- Timer component: settings persist, countdown state is runtime-only.
declare extern type TimerToken with
end
declare Timer: TimerToken
declare extern type Timer with
    enabled: boolean
    duration: number
    loop: boolean
    autoStart: boolean
    elapsed: number
    remaining: number
    running: boolean
    paused: boolean
    function start(self): ()
    function stop(self): ()
    function pause(self): ()
    function resume(self): ()
    function reset(self): ()
end

declare function Prefab(path: string): string

-- Engine namespaces use uppercase initial letters; standard Luau libraries do not.
declare Color: {red: Vector3, green: Vector3, blue: Vector3, white: Vector3,
    black: Vector3, yellow: Vector3, cyan: Vector3, magenta: Vector3, gray: Vector3,
    orange: Vector3, purple: Vector3, pink: Vector3}
type DateInput = {year: number?, month: number?, day: number?, hour: number?,
    minute: number?, second: number?, weekday: number?, dst: boolean?}
type DateDict = {year: number, month: number, day: number, weekday: number?, dst: boolean}
type ClockDict = {hour: number, minute: number, second: number}
type DateTimeDict = DateDict & ClockDict
declare Time: {
    getDateDictFromSystem: (utc: boolean?) -> DateDict,
    getTimeDictFromSystem: (utc: boolean?) -> ClockDict,
    getDateTimeDictFromSystem: (utc: boolean?) -> DateTimeDict,
    getDateStringFromSystem: (utc: boolean?) -> string,
    getTimeStringFromSystem: (utc: boolean?) -> string,
    getDateTimeStringFromSystem: (utc: boolean?, useSpace: boolean?) -> string,
    getTimeZoneFromSystem: () -> {name: string, bias: number},
    getOffsetStringFromOffsetMinutes: (offsetMinutes: number) -> string,
    getUnixTimeFromSystem: () -> number,
    getTicksMsec: () -> number,
    getTicksUsec: () -> number,
    getUnixTimeFromDateTime: (dateTimeDict: DateInput) -> number,
    getDateTimeDictFromUnixTime: (unixTime: number) -> DateTimeDict,
    getDateTimeStringFromUnixTime: (unixTime: number, useSpace: boolean?) -> string,
    getDateTimeDictFromDateTimeString: (dateTimeString: string, weekday: boolean?) -> DateTimeDict,
    getUnixTimeFromDateTimeString: (dateTimeString: string, weekday: boolean?) -> number,
    getDateTimeStringFromDateTimeDict: (dateTimeDict: DateInput, useSpace: boolean?) -> string,
    MONTH_JANUARY: number, MONTH_FEBRUARY: number, MONTH_MARCH: number,
    MONTH_APRIL: number, MONTH_MAY: number, MONTH_JUNE: number,
    MONTH_JULY: number, MONTH_AUGUST: number, MONTH_SEPTEMBER: number,
    MONTH_OCTOBER: number, MONTH_NOVEMBER: number, MONTH_DECEMBER: number,
    WEEKDAY_SUNDAY: number, WEEKDAY_MONDAY: number, WEEKDAY_TUESDAY: number,
    WEEKDAY_WEDNESDAY: number, WEEKDAY_THURSDAY: number, WEEKDAY_FRIDAY: number,
    WEEKDAY_SATURDAY: number
}
declare DiscordRPC: {
    appId: string, details: string, state: string,
    largeImage: string, largeImageText: string, smallImage: string, smallImageText: string,
    startTimestamp: number?, endTimestamp: number?, status: string,
    refresh: () -> (boolean, string?)
}
