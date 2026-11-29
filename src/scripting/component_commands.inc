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

// Lua-era convenience methods, operating on the same validated live components.
command<Transform>("Transform", "Vector3 backward() const", [](Transform& c, asIScriptGeneric* g) {
    result(g, rotateVector(c.rotation, {0, 0, 1}));
});
command<Transform>("Transform", "Vector3 left() const", [](Transform& c, asIScriptGeneric* g) {
    result(g, rotateVector(c.rotation, {-1, 0, 0}));
});
command<Transform>("Transform", "Vector3 down() const", [](Transform& c, asIScriptGeneric* g) {
    result(g, rotateVector(c.rotation, {0, -1, 0}));
});
command<RigidBody>("RigidBody",
                   "Vector3 getVelocity() const",
                   [](RigidBody& c, asIScriptGeneric* g) { result(g, c.linearVelocity); });
command<RigidBody>("RigidBody",
                   "void setVelocity(const Vector3 &in value)",
                   [](RigidBody& c, asIScriptGeneric* g) {
                       auto v = read<Vec3>(g);
                       if (!inRange(v, -1000000, 1000000)) {
                           fail("Invalid velocity");
                           return;
                       }
                       c.linearVelocity = v;
                   });
command<RigidBody>("RigidBody",
                   "void addVelocity(const Vector3 &in value)",
                   [](RigidBody& c, asIScriptGeneric* g) {
                       auto v = read<Vec3>(g), sum = c.linearVelocity + v;
                       if (!inRange(v, -1000000, 1000000) || !inRange(sum, -1000000, 1000000)) {
                           fail("Invalid velocity");
                           return;
                       }
                       c.linearVelocity = sum;
                   });
command<CharacterController>("CharacterController",
                             "void sprint(bool enabled = true)",
                             [](CharacterController& c, asIScriptGeneric* g) {
                                 c.sprintRequested = read<bool>(g);
                             });
command<AudioListener>("AudioListener", "void pause()", [](AudioListener& c, asIScriptGeneric*) {
    c.enabled = false;
});
command<AudioListener>("AudioListener", "void start()", [](AudioListener& c, asIScriptGeneric*) {
    c.enabled = true;
});

command<NavMeshAgent>("NavMeshAgent", "void stop()", [](NavMeshAgent& c, asIScriptGeneric*) {
    c.stopped = true;
    c.velocity = {};
});
command<NavMeshAgent>("NavMeshAgent", "void start()", [](NavMeshAgent& c, asIScriptGeneric*) {
    c.stopped = false;
});
command<NavMeshAgent>("NavMeshAgent",
                      "void setSpeed(float speed)",
                      [](NavMeshAgent& c, asIScriptGeneric* g) {
                          auto value = read<float>(g);
                          if (!inRange(value, 0, 100)) {
                              fail("Invalid navigation speed");
                              return;
                          }
                          c.speed = value;
                      });
command<NavMeshAgent>("NavMeshAgent",
                      "void setHeightOffset(float height)",
                      [](NavMeshAgent& c, asIScriptGeneric* g) {
                          auto value = read<float>(g);
                          if (!inRange(value, -1000, 1000)) {
                              fail("Invalid navigation height");
                              return;
                          }
                          c.heightOffset = value;
                      });
method("NavMeshAgent", "float get_distance() const property", [](asIScriptGeneric* g) {
    auto* h = static_cast<ComponentHandle*>(g->GetObject());
    auto* c = h->get<NavMeshAgent>();
    const auto* t = c ? h->world->tryGet<Transform>(h->entity) : nullptr;
    const auto delta = c && t && c->destinationSet ? c->destination - t->position : Vec3{};
    result(g, std::sqrt(dot(delta, delta)));
});

command<AudioSource>("AudioSource",
                     "float setVolume(float value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         auto v = read<float>(g);
                         if (!std::isfinite(v)) {
                             fail("Invalid volume");
                             return;
                         }
                         result(g, c.setVolume(v));
                     });
command<AudioSource>("AudioSource",
                     "float setPitch(float value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         auto v = read<float>(g);
                         if (!std::isfinite(v)) {
                             fail("Invalid pitch");
                             return;
                         }
                         result(g, c.setPitch(v));
                     });
command<AudioSource>("AudioSource",
                     "float setPan(float value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         auto v = read<float>(g);
                         if (!std::isfinite(v)) {
                             fail("Invalid pan");
                             return;
                         }
                         result(g, c.setPan(v));
                     });
command<AudioSource>("AudioSource",
                     "float setDistance(float value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         auto v = read<float>(g);
                         if (!std::isfinite(v)) {
                             fail("Invalid distance");
                             return;
                         }
                         result(g, c.setDistance(v));
                     });
command<AudioSource>("AudioSource",
                     "float setSpatialBlend(float value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         auto v = read<float>(g);
                         if (!std::isfinite(v)) {
                             fail("Invalid blend");
                             return;
                         }
                         result(g, c.spatialBlend(v));
                     });
command<AudioSource>("AudioSource",
                     "float spatialBlend(float value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         auto v = read<float>(g);
                         if (!std::isfinite(v)) {
                             fail("Invalid blend");
                             return;
                         }
                         result(g, c.spatialBlend(v));
                     });
command<AudioSource>("AudioSource",
                     "bool setLooping(bool value)",
                     [](AudioSource& c, asIScriptGeneric* g) {
                         result(g, c.setLooping(read<bool>(g)));
                     });
command<AudioSource>("AudioSource", "void mute()", [](AudioSource& c, asIScriptGeneric*) {
    c.mute();
});
command<AudioSource>("AudioSource", "void unmute()", [](AudioSource& c, asIScriptGeneric*) {
    c.unmute();
});
command<Animation>("Animation", "void reset()", [](Animation& c, asIScriptGeneric*) {
    if (!c.request(AnimationAction::Reset)) {
        fail("Animation queue full");
    }
});
command<Animation>(
    "Animation", "void playClip(const string &in path)", [](Animation& c, asIScriptGeneric* g) {
        auto path = read<std::string>(g);
        if (!inRange(path, 0, 0) || std::filesystem::path(path).extension() != ".leanim") {
            fail("Expected .leanim asset");
            return;
        }
        if (!c.request(AnimationAction::PlayClip, path)) {
            fail("Animation queue full");
        }
    });
command<FPSCamera>("FPSCamera",
                   "void setIsFreecam(bool value)",
                   [](FPSCamera& c, asIScriptGeneric* g) { c.isFreecam = read<bool>(g); });
command<FPSCamera>("FPSCamera", "bool getIsFreecam() const", [](FPSCamera& c, asIScriptGeneric* g) {
    result(g, c.isFreecam);
});
method("FPSCamera",
       "void linkToCharacter(CharacterController@ controller, const Vector3 &in offset)",
       [](asIScriptGeneric* g) {
           auto* h = static_cast<ComponentHandle*>(g->GetObject());
           auto* target = static_cast<ComponentHandle*>(g->GetArgObject(0));
           if (!h->get<FPSCamera>()) {
               return;
           }
           auto offset = read<Vec3>(g, 1);
           if (!target || !target->alive() || target->world != h->world ||
               !target->world->has<CharacterController>(target->entity) ||
               !inRange(offset, -1000000, 1000000)) {
               fail("Invalid character link");
               return;
           }
           if (!setParent(*h->world, h->entity, target->entity)) {
               fail("Invalid character parent");
               return;
           }
           auto local = localTransform(*h->world, h->entity);
           local.position = offset;
           setLocalTransform(*h->world, h->entity, local);
       });
command<RigidBody>("RigidBody", "void stop()", [](RigidBody& c, asIScriptGeneric*) {
    c.linearVelocity = c.angularVelocity = c.force = c.impulse = {};
});
method("RigidBody", "void movePosition(const Vector3 &in position)", [](asIScriptGeneric* g) {
    auto* h = static_cast<ComponentHandle*>(g->GetObject());
    if (!h->get<RigidBody>()) {
        return;
    }
    auto v = read<Vec3>(g);
    auto* t = h->world->tryGet<Transform>(h->entity);
    if (!t || !inRange(v, -1000000, 1000000)) {
        fail("Invalid body position");
        return;
    }
    t->position = v;
});
method("RigidBody", "void moveRotation(const Vector3 &in degrees)", [](asIScriptGeneric* g) {
    auto* h = static_cast<ComponentHandle*>(g->GetObject());
    if (!h->get<RigidBody>()) {
        return;
    }
    auto v = read<Vec3>(g);
    auto* t = h->world->tryGet<Transform>(h->entity);
    if (!t || !inRange(v, -1000000, 1000000)) {
        fail("Invalid body rotation");
        return;
    }
    t->rotation = composeRotation(
        axisAngle({0, 1, 0}, radians(v.y)),
        composeRotation(axisAngle({1, 0, 0}, radians(v.x)), axisAngle({0, 0, 1}, radians(v.z))));
});
command<MeshRenderer>("MeshRenderer",
                      "void setMaterial(const string &in path)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto path = read<std::string>(g);
                          if (!inRange(path, 0, 0) ||
                              (!path.empty() &&
                               std::filesystem::path(path).extension() != ".mat")) {
                              fail("Expected .mat asset");
                              return;
                          }
                          c.material = path;
                          c.materialOverrides = 0;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void resetMaterialOverrides()",
                      [](MeshRenderer& c, asIScriptGeneric*) { c.materialOverrides = 0; });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialColor(const Vector3 &in color)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.color = read<Vec3>(g);
                          if (!validMaterial(next)) {
                              fail("Invalid material color");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialColor;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialTexture(const string &in path)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.texture = read<std::string>(g);
                          if (!validMaterial(next)) {
                              fail("Invalid material texture");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialTexture;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialNormalMap(const string &in path)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.normalMap = read<std::string>(g);
                          if (!validMaterial(next)) {
                              fail("Invalid material normal map");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialNormal;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialShader(const string &in name)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          auto name = read<std::string>(g);
                          if (name == "Bumped Diffuse") {
                              name = "Diffuse Bumped";
                          }
                          const char* shaders[]{"Diffuse",
                                                "Diffuse Bumped",
                                                "Diffuse Transparent",
                                                "Diffuse Reflection",
                                                "Stochastic Texture Sampling"};
                          int index = 0;
                          while (index < 5 && name != shaders[index]) {
                              ++index;
                          }
                          if (index == 5) {
                              fail("Invalid material shader");
                              return;
                          }
                          next.shader = index;
                          c.materialValues = next;
                          c.materialOverrides |= MaterialShader;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialNormalStrength(float value)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.normalStrength = read<float>(g);
                          if (!validMaterial(next)) {
                              fail("Invalid normal strength");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialStrength;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialTiling(float x, float y)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.tilingX = read<float>(g);
                          next.tilingY = read<float>(g, 1);
                          if (!validMaterial(next)) {
                              fail("Invalid material tiling");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialTiling;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialAlpha(float value)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.alpha = read<float>(g);
                          if (!validMaterial(next)) {
                              fail("Invalid material alpha");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialAlpha;
                      });
command<MeshRenderer>("MeshRenderer",
                      "void setMaterialSpecular(float value)",
                      [](MeshRenderer& c, asIScriptGeneric* g) {
                          auto next = c.materialValues;
                          next.specular = read<float>(g);
                          if (!validMaterial(next)) {
                              fail("Invalid material specular");
                              return;
                          }
                          c.materialValues = next;
                          c.materialOverrides |= MaterialSpecular;
                      });
command<Skybox>("Skybox",
                "void setType(const string &in type)",
                [](Skybox& c, asIScriptGeneric* g) {
                    auto v = read<std::string>(g);
                    if (v != "HDR" && v != "Cubemap" && v != "Textures") {
                        fail("Invalid skybox type");
                        return;
                    }
                    c.type = v == "HDR" ? 1 : 0;
                });
command<Skybox>("Skybox", "void setHDR(const string &in path)", [](Skybox& c, asIScriptGeneric* g) {
    auto next = c;
    next.hdr = read<std::string>(g);
    next.type = 1;
    if (!validSkybox(next)) {
        fail("Invalid HDR path");
        return;
    }
    c = next;
});
command<Skybox>("Skybox",
                "void setCubemap(const string &in path)",
                [](Skybox& c, asIScriptGeneric* g) {
                    auto next = c;
                    next.cubemap = read<std::string>(g);
                    next.type = 0;
                    if (!validSkybox(next)) {
                        fail("Invalid cubemap path");
                        return;
                    }
                    c = next;
                });
command<Skybox>("Skybox",
                "void setFace(const string &in face, const string &in path)",
                [](Skybox& c, asIScriptGeneric* g) {
                    auto next = c;
                    auto face = read<std::string>(g);
                    auto path = read<std::string>(g, 1);
                    std::string* selected = face == "right"    ? &next.right
                                            : face == "left"   ? &next.left
                                            : face == "top"    ? &next.top
                                            : face == "bottom" ? &next.bottom
                                            : face == "front"  ? &next.front
                                            : face == "back"   ? &next.back
                                                               : nullptr;
                    if (!selected) {
                        fail("Invalid cubemap face");
                        return;
                    }
                    *selected = path;
                    if (!validSkybox(next)) {
                        fail("Invalid face path");
                        return;
                    }
                    c = next;
                });
command<Skybox>(
    "Skybox",
    "void setTextures(const string &in right, const string &in left, const string &in top, const string &in bottom, const string &in front, const string &in back)",
    [](Skybox& c, asIScriptGeneric* g) {
        auto next = c;
        int i = 0;
        for (auto* path :
             {&next.right, &next.left, &next.top, &next.bottom, &next.front, &next.back}) {
            *path = read<std::string>(g, i++);
        }
        if (!validSkybox(next)) {
            fail("Invalid skybox textures");
            return;
        }
        c = next;
    });

command<Transform>("Transform",
                   "Quaternion get_rotation() const property",
                   [](Transform& c, asIScriptGeneric* g) { result(g, c.rotation); });
command<Transform>("Transform",
                   "void set_rotation(const Quaternion &in rotation) property",
                   [](Transform& c, asIScriptGeneric* g) {
                       auto q = read<Quat>(g);
                       const float length = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
                       if (!std::isfinite(length) || length < 1e-12f) {
                           fail("Invalid quaternion");
                           return;
                       }
                       c.rotation = normalize(q);
                   });
method("RigidBody", "void moveRotation(const Quaternion &in rotation)", [](asIScriptGeneric* g) {
    auto* h = static_cast<ComponentHandle*>(g->GetObject());
    if (!h->get<RigidBody>()) {
        return;
    }
    auto q = read<Quat>(g);
    auto* t = h->world->tryGet<Transform>(h->entity);
    const float length = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!t || !std::isfinite(length) || length < 1e-12f) {
        fail("Invalid body quaternion");
        return;
    }
    t->rotation = normalize(q);
});
