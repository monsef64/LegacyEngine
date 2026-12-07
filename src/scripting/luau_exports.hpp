#pragma once
#include "animation/animation_clip.hpp"
#include "assets/assets.hpp"
#include "audio/audio_clip.hpp"
#include "core/components.hpp"
#include "scripting/luau_fields.hpp"
#include <Luau/Allocator.h>
#include <Luau/Parser.h>
#include <cctype>
#include <filesystem>
#include <iomanip>
#include <sstream>
inline bool exportReferenceType(const std::string& type) {
    return type == "Timer" || type == "Recoil" || type == "Decal" || type == "GameObject" ||
           type == "Transform" || type == "RigidBody" || type == "Collider" ||
           type == "MeshRenderer" || type == "ObjectName" || type == "LuauScript" ||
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
        return materialTexturePath(path) || AssetManager::extension(path) == ".hdr" ||
               compressedHDRAsset(path);
    }
    if (type == "Prefab") {
        return AssetManager::extension(path) == ".prefab";
    }
    return type == "Asset";
}
// Luau represents T? as a union containing AstTypeOptional. Only direct built-in
// names are inferred; resolving arbitrary aliases would require semantic analysis.
inline std::string exportOptionalType(Luau::AstType* annotation) {
    while (auto* group = annotation->as<Luau::AstTypeGroup>()) {
        annotation = group->type;
    }
    const auto* unionType = annotation->as<Luau::AstTypeUnion>();
    if (!unionType || unionType->types.size != 2) {
        return {};
    }
    std::string name;
    bool optional = false;
    for (auto* part : unionType->types) {
        while (auto* group = part->as<Luau::AstTypeGroup>()) {
            part = group->type;
        }
        if (part->is<Luau::AstTypeOptional>()) {
            optional = true;
            continue;
        }
        const auto* reference = part->as<Luau::AstTypeReference>();
        if (!reference || reference->prefix || reference->hasParameterList) {
            return {};
        }
        if (std::string_view(reference->name.value) == "nil") {
            optional = true;
        } else {
            name = reference->name.value;
        }
    }
    return optional && (exportReferenceType(name) || exportAssetType(name)) ? name : "";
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
// Inspect only direct top-level global assignments in the real Luau AST.
// No execution, source rewriting, comment annotations, or custom keywords.
inline void syncScriptExports(std::string_view source, std::vector<LegacyExportField>& fields) {
    fields.clear();
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    const auto parsed = Luau::Parser::parse(source.data(), source.size(), names, allocator);
    if (!parsed.errors.empty() || !parsed.root) {
        return;
    }
    auto numeric = [](Luau::AstExpr* expr, float& value) {
        float sign = 1;
        if (auto* unary = expr->as<Luau::AstExprUnary>()) {
            if (unary->op != Luau::AstExprUnary::Op::Minus) {
                return false;
            }
            sign = -1;
            expr = unary->expr;
        }
        auto* number = expr->as<Luau::AstExprConstantNumber>();
        if (!number || !std::isfinite(number->value) || std::abs(number->value) > 1000000) {
            return false;
        }
        value = sign * float(number->value);
        return true;
    };
    for (auto* statement : parsed.root->body) {
        auto* assignment = statement->as<Luau::AstStatAssign>();
        if (!assignment) {
            continue;
        }
        for (std::size_t i = 0; i < assignment->vars.size; ++i) {
            auto* global = assignment->vars.data[i]->as<Luau::AstExprGlobal>();
            if (!global || !exportName(global->name.value)) {
                continue;
            }
            const std::string name = global->name.value;
            fields.erase(std::remove_if(fields.begin(),
                                        fields.end(),
                                        [&](const auto& f) { return f.name == name; }),
                         fields.end());
            if (i >= assignment->values.size || fields.size() >= 64) {
                continue;
            }
            auto* value = assignment->values.data[i];
            LegacyExportField field;
            field.name = name;
            while (auto* group = value->as<Luau::AstExprGroup>()) {
                value = group->expr;
            }
            if (const auto* assertion = value->as<Luau::AstExprTypeAssertion>()) {
                auto* expr = assertion->expr;
                while (auto* group = expr->as<Luau::AstExprGroup>()) {
                    expr = group->expr;
                }
                field.type = exportOptionalType(assertion->annotation);
                if (!expr->is<Luau::AstExprConstantNil>() || field.type.empty()) {
                    continue;
                }
                field.initiallyNil = true;
            } else if (numeric(value, field.number)) {
                field.type = "number";
            } else if (auto* boolean = value->as<Luau::AstExprConstantBool>()) {
                field.type = "boolean";
                field.boolean = boolean->value;
            } else if (auto* text = value->as<Luau::AstExprConstantString>()) {
                field.type = "string";
                field.text.assign(text->value.data, text->value.size);
                if (field.text.size() > 4096) {
                    continue;
                }
            } else if (value->is<Luau::AstExprConstantNil>()) {
                field.type = "GameObject";
            } else if (auto* call = value->as<Luau::AstExprCall>()) {
                const auto* function = call->func->as<Luau::AstExprGlobal>();
                const std::string functionName = function ? function->name.value : "";
                if (functionName == "Vector3" && call->args.size <= 3) {
                    field.type = "Vector3";
                    float* axes[]{&field.vector.x, &field.vector.y, &field.vector.z};
                    bool valid = true;
                    for (std::size_t n = 0; n < call->args.size; ++n) {
                        valid &= numeric(call->args.data[n], *axes[n]);
                    }
                    if (!valid) {
                        continue;
                    }
                } else if ((functionName == "AudioClip" || functionName == "AnimationClip" ||
                            functionName == "Prefab") &&
                           call->args.size == 1) {
                    const auto* text = call->args.data[0]->as<Luau::AstExprConstantString>();
                    if (!text) {
                        continue;
                    }
                    field.type = functionName;
                    field.text.assign(text->value.data, text->value.size);
                    if (!exportAssetPath(field.text)) {
                        continue;
                    }
                } else if (auto* method = call->func->as<Luau::AstExprIndexName>();
                           method && std::string_view(method->index.value) == "getComponent" &&
                           call->args.size == 1) {
                    const auto* token = call->args.data[0]->as<Luau::AstExprGlobal>();
                    if (!token || !exportReferenceType(token->name.value)) {
                        continue;
                    }
                    field.type = token->name.value;
                } else {
                    continue;
                }
            } else {
                continue;
            }
            fields.push_back(std::move(field));
        }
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
    EXPORT_COMPONENT(LuauScript);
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
