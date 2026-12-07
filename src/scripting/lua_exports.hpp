#pragma once
#include "animation/animation_clip.hpp"
#include "assets/assets.hpp"
#include "audio/audio_clip.hpp"
#include "core/components.hpp"
#include "scripting/lua_fields.hpp"
#include "scripting/lua_highlight.hpp"
#include "scripting/lua_runtime.hpp"
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
inline bool exportReferenceType(const std::string& type) {
    return type == "Timer" || type == "Recoil" || type == "Decal" || type == "GameObject" ||
           type == "Transform" || type == "RigidBody" || type == "Collider" ||
           type == "MeshRenderer" || type == "ObjectName" || type == "LuaScript" ||
           type == "Camera" || type == "AudioSource" || type == "AudioListener" ||
           type == "DirectionalLight" || type == "PointLight" || type == "SpotLight" ||
           type == "Skybox" || type == "CharacterController" || type == "NavMeshObstacle" ||
           type == "NavMeshAgent" || type == "TPSCamera" || type == "FPSCamera" ||
           type == "Raycast" || type == "Animation" || type == "Animator" ||
           type == "ParticleSystem" || type == "Laser" || type == "LightShafts" ||
           type == "Water" || type == "BoneAttachment" || type == "Vehicle" ||
           type == "CloudSystem" || type == "River" || type == "Fog" || type == "CameraEffects";
}
inline bool exportAssetType(const std::string& type) {
    return type == "Asset" || type == "AudioClip" || type == "Texture" || type == "Prefab" ||
           type == "AnimationClip";
}
inline bool exportType(const std::string& type) {
    return exportReferenceType(type) || exportAssetType(type) || type == "number" ||
           type == "boolean" || type == "string" || type == "int" || type == "float" ||
           type == "bool" || type == "Vector3";
}
inline bool exportAssetPath(const std::string& path) {
    if (path.size() > 4096 || path.find('\0') != std::string::npos ||
        std::filesystem::path(path).is_absolute()) {
        return false;
    }
    for (const auto& part : std::filesystem::path(path)) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}
inline bool exportAssetValueValid(const std::string& type, const std::string& path) {
    if (!exportAssetPath(path)) {
        return false;
    }
    if (path.empty()) {
        return true;
    }
    if (type == "AudioClip") {
        return audioAsset(path);
    }
    if (type == "AnimationClip") {
        return animationAsset(path);
    }
    if (type == "Texture") {
        return materialTexturePath(path) || AssetManager::extension(path) == ".hdr";
    }
    if (type == "Prefab") {
        return AssetManager::extension(path) == ".prefab";
    }
    return type == "Asset";
}
inline bool exportName(const std::string& name) {
    if (name.empty() || name.size() > 128 ||
        !(std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_')) {
        return false;
    }
    for (unsigned char c : name) {
        if (!std::isalnum(c) && c != '_') {
            return false;
        }
    }
    return name != "self" && name != "onStart" && name != "onUpdate" && name != "onFixedUpdate" &&
           name != "onDestroy" && name != "onTriggerEnter" && name != "onTriggerStay" &&
           name != "onTriggerExit" && name != "onCollisionEnter" && name != "onCollisionStay" &&
           name != "onCollisionExit";
}
// Inspect literal initializers without executing scripts. LuaJIT has no public
// AST API. Only simple, top-level single assignments are inferred; expressions,
// locals, nested blocks and ambiguous initializers are deliberately ignored.
namespace LuaExports {
inline bool stringLiteral(std::string_view value, std::string& out) {
    out.clear();
    if (value.empty()) {
        return false;
    }
    if (value.front() == '[') {
        const auto open = value.find('[', 1);
        if (open == value.npos) {
            return false;
        }
        const auto close = "]" + std::string(open - 1, '=') + "]";
        if (value.size() < open + 1 + close.size() ||
            value.substr(value.size() - close.size()) != close) {
            return false;
        }
        value = value.substr(open + 1, value.size() - open - 1 - close.size());
        if (value.substr(0, 2) == "\r\n") {
            value.remove_prefix(2);
        } else if (!value.empty() && (value.front() == '\n' || value.front() == '\r')) {
            value.remove_prefix(1);
        }
        out = value;
        return out.size() <= 4096;
    }
    if (value.size() < 2 || (value.front() != '\'' && value.front() != '"') ||
        value.back() != value.front()) {
        return false;
    }
    value.remove_prefix(1);
    value.remove_suffix(1);
    for (std::size_t i = 0; i < value.size(); ++i) {
        char c = value[i];
        if (c == '\\') {
            if (++i >= value.size()) {
                return false;
            }
            c = value[i];
            switch (c) {
            case 'a':
                c = '\a';
                break;
            case 'b':
                c = '\b';
                break;
            case 'f':
                c = '\f';
                break;
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case 'v':
                c = '\v';
                break;
            case '\\':
            case '\'':
            case '"':
                break;
            case '\n':
                break;
            default:
                if (c < '0' || c > '9') {
                    return false;
                }
                unsigned n = c - '0';
                for (int j = 0;
                     j < 2 && i + 1 < value.size() && value[i + 1] >= '0' && value[i + 1] <= '9';
                     ++j) {
                    n = n * 10 + (value[++i] - '0');
                }
                if (n > 255) {
                    return false;
                }
                c = static_cast<char>(n);
            }
        }
        out += c;
        if (out.size() > 4096) {
            return false;
        }
    }
    return true;
}
inline bool number(std::string_view text, float& out) {
    std::string copy(text);
    char* end = nullptr;
    double value = std::strtod(copy.c_str(), &end);
    if (end == copy.c_str() || *end || !std::isfinite(value) || std::abs(value) > 1000000) {
        return false;
    }
    out = static_cast<float>(value);
    return true;
}
} // namespace LuaExports
inline void syncScriptExports(std::string_view source, std::vector<LegacyExportField>& fields) {
    fields.clear();
    if (source.size() > 64 * 1024) {
        return;
    }
    if (!LuaRuntime::checkSource(std::string(source)).empty()) {
        return;
    }
    auto raw = luaTokens(source);
    std::unordered_map<std::string, std::string> hints;
    std::vector<LuaToken> tokens;
    for (const auto& t : raw) {
        if (t.kind == LuaToken::Comment) {
            std::istringstream annotation(std::string(source.substr(t.begin, t.end - t.begin)));
            std::string marker, tag, name, type, extra;
            if (annotation >> marker >> tag >> name >> type && marker == "--" && tag == "@export" &&
                !(annotation >> extra) && exportName(name) &&
                (exportReferenceType(type) || exportAssetType(type))) {
                hints[name] = type;
            }
        }
        if (t.kind != LuaToken::Comment &&
            !(t.end == t.begin + 1 && std::isspace(static_cast<unsigned char>(source[t.begin])))) {
            tokens.push_back(t);
        }
    }
    auto text = [&](std::size_t i) {
        return source.substr(tokens[i].begin, tokens[i].end - tokens[i].begin);
    };
    int blocks = 0, brackets = 0, pendingDo = 0;
    std::unordered_set<std::string> locals;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto word = text(i);
        if (word == "end" || word == "until") {
            blocks = std::max(0, blocks - 1);
            continue;
        }
        if (word == "function" || word == "if" || word == "repeat") {
            ++blocks;
        }
        if (word == "for" || word == "while") {
            ++blocks;
            ++pendingDo;
        }
        if (word == "do") {
            if (pendingDo) {
                --pendingDo;
            } else {
                ++blocks;
            }
        }
        if (word == "(" || word == "{" || word == "[") {
            ++brackets;
        }
        if (word == ")" || word == "}" || word == "]") {
            --brackets;
        }
        if (blocks || brackets) {
            continue;
        }
        if (word == "local") {
            std::size_t n = i + 1;
            if (n < tokens.size() && text(n) == "function") {
                ++n;
            }
            while (n < tokens.size() && exportName(std::string(text(n)))) {
                locals.insert(std::string(text(n)));
                if (++n >= tokens.size() || text(n) != ",") {
                    break;
                }
                ++n;
            }
            continue;
        }
        // A statement boundary is required: never infer a field from a table
        // key, function argument, local declaration or member assignment.
        bool boundary = i == 0 || text(i - 1) == ";" || text(i - 1) == "end";
        if (i && !boundary) {
            auto gap = source.substr(tokens[i - 1].end, tokens[i].begin - tokens[i - 1].end);
            boundary = gap.find('\n') != gap.npos;
        }
        const std::string name(word);
        if (!boundary || !exportName(name) || locals.count(name) || i + 2 >= tokens.size() ||
            text(i + 1) != "=") {
            continue;
        }
        // Erase stale defaults even when a later assignment is not inferable.
        fields.erase(std::remove_if(fields.begin(),
                                    fields.end(),
                                    [&](const auto& f) { return f.name == name; }),
                     fields.end());
        std::size_t end = i + 2;
        int nesting = 0;
        for (; end < tokens.size(); ++end) {
            if (!nesting && text(end) == ";") {
                break;
            }
            if (end > i + 2 && !nesting) {
                auto gap =
                    source.substr(tokens[end - 1].end, tokens[end].begin - tokens[end - 1].end);
                if (gap.find('\n') != gap.npos) {
                    break;
                }
            }
            if (text(end) == "(" || text(end) == "{" || text(end) == "[") {
                ++nesting;
            }
            if (text(end) == ")" || text(end) == "}" || text(end) == "]") {
                --nesting;
            }
        }
        // A newline does not terminate a Lua expression if the next token is
        // an operator, call suffix, index or argument. Do not mistake a prefix
        // literal for the complete default in a multiline expression.
        if (end < tokens.size()) {
            const auto next = text(end);
            const std::string_view continuation = "+-*/%^.<>=~,:([";
            if (next == "and" || next == "or" || tokens[end].kind == LuaToken::String ||
                (next.size() == 1 && continuation.find(next.front()) != continuation.npos)) {
                continue;
            }
        }
        const auto first = i + 2;
        if (end <= first || fields.size() >= 64) {
            continue;
        }
        LegacyExportField field;
        field.name = name;
        const auto value =
            source.substr(tokens[first].begin, tokens[end - 1].end - tokens[first].begin);
        if (LuaExports::number(value, field.number)) {
            field.type = "number";
        } else if (end == first + 1 && (text(first) == "true" || text(first) == "false")) {
            field.type = "boolean";
            field.boolean = text(first) == "true";
        } else if (end == first + 1 && tokens[first].kind == LuaToken::String &&
                   LuaExports::stringLiteral(text(first), field.text)) {
            field.type = "string";
        } else if (end == first + 1 && text(first) == "nil") {
            field.type = hints.count(name) ? hints.at(name) : "GameObject";
            field.initiallyNil = true;
        } else if (end >= first + 3 && text(first + 1) == "(" && text(end - 1) == ")") {
            const auto function = text(first);
            if (function == "Vector3") {
                field.type = "Vector3";
                float* axes[]{&field.vector.x, &field.vector.y, &field.vector.z};
                std::size_t begin = first + 2, axis = 0;
                bool valid = true;
                for (std::size_t n = begin; n < end; ++n) {
                    if (text(n) == "," || n == end - 1) {
                        if (begin == n) {
                            valid = begin == first + 2 && n == end - 1;
                            break;
                        }
                        if (axis >= 3 || !LuaExports::number(
                                             source.substr(tokens[begin].begin,
                                                           tokens[n - 1].end - tokens[begin].begin),
                                             *axes[axis++])) {
                            valid = false;
                            break;
                        }
                        begin = n + 1;
                    }
                }
                if (!valid) {
                    continue;
                }
            } else if ((function == "AudioClip" || function == "AnimationClip" ||
                        function == "Prefab") &&
                       end == first + 4 && LuaExports::stringLiteral(text(first + 2), field.text) &&
                       exportAssetPath(field.text)) {
                field.type = function;
            } else {
                continue;
            }
        } else if (end >= first + 6 && text(end - 5) == ":" && text(end - 4) == "getComponent" &&
                   text(end - 3) == "(" && text(end - 1) == ")" &&
                   exportReferenceType(std::string(text(end - 2)))) {
            field.type = text(end - 2);
        } else {
            continue;
        }
        fields.push_back(std::move(field));
    }
}
inline bool exportHasComponent(World& world, Entity e, const std::string& type) {
    if (!world.alive(e)) {
        return false;
    }
    if (type == "GameObject") {
        return true;
    }
#define EXPORT_COMPONENT(T)                                                                        \
    if (type == #T)                                                                                \
    return world.has<T>(e)
    EXPORT_COMPONENT(Transform);
    EXPORT_COMPONENT(RigidBody);
    EXPORT_COMPONENT(Collider);
    EXPORT_COMPONENT(MeshRenderer);
    EXPORT_COMPONENT(ObjectName);
    EXPORT_COMPONENT(LuaScript);
    EXPORT_COMPONENT(Camera);
    EXPORT_COMPONENT(AudioSource);
    EXPORT_COMPONENT(AudioListener);
    EXPORT_COMPONENT(DirectionalLight);
    EXPORT_COMPONENT(PointLight);
    EXPORT_COMPONENT(SpotLight);
    EXPORT_COMPONENT(Skybox);
    EXPORT_COMPONENT(CharacterController);
    EXPORT_COMPONENT(FPSCamera);
    EXPORT_COMPONENT(TPSCamera);
    EXPORT_COMPONENT(NavMeshAgent);
    EXPORT_COMPONENT(NavMeshObstacle);
    EXPORT_COMPONENT(Raycast);
    EXPORT_COMPONENT(Animation);
    EXPORT_COMPONENT(Animator);
    EXPORT_COMPONENT(ParticleSystem);
    EXPORT_COMPONENT(Laser);
    EXPORT_COMPONENT(LightShafts);
    EXPORT_COMPONENT(CameraEffects);
    EXPORT_COMPONENT(Fog);
    EXPORT_COMPONENT(CloudSystem);
    EXPORT_COMPONENT(River);
    EXPORT_COMPONENT(Vehicle);
    EXPORT_COMPONENT(Timer);
    EXPORT_COMPONENT(Recoil);
    EXPORT_COMPONENT(Decal);
    EXPORT_COMPONENT(Water);
    EXPORT_COMPONENT(BoneAttachment);
#undef EXPORT_COMPONENT
    return false;
}
