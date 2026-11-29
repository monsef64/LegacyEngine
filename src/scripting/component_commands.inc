// Native command paths, not writable backend internals.
command<CharacterController>("CharacterController", "void move(const Vector3 &in direction, bool sprint = false)", [](CharacterController& c, asIScriptGeneric* g) {
    auto direction = read<Vec3>(g);
    if (!inRange(direction,-1,1)) { fail("Controller direction must be finite and each axis within -1..1"); return; }
    c.movement = {direction.x,0,direction.z};
    c.sprintRequested = read<bool>(g,1);
});
command<CharacterController>("CharacterController", "void jump()", [](CharacterController& c, asIScriptGeneric*) { c.jumpRequested = true; });
command<CharacterController>("CharacterController", "void stop()", [](CharacterController& c, asIScriptGeneric*) {
    c.movement = {}; c.sprintRequested = false; c.jumpRequested = false;
});
command<RigidBody>("RigidBody", "void addForce(const Vector3 &in value)", [](RigidBody& c, asIScriptGeneric* g) {
    auto v = read<Vec3>(g); auto sum = c.force + v;
    if (!inRange(v,-1000000,1000000) || !inRange(sum,-1000000,1000000)) { fail("Invalid force"); return; }
    c.force = sum;
});
command<RigidBody>("RigidBody", "void addImpulse(const Vector3 &in value)", [](RigidBody& c, asIScriptGeneric* g) {
    auto v = read<Vec3>(g); auto sum = c.impulse + v;
    if (!inRange(v,-1000000,1000000) || !inRange(sum,-1000000,1000000)) { fail("Invalid impulse"); return; }
    c.impulse = sum;
});
command<AudioSource>("AudioSource", "void play()", [](AudioSource& c, asIScriptGeneric*) { c.play(); });
command<AudioSource>("AudioSource", "void stop()", [](AudioSource& c, asIScriptGeneric*) { c.stop(); });
command<AudioSource>("AudioSource", "void pause()", [](AudioSource& c, asIScriptGeneric*) { c.pause(); });
command<AudioSource>("AudioSource", "void resume()", [](AudioSource& c, asIScriptGeneric*) { c.resume(); });
command<AudioSource>("AudioSource", "bool isPlaying() const", [](AudioSource& c, asIScriptGeneric* g) { result(g,c.isPlaying()); });
command<AudioSource>("AudioSource", "void playOneShot(const string &in path)", [](AudioSource& c, asIScriptGeneric* g) {
    auto path = read<std::string>(g);
    if (!inRange(path,0,0)) { fail("Invalid audio asset path"); return; }
    c.playOneShot(path);
});
command<AudioSource>("AudioSource", "void fadeIn(float seconds)", [](AudioSource& c, asIScriptGeneric* g) {
    float seconds = read<float>(g); if (!inRange(seconds,0,3600)) { fail("Invalid fade duration"); return; } c.fadeIn(seconds);
});
command<AudioSource>("AudioSource", "void fadeOut(float seconds)", [](AudioSource& c, asIScriptGeneric* g) {
    float seconds = read<float>(g); if (!inRange(seconds,0,3600)) { fail("Invalid fade duration"); return; } c.fadeOut(seconds);
});
command<Animation>("Animation", "void play()", [](Animation& c, asIScriptGeneric*) { if (!c.request(AnimationAction::Play)) fail("Animation queue full"); });
command<Animation>("Animation", "void stop()", [](Animation& c, asIScriptGeneric*) { c.request(AnimationAction::Stop); });
command<Animation>("Animation", "void pause()", [](Animation& c, asIScriptGeneric*) { if (!c.request(AnimationAction::Pause)) fail("Animation queue full"); });
command<Animation>("Animation", "void resume()", [](Animation& c, asIScriptGeneric*) { if (!c.request(AnimationAction::Resume)) fail("Animation queue full"); });
command<Animation>("Animation", "void crossFade(const string &in clip, float seconds)", [](Animation& c, asIScriptGeneric* g) {
    auto clip = read<std::string>(g); auto seconds = read<float>(g,1);
    if (!inRange(clip,0,0) || !inRange(seconds,0,3600)) { fail("Invalid clip/fade"); return; }
    if (!c.request(AnimationAction::CrossFade,clip,seconds)) fail("Animation queue full");
});
command<Animator>("Animator", "void play(const string &in state)", [](Animator& c, asIScriptGeneric* g) {
    auto state = read<std::string>(g);
    if (state.size()>1024 || state.find('\0')!=std::string::npos) { fail("Invalid state name"); return; }
    if (!c.request(AnimatorAction::Play,state)) fail("Animator queue full");
});
command<Animator>("Animator", "void crossFade(const string &in state, float seconds)", [](Animator& c, asIScriptGeneric* g) {
    auto state = read<std::string>(g); auto seconds = read<float>(g,1);
    if (state.size()>1024 || state.find('\0')!=std::string::npos || !inRange(seconds,0,3600)) { fail("Invalid state/fade"); return; }
    if (!c.request(AnimatorAction::CrossFade,state,seconds)) fail("Animator queue full");
});
command<Animator>("Animator", "void stop()", [](Animator& c, asIScriptGeneric*) { if (!c.request(AnimatorAction::Stop)) fail("Animator queue full"); });
command<Animator>("Animator", "void pause()", [](Animator& c, asIScriptGeneric*) { if (!c.request(AnimatorAction::Pause)) fail("Animator queue full"); });
command<Animator>("Animator", "void resume()", [](Animator& c, asIScriptGeneric*) { if (!c.request(AnimatorAction::Resume)) fail("Animator queue full"); });
command<Animator>("Animator", "void setBool(const string &in name, bool value)", [this](Animator& c, asIScriptGeneric* g) {
    if (!assets) { fail("No active asset manager"); return; } Animators::prepare(c,*assets);
    Animators::setParameter(c,read<std::string>(g),AnimatorParameterType::Bool,read<bool>(g,1)?1:0);
});
command<Animator>("Animator", "void setInt(const string &in name, int value)", [this](Animator& c, asIScriptGeneric* g) {
    if (!assets) { fail("No active asset manager"); return; } Animators::prepare(c,*assets);
    Animators::setParameter(c,read<std::string>(g),AnimatorParameterType::Int,read<int>(g,1));
});
command<Animator>("Animator", "void setFloat(const string &in name, float value)", [this](Animator& c, asIScriptGeneric* g) {
    auto value = read<float>(g,1); if (!std::isfinite(value)) { fail("Invalid parameter value"); return; }
    if (!assets) { fail("No active asset manager"); return; } Animators::prepare(c,*assets);
    Animators::setParameter(c,read<std::string>(g),AnimatorParameterType::Float,value);
});
command<ParticleSystem>("ParticleSystem", "void play()", [](ParticleSystem& c, asIScriptGeneric*) { c.play(); });
command<ParticleSystem>("ParticleSystem", "void stop()", [](ParticleSystem& c, asIScriptGeneric*) { c.stop(); });
command<ParticleSystem>("ParticleSystem", "void pause()", [](ParticleSystem& c, asIScriptGeneric*) { c.pause(); });
command<ParticleSystem>("ParticleSystem", "void resume()", [](ParticleSystem& c, asIScriptGeneric*) { c.resume(); });
command<ParticleSystem>("ParticleSystem", "void restart()", [](ParticleSystem& c, asIScriptGeneric*) { c.restart(); });
command<ParticleSystem>("ParticleSystem", "void clear()", [](ParticleSystem& c, asIScriptGeneric*) { c.clear(); });
command<ParticleSystem>("ParticleSystem", "void emit(int count)", [](ParticleSystem& c, asIScriptGeneric* g) {
    auto count = read<int>(g); if (count<0 || count>10000) { fail("Emission count must be 0..10000"); return; } c.emit(count);
});
command<Recoil>("Recoil", "void trigger(float strength = 1)", [](Recoil& c, asIScriptGeneric* g) {
    auto strength = read<float>(g); if (!inRange(strength,0,10)) { fail("Invalid recoil strength"); return; } c.trigger(strength);
});
command<Recoil>("Recoil", "void start()", [](Recoil& c, asIScriptGeneric*) { c.start(); });
command<Recoil>("Recoil", "void startSequence()", [](Recoil& c, asIScriptGeneric*) { c.startSequence(); });
command<Recoil>("Recoil", "void stop()", [](Recoil& c, asIScriptGeneric*) { c.stop(); });
command<Recoil>("Recoil", "void reset()", [](Recoil& c, asIScriptGeneric*) { c.reset(); });
command<NavMeshAgent>("NavMeshAgent", "void setDestination(const Vector3 &in destination)", [](NavMeshAgent& c, asIScriptGeneric* g) {
    auto destination = read<Vec3>(g); if (!inRange(destination,-1000000,1000000)) { fail("Invalid destination"); return; }
    c.destination = destination; c.destinationSet = true; c.requested = true; c.pathPending = true; c.stopped = false;
});
command<NavMeshAgent>("NavMeshAgent", "void resetPath()", [](NavMeshAgent& c, asIScriptGeneric*) {
    c.destinationSet = c.requested = c.hasPath = c.pathPending = false;
    c.corners.clear(); c.corner = 0; c.remainingDistance = 0; c.velocity = {}; c.status = "Idle";
});
command<Transform>("Transform", "Vector3 forward() const", [](Transform& c, asIScriptGeneric* g) { result(g,rotateVector(c.rotation,{0,0,-1})); });
command<Transform>("Transform", "Vector3 right() const", [](Transform& c, asIScriptGeneric* g) { result(g,rotateVector(c.rotation,{1,0,0})); });
command<Transform>("Transform", "Vector3 up() const", [](Transform& c, asIScriptGeneric* g) { result(g,rotateVector(c.rotation,{0,1,0})); });
command<Transform>("Transform", "void setEulerAngles(const Vector3 &in degrees)", [](Transform& c, asIScriptGeneric* g) {
    auto v = read<Vec3>(g); if (!inRange(v,-1000000,1000000)) { fail("Invalid rotation"); return; }
    c.rotation = composeRotation(axisAngle({0,1,0},radians(v.y)),composeRotation(axisAngle({1,0,0},radians(v.x)),axisAngle({0,0,1},radians(v.z))));
});
command<Collider>("Collider", "int get_shape() const property", [](Collider& c, asIScriptGeneric* g) { result(g,int(c.shape)); });
command<Collider>("Collider", "void set_shape(int value) property", [](Collider& c, asIScriptGeneric* g) {
    auto value = read<int>(g); if (value<0 || value>4) { fail("Collider shape must be 0 Box, 1 Sphere, 2 Capsule, 3 Cone or 4 Mesh"); return; } c.shape = ColliderShape(value);
});
command<Terrain>("Terrain", "int get_resolution() const property", [](Terrain& c, asIScriptGeneric* g) { result(g,c.data?c.data->resolution:0); });
command<Terrain>("Terrain", "float get_size() const property", [](Terrain& c, asIScriptGeneric* g) { result(g,c.data?c.data->size:0.f); });
command<Terrain>("Terrain", "float getHeight(int x, int z) const", [](Terrain& c, asIScriptGeneric* g) {
    auto x = read<int>(g), z = read<int>(g,1);
    if (!c.data || x<0 || z<0 || x>=c.data->resolution || z>=c.data->resolution) { fail("Terrain grid coordinates out of bounds"); return; }
    auto index = std::size_t(z)*c.data->resolution+x;
    if (index>=c.data->heights.size()) { fail("Terrain data unavailable"); return; }
    result(g,c.data->heights[index]);
});
// Expose curve points through bounded methods, never a native std::vector pointer.
command<River>("River", "int pointCount() const", [](River& c, asIScriptGeneric* g) { result(g,int(c.points.size())); });
command<River>("River", "Vector3 getPoint(int index) const", [](River& c, asIScriptGeneric* g) {
    auto i=read<int>(g); if (i<0 || std::size_t(i)>=c.points.size()) { fail("River point out of range"); return; } result(g,c.points[i]);
});
command<River>("River", "void setPoint(int index, const Vector3 &in point)", [](River& c, asIScriptGeneric* g) {
    auto i=read<int>(g); auto p=read<Vec3>(g,1);
    if (i<0 || std::size_t(i)>=c.points.size() || !inRange(p,-100000,100000)) { fail("Invalid river point"); return; } c.points[i]=p;
});
method("GameObject", "GameObject@ getParent() const", [](asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject());
    Entity parent = o->alive() ? ::getParent(*o->world,o->entity) : Entity{};
    g->SetReturnAddress(o->alive() && o->world->alive(parent) ? new Object{1,o->world,parent} : nullptr);
});
method("GameObject", "int childCount() const", [](asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject()); int count=0;
    if (o->alive()) o->world->each<Parent>([&](Entity, const Parent& p) { if (p.entity==o->entity) ++count; });
    result(g,count);
});
method("GameObject", "GameObject@ getChild(int index) const", [](asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject()); int index=read<int>(g); Entity child{};
    if (o->alive() && index>=0) o->world->each<Parent>([&](Entity entity, const Parent& p) { if (p.entity==o->entity && index--==0) child=entity; });
    g->SetReturnAddress(o->alive() && o->world->alive(child) ? new Object{1,o->world,child} : nullptr);
});
reference<Camera>("Camera", "Target", &Camera::targetEntity);
reference<TPSCamera>("TPSCamera", "Target", &TPSCamera::target);
reference<BoneAttachment>("BoneAttachment", "Source", &BoneAttachment::source);
method("GameObject", "bool isActive() const", [](asIScriptGeneric* g) {
    auto* o=static_cast<Object*>(g->GetObject()); result(g,o->alive() && ::isActive(*o->world,o->entity));
});
method("GameObject", "int getLayer() const", [](asIScriptGeneric* g) {
    auto* o=static_cast<Object*>(g->GetObject()); int layer=0;
    if (o->alive()) if (auto* c=o->world->tryGet<ObjectLayer>(o->entity)) layer=c->value;
    result(g,layer);
});
method("GameObject", "void setLayer(int layer)", [](asIScriptGeneric* g) {
    auto* o=static_cast<Object*>(g->GetObject()); int layer=read<int>(g);
    if (layer<0 || layer>31) { fail("Layer index must be 0..31"); return; }
    if (!o->alive()) { fail("Destroyed GameObject"); return; }
    o->world->add(o->entity,ObjectLayer{layer});
});
