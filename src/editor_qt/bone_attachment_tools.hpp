#pragma once
#include "animation/bone_attachment_system.hpp"
#include "project/project_io.hpp"
#include <set>

namespace QtBoneAttachments {
// Match the runtime's unsupported dependency-chain policy, additionally
// diagnosing a cyclic or excessively deep hierarchy rather than truncating it.
inline void validateSource(World& world, Entity object, Entity source) {
    if (!world.has<Transform>(object) || !world.has<Transform>(source) || source == object) {
        throw std::runtime_error("Select another model object as attachment source");
    }
    if (const auto* body = world.tryGet<RigidBody>(object);
        body && body->mass > 0 && !body->isKinematic) {
        throw std::runtime_error("Attached objects must not have a dynamic RigidBody");
    }
    std::set<std::uint32_t> visited;
    auto ancestor = source;
    unsigned depth = 0;
    while (world.alive(ancestor)) {
        const auto key = (std::uint32_t(ancestor.generation) << 16) | ancestor.index;
        if (++depth > 128 || !visited.insert(key).second) {
            throw std::runtime_error("Attachment source hierarchy is cyclic or too deep");
        }
        if (ancestor == object || world.has<BoneAttachment>(ancestor)) {
            throw std::runtime_error("Attachment dependency cycles/chains are not supported");
        }
        ancestor = getParent(world, ancestor);
    }
}
inline const BoneAttachments::AttachmentSkeleton&
sourceSkeleton(World& world, Entity object, Entity source, const std::filesystem::path& root) {
    validateSource(world, object, source);
    if (root.empty()) {
        throw std::runtime_error("Open a project before browsing source nodes");
    }
    const auto path = BoneAttachments::sourceModel(world, source);
    if (path.empty()) {
        throw std::runtime_error("Source needs an imported skeletal model");
    }
    AssetManager assets;
    assets.root = root;
    return BoneAttachments::skeleton(assets, path);
}
inline void validate(World& world,
                     Entity object,
                     const BoneAttachment& draft,
                     const std::filesystem::path& root) {
    // Empty/disabled components are useful authoring drafts. A configured,
    // enabled attachment must resolve before it replaces the scene component.
    if (!draft.enabled || draft.source == Entity{}) {
        return;
    }
    const auto& skeleton = sourceSkeleton(world, object, draft.source, root);
    if (draft.node < 0 || std::size_t(draft.node) >= skeleton.names.size()) {
        throw std::runtime_error("Choose a valid node from the selected source model");
    }
}
} // namespace QtBoneAttachments
