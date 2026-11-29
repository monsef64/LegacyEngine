#include "scripting/angel_runtime.hpp"
#include "animation/animator_controller.hpp"
#include "core/hierarchy.hpp"
#include "project/layers.hpp"
#include "rendering/texture_quality.hpp"
#include "scene/scene_camera.hpp"
#include "scene/skybox_transition.hpp"
#include <algorithm>
#include <angelscript.h>
#include <cctype>
#include <chrono>
#include <deque>
#include <fstream>
#include <map>
#include <new>
#include <random>
#include <scriptarray.h>
#include <scriptstdstring.h>
#include <stdexcept>
#include <type_traits>

namespace {
void checked(int result) {
    if (result < 0) {
        throw std::runtime_error("AngelScript binding registration failed: " +
                                 std::to_string(result));
    }
}
void fail(const char* text) {
    if (auto* context = asGetActiveContext()) {
        context->SetException(text);
    }
}
void quaternionDefault(asIScriptGeneric* g) {
    new (g->GetObject()) Quat{};
}
void quaternionCopy(asIScriptGeneric* g) {
    new (g->GetObject()) Quat(*static_cast<Quat*>(g->GetArgObject(0)));
}
void quaternionConstruct(asIScriptGeneric* g) {
    new (g->GetObject())
        Quat{g->GetArgFloat(0), g->GetArgFloat(1), g->GetArgFloat(2), g->GetArgFloat(3)};
}
struct Object {
    unsigned references = 1;
    World* world;
    Entity entity;
    bool alive() const {
        return world && world->alive(entity);
    }
    Transform* transform() const {
        if (alive()) {
            if (auto* t = world->tryGet<Transform>(entity)) {
                return t;
            }
        }
        fail("GameObject is destroyed or has no Transform");
        return nullptr;
    }
};
bool valid(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z) &&
           std::abs(v.x) <= 1e6f && std::abs(v.y) <= 1e6f && std::abs(v.z) <= 1e6f;
}
void vectorDefault(asIScriptGeneric* g) {
    new (g->GetObject()) Vec3{};
}
void vectorCopy(asIScriptGeneric* g) {
    new (g->GetObject()) Vec3(*static_cast<Vec3*>(g->GetArgObject(0)));
}
void vectorConstruct(asIScriptGeneric* g) {
    new (g->GetObject()) Vec3{g->GetArgFloat(0), g->GetArgFloat(1), g->GetArgFloat(2)};
}
void vectorAdd(asIScriptGeneric* g) {
    auto v = *static_cast<Vec3*>(g->GetObject()) + *static_cast<Vec3*>(g->GetArgObject(0));
    g->SetReturnObject(&v);
}
void vectorSub(asIScriptGeneric* g) {
    auto v = *static_cast<Vec3*>(g->GetObject()) - *static_cast<Vec3*>(g->GetArgObject(0));
    g->SetReturnObject(&v);
}
void vectorMul(asIScriptGeneric* g) {
    auto v = *static_cast<Vec3*>(g->GetObject()) * g->GetArgFloat(0);
    g->SetReturnObject(&v);
}
void vectorLength(asIScriptGeneric* g) {
    const auto v = *static_cast<Vec3*>(g->GetObject());
    g->SetReturnFloat(std::sqrt(dot(v, v)));
}
void vectorNormal(asIScriptGeneric* g) {
    auto v = normalize(*static_cast<Vec3*>(g->GetObject()));
    g->SetReturnObject(&v);
}
void addRef(asIScriptGeneric* g) {
    ++static_cast<Object*>(g->GetObject())->references;
}
void release(asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject());
    if (!--o->references) {
        delete o;
    }
}
void alive(asIScriptGeneric* g) {
    g->SetReturnByte(static_cast<Object*>(g->GetObject())->alive());
}
void getPosition(asIScriptGeneric* g) {
    Vec3 v{};
    if (auto* t = static_cast<Object*>(g->GetObject())->transform()) {
        v = t->position;
    }
    g->SetReturnObject(&v);
}
void setPosition(asIScriptGeneric* g) {
    auto v = *static_cast<Vec3*>(g->GetArgObject(0));
    if (!valid(v)) {
        fail("Invalid position");
        return;
    }
    if (auto* t = static_cast<Object*>(g->GetObject())->transform()) {
        t->position = v;
    }
}
void getScale(asIScriptGeneric* g) {
    Vec3 v{};
    if (auto* t = static_cast<Object*>(g->GetObject())->transform()) {
        v = t->scale;
    }
    g->SetReturnObject(&v);
}
void setScale(asIScriptGeneric* g) {
    auto v = *static_cast<Vec3*>(g->GetArgObject(0));
    if (!valid(v)) {
        fail("Invalid scale");
        return;
    }
    if (auto* t = static_cast<Object*>(g->GetObject())->transform()) {
        t->scale = v;
    }
}
void translate(asIScriptGeneric* g) {
    auto* t = static_cast<Object*>(g->GetObject())->transform();
    if (!t) {
        return;
    }
    auto v = t->position + Vec3{g->GetArgFloat(0), g->GetArgFloat(1), g->GetArgFloat(2)};
    if (!valid(v)) {
        fail("Invalid translation");
        return;
    }
    t->position = v;
}
void rotate(asIScriptGeneric* g) {
    Vec3 v{g->GetArgFloat(0), g->GetArgFloat(1), g->GetArgFloat(2)};
    if (!valid(v)) {
        fail("Invalid rotation");
        return;
    }
    if (auto* t = static_cast<Object*>(g->GetObject())->transform()) {
        auto delta = composeRotation(axisAngle({0, 1, 0}, radians(v.y)),
                                     composeRotation(axisAngle({1, 0, 0}, radians(v.x)),
                                                     axisAngle({0, 0, 1}, radians(v.z))));
        t->rotation = composeRotation(t->rotation, delta);
    }
}
void getName(asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject());
    std::string name;
    if (o->alive()) {
        if (auto* n = o->world->tryGet<ObjectName>(o->entity)) {
            name = n->value;
        }
    } else {
        fail("GameObject is destroyed");
    }
    g->SetReturnObject(&name);
}
void setName(asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject());
    const auto& name = *static_cast<std::string*>(g->GetArgObject(0));
    if (name.size() > 1024 || name.find('\0') != name.npos) {
        fail("Invalid object name");
        return;
    }
    if (o->alive()) {
        o->world->add(o->entity, ObjectName{name});
    } else {
        fail("GameObject is destroyed");
    }
}
void setActive(asIScriptGeneric* g) {
    auto* o = static_cast<Object*>(g->GetObject());
    if (o->alive()) {
        setObjectActive(*o->world, o->entity, g->GetArgByte(0) != 0);
    } else {
        fail("GameObject is destroyed");
    }
}
struct Budget {
    unsigned lines = 0;
    std::chrono::steady_clock::time_point deadline;
};
void lineCallback(asIScriptContext* context, void* data) {
    auto& b = *static_cast<Budget*>(data);
    if (++b.lines > 100000 || std::chrono::steady_clock::now() > b.deadline) {
        context->Abort();
    }
}
struct ScriptRayHit {
    unsigned references=1;
    World* world=nullptr;
    RayHit hit;
    static void addRef(asIScriptGeneric* g) { ++static_cast<ScriptRayHit*>(g->GetObject())->references; }
    static void release(asIScriptGeneric* g) { auto* h=static_cast<ScriptRayHit*>(g->GetObject()); if (!--h->references) delete h; }
};
#include "component_bindings.inc"
} // namespace

struct AngelRuntime::Impl {
    asIScriptEngine* engine = nullptr;
    ComponentBindings components;
    ScriptServices services;
    std::vector<Entity> pendingDestroy;
    bool stopping=false;
    unsigned sceneCommands=0;
    World* world = nullptr;
    const AssetManager* assets = nullptr;
    std::function<void(const std::string&)> logger;
    std::function<bool(const std::string&, int)> inputQuery;
    std::function<bool(bool)> mouseLock;
    struct Entry {
        Entity entity;
        std::string path, moduleName;
        asIScriptModule* module = nullptr;
        bool failed = false, started = false, destroying = false;
        std::array<unsigned,5> audioEvents{};
        std::array<unsigned,6> animationEvents{};
        std::uint64_t animationInstance=0, audioInstance=0;
        std::string navStatus;
        bool hadNavAgent = false;
    };
    std::map<std::uint64_t, Entry> entries;
    unsigned moduleId = 0, frameMessages = 0;
    bool limitReported = false;
    void log(const std::string& text) {
        if (frameMessages++ < 64 && logger) {
            logger(text.substr(0, 8192));
        }
    }
    static void message(const asSMessageInfo* info, void* data) {
        auto& self = *static_cast<Impl*>(data);
        self.log(std::string(info->section ? info->section : "AngelScript") + ":" +
                 std::to_string(info->row) + ":" + std::to_string(info->col) + ": " +
                 info->message);
    }
    static void print(asIScriptGeneric* g) {
        auto* self = static_cast<Impl*>(g->GetEngine()->GetUserData());
        self->log(*static_cast<std::string*>(g->GetArgObject(0)));
    }
    static void input(asIScriptGeneric* g) {
        auto* self = static_cast<Impl*>(g->GetEngine()->GetUserData());
        const auto& name = *static_cast<std::string*>(g->GetArgObject(0));
        const std::string_view function = g->GetFunction()->GetName();
        const int phase = function == "isButtonPressed"    ? 0
                          : function == "isButtonReleased" ? 2
                                                           : 1;
        g->SetReturnByte(name.size() <= 128 && self->inputQuery && self->inputQuery(name, phase));
    }
    static void lockMouse(asIScriptGeneric* g) {
        auto* runtime = static_cast<Impl*>(g->GetEngine()->GetUserData());
        g->SetReturnByte(runtime->mouseLock && runtime->mouseLock(g->GetArgByte(0) != 0));
    }
#include "gameplay_bindings.inc"
#include "input_bindings.inc"
#include "parity_bindings.inc"
    Impl() {
        engine = asCreateScriptEngine();
        if (!engine) {
            throw std::runtime_error("Cannot initialize AngelScript");
        }
        try {
            engine->SetUserData(this);
            checked(engine->SetMessageCallback(asFUNCTION(message), this, asCALL_CDECL));
            checked(engine->SetEngineProperty(asEP_INIT_GLOBAL_VARS_AFTER_BUILD, false));
            checked(engine->SetEngineProperty(asEP_MAX_CALL_STACK_SIZE, 128));
            RegisterStdString(engine);
            RegisterScriptArray(engine,true);
            checked(engine->SetDefaultNamespace("Input"));
            for (const char* declaration : {"bool isButtonDown(const string &in)",
                                            "bool isButtonPressed(const string &in)",
                                            "bool isButtonReleased(const string &in)"}) {
                checked(
                    engine->RegisterGlobalFunction(declaration, asFUNCTION(input), asCALL_GENERIC));
            }
            checked(engine->RegisterGlobalFunction("bool setMouseLocked(bool locked)", asFUNCTION(lockMouse), asCALL_GENERIC));
            checked(engine->SetDefaultNamespace(""));

            checked(engine->RegisterGlobalFunction(
                "void print(const string &in)", asFUNCTION(print), asCALL_GENERIC));
            checked(engine->RegisterObjectType(
                "Vector3", sizeof(Vec3), asOBJ_VALUE | asOBJ_POD | asGetTypeTraits<Vec3>()));
            checked(engine->RegisterObjectBehaviour("Vector3",
                                                    asBEHAVE_CONSTRUCT,
                                                    "void f()",
                                                    asFUNCTION(vectorDefault),
                                                    asCALL_GENERIC));
            checked(engine->RegisterObjectBehaviour("Vector3",
                                                    asBEHAVE_CONSTRUCT,
                                                    "void f(const Vector3 &in)",
                                                    asFUNCTION(vectorCopy),
                                                    asCALL_GENERIC));
            checked(engine->RegisterObjectBehaviour("Vector3",
                                                    asBEHAVE_CONSTRUCT,
                                                    "void f(float, float, float)",
                                                    asFUNCTION(vectorConstruct),
                                                    asCALL_GENERIC));
            checked(engine->RegisterObjectProperty("Vector3", "float x", asOFFSET(Vec3, x)));
            checked(engine->RegisterObjectProperty("Vector3", "float y", asOFFSET(Vec3, y)));
            checked(engine->RegisterObjectProperty("Vector3", "float z", asOFFSET(Vec3, z)));
            auto method = [&](const char* type, const char* decl, asSFuncPtr fn) {
                checked(engine->RegisterObjectMethod(type, decl, fn, asCALL_GENERIC));
            };
            method("Vector3", "Vector3 opAdd(const Vector3 &in) const", asFUNCTION(vectorAdd));
            method("Vector3", "Vector3 opSub(const Vector3 &in) const", asFUNCTION(vectorSub));
            method("Vector3", "Vector3 opMul(float) const", asFUNCTION(vectorMul));
            method("Vector3", "float length() const", asFUNCTION(vectorLength));
            method("Vector3", "Vector3 normalized() const", asFUNCTION(vectorNormal));
            checked(engine->RegisterObjectType(
                "Quaternion", sizeof(Quat), asOBJ_VALUE | asOBJ_POD | asGetTypeTraits<Quat>()));
            checked(engine->RegisterObjectBehaviour("Quaternion",
                                                    asBEHAVE_CONSTRUCT,
                                                    "void f()",
                                                    asFUNCTION(quaternionDefault),
                                                    asCALL_GENERIC));
            checked(engine->RegisterObjectBehaviour("Quaternion",
                                                    asBEHAVE_CONSTRUCT,
                                                    "void f(const Quaternion &in)",
                                                    asFUNCTION(quaternionCopy),
                                                    asCALL_GENERIC));
            checked(engine->RegisterObjectBehaviour("Quaternion",
                                                    asBEHAVE_CONSTRUCT,
                                                    "void f(float, float, float, float)",
                                                    asFUNCTION(quaternionConstruct),
                                                    asCALL_GENERIC));
            checked(engine->RegisterObjectProperty("Quaternion", "float x", asOFFSET(Quat, x)));
            checked(engine->RegisterObjectProperty("Quaternion", "float y", asOFFSET(Quat, y)));
            checked(engine->RegisterObjectProperty("Quaternion", "float z", asOFFSET(Quat, z)));
            checked(engine->RegisterObjectProperty("Quaternion", "float w", asOFFSET(Quat, w)));
            checked(engine->RegisterObjectType("GameObject", 0, asOBJ_REF));
            checked(engine->RegisterObjectBehaviour(
                "GameObject", asBEHAVE_ADDREF, "void f()", asFUNCTION(addRef), asCALL_GENERIC));
            checked(engine->RegisterObjectBehaviour(
                "GameObject", asBEHAVE_RELEASE, "void f()", asFUNCTION(release), asCALL_GENERIC));
            method("GameObject", "bool isAlive() const", asFUNCTION(alive));
            method("GameObject", "Vector3 get_position() const property", asFUNCTION(getPosition));
            method("GameObject",
                   "void set_position(const Vector3 &in) property",
                   asFUNCTION(setPosition));
            method("GameObject", "Vector3 get_scale() const property", asFUNCTION(getScale));
            method(
                "GameObject", "void set_scale(const Vector3 &in) property", asFUNCTION(setScale));
            method("GameObject", "void translate(float, float, float)", asFUNCTION(translate));
            method("GameObject", "void rotate(float, float, float)", asFUNCTION(rotate));
            method("GameObject", "string getName() const", asFUNCTION(getName));
            method("GameObject", "void setName(const string &in)", asFUNCTION(setName));
            method("GameObject", "void setActive(bool)", asFUNCTION(setActive));
            components.allowMutation = [this] { return sceneAllowed(); };
            components.bind(engine);
            bindGameplay();
            bindInput();
            bindParity();
        } catch (...) {
            engine->ShutDownAndRelease();
            engine = nullptr;
            throw;
        }
    }
    ~Impl() {
        if (engine) {
            engine->ShutDownAndRelease();
        }
    }
    unsigned callDepth=0, callbackCount=0;
    bool execute(Entry& entry,
                 asIScriptFunction* function,
                 float dt = 0,
                 Entity other = {},
                 const std::vector<std::string>* strings = nullptr) {
        if (!function || entry.failed) {
            return !entry.failed;
        }
        auto* context = engine->CreateContext();
        if (!context) {
            entry.failed = true;
            log(entry.path + ": cannot create execution context");
            return false;
        }
        int result = context->Prepare(function);
        Object* argument=nullptr;
        if (result >= 0 && strings) {
            for (asUINT i = 0; i < strings->size() && result >= 0; ++i) {
                result = context->SetArgObject(i, const_cast<std::string*>(&(*strings)[i]));
            }
        }
        if (result >= 0 && !strings && function->GetParamCount()) {
            int type=0; function->GetParam(0,&type);
            if (type==asTYPEID_FLOAT) result=context->SetArgFloat(0,dt);
            else {
                argument=new Object{1,world,other};
                result=context->SetArgObject(0,argument);
            }
        }
        if (result < 0) { context->Release(); if (argument && !--argument->references) delete argument; entry.failed=true; return false; }
        const bool success=runContext(entry,context);
        if (argument && !--argument->references) delete argument;
        return success;
    }
    bool runContext(Entry& entry,asIScriptContext* context) {
        if (++callbackCount>512) { context->Release(); if (callbackCount==513) log("Script callback limit reached (512 per tick)"); return false; }
        if (++callDepth>8) { --callDepth; context->Release(); entry.failed=true; log("Cross-script call depth exceeded (8)"); return false; }
        context->SetUserData(&entry);
        Budget budget{0, std::chrono::steady_clock::now() + std::chrono::milliseconds(10)};
        context->SetLineCallback(asFUNCTION(lineCallback), &budget, asCALL_CDECL);
        int result=context->Execute();
        --callDepth;
        if (result==asEXECUTION_SUSPENDED && waits.count(context) && suspended.size()<128) {
            suspended.push_back({entry.entity,waits[context],context,updateSequence+1}); waits.erase(context); return true;
        }
        waits.erase(context);
        if (result != asEXECUTION_FINISHED) {
            entry.failed = true;
            resetController(entry.entity);
            const char* error =
                result == asEXECUTION_EXCEPTION ? context->GetExceptionString() : nullptr;
            const int line = result == asEXECUTION_EXCEPTION ? context->GetExceptionLineNumber()
                                                             : context->GetLineNumber();
            log(entry.path + (line > 0 ? ":" + std::to_string(line) : std::string{}) + ": " +
                (error && *error ? error : "execution budget exceeded or callback aborted"));
        }
        context->Release();
        return !entry.failed;
    }
    void call(Entry& e, const char* declaration, float dt = 0) {
        if (e.module) {
            execute(e, e.module->GetFunctionByDecl(declaration), dt);
        }
    }
    void resetController(Entity entity) {
        if (world && world->alive(entity)) {
            if (auto* c = world->tryGet<CharacterController>(entity)) {
                c->movement = {}; c->sprintRequested = c->jumpRequested = false;
            }
        }
    }
    void discard(Entry& e) {
        resetController(e.entity);
        e.destroying=true;
        cancelTasks(e.entity);
        if (e.module) {
            call(e, "void Destroy()");
            resetController(e.entity);
            engine->DiscardModule(e.moduleName.c_str());
            e.module = nullptr;
        }
    }
    static void validateCallbacks(asIScriptModule* module) {
        for (asUINT i = 0; i < module->GetFunctionCount(); ++i) {
            auto* f = module->GetFunctionByIndex(i);
            std::string name = f->GetName();
            if (name == "onStart" || name == "onUpdate" || name == "onFixedUpdate" ||
                name == "onDestroy" || name == "onAwake") {
                throw std::runtime_error("Rename built-in callback " + name + " to " +
                                         name.substr(2));
            }
            if (name == "LevelLoaded" || name == "LevelFailedToLoad") {
                const asUINT count = name == "LevelLoaded" ? 1u : 2u;
                bool valid = f->GetReturnTypeId() == asTYPEID_VOID && f->GetParamCount() == count;
                for (asUINT p = 0; valid && p < count; ++p) {
                    int type = 0;
                    asDWORD flags = 0;
                    f->GetParam(p, &type, &flags);
                    valid = type == module->GetEngine()->GetTypeIdByDecl("string") &&
                            flags == asTM_NONE;
                }
                if (!valid) {
                    throw std::runtime_error("Level callbacks must take string values: " + name);
                }
            }
            const bool contact=name=="CollisionEnter" || name=="CollisionStay" || name=="CollisionExit" || name=="TriggerEnter" || name=="TriggerStay" || name=="TriggerExit";
            const bool notification =
                name == "NavMeshAgentStatusChanged" || name == "NavMeshAgentMoving" ||
                name == "NavMeshAgentArrived" || name == "NavMeshAgentBlocked" ||
                name == "NavMeshAgentUnreachable" || name == "NavMeshAgentStopped" ||
                name == "MouseEnter" || name == "MouseExit" || name == "MouseOver" ||
                name == "MouseDown" || name == "MouseUp" || name == "AudioStarted" ||
                name == "AudioFinished" || name == "AudioPaused" || name == "AudioResumed" ||
                name == "AudioStopped" || name == "AnimationFinished" ||
                name == "AnimationRestarted" || name == "AnimationStopped" ||
                name == "AnimationStarted" || name == "AnimationPaused" ||
                name == "AnimationResumed";
            if (contact || notification) {
                bool ok=f->GetReturnTypeId()==asTYPEID_VOID && f->GetParamCount()==(contact?1u:0u);
                if (ok && contact) { int type=0; asDWORD flags=0; f->GetParam(0,&type,&flags); ok=type==module->GetEngine()->GetTypeIdByDecl("GameObject@") && flags==asTM_NONE; }
                if (!ok) throw std::runtime_error("Invalid gameplay callback signature: "+name);
            }
            if (name == "Awake" || name == "Start" || name == "Destroy" || name == "Update" ||
                name == "FixedUpdate") {
                const bool delta = name == "Update" || name == "FixedUpdate";
                if (f->GetReturnTypeId() != asTYPEID_VOID ||
                    f->GetParamCount() != (delta ? 1u : 0u)) {
                    throw std::runtime_error("Invalid lifecycle callback signature: " + name);
                }
                if (delta) {
                    int type = 0;
                    asDWORD flags = 0;
                    f->GetParam(0, &type, &flags);
                    if (type != asTYPEID_FLOAT || flags != asTM_NONE) {
                        throw std::runtime_error("Callback delta must be float by value");
                    }
                }
            }
        }
    }
    void load(Entry& entry) {
        try {
            const auto file = assets->resolve(entry.path);
            if (AssetManager::extension(file) != ".as" || !std::filesystem::is_regular_file(file) ||
                std::filesystem::file_size(file) > 64 * 1024) {
                throw std::runtime_error(
                    "Expected an accessible .as asset, at most 64 KiB; re-export if missing in the player");
            }
            std::ifstream in(file, std::ios::binary);
            if (!in) {
                throw std::runtime_error("Cannot read script asset");
            }
            std::string source(64 * 1024 + 1, '\0');
            in.read(source.data(), static_cast<std::streamsize>(source.size()));
            source.resize(static_cast<std::size_t>(in.gcount()));
            if (in.bad() || source.size() > 64 * 1024) {
                throw std::runtime_error("Cannot read script within the 64 KiB limit");
            }
            entry.moduleName = "attachment_" + std::to_string(++moduleId);
            entry.module = engine->GetModule(entry.moduleName.c_str(), asGM_ALWAYS_CREATE);
            checked(entry.module->AddScriptSection("engine self", "GameObject@ self;"));
            checked(
                entry.module->AddScriptSection(entry.path.c_str(), source.data(), source.size()));
            if (entry.module->Build() < 0) {
                throw std::runtime_error("Compilation failed");
            }
            auto* context = engine->CreateContext();
            if (!context) {
                throw std::runtime_error("Cannot initialize script globals");
            }
            Budget budget{0, std::chrono::steady_clock::now() + std::chrono::milliseconds(10)};
            context->SetLineCallback(asFUNCTION(lineCallback), &budget, asCALL_CDECL);
            int result = entry.module->ResetGlobalVars(context);
            context->Release();
            if (result < 0) {
                throw std::runtime_error("Global initialization failed or exceeded its budget");
            }
            int index = entry.module->GetGlobalVarIndexByName("self");
            *static_cast<Object**>(entry.module->GetAddressOfGlobalVar(index)) =
                new Object{1, world, entry.entity};
            if (const auto* attachment=world->tryGet<AngelScript>(entry.entity)) {
                for (const auto& [name,field]:attachment->fields) {
                    int index=entry.module->GetGlobalVarIndexByName(name.c_str());
                    if (index<0 || name=="self") continue;
                    int type=0; bool constant=false; entry.module->GetGlobalVar(index,nullptr,nullptr,&type,&constant);
                    if (constant) continue;
                    std::visit([&](const auto& value) {
                        using T=std::decay_t<decltype(value)>;
                        if constexpr (std::is_same_v<T, ScriptReference>) {
                            const auto declaration = value.type + "@";
                            if (type != engine->GetTypeIdByDecl(declaration.c_str())) {
                                log(entry.path + ": ignored type-changed reference " + name);
                                return;
                            }
                            void* replacement = nullptr;
                            if (world->alive(value.entity)) {
                                if (value.type == "GameObject") {
                                    replacement = new Object{1, world, value.entity};
                                } else {
                                    auto it = components.componentTypes.find(value.type);
                                    if (it != components.componentTypes.end() &&
                                        it->second(*world, value.entity)) {
                                        replacement =
                                            new ComponentHandle{1, world, value.entity, it->second};
                                    }
                                }
                            }
                            auto** address =
                                static_cast<void**>(entry.module->GetAddressOfGlobalVar(index));
                            if (*address) {
                                engine->ReleaseScriptObject(*address,
                                                            engine->GetTypeInfoById(type));
                            }
                            *address = replacement;
                        } else {
                            int expected = 0;
                            if constexpr (std::is_same_v<T, bool>)
                                expected = asTYPEID_BOOL;
                            else if constexpr (std::is_same_v<T, int>)
                                expected = asTYPEID_INT32;
                            else if constexpr (std::is_same_v<T, float>)
                                expected = asTYPEID_FLOAT;
                            else if constexpr (std::is_same_v<T, std::string>)
                                expected = engine->GetTypeIdByDecl("string");
                            else
                                expected = engine->GetTypeIdByDecl("Vector3");
                            if (type == expected)
                                *static_cast<T*>(entry.module->GetAddressOfGlobalVar(index)) =
                                    value;
                            else
                                log(entry.path + ": ignored type-changed field " + name);
                        }
                    },field);
                }
            }
            if (auto* a = world->tryGet<NavMeshAgent>(entry.entity)) {
                entry.hadNavAgent = true;
                entry.navStatus = a->status;
            }
            if (auto* a=world->tryGet<AudioSource>(entry.entity)) { entry.audioEvents=a->eventSequence; entry.audioInstance=a->eventInstance; }
            if (auto* a=world->tryGet<Animation>(entry.entity)) { entry.animationEvents=a->eventSequence; entry.animationInstance=a->eventInstance; }
            validateCallbacks(entry.module);
            call(entry, "void Awake()");
        } catch (const std::exception& e) {
            entry.failed = true;
            log(entry.path + ": " + e.what());
        }
    }
    void sync() {
        if (!world || !assets) {
            return;
        }
        for (auto i = entries.begin(); i != entries.end();) {
            const auto* script = world->alive(i->second.entity)
                                     ? world->tryGet<AngelScript>(i->second.entity)
                                     : nullptr;
            if (!script || !script->enabled || script->path != i->second.path) {
                discard(i->second);
                i = entries.erase(i);
            } else {
                ++i;
            }
        }
        std::vector<std::pair<Entity,AngelScript>> candidates;
        world->each<AngelScript>([&](Entity e,const AngelScript& script) { candidates.emplace_back(e,script); });
        for (const auto& candidate:candidates) {
            const auto e=candidate.first; const auto& script=candidate.second;
            if (!world->alive(e) || scheduled(e)) continue;
            if (!script.enabled || script.path.empty() || !isActive(*world, e)) {
                continue;
            }
            const auto key = (std::uint64_t(e.generation) << 32) | e.index;
            if (entries.count(key)) {
                continue;
            }
            if (entries.size() >= 256) {
                if (!limitReported) {
                    log("AngelScript attachment limit reached (256)");
                    limitReported = true;
                }
                continue;
            }
            auto [it, inserted] = entries.emplace(key, Entry{e, script.path, {}});
            if (inserted) {
                load(it->second);
            }
        }
        // All newly loaded active modules awaken before any of them starts.
        for (auto& [key, entry] : entries) {
            if (!entry.failed && !entry.started && world->alive(entry.entity) &&
                isActive(*world, entry.entity) && !scheduled(entry.entity)) {
                entry.started = true;
                call(entry, "void Start()");
            }
        }
    }
    void tick(const char* declaration, float dt) {
        frameMessages = 0;
        sceneCommands = 0;
        callbackCount = 0;
        sync();
        playbackEvents();
        navigationEvents();
        if (std::string_view(declaration)=="void Update(float)") advanceTasks(dt);
        for (auto& [key, e] : entries) {
            if (e.started && world->alive(e.entity) && isActive(*world, e.entity) && !scheduled(e.entity)) {
                call(e, declaration, dt);
            }
        }
        flushDestroy();
    }
};
AngelRuntime::AngelRuntime() : impl_(std::make_unique<Impl>()) {}
AngelRuntime::~AngelRuntime() {
    stop();
}
void AngelRuntime::setLogger(std::function<void(const std::string&)> logger) {
    impl_->logger = std::move(logger);
}
void AngelRuntime::start(World& world, const AssetManager& assets) {
    stop();
    impl_->stopping=false;
    impl_->world = &world;
    impl_->assets = &assets;
    impl_->components.assets = &assets;
    impl_->frameMessages = 0;
    impl_->limitReported = false;
    impl_->sync();
}
void AngelRuntime::update(float dt) {
    if (impl_->world) {
        ++impl_->updateSequence;
        for (auto it=impl_->timers.begin();it!=impl_->timers.end();) {
            it->second-=std::clamp(dt,0.0f,0.25f);
            if (!impl_->world->alive(it->first)) it=impl_->timers.erase(it);
            else if (it->second<=0) { impl_->pendingDestroy.push_back(it->first); it=impl_->timers.erase(it); }
            else ++it;
        }
        impl_->tick("void Update(float)", dt);
    }
}
void AngelRuntime::fixedUpdate(float dt) {
    if (impl_->world) {
        impl_->tick("void FixedUpdate(float)", dt);
    }
}
void AngelRuntime::stop() {
    impl_->stopping=true;
    impl_->pendingDestroy.clear();
    impl_->timers.clear();
    impl_->eventQueue.clear();
    impl_->mouseHovered={};
    for (auto& [key, e] : impl_->entries) {
        impl_->discard(e);
    }
    impl_->entries.clear();
    impl_->world = nullptr;
    impl_->assets = nullptr;
    impl_->components.assets = nullptr;
    if (impl_->mouseLock) impl_->mouseLock(false);
    impl_->engine->GarbageCollect(asGC_FULL_CYCLE);
}

void AngelRuntime::setInputQuery(std::function<bool(const std::string&, int)> query) {
    impl_->inputQuery = std::move(query);
}

std::vector<AngelRuntime::Diagnostic> AngelRuntime::checkSource(const std::string& source) {
    std::vector<Diagnostic> diagnostics;
    if (source.size() > 64 * 1024) {
        diagnostics.push_back({1, 1, 0, "Script exceeds the 64 KiB source limit"});
        return diagnostics;
    }
    try {
        Impl compiler;
        auto message = +[](const asSMessageInfo* info, void* data) {
            auto& result = *static_cast<std::vector<Diagnostic>*>(data);
            const int severity = info->type == asMSGTYPE_ERROR ? 0 :
                                 info->type == asMSGTYPE_WARNING ? 1 : 2;
            result.push_back({info->row, info->col, severity, info->message});
        };
        checked(compiler.engine->SetMessageCallback(asFUNCTION(message), &diagnostics, asCALL_CDECL));
        auto* module = compiler.engine->GetModule("check", asGM_ALWAYS_CREATE);
        checked(module->AddScriptSection("engine self", "GameObject@ self;"));
        checked(module->AddScriptSection("source", source.data(), source.size()));
        if (module->Build() >= 0) {
            Impl::validateCallbacks(module);
        }
        // asEP_INIT_GLOBAL_VARS_AFTER_BUILD is false. Never ResetGlobalVars here.
    } catch (const std::exception& error) {
        diagnostics.push_back({1, 1, 0, error.what()});
    }
    return diagnostics;
}

void AngelRuntime::setMouseLock(std::function<bool(bool)> callback) {
    impl_->mouseLock = std::move(callback);
}

void AngelRuntime::setServices(ScriptServices services) { impl_->services=std::move(services); }
void AngelRuntime::postPhysics(const std::vector<ScriptContact>& contacts) {
    if (!impl_->world) return;
    impl_->contacts(contacts);
}

std::map<std::string,ScriptField> AngelRuntime::inspectFields(const std::string& source) {
    std::map<std::string,ScriptField> fields;
    if (source.size()>64*1024) return fields;
    try {
        Impl compiler;
        auto* module=compiler.engine->GetModule("fields",asGM_ALWAYS_CREATE);
        checked(module->AddScriptSection("engine self","GameObject@ self;"));
        checked(module->AddScriptSection("fields",source.data(),source.size()));
        if (module->Build()<0) return fields;
        for (asUINT i=0;i<module->GetGlobalVarCount() && fields.size()<128;++i) {
            const char* name=nullptr; const char* space=nullptr; int type=0; bool constant=false;
            module->GetGlobalVar(i,&name,&space,&type,&constant);
            if (constant || !name || std::string_view(name)=="self" || (space && *space)) continue;
            if (type==asTYPEID_BOOL) fields[name]=false;
            else if (type==asTYPEID_INT32) fields[name]=0;
            else if (type==asTYPEID_FLOAT) fields[name]=0.0f;
            else if (type==compiler.engine->GetTypeIdByDecl("string")) fields[name]=std::string{};
            else if (type==compiler.engine->GetTypeIdByDecl("Vector3")) fields[name]=Vec3{};
            else if ((type & asTYPEID_OBJHANDLE) != 0 && (type & asTYPEID_HANDLETOCONST) == 0) {
                const auto* info = compiler.engine->GetTypeInfoById(type);
                if (info) {
                    const std::string typeName = info->GetName();
                    if (typeName == "GameObject" ||
                        compiler.components.componentTypes.count(typeName)) {
                        fields[name] = ScriptReference{typeName, {}};
                    }
                }
            }
        }
    } catch (...) { fields.clear(); }
    return fields;
}

void AngelRuntime::postMouse(Entity hovered,bool pressed,bool released) {
    if (impl_->world) impl_->mouse(hovered,pressed,released);
}

std::vector<AngelRuntime::Diagnostic> AngelRuntime::checkSourceOnWorker(const std::string& source) {
    auto diagnostics = checkSource(source);
    asThreadCleanup();
    return diagnostics;
}

void AngelRuntime::postLevel(const std::string& name, const std::string& error, bool failed) {
    if (!impl_->world) {
        return;
    }
    const std::vector<std::string> args =
        failed ? std::vector<std::string>{name, error} : std::vector<std::string>{name};
    const char* declaration =
        failed ? "void LevelFailedToLoad(string, string)" : "void LevelLoaded(string)";
    for (auto& pair : impl_->entries) {
        if (impl_->runnable(&pair.second)) {
            impl_->execute(
                pair.second, pair.second.module->GetFunctionByDecl(declaration), 0, {}, &args);
        }
    }
    impl_->flushDestroy();
}
