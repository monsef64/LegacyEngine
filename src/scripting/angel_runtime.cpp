#include "scripting/angel_runtime.hpp"
#include "core/hierarchy.hpp"
#include <algorithm>
#include <angelscript.h>
#include <chrono>
#include <fstream>
#include <map>
#include <new>
#include <scriptstdstring.h>
#include <stdexcept>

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
} // namespace

struct AngelRuntime::Impl {
    asIScriptEngine* engine = nullptr;
    World* world = nullptr;
    const AssetManager* assets = nullptr;
    std::function<void(const std::string&)> logger;
    std::function<bool(const std::string&, int)> inputQuery;
    struct Entry {
        Entity entity;
        std::string path, moduleName;
        asIScriptModule* module = nullptr;
        bool failed = false, started = false;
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
            checked(engine->SetDefaultNamespace("Input"));
            for (const char* declaration : {"bool isButtonDown(const string &in)",
                                            "bool isButtonPressed(const string &in)",
                                            "bool isButtonReleased(const string &in)"}) {
                checked(
                    engine->RegisterGlobalFunction(declaration, asFUNCTION(input), asCALL_GENERIC));
            }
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
    bool execute(Entry& entry, asIScriptFunction* function, float dt = 0) {
        if (!function || entry.failed) {
            return !entry.failed;
        }
        auto* context = engine->CreateContext();
        if (!context) {
            entry.failed = true;
            log(entry.path + ": cannot create execution context");
            return false;
        }
        Budget budget{0, std::chrono::steady_clock::now() + std::chrono::milliseconds(10)};
        context->SetLineCallback(asFUNCTION(lineCallback), &budget, asCALL_CDECL);
        int result = context->Prepare(function);
        if (result >= 0 && function->GetParamCount()) {
            result = context->SetArgFloat(0, dt);
        }
        if (result >= 0) {
            result = context->Execute();
        }
        if (result != asEXECUTION_FINISHED) {
            entry.failed = true;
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
    void discard(Entry& e) {
        if (e.module) {
            call(e, "void Destroy()");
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
        world->each<AngelScript>([&](Entity e, const AngelScript& script) {
            if (!script.enabled || script.path.empty() || !isActive(*world, e)) {
                return;
            }
            const auto key = (std::uint64_t(e.generation) << 32) | e.index;
            if (entries.count(key)) {
                return;
            }
            if (entries.size() >= 256) {
                if (!limitReported) {
                    log("AngelScript attachment limit reached (256)");
                    limitReported = true;
                }
                return;
            }
            auto [it, inserted] = entries.emplace(key, Entry{e, script.path, {}});
            if (inserted) {
                load(it->second);
            }
        });
        // All newly loaded active modules awaken before any of them starts.
        for (auto& [key, entry] : entries) {
            if (!entry.failed && !entry.started && world->alive(entry.entity) &&
                isActive(*world, entry.entity)) {
                entry.started = true;
                call(entry, "void Start()");
            }
        }
    }
    void tick(const char* declaration, float dt) {
        frameMessages = 0;
        sync();
        for (auto& [key, e] : entries) {
            if (e.started && world->alive(e.entity) && isActive(*world, e.entity)) {
                call(e, declaration, dt);
            }
        }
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
    impl_->world = &world;
    impl_->assets = &assets;
    impl_->frameMessages = 0;
    impl_->limitReported = false;
    impl_->sync();
}
void AngelRuntime::update(float dt) {
    if (impl_->world) {
        impl_->tick("void Update(float)", dt);
    }
}
void AngelRuntime::fixedUpdate(float dt) {
    if (impl_->world) {
        impl_->tick("void FixedUpdate(float)", dt);
    }
}
void AngelRuntime::stop() {
    for (auto& [key, e] : impl_->entries) {
        impl_->discard(e);
    }
    impl_->entries.clear();
    impl_->world = nullptr;
    impl_->assets = nullptr;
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
