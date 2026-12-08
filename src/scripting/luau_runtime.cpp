#include "scripting/luau_runtime.hpp"
#include "input/input.hpp"
#include "project/tags.hpp"
#include "scripting/luau_compat.hpp"
#include "scripting/luau_discord.hpp"
#include "scripting/luau_exports.hpp"
#include "scripting/luau_platform.hpp"
#include "scripting/luau_vm.hpp"
#include <algorithm>
#include <map>
namespace {
bool scriptAsset(const std::string& path) {
    const auto ext = AssetManager::extension(path);
    return ext == ".luau" || ext == ".lua" || ext == ".ls";
}
} // namespace
struct LuauRuntime::Impl {
    World* world = nullptr;
    const AssetManager* assets = nullptr;
    std::array<MeshHandle, 6> meshes{};
    ScriptServices services;
    std::function<void(const std::string&)> logger;
    bool editor = true, stopping = false;
    Entity mouseHovered{};
    std::vector<std::string> scriptTypes;
    struct Entry {
        Entity owner;
        std::string path;
        std::unique_ptr<LuauVM> vm;
        std::array<unsigned, 5> audio{};
        std::array<unsigned, 6> animation{};
        std::uint64_t audioInstance = 0, animationInstance = 0;
        std::string navStatus;
    };
    using Key = std::pair<std::uint64_t, std::string>;
    std::map<Key, Entry> entries;
    static std::uint64_t key(Entity e) {
        return (std::uint64_t(e.generation) << 32) | e.index;
    }
    bool valid(const Entry& entry) const {
        const auto* script = world ? world->tryGet<LuauScript>(entry.owner) : nullptr;
        if (script) {
            for (const auto* item : scriptSlots(*script)) {
                if (item->enabled && item->path == entry.path) {
                    return true;
                }
            }
        }
        return false;
    }
    void log(const std::string& message) {
        if (logger) {
            logger(message);
        }
    }
    void drain(Entry& entry) {
        if (entry.vm) {
            for (const auto& line : entry.vm->lines()) {
                auto message = entry.path + ": ";
                message.append(line.text.data(), line.text.size());
                log(message);
            }
            entry.vm->clear();
        }
    }
    void sync() {
        if (!world || stopping) {
            return;
        }
        for (auto it = entries.begin(); it != entries.end();) {
            if (!valid(it->second)) {
                if (it->second.vm) {
                    it->second.vm->shutdown();
                    drain(it->second);
                }
                it = entries.erase(it);
            } else {
                ++it;
            }
        }
        std::vector<std::pair<Entity, std::string>> pending;
        world->each<LuauScript>([&](Entity e, const LuauScript& scripts) {
            for (const auto* script : scriptSlots(scripts)) {
                if (script->enabled && !script->path.empty() && isActive(*world, e) &&
                    !entries.count({key(e), script->path}) &&
                    pending.size() + entries.size() < 128) {
                    pending.push_back({e, script->path});
                }
            }
        });
        std::vector<Key> initialized;
        for (const auto& pendingScript : pending) {
            const auto e = pendingScript.first;
            auto* scripts = world->tryGet<LuauScript>(e);
            ScriptAttachment* script = nullptr;
            if (scripts) {
                for (auto* item : scriptSlots(*scripts)) {
                    if (item->path == pendingScript.second && item->enabled) {
                        script = item;
                        break;
                    }
                }
            }
            if (!script) {
                continue;
            }
            Entry entry;
            entry.owner = e;
            entry.path = script->path;
            try {
                if (!scriptAsset(entry.path)) {
                    throw std::runtime_error("Expected .luau, .lua or .ls source");
                }
                const auto file = assets->resolve(entry.path);
                if (std::filesystem::file_size(file) > 64 * 1024) {
                    throw std::runtime_error("Script exceeds 64 KiB");
                }
                std::ifstream input(file, std::ios::binary);
                if (!input) {
                    throw std::runtime_error("Cannot open script");
                }
                const std::string source{std::istreambuf_iterator<char>(input), {}};
                const auto diagnostics = LuauRuntime::checkSource(source);
                if (!diagnostics.empty()) {
                    throw std::runtime_error(diagnostics.front().message);
                }
                std::vector<LegacyExportField> fields;
                syncScriptExports(source, fields);
                // Read plain global defaults without execution. Only explicit
                // Inspector overrides are applied after top-level initialization.
                for (auto& field : fields) {
                    auto it = script->fields.find(field.name);
                    if (it == script->fields.end()) {
                        continue;
                    }
                    std::visit(
                        [&](const auto& v) {
                            using T = std::decay_t<decltype(v)>;
                            if constexpr (std::is_same_v<T, bool>) {
                                if (field.type == "boolean") {
                                    field.boolean = v;
                                }
                            } else if constexpr (std::is_same_v<T, int> ||
                                                 std::is_same_v<T, float>) {
                                if (field.type == "int" || field.type == "number") {
                                    field.number = float(v);
                                }
                            } else if constexpr (std::is_same_v<T, std::string>) {
                                if (field.type == "string" || exportAssetType(field.type)) {
                                    field.text = v;
                                }
                            } else if constexpr (std::is_same_v<T, ScriptReference>) {
                                if (field.type == v.type) {
                                    field.entity = v.entity;
                                }
                            } else if constexpr (std::is_same_v<T, Vec3>) {
                                if (field.type == "Vector3") {
                                    field.vector = v;
                                }
                            }
                        },
                        it->second);
                }
                fields.erase(std::remove_if(fields.begin(),
                                            fields.end(),
                                            [&](const auto& field) {
                                                return !script->fields.count(field.name);
                                            }),
                             fields.end());
                entry.vm = std::make_unique<LuauVM>();
                entry.vm->setServices(&services);
                entry.vm->setAssetRoot(assets->root);
                entry.vm->bindWorld(*world, meshes[2], meshes[3], meshes[4], meshes[5], meshes[1]);
                if (!entry.vm->bindObject(e)) {
                    throw std::runtime_error("Cannot bind script exports");
                }
                if (!entry.vm->bindScriptTypes(scriptTypes)) {
                    throw std::runtime_error("Cannot register script component types");
                }
                entry.vm->nameScript(e, entry.path);
                if (!entry.vm->execute(source, entry.path, false)) {
                    throw std::runtime_error("Script initialization failed");
                }
                if (!entry.vm->bindExports(fields)) {
                    throw std::runtime_error("Cannot apply Inspector overrides");
                }
                if (auto* c = world->tryGet<AudioSource>(e)) {
                    entry.audio = c->eventSequence;
                    entry.audioInstance = c->eventInstance;
                }
                if (auto* c = world->tryGet<Animation>(e)) {
                    entry.animation = c->eventSequence;
                    entry.animationInstance = c->eventInstance;
                }
                if (auto* c = world->tryGet<NavMeshAgent>(e)) {
                    entry.navStatus = c->status;
                }
            } catch (const std::exception& error) {
                log(entry.path + ": " + error.what());
                if (entry.vm) {
                    entry.vm->shutdown();
                    drain(entry);
                }
                entry.vm.reset();
            }
            auto [it, inserted] =
                entries.emplace(Key{key(e), pendingScript.second}, std::move(entry));
            if (inserted && it->second.vm) {
                initialized.push_back({key(e), pendingScript.second});
            }
        }
        // Register/initialize the entire batch before onStart so a script can
        // resolve another object's script regardless of entity creation order.
        // Callback ordering itself remains unspecified.
        for (const auto& id : initialized) {
            auto it = entries.find(id);
            if (it != entries.end() && valid(it->second) && it->second.vm &&
                isActive(*world, it->second.owner)) {
                it->second.vm->startRuntime();
                drain(it->second);
            }
        }
    }
    void event(Entity e, const char* name, Entity other = {}, bool collider = false) {
        for (auto& pair : entries) {
            auto& entry = pair.second;
            if (entry.owner == e && valid(entry) && entry.vm && isActive(*world, e)) {
                entry.vm->objectEvent(e, name, other, collider);
                drain(entry);
            }
        }
    }
    void notifications() {
        for (auto& pair : entries) {
            auto& entry = pair.second;
            if (!valid(entry) || !entry.vm || !isActive(*world, entry.owner)) {
                continue;
            }
            auto emit = [&](auto& previous, const auto current, const char* const* names) {
                for (std::size_t i = 0; i < current.size(); ++i) {
                    unsigned count = std::min(current[i] - previous[i], 32u);
                    previous[i] = current[i];
                    for (unsigned n = 0; n < count; ++n) {
                        const auto name = std::string("on") + names[i];
                        entry.vm->objectEvent(entry.owner, name.c_str());
                        drain(entry);
                    }
                }
            };
            if (auto* a = world->tryGet<AudioSource>(entry.owner)) {
                if (entry.audioInstance == a->eventInstance) {
                    emit(entry.audio, a->eventSequence, AudioSource::eventNames);
                } else {
                    entry.audio = a->eventSequence;
                    entry.audioInstance = a->eventInstance;
                }
            }
            if (auto* a = world->tryGet<Animation>(entry.owner)) {
                if (entry.animationInstance == a->eventInstance) {
                    emit(entry.animation, a->eventSequence, Animation::eventNames);
                } else {
                    entry.animation = a->eventSequence;
                    entry.animationInstance = a->eventInstance;
                }
            }
            if (auto* a = world->tryGet<NavMeshAgent>(entry.owner)) {
                const auto status = a->status;
                if (!entry.navStatus.empty() && entry.navStatus != status) {
                    entry.navStatus = status;
                    entry.vm->objectEvent(entry.owner, "onNavMeshAgentStatusChanged");
                    drain(entry);
                    const char* name = status == "Moving"                ? "onNavMeshAgentMoving"
                                       : status == "Arrived"             ? "onNavMeshAgentArrived"
                                       : status == "Stopped"             ? "onNavMeshAgentStopped"
                                       : status.rfind("Blocked", 0) == 0 ? "onNavMeshAgentBlocked"
                                       : status.rfind("Unreachable", 0) == 0
                                           ? "onNavMeshAgentUnreachable"
                                           : nullptr;
                    if (name) {
                        entry.vm->objectEvent(entry.owner, name);
                        drain(entry);
                    }
                } else {
                    entry.navStatus = status;
                }
            } else {
                entry.navStatus.clear();
            }
        }
    }
};
LuauRuntime::LuauRuntime() : impl_(std::make_unique<Impl>()) {}
LuauRuntime::~LuauRuntime() {
    stop();
}
std::vector<LuauRuntime::Diagnostic> LuauRuntime::checkSource(const std::string& source) {
    if (source.size() > 64 * 1024) {
        return {{1, 1, 0, "Source exceeds 64 KiB"}};
    }
    const auto bytecode = Luau::compile(source);
    if (!bytecode.empty() && bytecode[0] == '\0') {
        std::string error = bytecode.substr(1);
        int row = 1;
        std::size_t used = 0;
        try {
            row = std::stoi(error, &used);
        } catch (...) {
        }
        return {{std::max(row, 1), 1, 0, error}};
    }
    return {};
}
std::map<std::string, ScriptField> LuauRuntime::inspectFields(const std::string& source) {
    std::map<std::string, ScriptField> result;
    if (!checkSource(source).empty()) {
        return result;
    }
    std::vector<LegacyExportField> fields;
    syncScriptExports(source, fields);
    for (const auto& f : fields) {
        if (f.type == "boolean") {
            result[f.name] = f.boolean;
        } else if (f.type == "int") {
            result[f.name] = int(f.number);
        } else if (f.type == "number") {
            result[f.name] = f.number;
        } else if (f.type == "Vector3") {
            result[f.name] = f.vector;
        } else if (f.type == "string" || exportAssetType(f.type)) {
            result[f.name] = f.text;
        } else if (exportReferenceType(f.type)) {
            result[f.name] = ScriptReference{f.type, {}};
        }
    }
    return result;
}
void LuauRuntime::start(World& world, const AssetManager& assets) {
    stop();
    impl_->world = &world;
    impl_->assets = &assets;
    impl_->stopping = false;
    auto* input = InputState::current;
    GameServices::configure(input ? input->window : nullptr,
                            impl_->editor,
                            "",
                            assets.root.parent_path().filename().string(),
                            assets.root,
                            impl_->editor);
    DiscordPresence::configure(assets);
    TagSettings tags;
    tags.load(assets);
    impl_->world->each<Timer>([](Entity, Timer& timer) {
        timer.elapsed = 0;
        timer.running = timer.paused = timer.initialized = false;
    });
    impl_->scriptTypes.clear();
    for (const auto& file : assets.files()) {
        if (scriptSourcePath(file)) {
            auto name = std::filesystem::path(file).stem().string();
            const auto start = [](unsigned char c) { return std::isalpha(c) || c == '_'; };
            if (name.empty() || !start(static_cast<unsigned char>(name.front())) ||
                !std::all_of(name.begin(), name.end(), [](unsigned char c) {
                    return std::isalnum(c) || c == '_';
                })) {
                continue;
            }
            impl_->scriptTypes.push_back(std::move(name));
        }
    }
    std::sort(impl_->scriptTypes.begin(), impl_->scriptTypes.end());
    impl_->scriptTypes.erase(std::unique(impl_->scriptTypes.begin(), impl_->scriptTypes.end()),
                             impl_->scriptTypes.end());
    impl_->sync();
}
void LuauRuntime::stop() {
    impl_->stopping = true;
    DiscordPresence::service.stop();
    for (auto& pair : impl_->entries) {
        if (pair.second.vm) {
            pair.second.vm->shutdown();
            impl_->drain(pair.second);
        }
    }
    DiscordPresence::service.stop();
    impl_->entries.clear();
    impl_->world = nullptr;
    impl_->assets = nullptr;
    impl_->mouseHovered = {};
    LuauVM::clearEvents();
}
void LuauRuntime::update(float dt) {
    if (!impl_->world) {
        return;
    }
    auto* input = InputState::current;
    GameServices::update(input ? input->window : nullptr, true);
    LuauVM::dispatchEvents();
    impl_->sync();
    impl_->notifications();
    std::vector<Entity> timeouts;
    impl_->world->each<Timer>([&](Entity e, Timer& timer) {
        if (isActive(*impl_->world, e) && timer.advance(dt)) {
            timeouts.push_back(e);
        }
    });
    for (auto e : timeouts) {
        if (impl_->world->has<Timer>(e)) {
            impl_->event(e, "onTimerTimeout");
        }
    }
    for (auto& p : impl_->entries) {
        if (impl_->valid(p.second) && p.second.vm) {
            p.second.vm->update(dt);
            impl_->drain(p.second);
        }
    }
}
void LuauRuntime::fixedUpdate(float dt) {
    if (!impl_->world) {
        return;
    }
    impl_->sync();
    for (auto& p : impl_->entries) {
        if (impl_->valid(p.second) && p.second.vm) {
            p.second.vm->fixedUpdate(dt);
            impl_->drain(p.second);
        }
    }
}
void LuauRuntime::postPhysics(const std::vector<ScriptContact>& contacts) {
    static const char* names[]{"onCollisionEnter",
                               "onCollisionStay",
                               "onCollisionExit",
                               "onTriggerEnter",
                               "onTriggerStay",
                               "onTriggerExit"};
    unsigned count = 0;
    for (const auto& c : contacts) {
        if (++count <= 4096 && c.phase >= 0 && c.phase < 3) {
            impl_->event(c.receiver, names[c.phase + (c.trigger ? 3 : 0)], c.other, true);
        }
    }
}
void LuauRuntime::postMouse(Entity hovered, bool pressed, bool released) {
    if (!impl_->world) {
        return;
    }
    if (hovered != impl_->mouseHovered) {
        impl_->event(impl_->mouseHovered, "onMouseExit");
        impl_->mouseHovered = hovered;
        impl_->event(hovered, "onMouseEnter");
    }
    impl_->event(hovered, "onMouseOver");
    if (pressed) {
        impl_->event(hovered, "onMouseDown");
    }
    if (released) {
        impl_->event(hovered, "onMouseUp");
    }
}
void LuauRuntime::postLevel(const std::string& name, const std::string& error, bool failed) {
    LuauVM::postEvent(failed ? "onLevelFailedToLoad" : "onLevelLoaded",
                      failed ? std::vector<LuauVM::EventValue>{name, error}
                             : std::vector<LuauVM::EventValue>{name});
}
void LuauRuntime::setServices(ScriptServices services) {
    impl_->services = std::move(services);
}
void LuauRuntime::setMeshes(const std::array<MeshHandle, 6>& meshes) {
    impl_->meshes = meshes;
}
void LuauRuntime::setEditorMode(bool editor) {
    impl_->editor = editor;
}
void LuauRuntime::setMouseLock(
    std::function<bool(bool)>) { /* Native input adapter is shared with the old Lua-style API. */ }
void LuauRuntime::setInputQuery(
    std::function<bool(const std::string&, int)>) { /* Project InputState actions are queried
                                                       directly. */
}
void LuauRuntime::setLogger(std::function<void(const std::string&)> logger) {
    impl_->logger = std::move(logger);
}
