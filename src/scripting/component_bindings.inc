// Included inside angel_runtime.cpp's private namespace. No native component
// addresses escape: every operation re-resolves entity generation and pool storage.
struct ComponentHandle {
    unsigned references = 1;
    World* world;
    Entity entity;
    bool (*contains)(World&, Entity);
    bool alive() const { return world && world->alive(entity) && contains(*world, entity); }
    template<class T> T* get() const {
        if (alive()) return world->tryGet<T>(entity);
        fail("Component owner was destroyed or component was removed");
        return nullptr;
    }
};
struct ComponentBindings {
    struct Operation {
        std::function<void(asIScriptGeneric*)> invoke;
    };
    std::vector<std::unique_ptr<Operation>> operations;
    std::map<std::string, bool (*)(World&, Entity)> componentTypes;
    std::function<bool()> allowMutation;
    asIScriptEngine* engine = nullptr;
    const AssetManager* assets = nullptr;
    static void dispatch(asIScriptGeneric* g) {
        auto* operation = static_cast<Operation*>(g->GetFunction()->GetUserData());
        try { operation->invoke(g); }
        catch (const std::exception& error) { fail(error.what()); }
    }
    template<class F> void method(const char* type, const std::string& declaration, F function) {
        auto operation = std::make_unique<Operation>();
        operation->invoke = std::move(function);
        int id = engine->RegisterObjectMethod(type, declaration.c_str(), asFUNCTION(dispatch), asCALL_GENERIC);
        if (id < 0) {
            throw std::runtime_error(std::string(type) + "::" + declaration +
                                     ": registration failed " + std::to_string(id));
        }
        engine->GetFunctionById(id)->SetUserData(operation.get());
        operations.push_back(std::move(operation));
    }
    template<class F> void global(const std::string& declaration,F function) {
        auto operation=std::make_unique<Operation>(); operation->invoke=std::move(function);
        int id=engine->RegisterGlobalFunction(declaration.c_str(),asFUNCTION(dispatch),asCALL_GENERIC);
        if (id < 0) {
            throw std::runtime_error(std::string(engine->GetDefaultNamespace()) + "::" +
                                     declaration + ": registration failed " + std::to_string(id));
        }
        engine->GetFunctionById(id)->SetUserData(operation.get());
        operations.push_back(std::move(operation));
    }
    template<class T> static bool contains(World& w, Entity e) { return w.has<T>(e); }
    template<class T> void type(const char* name) {
        componentTypes[name] = contains<T>;
        checked(engine->RegisterObjectType(name, 0, asOBJ_REF));
        checked(engine->RegisterObjectBehaviour(name, asBEHAVE_ADDREF, "void f()",
            asFUNCTION(handleAddRef), asCALL_GENERIC));
        checked(engine->RegisterObjectBehaviour(name, asBEHAVE_RELEASE, "void f()",
            asFUNCTION(handleRelease), asCALL_GENERIC));
        method(name, "bool isValid() const", [](asIScriptGeneric* g) {
            g->SetReturnByte(static_cast<ComponentHandle*>(g->GetObject())->alive());
        });
        method(name, "GameObject@ getOwner() const", [](asIScriptGeneric* g) {
            auto* h = static_cast<ComponentHandle*>(g->GetObject());
            g->SetReturnAddress(h->alive() ? new Object{1, h->world, h->entity} : nullptr);
        });
        method("GameObject", "bool GetComponent(" + std::string(name) + "@ &out component) const", [](asIScriptGeneric* g) {
            auto* owner = static_cast<Object*>(g->GetObject());
            auto** output = static_cast<ComponentHandle**>(g->GetArgAddress(0));
            const bool found = owner->alive() && owner->world->has<T>(owner->entity);
            // &out is a VM-managed temporary handle: transfer one owned reference.
            // Never release the caller's old handle here; the VM replaces it.
            *output = found ? new ComponentHandle{1, owner->world, owner->entity, contains<T>} : nullptr;
            g->SetReturnByte(found);
        });
        method("GameObject",
               "bool AddComponent(" + std::string(name) + "@ &out component)",
               [this](asIScriptGeneric* g) {
                   auto* owner = static_cast<Object*>(g->GetObject());
                   auto** output = static_cast<ComponentHandle**>(g->GetArgAddress(0));
                   *output = nullptr;
                   if (!allowMutation || !allowMutation()) {
                       return;
                   }
                   if (!owner->alive()) {
                       fail("Destroyed GameObject");
                       return;
                   }
                   if (!owner->world->has<T>(owner->entity)) {
                       owner->world->add(owner->entity, T{});
                   }
                   *output = new ComponentHandle{1, owner->world, owner->entity, contains<T>};
                   g->SetReturnByte(true);
               });
        method("GameObject",
               "bool RemoveComponent(" + std::string(name) + "@ component)",
               [this](asIScriptGeneric* g) {
                   auto* owner = static_cast<Object*>(g->GetObject());
                   auto* component = static_cast<ComponentHandle*>(g->GetArgObject(0));
                   if (!allowMutation || !allowMutation()) {
                       return;
                   }
                   if (!owner->alive() || !component || component->world != owner->world ||
                       component->entity != owner->entity || !component->alive()) {
                       g->SetReturnByte(false);
                       return;
                   }
                   if constexpr (std::is_same_v<T, AudioSource>) {
                       if (auto* audio = owner->world->tryGet<AudioSource>(owner->entity)) {
                           audio->stop();
                       }
                   }
                   owner->world->remove<T>(owner->entity);
                   g->SetReturnByte(true);
               });
    }
    static void handleAddRef(asIScriptGeneric* g) { ++static_cast<ComponentHandle*>(g->GetObject())->references; }
    static void handleRelease(asIScriptGeneric* g) {
        auto* h = static_cast<ComponentHandle*>(g->GetObject());
        if (!--h->references) delete h;
    }
    template<class T> static T read(asIScriptGeneric* g, unsigned index = 0) {
        if constexpr (std::is_same_v<T, bool>) return g->GetArgByte(index) != 0;
        else if constexpr (std::is_same_v<T, float>) return g->GetArgFloat(index);
        else if constexpr (std::is_same_v<T, int>) return static_cast<int>(g->GetArgDWord(index));
        else if constexpr (std::is_same_v<T, unsigned>) return g->GetArgDWord(index);
        else return *static_cast<T*>(g->GetArgObject(index));
    }
    template<class T> static void result(asIScriptGeneric* g, const T& value) {
        if constexpr (std::is_same_v<T, bool>) g->SetReturnByte(value);
        else if constexpr (std::is_same_v<T, float>) g->SetReturnFloat(value);
        else if constexpr (std::is_integral_v<T>) g->SetReturnDWord(value);
        else g->SetReturnObject(const_cast<T*>(&value));
    }
    template<class T> static bool inRange(const T& value, double lo, double hi) {
        if constexpr (std::is_same_v<T, Vec3>)
            return inRange(value.x,lo,hi) && inRange(value.y,lo,hi) && inRange(value.z,lo,hi);
        else if constexpr (std::is_same_v<T, std::string>)
            return value.size() <= 4096 && materialPathValid(value) && value.find(':') == std::string::npos && value.find('\\') == std::string::npos;
        else return std::isfinite(double(value)) && double(value) >= lo && double(value) <= hi;
    }
    template<class T> static bool validComponent(const T& c) {
        if constexpr (std::is_base_of_v<LightSettings,T>) return validLight(c);
        else if constexpr (std::is_same_v<T,Fog>) return Fogs::valid(c);
        else if constexpr (std::is_same_v<T,Skybox>) return validSkybox(c);
        else if constexpr (std::is_same_v<T,CloudSystem> || std::is_base_of_v<River,T>) return Environment::valid(c);
        else if constexpr (std::is_same_v<T,CameraEffects>) return CameraFx::valid(c);
        else if constexpr (std::is_same_v<T,Vehicle>) return Vehicles::valid(c);
        else if constexpr (std::is_same_v<T,Camera>) return c.nearClip < c.farClip;
        else if constexpr (std::is_same_v<T,TPSCamera>) return c.minDistance <= c.maxDistance && c.minPitch <= c.maxPitch;
        else if constexpr (std::is_same_v<T,ParticleSystem>) return c.lifetimeMin <= c.lifetimeMax && c.speedMin <= c.speedMax && c.sizeMin <= c.sizeMax && c.rotationMin <= c.rotationMax;
        else return true;
    }
    template<class T, class B, class V> void field(const char* name, const char* scriptType,
        const char* key, V B::* member, double lo = -1000000, double hi = 1000000, bool writable = true) {
        method(name, std::string(scriptType) + " get_" + key + "() const property", [member](asIScriptGeneric* g) {
            auto* c = static_cast<ComponentHandle*>(g->GetObject())->get<T>();
            result<V>(g, c ? c->*member : V{});
        });
        if (!writable) return;
        const bool object = std::is_same_v<V, Vec3> || std::is_same_v<V, std::string>;
        method(name, "void set_" + std::string(key) + "(" + (object ? "const " : "") + scriptType +
            (object ? " &in" : "") + ") property", [member,lo,hi,property=std::string(key)](asIScriptGeneric* g) {
                auto value = read<V>(g);
                if (!inRange(value,lo,hi)) { fail("Component property is outside its supported range or asset path is invalid"); return; }
                auto* c = static_cast<ComponentHandle*>(g->GetObject())->get<T>();
                if (c) {
                    auto old = c->*member;
                    if (old == value) return;
                    c->*member = std::move(value);
                    if (!validComponent(*c)) {
                        c->*member = std::move(old);
                        fail("Property edit violates native component constraints; no change applied");
                        return;
                    }
                    if constexpr (std::is_base_of_v<LightSettings,T>) {
                        if (!c->bake.empty()) {
                            auto* h=static_cast<ComponentHandle*>(g->GetObject());
                            const auto bake=c->bake;
                            h->world->each<MeshRenderer>([&](Entity,MeshRenderer& mesh) {
                                auto manifest=(std::filesystem::path(mesh.lightmap).parent_path()/"bake.json").generic_string();
                                if (!mesh.lightmap.empty() && (bake=="@legacy" || bake==manifest)) { mesh.lightmap.clear(); mesh.lightmapGrid=0; }
                            });
                            c->bake.clear();
                        }
                    }
                    if constexpr (std::is_same_v<T,MeshRenderer>) {
                        if (property=="color") { c->materialValues.color=c->color; c->materialOverrides|=MaterialColor; }
                        if (property=="specular") { c->materialValues.specular=c->specular; c->materialOverrides|=MaterialSpecular; }
                        if (property=="material") c->materialOverrides=0;
                    }
                }
            });
    }
    template<class T, class F> void command(const char* name, const char* declaration, F fn) {
        method(name, declaration, [fn](asIScriptGeneric* g) {
            if (auto* c = static_cast<ComponentHandle*>(g->GetObject())->get<T>()) fn(*c,g);
        });
    }
    template<class T> void reference(const char* typeName, const char* suffix, Entity T::* member) {
        method(typeName,std::string("GameObject@ get")+suffix+"() const",[member](asIScriptGeneric* g) {
            auto* h=static_cast<ComponentHandle*>(g->GetObject());
            auto* c=h->get<T>(); Entity entity=c ? c->*member : Entity{};
            g->SetReturnAddress(c && h->world->alive(entity) ? new Object{1,h->world,entity} : nullptr);
        });
        method(typeName,std::string("void set")+suffix+"(GameObject@ object)",[member](asIScriptGeneric* g) {
            auto* h=static_cast<ComponentHandle*>(g->GetObject());
            auto* target=static_cast<Object*>(g->GetArgObject(0));
            if (target && (!target->alive() || target->world!=h->world)) { fail("Reference must be a live object in the same world"); return; }
            if (auto* c=h->get<T>()) c->*member=target ? target->entity : Entity{};
        });
    }
    void bind(asIScriptEngine* e);
};

void ComponentBindings::bind(asIScriptEngine* e) {
    engine = e;
#include "component_registration.inc"
#include "component_commands.inc"
}
