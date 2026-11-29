std::mt19937_64 randomEngine{std::random_device{}()};
void bindParity() {
    using B = ComponentBindings;
    for (const char* ns : {"", "Random"}) {
        checked(engine->SetDefaultNamespace(ns));
        components.global(
            "float randomFloat(float minimum, float maximum)", [this](asIScriptGeneric* g) {
                auto a = B::read<float>(g), b = B::read<float>(g, 1);
                if (!std::isfinite(a) || !std::isfinite(b) || a > b) {
                    throw std::runtime_error("Invalid random range");
                }
                B::result(g, float(std::uniform_real_distribution<double>(a, b)(randomEngine)));
            });
        components.global("int randomInt(int minimum, int maximum)", [this](asIScriptGeneric* g) {
            auto a = B::read<int>(g), b = B::read<int>(g, 1);
            if (a > b) {
                throw std::runtime_error("Invalid random range");
            }
            B::result(g, std::uniform_int_distribution<int>(a, b)(randomEngine));
        });
        components.global("bool randomBool()", [this](asIScriptGeneric* g) {
            B::result(g, std::uniform_int_distribution<int>(0, 1)(randomEngine) != 0);
        });
        components.global("string randomString(int length)", [this](asIScriptGeneric* g) {
            auto length = B::read<int>(g);
            if (length < 0 || length > 4096) {
                throw std::runtime_error("Random string length must be 0..4096");
            }
            const char alphabet[] =
                "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
            std::string value(std::size_t(length), ' ');
            for (auto& c : value) {
                c = alphabet[std::uniform_int_distribution<int>(0, 61)(randomEngine)];
            }
            B::result(g, value);
        });
    }
    checked(engine->SetDefaultNamespace(""));
    components.global("int getTextureQuality()",
                      [](asIScriptGeneric* g) { B::result(g, TextureQuality::current()); });
    components.global("void setTextureQuality(int quality)", [this](asIScriptGeneric* g) {
        caller();
        auto quality = B::read<int>(g);
        if (quality < 0 || quality > 3) {
            throw std::runtime_error("Texture quality must be 0..3");
        }
        TextureQuality::runtime = quality;
    });
    checked(engine->SetDefaultNamespace("Levels"));
    components.global("bool unload(const string &in name = \"\")", [this](asIScriptGeneric* g) {
        if (!sceneAllowed()) {
            return;
        }
        auto name = B::read<std::string>(g);
        if (name.size() > 128 || name.find_first_of("/\\:\0", 0, 4) != std::string::npos) {
            throw std::runtime_error("Invalid level name");
        }
        if (!services.levelRequest) {
            throw std::runtime_error("Level service unavailable");
        }
        B::result(g, services.levelRequest(name, 3));
    });
    components.global("bool restart()", [this](asIScriptGeneric* g) {
        if (!sceneAllowed()) {
            return;
        }
        if (!services.levelRequest || !services.currentLevel) {
            throw std::runtime_error("Level service unavailable");
        }
        B::result(g, services.levelRequest(services.currentLevel(), 0));
    });
    checked(engine->SetDefaultNamespace("Cameras"));
    components.global("GameObject@ getActive()", [this](asIScriptGeneric* g) {
        caller();
        auto e = activeCamera(*world);
        g->SetReturnAddress(world->alive(e) ? new Object{1, world, e} : nullptr);
    });
    components.global("void setActive(GameObject@ camera)", [this](asIScriptGeneric* g) {
        caller();
        auto* o = static_cast<Object*>(g->GetArgObject(0));
        if (!o) {
            world->each<Camera>([](Entity, Camera& c) { c.active = false; });
        } else {
            if (!o->alive() || o->world != world) {
                throw std::runtime_error("Invalid camera owner");
            }
            activateCamera(*world, o->entity);
        }
    });
    components.global("GameObject@ create(const string &in name)", [this](asIScriptGeneric* g) {
        if (!sceneAllowed()) {
            return;
        }
        auto name = B::read<std::string>(g);
        if (name.size() > 1024 || name.find('\0') != std::string::npos ||
            world->entities().size() >= 10000) {
            throw std::runtime_error("Invalid camera name or scene limit");
        }
        const bool first = activeCamera(*world) == Entity{};
        auto e = world->create();
        world->add(e, Transform{});
        world->add(e, ObjectName{name});
        Camera c;
        c.active = first;
        world->add(e, c);
        g->SetReturnAddress(new Object{1, world, e});
    });
    checked(engine->SetDefaultNamespace(""));
    components.method("Camera", "void setActive()", [](asIScriptGeneric* g) {
        auto* h = static_cast<ComponentHandle*>(g->GetObject());
        if (h->get<Camera>()) {
            activateCamera(*h->world, h->entity);
        }
    });
    for (bool toScreen : {false, true}) {
        components.method("Camera",
                          toScreen ? "Vector3 worldToScreen(const Vector3 &in point) const"
                                   : "Vector3 screenToWorld(const Vector3 &in point) const",
                          [toScreen](asIScriptGeneric* g) {
                              auto* h = static_cast<ComponentHandle*>(g->GetObject());
                              auto* c = h->get<Camera>();
                              if (!c) {
                                  return;
                              }
                              auto* t = h->world->tryGet<Transform>(h->entity);
                              auto p = B::read<Vec3>(g);
                              if (!t || !B::inRange(p, -1000000, 1000000) || !validCamera(*c)) {
                                  throw std::runtime_error("Invalid camera projection");
                              }
                              B::result(g,
                                        toScreen ? cameraWorldToScreen(*t, *c, p)
                                                 : cameraScreenToWorld(*t, *c, p));
                          });
    }
    components.command<Camera>(
        "Camera",
        "void setShake(float intensity, float seconds)",
        [](Camera& c, asIScriptGeneric* g) {
            auto intensity = B::read<float>(g), seconds = B::read<float>(g, 1);
            if (!B::inRange(intensity, 0, 1000000) || !B::inRange(seconds, 0, 3600)) {
                throw std::runtime_error("Invalid shake");
            }
            c.shakeIntensity = intensity;
            c.shakeRemaining = seconds;
            c.shakePhase = 0;
        });
    components.command<Camera>("Camera",
                               "void setViewport(float x, float y, float width, float height)",
                               [](Camera& c, asIScriptGeneric* g) {
                                   auto next = c;
                                   next.viewportX = B::read<float>(g);
                                   next.viewportY = B::read<float>(g, 1);
                                   next.viewportWidth = B::read<float>(g, 2);
                                   next.viewportHeight = B::read<float>(g, 3);
                                   if (!validCamera(next)) {
                                       throw std::runtime_error("Invalid normalized viewport");
                                   }
                                   c = next;
                               });
    for (int mode = 0; mode < 3; ++mode) {
        for (bool object : {false, true}) {
            const char* names[]{"lookAt", "trackTarget", "setFollowTarget"};
            const std::string decl =
                std::string("void ") + names[mode] +
                (object ? "(GameObject@ target" : "(const Vector3 &in target") +
                (mode == 2 ? ", const Vector3 &in offset)" : ")");
            components.method("Camera", decl, [mode, object](asIScriptGeneric* g) {
                auto* h = static_cast<ComponentHandle*>(g->GetObject());
                auto* c = h->get<Camera>();
                if (!c) {
                    return;
                }
                auto* t = h->world->tryGet<Transform>(h->entity);
                if (!t) {
                    throw std::runtime_error("Camera needs Transform");
                }
                Entity entity{};
                Vec3 point{};
                if (object) {
                    auto* o = static_cast<Object*>(g->GetArgObject(0));
                    if (!o) {
                        c->tracking = c->following = false;
                        c->targetEntity = {};
                        return;
                    }
                    if (!o->alive() || o->world != h->world || o->entity == h->entity ||
                        !o->transform()) {
                        throw std::runtime_error("Invalid camera target");
                    }
                    entity = o->entity;
                    point = o->transform()->position;
                } else {
                    point = B::read<Vec3>(g);
                }
                auto offset = mode == 2 ? B::read<Vec3>(g, 1) : Vec3{};
                if (!B::inRange(point, -1000000, 1000000) ||
                    !B::inRange(offset, -1000000, 1000000) ||
                    !B::inRange(point + offset, -1000000, 1000000)) {
                    throw std::runtime_error("Invalid camera point");
                }
                c->target = point;
                c->targetEntity = entity;
                c->tracking = mode != 0;
                c->following = mode == 2;
                c->followOffset = offset;
                if (c->following) {
                    t->position = point + offset;
                }
                aimCamera(*t, point);
            });
        }
    }
    components.method(
        "Skybox", "void fadeTo(Skybox@ destination, float speed)", [](asIScriptGeneric* g) {
            auto* h = static_cast<ComponentHandle*>(g->GetObject());
            auto* target = static_cast<ComponentHandle*>(g->GetArgObject(0));
            if (!h->get<Skybox>()) {
                return;
            }
            if (!target || !target->alive() || target->world != h->world) {
                throw std::runtime_error("Invalid destination skybox");
            }
            if (const char* error =
                    beginSkyboxFade(*h->world, h->entity, target->entity, B::read<float>(g, 1))) {
                throw std::runtime_error(error);
            }
        });
    components.method("Raycast", "RayHit@ castNearest() const", [this](asIScriptGeneric* g) {
        auto* h = static_cast<ComponentHandle*>(g->GetObject());
        auto* c = h->get<Raycast>();
        if (!c) {
            return;
        }
        if (!services.componentQuery || h->world != world) {
            throw std::runtime_error("Query service unavailable");
        }
        auto hits = services.componentQuery(h->entity, *c);
        g->SetReturnAddress(hits.empty() ? nullptr : new ScriptRayHit{1, world, hits.front()});
    });
    components.method("Raycast", "array<RayHit@>@ castAll() const", [this](asIScriptGeneric* g) {
        auto* h = static_cast<ComponentHandle*>(g->GetObject());
        auto* c = h->get<Raycast>();
        if (!c) {
            return;
        }
        if (!services.componentQuery || h->world != world) {
            throw std::runtime_error("Query service unavailable");
        }
        auto hits = services.componentQuery(h->entity, *c);
        if (hits.size() > 1024) {
            hits.resize(1024);
        }
        auto* array =
            CScriptArray::Create(engine->GetTypeInfoByDecl("array<RayHit@>"), asUINT(hits.size()));
        for (asUINT i = 0; i < hits.size(); ++i) {
            auto* hit = new ScriptRayHit{1, world, hits[i]};
            array->SetValue(i, &hit);
            if (!--hit->references) {
                delete hit;
            }
        }
        g->SetReturnAddress(array);
    });
    components.command<Raycast>("Raycast",
                                "void setLayers(const array<string> &in names)",
                                [](Raycast& c, asIScriptGeneric* g) {
                                    auto* names = static_cast<CScriptArray*>(g->GetArgObject(0));
                                    if (names->GetSize() > 32) {
                                        throw std::runtime_error("At most 32 layers");
                                    }
                                    unsigned mask = 0;
                                    for (asUINT i = 0; i < names->GetSize(); ++i) {
                                        auto& name = *static_cast<std::string*>(names->At(i));
                                        auto layer = LayerSettings::find(name);
                                        if (layer < 0) {
                                            throw std::runtime_error("Unknown layer");
                                        }
                                        mask |= 1u << layer;
                                    }
                                    c.layerMask = mask;
                                });
    components.method(
        "RayHit", "GameObject@ get_gameObject() const property", [](asIScriptGeneric* g) {
            auto* h = static_cast<ScriptRayHit*>(g->GetObject());
            g->SetReturnAddress(h->world && h->world->alive(h->hit.entity)
                                    ? new Object{1, h->world, h->hit.entity}
                                    : nullptr);
        });
    components.method("RayHit", "Collider@ get_collider() const property", [](asIScriptGeneric* g) {
        auto* h = static_cast<ScriptRayHit*>(g->GetObject());
        g->SetReturnAddress(
            h->world && h->world->has<Collider>(h->hit.entity)
                ? new ComponentHandle{1, h->world, h->hit.entity, B::contains<Collider>}
                : nullptr);
    });
    components.method(
        "RayHit", "Transform@ get_transform() const property", [](asIScriptGeneric* g) {
            auto* h = static_cast<ScriptRayHit*>(g->GetObject());
            g->SetReturnAddress(
                h->world && h->world->has<Transform>(h->hit.entity)
                    ? new ComponentHandle{1, h->world, h->hit.entity, B::contains<Transform>}
                    : nullptr);
        });
    components.command<Recoil>(
        "Recoil", "void playSequence()", [](Recoil& c, asIScriptGeneric*) { c.startSequence(); });
    components.command<Recoil>(
        "Recoil",
        "void setSequence(const array<float> &in times, const array<float> &in strengths)",
        [](Recoil& c, asIScriptGeneric* g) {
            auto* times = static_cast<CScriptArray*>(g->GetArgObject(0));
            auto* strengths = static_cast<CScriptArray*>(g->GetArgObject(1));
            if (times->GetSize() > 256 || times->GetSize() != strengths->GetSize()) {
                throw std::runtime_error("Sequence arrays must have equal sizes, at most 256");
            }
            auto json = Recoils::settings(c);
            json["sequence"] = Json::array();
            for (asUINT i = 0; i < times->GetSize(); ++i) {
                json["sequence"].push_back({{"time", *static_cast<float*>(times->At(i))},
                                            {"strength", *static_cast<float*>(strengths->At(i))}});
            }
            auto validated = Recoils::parse(json);
            c.sequence = std::move(validated.sequence);
            c.stop();
        });
    checked(engine->SetDefaultNamespace("Scene"));
    components.global(
        "array<GameObject@>@ findByComponent(const string &in type)", [this](asIScriptGeneric* g) {
            caller();
            auto type = B::read<std::string>(g);
            auto it = components.componentTypes.find(type);
            if (it == components.componentTypes.end()) {
                throw std::runtime_error("Unknown component type");
            }
            auto* array = CScriptArray::Create(engine->GetTypeInfoByDecl("array<GameObject@>"));
            for (auto e : world->entities()) {
                if (!scheduled(e) && it->second(*world, e)) {
                    auto* object = new Object{1, world, e};
                    array->InsertLast(&object);
                    if (!--object->references) {
                        delete object;
                    }
                }
            }
            g->SetReturnAddress(array);
        });
    checked(engine->SetDefaultNamespace(""));
}
