#include "rendering/renderer.hpp"
#include "audio/audio_gizmo.hpp"
#include "core/profiler.hpp"
#include "core/round_robin.hpp"
#include "core/streaming_budget.hpp"
#include "core/worker_pool.hpp"
#include "effects/wind_render.hpp"
#include "lighting/cascades.hpp"
#include "lighting/lighting.hpp"
#include "models/mesh_simplify.hpp"
#include "models/model_asset.hpp"
#include "physics/collider_debug.hpp"
#include "project/layers.hpp"
#include "rendering/buffer_upload.hpp"
#include "rendering/graphics_context.hpp"
#include "rendering/indexed_geometry.hpp"
#include "rendering/shader_data.hpp"
#include "scene/camera_gizmo.hpp"
#include "scene/skybox_transition.hpp"
#include <string_view>

#include "core/components.hpp"

#include <glad/gl.h>

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <tuple>

namespace {

GLuint compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        char log[1024] = "";
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Shader compilation failed:\n%s", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// Returns 0 on failure (the reason is logged).
GLuint createProgram(const char* vertexSource, const char* fragmentSource) {
    const GLuint vertexShader = compileShader(GL_VERTEX_SHADER, vertexSource);
    const GLuint fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentSource);

    GLuint program = 0;
    if (vertexShader && fragmentShader) {
        program = glCreateProgram();
        glAttachShader(program, vertexShader);
        glAttachShader(program, fragmentShader);
        glLinkProgram(program);

        GLint linked = GL_FALSE;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            char log[1024] = "";
            glGetProgramInfoLog(program, sizeof(log), nullptr, log);
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Shader linking failed:\n%s", log);
            glDeleteProgram(program);
            program = 0;
        }
    }

    // Once linked (or failed), the program no longer needs the shader objects.
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    return program;
}

} // namespace

MeshHandle Renderer::publishMesh(const GpuMesh& value) {
    for (std::size_t i = 0; i < meshes_.size(); ++i) {
        auto& slot = meshes_[i];
        if (!slot.vertexArray && !slot.retired) {
            const auto generation = slot.generation;
            slot = value;
            slot.generation = generation;
            return MeshHandle::make(std::uint16_t(i), generation);
        }
    }
    if (meshes_.size() >= UINT16_MAX || meshEpoch_ > UINT16_MAX) {
        throw std::runtime_error("Mesh handle slots/generations exhausted");
    }
    auto slot = value;
    slot.generation = std::uint16_t(meshEpoch_);
    meshes_.push_back(slot);
    return MeshHandle::make(std::uint16_t(meshes_.size() - 1), slot.generation);
}

std::shared_ptr<const ModelAssetOwnership> Renderer::retainModel(const std::string& path) {
    if (path.empty() || !requestModel(path)) {
        return {};
    }
    return modelAssets_.at(path);
}
std::shared_ptr<const MaterialProperties> Renderer::retainMaterial(const std::string& path) {
    return path.empty() ? nullptr : materialCache_.acquire(materialAssets_, path);
}
LowMemory::ResourceLease Renderer::retainMesh(MeshHandle handle) {
    if (!validMesh(handle) || !glObjects_) {
        return {};
    }
    const auto& gpu = meshes_[handle.index()];
    return glObjects_->lease(handle.id,
                             {gpu.vertexArrayOwner, gpu.vertexBufferOwner, gpu.indexBufferOwner});
}
void Renderer::assignMesh(MeshRenderer& component, MeshHandle handle) {
    if (handle && !validMesh(handle)) {
        throw std::runtime_error("Cannot assign stale mesh handle");
    }
    auto lease = retainMesh(handle); // acquire before changing the component
    component.mesh = handle;
    component.meshLease = std::move(lease);
}
void Renderer::assignModel(MeshRenderer& component, const std::string& path) {
    auto owner = retainModel(path);
    const auto found = modelMeshes_.find(path);
    const auto handle = owner && found != modelMeshes_.end() ? found->second : MeshHandle{};
    auto lease = retainMesh(handle);
    component.model = path;
    component.modelLease = std::move(owner);
    component.mesh = handle;
    component.meshLease = std::move(lease);
    component.shaderLease = {};
}
void Renderer::assignMaterial(MeshRenderer& component, const std::string& path) {
    auto owner = retainMaterial(path);
    component.material = path;
    component.materialLease = std::move(owner);
    component.textureLease = {};
}
void Renderer::bindMeshLease(MeshRenderer& component) {
    auto asset = modelAssets_.find(component.model);
    const auto bounds = modelStreamBounds_.find(component.model);
    if (bounds != modelStreamBounds_.end() && !bounds->second.lods.empty()) {
        asset = modelAssets_.end();
        const auto base = modelMeshes_.find(component.model);
        if (base != modelMeshes_.end() && base->second.id == component.mesh.id) {
            asset = modelAssets_.find(component.model);
        } else {
            for (const auto& level : bounds->second.lods) {
                const auto mesh = modelMeshes_.find(level.mesh);
                if (mesh != modelMeshes_.end() && mesh->second.id == component.mesh.id) {
                    asset = modelAssets_.find(level.mesh);
                    break;
                }
            }
        }
    }
    component.modelLease = asset == modelAssets_.end() ? nullptr : asset->second;
    if (component.material.empty()) {
        component.materialLease.reset();
    } else {
        try {
            auto material = materialCache_.acquire(materialAssets_, component.material);
            if (component.materialLease != material) {
                component.textureLease = {};
            }
            component.materialLease = std::move(material);
        } catch (const std::exception& e) {
            component.materialLease.reset();
            materialError = e.what();
        }
    }
    // Reconcile even inactive/culled components. Public settings remain compatible
    // with scripts/serialization, but an old selection must not pin its textures.
    static const MaterialProperties defaults;
    static const std::string emptyTexture;
    const auto& base = component.materialLease ? *component.materialLease : defaults;
    const auto mask = component.materialOverrides;
    const auto& values = component.materialValues;
    const auto& diffuse = mask & MaterialTexture ? values.texture : base.texture;
    const auto& normal = mask & MaterialNormal ? values.normalMap : base.normalMap;
    const auto shader = mask & MaterialShader ? values.shader : base.shader;
    materialTextures_.retainMaterial(component.textureLease,
                                     diffuse,
                                     (shader == 1 || shader == 4 || shader == 5) ? normal
                                                                                 : emptyTexture,
                                     component.lightmap,
                                     emptyTexture);
    if (!validMesh(component.mesh) || !glObjects_) {
        component.meshLease = {};
        component.shaderLease = {};
        return;
    }
    if (!glObjects_->owns(component.meshLease, component.mesh.id)) {
        component.meshLease = retainMesh(component.mesh);
    }
    const auto& gpu = meshes_[component.mesh.index()];
    const auto program = gpu.lines ? unlitProgramOwner_ : litProgramOwner_;
    if (!glObjects_->owns(component.shaderLease, program.value)) {
        component.shaderLease = glObjects_->lease(program.value, {program, {}, {}});
    }
}

void Renderer::ownMesh(GpuMesh& mesh) {
    if (!glObjects_) {
        glObjects_ = std::make_unique<GlObjectCache>();
    }
    mesh.vertexArrayOwner = glObjects_->adopt(GlObjectCache::Type::VertexArray, mesh.vertexArray);
    mesh.vertexBufferOwner = glObjects_->adopt(GlObjectCache::Type::Buffer,
                                               mesh.vertexBuffer,
                                               std::size_t(mesh.vertexCount) * sizeof(Vertex));
    if (mesh.indexBuffer) {
        mesh.indexBufferOwner =
            glObjects_->adopt(GlObjectCache::Type::Buffer,
                              mesh.indexBuffer,
                              std::size_t(mesh.indexCount) * sizeof(std::uint32_t));
    }
    if (!mesh.vertexArrayOwner || !mesh.vertexBufferOwner ||
        (mesh.indexBuffer && !mesh.indexBufferOwner)) {
        throw std::runtime_error("Fixed GL object ownership cache exhausted");
    }
}
void Renderer::destroyMesh(GpuMesh& mesh) noexcept {
    if (mesh.vertexBufferOwner && glObjects_) {
        glObjects_->release(mesh.vertexBufferOwner);
    } else if (mesh.vertexBuffer) {
        glDeleteBuffers(1, &mesh.vertexBuffer);
    }
    if (mesh.indexBufferOwner && glObjects_) {
        glObjects_->release(mesh.indexBufferOwner);
    } else if (mesh.indexBuffer) {
        glDeleteBuffers(1, &mesh.indexBuffer);
    }
    if (mesh.vertexArrayOwner && glObjects_) {
        glObjects_->release(mesh.vertexArrayOwner);
    } else if (mesh.vertexArray) {
        glDeleteVertexArrays(1, &mesh.vertexArray);
    }
    auto identity = static_cast<MeshSlotIdentity&>(mesh);
    identity.invalidate();
    mesh = {};
    static_cast<MeshSlotIdentity&>(mesh) = identity;
    meshEpoch_ =
        std::max(meshEpoch_, std::uint32_t(identity.generation) + (identity.retired ? 1u : 0u));
}
void Renderer::destroyProgram(unsigned& program, LowMemory::Handle& owner) noexcept {
    if (owner && glObjects_) {
        glObjects_->release(owner);
        glObjects_->pump(1);
    } else if (program) {
        glDeleteProgram(program);
    }
    program = 0;
    owner = {};
}

bool Renderer::init() {
    return init(SDL_GL_GetProcAddress);
}
bool Renderer::init(GLADloadfunc loader) {
    if (!loader || !gladLoadGL(loader)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not load the OpenGL functions");
        return false;
    }
    SDL_Log("OpenGL %s on %s",
            reinterpret_cast<const char*>(glGetString(GL_VERSION)),
            reinterpret_cast<const char*>(glGetString(GL_RENDERER)));

    if (!skyboxRenderer_.init() || !skyboxFadeRenderer_.init()) {
        shutdown();
        return false;
    }
    try {
        unlitProgram_ = createProgram(loadShaderData("unlit.vert").c_str(),
                                      loadShaderData("unlit.frag").c_str());
        litProgram_ =
            createProgram(loadShaderData("lit.vert").c_str(), loadShaderData("lit.frag").c_str());
        if (!glObjects_) {
            glObjects_ = std::make_unique<GlObjectCache>();
        }
        if (unlitProgram_) {
            unlitProgramOwner_ = glObjects_->adopt(GlObjectCache::Type::Program, unlitProgram_);
        }
        if (litProgram_) {
            litProgramOwner_ = glObjects_->adopt(GlObjectCache::Type::Program, litProgram_);
        }
        if ((unlitProgram_ && !unlitProgramOwner_) || (litProgram_ && !litProgramOwner_)) {
            throw std::runtime_error("GL program ownership cache exhausted");
        }
    } catch (const std::exception& error) {
        SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Shader data: %s", error.what());
        shutdown();
        return false;
    }
    if (!unlitProgram_ || !litProgram_) {
        shutdown();
        return false;
    }

    unlitModelViewProjection_ = glGetUniformLocation(unlitProgram_, "uModelViewProjection");
    unlitColor_ = glGetUniformLocation(unlitProgram_, "uColor");
    shadowCutout_ = glGetUniformLocation(unlitProgram_, "uCutout");
    shadowAlphaTexture_ = glGetUniformLocation(unlitProgram_, "uAlphaTexture");
    shadowAlpha_ = glGetUniformLocation(unlitProgram_, "uAlpha");
    shadowTiling_ = glGetUniformLocation(unlitProgram_, "uTiling");
    shadowTextured_ = glGetUniformLocation(unlitProgram_, "uTextured");
    litInstanced_ = glGetUniformLocation(litProgram_, "uInstanced");
    litInstanceViewProjection_ = glGetUniformLocation(litProgram_, "uInstanceViewProjection");
    if (litInstanced_ >= 0 && litInstanceViewProjection_ >= 0) {
        glGenBuffers(1, &instanceBuffer_);
    } else {
        SDL_LogWarn(SDL_LOG_CATEGORY_RENDER,
                    "GPU instancing unavailable: update the packaged lit.vert shader");
    }
    litModel_ = glGetUniformLocation(litProgram_, "uModel");
    litCameraPosition_ = glGetUniformLocation(litProgram_, "uCameraPosition");
    litCheckerboard_ = glGetUniformLocation(litProgram_, "uCheckerboard");
    litCheckerTexture_ = glGetUniformLocation(litProgram_, "uCheckerTexture");
    litSpecular_ = glGetUniformLocation(litProgram_, "uSpecular");
    litModelViewProjection_ = glGetUniformLocation(litProgram_, "uModelViewProjection");
    litNormalMatrix_ = glGetUniformLocation(litProgram_, "uNormalMatrix");
    litColor_ = glGetUniformLocation(litProgram_, "uColor");

    indirectLocation_ = glGetUniformLocation(litProgram_, "uIndirectLightmap");
    hasIndirectLocation_ = glGetUniformLocation(litProgram_, "uHasIndirectLightmap");
    lightmapLocation_ = glGetUniformLocation(litProgram_, "uLightmap");
    lightmapGridLocation_ = glGetUniformLocation(litProgram_, "uLightmapGrid");
    lightCountLocation_ = glGetUniformLocation(litProgram_, "uLightCount");
    cookieSampler_ = glGetUniformLocation(litProgram_, "uCookieTexture");
    for (int i = 0; i < 16; ++i) {
        cookieRight_[i] =
            glGetUniformLocation(litProgram_, ("uCookieRight[" + std::to_string(i) + "]").c_str());
        cookieUp_[i] =
            glGetUniformLocation(litProgram_, ("uCookieUp[" + std::to_string(i) + "]").c_str());
    }
    shadowSamplerLocation_ = glGetUniformLocation(litProgram_, "uShadowTexture");
    bakedSoft_ = glGetUniformLocation(litProgram_, "uBakedSoft");
    for (int i = 0; i < 16; ++i) {
        dynamicShadow_[i] = glGetUniformLocation(
            litProgram_, ("uDynamicShadowBase[" + std::to_string(i) + "]").c_str());
    }
    softShadowLocation_ = glGetUniformLocation(litProgram_, "uSoftShadows");
    shadowViewLocation_ = glGetUniformLocation(litProgram_, "uShadowView");
    for (int i = 0; i < 16; ++i) {
        lightBakedLocations_[i] =
            glGetUniformLocation(litProgram_, ("uLightBaked[" + std::to_string(i) + "]").c_str());
        cascadeCountLocations_[i] =
            glGetUniformLocation(litProgram_, ("uCascadeCount[" + std::to_string(i) + "]").c_str());
        cascadeSplitLocations_[i] = glGetUniformLocation(
            litProgram_, ("uCascadeSplits[" + std::to_string(i) + "]").c_str());
    }
    const char* lightNames[]{"uLightPosition", "uLightColor", "uLightDirection", "uLightShadow"};
    for (int i = 0; i < Lighting::maxLights; ++i) {
        for (int field = 0; field < 4; ++field) {
            lightLocations_[i][field] = glGetUniformLocation(
                litProgram_,
                (std::string(lightNames[field]) + "[" + std::to_string(i) + "]").c_str());
        }
    }
    for (int i = 0; i < Lighting::maxShadowLayers; ++i) {
        shadowMatrixLocations_[i] =
            glGetUniformLocation(litProgram_, ("uShadowMatrix[" + std::to_string(i) + "]").c_str());
    }

    litReflective_ = glGetUniformLocation(litProgram_, "uReflective");
    environmentCube_ = glGetUniformLocation(litProgram_, "uEnvironmentCube");
    environmentPanorama_ = glGetUniformLocation(litProgram_, "uEnvironmentPanorama");
    environmentType_ = glGetUniformLocation(litProgram_, "uEnvironmentType");
    environmentColor_ = glGetUniformLocation(litProgram_, "uEnvironmentColor");
    litTree_ = glGetUniformLocation(litProgram_, "uTree");
    litTransparent_ = glGetUniformLocation(litProgram_, "uTransparent");
    litAlpha_ = glGetUniformLocation(litProgram_, "uMaterialAlpha");
    litTexture_ = glGetUniformLocation(litProgram_, "uMaterialTexture");
    litNormalTexture_ = glGetUniformLocation(litProgram_, "uNormalTexture");
    litHasTexture_ = glGetUniformLocation(litProgram_, "uHasMaterialTexture");
    litBumped_ = glGetUniformLocation(litProgram_, "uBumped");
    litStochastic_ = glGetUniformLocation(litProgram_, "uStochastic");
    litStrength_ = glGetUniformLocation(litProgram_, "uNormalStrength");
    litTiling_ = glGetUniformLocation(litProgram_, "uTiling");
    // Small generated texture: no external asset paths, with mipmaps to reduce
    // shimmer at distance and nearest magnification for crisp checker edges.
    const unsigned char checks[]{0, 0, 0, 255, 255, 255, 255, 255, 255, 0, 0, 0};
    glGenTextures(1, &checkerTexture_);
    glBindTexture(GL_TEXTURE_2D, checkerTexture_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, checks);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glGenerateMipmap(GL_TEXTURE_2D);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    // Lines often lie exactly on a surface: the grid on the plane, for example.
    // Pushing surfaces a hair back in the depth buffer lets those lines win the
    // depth test instead of showing through in patches.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 1.0f);
    return true;
}

ResourceBudget::Usage Renderer::modelBudgetUsage() const {
    ResourceBudget::Usage usage{gpuSkinning_.cpuBytes(), gpuSkinning_.gpuBytes()};
    for (const auto& entry : modelRecords_) {
        usage.cpu += entry.second->storageBytes();
    }
    for (const auto& entry : modelMeshes_) {
        const auto& mesh = meshes_.at(entry.second.index());
        usage.gpu += std::size_t(mesh.vertexCount) * sizeof(Vertex) +
                     std::size_t(mesh.indexCount) * sizeof(std::uint32_t);
    }
    for (const auto& entry : partialModelUploads_) {
        usage.gpu += entry.second.bytes;
    }
    return usage;
}
void Renderer::protectModel(const std::string& path) {
    if (!protectedModels_.insert(path).second) {
        return;
    }
    const auto found = modelRecords_.find(path);
    if (found == modelRecords_.end()) {
        return;
    }
    if (!found->second->settings.empty()) {
        protectModel(found->second->settings);
    }
    // A streamed manifest owns metadata, not resident sibling geometry.
    if (!found->second->streamed) {
        for (const auto& part : found->second->parts) {
            protectModel(part);
        }
    }
}
bool Renderer::modelPinned(const std::string& path) const {
    const auto match = [&](const std::string& root) {
        return path == root ||
               (path.size() > root.size() && path.compare(0, root.size(), root) == 0 &&
                path[root.size()] == '@');
    };
    for (const auto& root : protectedModels_) {
        if (match(root)) {
            return true;
        }
    }
    for (const auto& asset : modelAssets_) {
        if (asset.second.use_count() > 1 &&
            (match(asset.first) || asset.second->records.count(path))) {
            return true;
        }
    }
    return false;
}
ResourceBudget::Usage Renderer::trimModelBudget() {
    if (!GraphicsContext::current()) {
        return modelBudgetUsage();
    }
    for (auto it = modelMeshes_.begin(); it != modelMeshes_.end();) {
        const bool pinned = modelPinned(it->first);
        if (pinned) {
            ++it;
            continue;
        }
        auto& mesh = meshes_.at(it->second.index());
        if (glObjects_ && glObjects_->references(mesh.vertexArrayOwner) > 1) {
            ++it;
            continue;
        }
        gpuSkinning_.evict(it->first, mesh.vertexBuffer);
        destroyMesh(mesh);
        modelAssets_.erase(it->first);
        modelMeshes_.erase(it);
        return modelBudgetUsage();
    }
    for (auto it = modelRecords_.begin(); it != modelRecords_.end(); ++it) {
        if (!modelPinned(it->first) && it->second.use_count() == 1) {
            modelRecords_.erase(it);
            return modelBudgetUsage();
        }
    }
    gpuSkinning_.evictOneUnprotectedIf([&](const std::string& path) { return modelPinned(path); });
    return modelBudgetUsage();
}
void Renderer::cancelModelUpload(const std::string& path) noexcept {
    const auto found = partialModelUploads_.find(path);
    if (found == partialModelUploads_.end()) {
        return;
    }
    if (validMesh(found->second.mesh)) {
        destroyMesh(meshes_[found->second.mesh.index()]);
    }
    partialModelUploads_.erase(found);
}
void Renderer::cancelModelUploads() noexcept {
    while (!partialModelUploads_.empty()) {
        cancelModelUpload(partialModelUploads_.begin()->first);
    }
}
void Renderer::clearModelCache() {
    treeLods_.clear();
    cancelModelUploads();
    pendingModels_.clear();
    modelAttemptCursor_.clear();
    failedModels_.clear();
    gpuSkinning_.clear();
    for (const auto& entry : modelMeshes_) {
        if (validMesh(entry.second)) {
            auto& mesh = meshes_[entry.second.index()];
            destroyMesh(mesh);
        }
    }
    modelMeshes_.clear();
    modelAssets_.clear();
    modelRecords_.clear();
    modelStreamBounds_.clear();
    colliderTriangles_.clear();
    decltype(instanceBatches_){}.swap(instanceBatches_);
    hiddenVisibility_ = {};
    visibilityCandidates_ = {};
    modelError.clear();
    protectedModels_.clear();
    meshVisibility_ = {};
    // Asset invalidation is an ownership boundary, unlike steady-state draw().
    // Drop old high-water scratch storage and stale draw pointers as well.
    decltype(visibilityItems_){}.swap(visibilityItems_);
    decltype(transparentDraws_){}.swap(transparentDraws_);
    decltype(shadowCasters_){}.swap(shadowCasters_);
    visibilityCandidates_.clear();
    modelBudget_.report(modelBudgetUsage());
}
void Renderer::shutdown() {
    treeLods_.clear();
    glDeleteBuffers(1, &instanceBuffer_);
    instanceBuffer_ = 0;
    particles_.shutdown();
    terrainRenderer_.shutdown();
    cameraEffects_.shutdown();
    editorLines_.shutdown();
    lasers_.shutdown();
    decals_.shutdown();
    foliage_.shutdown();
    environment_.shutdown();
    shafts_.shutdown();
    cookies_.shutdown();
    cancelModelUploads();
    pendingModels_.clear();
    modelAttemptCursor_.clear();
    failedModels_.clear();
    gpuSkinning_.shutdown();
    editorGrid_ = {};
    gridCells_ = 0;
    gridSpacing_ = 0;
    transparentDraws_.clear();
    shadowCasters_.clear();
    lights_.clear();
    skyboxRenderer_.shutdown();
    skyboxFadeRenderer_.shutdown();
    materialTextures_.clear();
    materialCache_.clear();
    for (GpuMesh& mesh : meshes_) {
        destroyMesh(mesh);
    }
    decltype(meshes_){}.swap(meshes_);
    modelMeshes_.clear();
    modelAssets_.clear();
    modelRecords_.clear();
    modelStreamBounds_.clear();
    protectedModels_.clear();
    modelBudget_.report({});
    glDeleteTextures(1, &shadowTexture_);
    glDeleteFramebuffers(1, &shadowFramebuffer_);
    shadowTexture_ = shadowFramebuffer_ = 0;
    glDeleteTextures(1, &checkerTexture_);
    checkerTexture_ = 0;
    glDeleteBuffers(1, &colliderVertexBuffer_);
    glDeleteVertexArrays(1, &colliderVertexArray_);
    colliderVertexBuffer_ = colliderVertexArray_ = 0;

    destroyProgram(litProgram_, litProgramOwner_);
    destroyProgram(unlitProgram_, unlitProgramOwner_);
    glObjects_.reset();
}

MeshHandle Renderer::createMesh(const MeshData& data, bool allowIndexing) {
    return createPreparedMesh(data, prepareMeshUpload(data, allowIndexing));
}
MeshHandle Renderer::createPreparedMesh(const MeshData& data,
                                        const PreparedMeshUpload& prepared,
                                        bool allocateOnly) {
    const auto& indexed = prepared.indexed;
    const auto& vertices = indexed.indices.empty() ? data.vertices : indexed.vertices;
    GpuMesh mesh;
    auto cleanup = [this](GpuMesh* value) {
        if (value) {
            destroyMesh(*value);
        }
    };
    std::unique_ptr<GpuMesh, decltype(cleanup)> guard(&mesh, cleanup);
    mesh.vertexCount = static_cast<int>(vertices.size());
    mesh.low = prepared.low;
    mesh.high = prepared.high;
    mesh.radius = prepared.radius;
    mesh.lines = data.topology == MeshData::Topology::Lines;

    glGenVertexArrays(1, &mesh.vertexArray);
    glBindVertexArray(mesh.vertexArray);

    glGenBuffers(1, &mesh.vertexBuffer);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
                 allocateOnly ? nullptr : vertices.data(),
                 GL_STATIC_DRAW);

    if (!indexed.indices.empty()) {
        mesh.indexCount = int(indexed.indices.size());
        glGenBuffers(1, &mesh.indexBuffer);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                     GLsizeiptr(indexed.indices.size() * sizeof(std::uint32_t)),
                     allocateOnly ? nullptr : indexed.indices.data(),
                     GL_STATIC_DRAW);
    }

    // Attribute 0 is the position and attribute 1 the normal, as the shaders
    // expect.
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0,
                          3,
                          GL_FLOAT,
                          GL_FALSE,
                          sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1,
                          3,
                          GL_FLOAT,
                          GL_FALSE,
                          sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, normal)));

    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2,
                          2,
                          GL_FLOAT,
                          GL_FALSE,
                          sizeof(Vertex),
                          reinterpret_cast<const void*>(offsetof(Vertex, u)));
    glBindVertexArray(0);

    ownMesh(mesh);
    const auto handle = publishMesh(mesh);
    guard.release(); // generation-checked, reusable slot owns all three handles
    return handle;
}

// Decode/decompress/pose the bind mesh with a private document cache on a CPU
// worker. Only this render-thread completion path publishes cache entries/GL IDs.
void Renderer::syncAssetChanges() {
    if (assetCleanupRevision_ == modelAssetRevision && modelRevision_ == modelAssetRevision) {
        return;
    }
    std::vector<std::string> paths;
    if (!AssetChanges::since(modelRevision_, materialAssets_.root, paths)) {
        clearModelCache();
        materialCache_.clear();
        materialTextures_.clear();
        skyboxRenderer_.clear();
        skyboxFadeRenderer_.clear();
    } else {
        // Include containers/animated owners whose decoded dependency set contains
        // a changed member, but retain every unrelated GPU mesh and material.
        std::vector<std::string> affected = paths;
        for (const auto& owner : modelAssets_) {
            for (const auto& record : owner.second->records) {
                if (AssetChanges::matches(record.first, paths)) {
                    affected.push_back(owner.first);
                    break;
                }
            }
        }
        bool modelDependenciesChanged = false;
        for (const auto& path : paths) {
            modelDependenciesChanged |=
                modelAsset(path) || std::filesystem::path(path).extension().empty();
        }
        if (modelDependenciesChanged) {
            // An unfinished container has not published its dependency set yet.
            // Discard those jobs, not unrelated resident scene geometry.
            cancelModelUploads();
            pendingModels_.clear();
            modelAttemptCursor_.clear();
        }
        for (auto it = pendingModels_.begin(); it != pendingModels_.end();) {
            if (AssetChanges::matches(it->first, affected)) {
                cancelModelUpload(it->first);
                it = pendingModels_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = modelMeshes_.begin(); it != modelMeshes_.end();) {
            if (!AssetChanges::matches(it->first, affected)) {
                ++it;
                continue;
            }
            if (validMesh(it->second)) {
                auto& mesh = meshes_[it->second.index()];
                gpuSkinning_.evict(it->first, mesh.vertexBuffer);
                destroyMesh(mesh);
            }
            it = modelMeshes_.erase(it);
        }
        auto eraseMatching = [&](auto& map) {
            for (auto it = map.begin(); it != map.end();) {
                if (AssetChanges::matches(it->first, affected)) {
                    it = map.erase(it);
                } else {
                    ++it;
                }
            }
        };
        eraseMatching(modelAssets_);
        eraseMatching(modelRecords_);
        eraseMatching(modelStreamBounds_);
        eraseMatching(failedModels_);
        materialCache_.invalidate(paths);
        materialTextures_.invalidate(paths);
        skyboxRenderer_.invalidate(paths);
        skyboxFadeRenderer_.invalidate(paths);
        if (!paths.empty()) {
            occlusion.clear();
            colliderTriangles_.clear();
        }
        modelBudget_.report(modelBudgetUsage());
    }
    invalidateModelContainer();
    modelRevision_ = assetCleanupRevision_ = modelAssetRevision;
}
void Renderer::beginFrame() {
    syncAssetChanges();
    ResourceBudget::shared().beginFrame();
    ResourceBudget::shared().recoverPressure(LowMemory::coreBudget());
    modelUploads_ = 0;
    materialTextures_.beginFrame();
    if (glObjects_) {
        glObjects_->pump(12);
    }
}
bool Renderer::streamedModelBounds(const std::string& path, Vec3& low, Vec3& high) {
    auto it = modelStreamBounds_.find(path);
    if (it == modelStreamBounds_.end()) {
        // Bound metadata growth even when scripts cycle through many asset paths.
        if (modelStreamBounds_.size() >= 4096) {
            modelStreamBounds_.erase(modelStreamBounds_.begin());
        }
        StreamBounds bounds;
        bounds.available = modelMetadataBounds(materialAssets_, path, bounds.low, bounds.high);
        if (bounds.available) {
            const auto doc = modelMetadata(materialAssets_, path);
            if (doc->contains("streamedMember") && doc->value("streamedLods", false)) {
                const auto& levels = doc->at("lods");
                if (!levels.is_array() || levels.empty() || levels.size() > 2) {
                    throw std::runtime_error("Invalid streamed LOD list");
                }
                float previous = 0;
                for (const auto& level : levels) {
                    const auto threshold = level.at("distance").get<float>();
                    auto mesh = level.at("mesh").get<std::string>();
                    if (!std::isfinite(threshold) || threshold <= previous || mesh == path ||
                        !modelAsset(mesh) || !embeddedAsset(mesh) ||
                        assetContainerPath(mesh) != assetContainerPath(path)) {
                        throw std::runtime_error("Invalid streamed LOD reference");
                    }
                    previous = threshold;
                    bounds.lods.push_back({threshold, std::move(mesh)});
                }
            }
        }
        it = modelStreamBounds_.emplace(path, std::move(bounds)).first;
    }
    if (!it->second.available) {
        return false;
    }
    low = it->second.low;
    high = it->second.high;
    return true;
}
bool Renderer::selectStreamedLod(const std::string& path,
                                 const Transform& transform,
                                 Vec3 eye,
                                 MeshHandle& selected) {
    Vec3 low{}, high{};
    if (!streamedModelBounds(path, low, high)) {
        return false;
    }
    const auto& bounds = modelStreamBounds_.at(path);
    if (bounds.lods.empty()) {
        return false;
    }
    const auto center =
        modelPoint(transformMatrix(transform.position, transform.rotation, transform.scale),
                   (low + high) * .5f);
    const auto delta = center - eye;
    const auto extent = (high - low) * .5f;
    const Vec3 scaled{
        extent.x * transform.scale.x, extent.y * transform.scale.y, extent.z * transform.scale.z};
    const auto scale = std::max({std::abs(transform.scale.x),
                                 std::abs(transform.scale.y),
                                 std::abs(transform.scale.z),
                                 .001f});
    const auto distance =
        std::max(0.f, std::sqrt(dot(delta, delta)) - std::sqrt(dot(scaled, scaled))) / scale;
    const std::string* desired = &path;
    for (const auto& level : bounds.lods) {
        if (distance >= level.distance) {
            desired = &level.mesh;
        }
    }
    const auto& coarse = bounds.lods.back().mesh;
    auto resident = [&](const std::string& key) {
        const auto found = modelMeshes_.find(key);
        return found != modelMeshes_.end() && modelAssets_.count(key) && validMesh(found->second)
                   ? found->second
                   : MeshHandle{};
    };
    // Always establish a small drawable fallback before requesting refinement.
    const bool coarseReady = requestModel(coarse);
    if (coarseReady && *desired != coarse) {
        requestModel(*desired);
    }
    selected = resident(*desired);
    if (!validMesh(selected)) {
        selected = resident(coarse);
    }
    if (!validMesh(selected)) {
        // Keep a previously resident alternative while the coarse request runs.
        for (auto it = bounds.lods.rbegin(); it != bounds.lods.rend(); ++it) {
            selected = resident(it->mesh);
            if (validMesh(selected)) {
                protectModel(it->mesh);
                break;
            }
        }
        if (!validMesh(selected)) {
            selected = resident(path);
            if (validMesh(selected)) {
                protectModel(path);
            }
        }
    }
    if (validMesh(resident(*desired))) {
        protectModel(*desired);
    }
    return true;
}
bool Renderer::preloadAssets(const std::set<std::string>& paths) {
    syncAssetChanges();
    protectedModels_.clear();
    for (const auto& path : paths) {
        if (modelAsset(path)) {
            Vec3 low{}, high{};
            if (!streamedModelBounds(path, low, high)) {
                protectModel(path);
            }
        }
    }
    pumpModels();
    materialTextures_.discardUnrequested(paths);
    // Mark all resident dependencies before uploads can evict anything. An
    // oversized required set must report a cache-budget error, not thrash until
    // the loading screen times out.
    for (const auto& path : paths) {
        if (materialTexturePath(path)) {
            materialTextures_.retainForFrame(path);
        }
    }
    bool ready = true;
    for (const auto& path : paths) {
        if (modelAsset(path)) {
            Vec3 low{}, high{};
            // Static streamed geometry is requested by camera/shadow demand,
            // not made wholly resident merely to enter Play.
            if (streamedModelBounds(path, low, high)) {
                continue;
            }
            if (failedModels_.count(path)) {
                throw std::runtime_error("Cannot preload model: " + path + ": " + modelError);
            }
            if (!requestModel(path, false)) {
                ready = false;
            }
        } else if (!path.empty() && materialTexturePath(path)) {
            std::string error;
            const auto texture = materialTextures_.get(materialAssets_, path, error, false, false);
            if (!error.empty()) {
                throw std::runtime_error("Cannot preload texture: " + path + ": " + error);
            }
            if (!texture) {
                ready = false;
            }
        }
    }
    // Only requested dependencies gate Play. The cache may also contain editor
    // preview/revalidation jobs whose results are consumed only by get(path).
    // Waiting for those unrelated jobs here can never complete.
    return ready;
}

void Renderer::pumpModels(bool blocking) {
    if (!blocking && modelUploads_ >= 1) {
        return;
    }
    auto it = nextReadyAfter(pendingModels_, modelAttemptCursor_, [](auto& pending) {
        return pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    });
    if (it == pendingModels_.end()) {
        return;
    }
    do {
        modelAttemptCursor_ = it->first; // Advance even when this result must defer.
        ++modelUploads_;
        const auto path = it->first;
        auto& future = it->second;
        try {
            auto& result = future.get();
            const auto& vertices = result.upload.indexed.indices.empty()
                                       ? result.mesh.vertices
                                       : result.upload.indexed.vertices;
            const auto vertexBytes = vertices.size() * sizeof(Vertex);
            std::size_t copyBytes = 0;
            if (!modelMeshes_.count(path)) {
                const auto partial = partialModelUploads_.find(path);
                const UploadProgress initial;
                const auto& progress =
                    partial == partialModelUploads_.end() ? initial : partial->second.progress;
                const auto total = result.upload.gpuBytes(result.mesh);
                if (progress.copied() < total) {
                    copyBytes =
                        progress.next(total, progress.copied() < vertexBytes ? vertexBytes : total);
                }
            }
            // One ticket covers setup, one bounded copy and final publication.
            // Do not consume a separate setup operation: operations=1 must progress.
            Streaming::Work streamWork(copyBytes);
            // Explicit editor bounds requests may have loaded it in the meantime.
            const auto uploadedVertices = result.mesh.vertices.size();
            if (!modelMeshes_.count(path)) {
                auto [partial, inserted] = partialModelUploads_.try_emplace(path);
                auto& upload = partial->second;
                if (inserted) {
                    upload.mesh = createPreparedMesh(result.mesh, result.upload, true);
                    upload.bytes = result.upload.gpuBytes(result.mesh);
                    if (glGetError() != GL_NO_ERROR) {
                        throw std::runtime_error("Cannot allocate model upload buffers");
                    }
                    modelBudget_.report(modelBudgetUsage());
                }
                const auto& mesh = meshes_.at(upload.mesh.index());
                if (!copyModelBufferRange(upload.progress,
                                          mesh.vertexBuffer,
                                          vertices.data(),
                                          vertexBytes,
                                          mesh.indexBuffer,
                                          result.upload.indexed.indices.data(),
                                          result.upload.indexed.indices.size() *
                                              sizeof(std::uint32_t),
                                          copyBytes)) {
                    break; // retain CPU and private GPU staging
                }
                modelMeshes_.emplace(path, upload.mesh); // publish only a fully initialized buffer
                partialModelUploads_.erase(partial);     // ownership transferred, do not destroy
            } else {
                cancelModelUpload(path); // synchronous load may have won while staging
            }
            // This worker-owned upload stream is no longer needed. Runtime
            // collision/skinning records retain their separate required data.
            decltype(result.mesh.vertices){}.swap(result.mesh.vertices);
            result.upload.indexed = {};
            auto ownership = std::allocate_shared<ModelAssetOwnership>(
                LowMemory::TrackedAllocator<ModelAssetOwnership, LowMemory::Tag::Meshes>{});
            for (auto& document : result.records) {
                auto existing = modelRecords_.find(document.first);
                if (existing == modelRecords_.end()) {
                    auto record = std::allocate_shared<const RuntimeModel>(
                        LowMemory::TrackedAllocator<RuntimeModel, LowMemory::Tag::Meshes>{},
                        std::move(document.second));
                    existing = modelRecords_.emplace(document.first, std::move(record)).first;
                }
                ownership->records.emplace(document.first, existing->second);
            }
            // Expand newly decoded roots even if queueModel pinned the path
            // before its metadata was available.
            for (const auto& entry : modelRecords_) {
                if (protectedModels_.count(entry.first)) {
                    if (!entry.second->settings.empty()) {
                        protectModel(entry.second->settings);
                    }
                    if (!entry.second->streamed) {
                        for (const auto& part : entry.second->parts) {
                            protectModel(part);
                        }
                    }
                }
            }
            for (auto& source : result.skinSources) {
                gpuSkinning_.publishSource(source.first, std::move(source.second));
            }
            modelAssets_.insert_or_assign(path, std::move(ownership));
            modelBudget_.report(modelBudgetUsage());
            Diagnostics::record("model.ready", [&] {
                return path + " vertices=" + std::to_string(uploadedVertices) +
                       " records=" + std::to_string(result.records.size());
            });
            failedModels_.erase(path);
        } catch (const ResourceBudget::Deferred&) {
            // Keep successful decoded results; a worker staging exception has
            // consumed its future and must be requeued by the next request.
            if (it->second.consumedWithoutResult()) {
                pendingModels_.erase(it);
            }
            break;
        } catch (const std::exception& error) {
            cancelModelUpload(path);
            // Failed publication may still have reusable uploaded/cache entries.
            modelBudget_.report(modelBudgetUsage());
            modelError = path + ": " + error.what();
            Diagnostics::record("model.failed", [&] { return modelError; });
            if (failedModels_.size() >= 256 && !failedModels_.count(path)) {
                failedModels_.erase(failedModels_.begin());
            }
            failedModels_[path] = std::chrono::steady_clock::now();
        }
        pendingModels_.erase(path);
        break; // At most one async mesh upload per application frame.
    } while (false);
}
bool Renderer::requestModel(const std::string& path, bool waitForReady) {
    if (queueModel(path)) {
        return true;
    }
    // Compatibility hint only: no worker wait, delay loop, or private frame
    // reset can bypass the application's streaming allowance.
    if (waitForReady) {
        pumpModels(false);
    }
    return queueModel(path);
}
bool Renderer::queueModel(const std::string& path) {
    protectModel(path);
    if (modelMeshes_.count(path) && modelAssets_.count(path)) {
        return true;
    }
    if (pendingModels_.count(path) || pendingModels_.size() >= 2) {
        return false;
    }
    const auto failure = failedModels_.find(path);
    if (failure != failedModels_.end() &&
        std::chrono::steady_clock::now() - failure->second < std::chrono::seconds(2)) {
        return false;
    }
    auto request = WorkerPool::shared().submit([assets = materialAssets_, path] {
        StreamedModel result;
        ModelDocumentCache documents;
        result.mesh = loadModelAsset(assets, path, 0, -1, 0, &documents);
        result.records = runtimeModelRecords(documents);
        auto decode = [&](const std::string& key, const Json& doc) {
            if (doc.value("format", std::string{}) != "LegacyEngineMesh") {
                return;
            }
            result.animated |= doc.contains("animations") && !doc.at("animations").empty();
            if (doc.contains("bones") && doc.contains("weights") && doc.contains("vertices") &&
                (!doc.value("rigidWeights", false) || result.animated)) {
                result.skinSources.emplace(key, GpuSkinning::prepareSource(doc));
                result.animated = true;
            }
        };
        for (const auto& entry : documents) {
            decode(entry.first, (*entry.second));
            if ((*entry.second).contains("embeddedAssets")) {
                for (auto child = (*entry.second).at("embeddedAssets").begin();
                     child != (*entry.second).at("embeddedAssets").end();
                     ++child) {
                    decode(entry.first + "#" + child.key(), child.value());
                }
            }
        }
        // Typed metadata/skin streams no longer depend on the decoded DOM.
        // Drop it before indexing scratch and upload arrays overlap the mesh.
        documents.clear();
        releaseModelContainerCache();
        result.upload = prepareMeshUpload(result.mesh, !result.animated);
        // The worker's JSON and decoded images die here; only typed records and
        // upload staging streams are handed to the render thread.
        return result;
    });
    if (request) {
        Diagnostics::record("model.queue", [&] { return path; });
        pendingModels_.emplace(path, std::move(*request));
    }
    return false;
}
MeshHandle Renderer::cloneModelMesh(MeshHandle source) {
    if (!validMesh(source)) {
        throw std::runtime_error("Stale source mesh handle");
    }
    GpuMesh mesh = meshes_.at(source.index());
    mesh.poseThrottle = {};
    if (mesh.indexBuffer) {
        throw std::runtime_error("Animated mesh requires expanded vertex layout");
    }
    const auto original = mesh.vertexBuffer;
    mesh.vertexArray = mesh.vertexBuffer = mesh.indexBuffer = 0;
    mesh.vertexArrayOwner = mesh.vertexBufferOwner = mesh.indexBufferOwner = {};
    auto cleanup = [this](GpuMesh* value) {
        if (value) {
            destroyMesh(*value);
        }
    };
    std::unique_ptr<GpuMesh, decltype(cleanup)> guard(&mesh, cleanup);
    glGenVertexArrays(1, &mesh.vertexArray);
    glGenBuffers(1, &mesh.vertexBuffer);
    glBindVertexArray(mesh.vertexArray);
    glBindBuffer(GL_COPY_READ_BUFFER, original);
    glBindBuffer(GL_COPY_WRITE_BUFFER, mesh.vertexBuffer);
    const auto bytes = GLsizeiptr(mesh.vertexCount) * sizeof(Vertex);
    glBufferData(GL_COPY_WRITE_BUFFER, bytes, nullptr, GL_DYNAMIC_DRAW);
    glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, bytes);
    glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
    for (int attribute = 0; attribute < 3; ++attribute) {
        glEnableVertexAttribArray(attribute);
        glVertexAttribPointer(attribute,
                              attribute == 2 ? 2 : 3,
                              GL_FLOAT,
                              GL_FALSE,
                              sizeof(Vertex),
                              reinterpret_cast<void*>(attribute == 0   ? offsetof(Vertex, position)
                                                      : attribute == 1 ? offsetof(Vertex, normal)
                                                                       : offsetof(Vertex, u)));
    }
    glBindVertexArray(0);
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    ownMesh(mesh);
    const auto handle = publishMesh(mesh);
    guard.release();
    return handle;
}

void Renderer::draw(World& world,
                    const Mat4& viewProjection,
                    int width,
                    int height,
                    Vec3 cameraPosition,
                    int x,
                    int y,
                    bool editorView,
                    const CameraEffects* effects,
                    std::uint64_t cameraKey,
                    Entity visibilityCamera,
                    bool prefabPreview,
                    bool previewLighting,
                    bool clearWithinViewport) {
    if (backfaceCulling) {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
    } else {
        glDisable(GL_CULL_FACE);
    }
    CameraEffects composed = effects ? *effects : CameraEffects{};
    if (!composingEffects_) {
        bool found = false;
        world.each<Fog>([&](Entity e, const Fog& f) {
            if (!found && isActive(world, e) && f.enabled && Fogs::valid(f)) {
                found = true;
                composed.fog = true;
                composed.fogR = f.color.x;
                composed.fogG = f.color.y;
                composed.fogB = f.color.z;
                composed.fogDensity = f.density;
                composed.fogStart = f.start;
                composed.fogEnd = f.end;
            }
        });
        // Scene fog is independent of the camera's optional effect master switch.
        if (!composed.enabled) {
            bool fog = composed.fog;
            auto copy = composed;
            composed = CameraEffects{};
            composed.fog = fog;
            composed.fogR = copy.fogR;
            composed.fogG = copy.fogG;
            composed.fogB = copy.fogB;
            composed.fogDensity = copy.fogDensity;
            composed.fogStart = copy.fogStart;
            composed.fogEnd = copy.fogEnd;
            composed.fadeR = copy.fadeR;
            composed.fadeG = copy.fadeG;
            composed.fadeB = copy.fadeB;
            composed.fadeAmount = copy.fadeAmount;
        }
        if (CameraFx::mask(composed) && CameraFx::valid(composed)) {
            composingEffects_ = true;
            try {
                cameraEffects_.render(
                    composed, width, height, x, y, viewProjection, cameraPosition, cameraKey, [&] {
                        draw(world,
                             viewProjection,
                             width,
                             height,
                             cameraPosition,
                             0,
                             0,
                             editorView,
                             nullptr,
                             0,
                             visibilityCamera,
                             prefabPreview,
                             false,
                             clearWithinViewport);
                    });
            } catch (...) {
                composingEffects_ = false;
                throw;
            }
            composingEffects_ = false;
            return;
        }
    }
    syncAssetChanges();
    world.eachReadOnly<SpotLight>([&](Entity, const SpotLight& light) {
        materialTextures_.retainTexture(light.cookieLease, light.cookie, true);
    });
    const ViewFrustum streamingCamera(viewProjection);
    std::array<Mat4, Lighting::maxShadowLayers> streamingShadows{};
    std::size_t streamingShadowCount = 0;
    bool uncertainShadowDemand = false;
    Lighting::gather(world,
                     viewProjection,
                     cameraPosition,
                     lights_,
                     shadowSettings_.mode == 0,
                     &materialAssets_);
    for (const auto& light : lights_) {
        if (light.shadowLayer < 0) {
            continue;
        }
        try {
            if (light.type == 0 && light.shadowCount == 4) {
                const auto cascades = Lighting::buildCascades(
                    viewProjection,
                    cameraPosition,
                    light.direction,
                    light.settings.shadowDistance * 2,
                    shadowSettings_.lightResolution(light.settings.shadowQuality));
                for (const auto& matrix : cascades.matrices) {
                    streamingShadows[streamingShadowCount++] = matrix;
                }
            } else {
                for (int face = 0; face < light.shadowCount; ++face) {
                    streamingShadows[streamingShadowCount++] = Lighting::shadowMatrix(
                        light,
                        cameraPosition,
                        face,
                        shadowSettings_.lightResolution(light.settings.shadowQuality));
                }
            }
        } catch (const std::exception&) {
            uncertainShadowDemand = true; // Never cull an uncertain caster.
        }
    }
    std::set<std::uint64_t> demandedModels;
    protectedModels_.clear();
    world.eachMutable<MeshRenderer>([&](Entity entity, MeshRenderer& mesh) {
        if (mesh.model.empty()) {
            bindMeshLease(mesh);
            return;
        }
        bool demand = isActive(world, entity);
        const auto* transform = world.tryGet<Transform>(entity);
        Vec3 low{}, high{};
        if (demand && transform) {
            try {
                if (streamedModelBounds(mesh.model, low, high)) {
                    const auto center = modelPoint(
                        transformMatrix(transform->position, transform->rotation, transform->scale),
                        (low + high) * .5f);
                    const auto extent = (high - low) * .5f;
                    const Vec3 scaled{extent.x * transform->scale.x,
                                      extent.y * transform->scale.y,
                                      extent.z * transform->scale.z};
                    const auto radius = std::sqrt(dot(scaled, scaled));
                    if (std::isfinite(center.x) && std::isfinite(center.y) &&
                        std::isfinite(center.z) && std::isfinite(radius)) {
                        demand = streamingCamera.visible(center, radius) ||
                                 (mesh.castShadow && uncertainShadowDemand);
                        if (!demand && mesh.castShadow) {
                            for (std::size_t i = 0; i < streamingShadowCount; ++i) {
                                if (Lighting::visibleSphere(streamingShadows[i], center, radius)) {
                                    demand = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            } catch (const std::exception&) {
                // Let the normal request path report malformed/missing assets.
                demand = true;
            }
        }
        if (demand) {
            demandedModels.insert(RenderVisibility::key(entity));
            bool lodHandled = false;
            if (transform && mesh.lightmap.empty() && !(occlusion.valid && transform->isStatic) &&
                !world.has<Water>(entity)) {
                try {
                    lodHandled =
                        selectStreamedLod(mesh.model, *transform, cameraPosition, mesh.mesh);
                } catch (const std::exception& e) {
                    modelError = e.what();
                }
            }
            if (!lodHandled) {
                protectModel(mesh.model);
            }
            bindMeshLease(mesh);
        } else {
            // Release GPU and typed-record owners before admission/eviction.
            // Asset paths remain authoritative and can be requested next frame.
            mesh.meshLease = {};
            mesh.shaderLease = {};
            mesh.textureLease = {};
            mesh.materialLease.reset();
            mesh.modelLease.reset();
            mesh.mesh = {};
        }
    });
    pumpModels();
    gpuSkinning_.beginDraw();
    std::set<std::pair<unsigned, unsigned>> attachmentSources;
    if (PoseThrottling::enabled) {
        world.eachReadOnly<BoneAttachment>([&](Entity, const BoneAttachment& attachment) {
            if (!attachment.enabled) {
                return;
            }
            Entity ancestor = attachment.source;
            for (unsigned depth = 0; depth < 4096 && world.alive(ancestor); ++depth) {
                attachmentSources.emplace(ancestor.index, ancestor.generation);
                const auto* parent = world.tryGet<Parent>(ancestor);
                if (!parent) {
                    break;
                }
                ancestor = parent->entity;
            }
        });
    }
    const auto poseNow = SDL_GetTicks();
    poseUpdates = poseReused = 0;
    // Resolve persistent asset references before shadow and visible-mesh gathering.
    world.eachMutable<MeshRenderer>([&](Entity entity, MeshRenderer& mesh) {
        if (mesh.model.empty() || !isActive(world, entity)) {
            return;
        }
        if (!demandedModels.count(RenderVisibility::key(entity))) {
            return;
        }
        if (const auto* transform = world.tryGet<Transform>(entity);
            transform && mesh.lightmap.empty() && !(occlusion.valid && transform->isStatic) &&
            !world.has<Water>(entity)) {
            try {
                if (selectStreamedLod(mesh.model, *transform, cameraPosition, mesh.mesh)) {
                    return;
                }
            } catch (const std::exception& e) {
                modelError = e.what();
            }
        }
        if (!requestModel(mesh.model)) {
            mesh.mesh = {}; // Pending assets are skipped, never replaced by a wrong primitive.
            return;
        }
        const Animation* animation = nullptr;
        Entity current = entity;
        for (std::size_t depth = 0; depth < 4096 && world.alive(current); ++depth) {
            if (const auto* candidate = world.tryGet<Animation>(current);
                candidate && candidate->poseActive) {
                animation = candidate;
                break;
            }
            const auto* parent = world.tryGet<Parent>(current);
            if (!parent) {
                break;
            }
            current = parent->entity;
        }
        bool animated = false;
        try {
            if (animation) {
                const auto& doc = modelRecord(mesh.model);
                animated = mesh.model == animation->model || doc.settings == animation->model;
            }
            const auto key = animated ? mesh.model + "@" + std::to_string(entity.index) + ":" +
                                            std::to_string(entity.generation)
                                      : mesh.model;
            auto found = modelMeshes_.find(key);
            if (animated) {
                const auto& part = modelRecord(mesh.model);
                const auto* poseTransform = world.tryGet<Transform>(entity);
                const auto delta =
                    poseTransform ? poseTransform->position - cameraPosition : Vec3{};
                const float boundScale = poseTransform
                                             ? std::max({std::abs(poseTransform->scale.x),
                                                         std::abs(poseTransform->scale.y),
                                                         std::abs(poseTransform->scale.z)})
                                             : 1.f;
                const auto& boundMesh = meshes_.at(
                    (found != modelMeshes_.end() ? found->second : modelMeshes_.at(mesh.model))
                        .index());
                const float distance =
                    std::max(0.f, std::sqrt(dot(delta, delta)) - boundMesh.radius * boundScale);
                const auto rate = PoseThrottling::intervalMs(
                    distance,
                    !poseTransform || editorView || prefabPreview ||
                        attachmentSources.count({current.index, current.generation}));
                if (found != modelMeshes_.end() &&
                    !meshes_[found->second.index()].poseThrottle.due(*animation, poseNow, rate)) {
                    mesh.mesh = found->second;
                    ++poseReused;
                    return;
                }
                if (found == modelMeshes_.end()) {
                    const auto clone = cloneModelMesh(modelMeshes_.at(mesh.model));
                    try {
                        found = modelMeshes_.emplace(key, clone).first;
                    } catch (...) {
                        destroyMesh(meshes_.at(clone.index()));
                        throw;
                    }
                }
                auto& gpu = meshes_[found->second.index()];
                if (part.version == 2) {
                    for (const auto& path : part.parts) {
                        gpuSkinning_.prepareUpload(path);
                    }
                } else {
                    gpuSkinning_.prepareUpload(mesh.model);
                }
                if (part.version == 2) {
                    std::size_t offset = 0;
                    bool first = true;
                    gpu.radius = 0;
                    for (const auto& entry : part.parts) {
                        const auto path = entry;
                        const auto& child = modelRecord(path);
                        Vec3 low{}, high{};
                        float radius = 0;
                        gpuSkinning_.skin(path,
                                          child,
                                          part,
                                          *animation,
                                          gpu.vertexBuffer,
                                          low,
                                          high,
                                          radius,
                                          GLintptr(offset));
                        offset += child.vertexCount * sizeof(Vertex);
                        if (first) {
                            gpu.low = low;
                            gpu.high = high;
                            first = false;
                        } else {
                            gpu.low = {std::min(gpu.low.x, low.x),
                                       std::min(gpu.low.y, low.y),
                                       std::min(gpu.low.z, low.z)};
                            gpu.high = {std::max(gpu.high.x, high.x),
                                        std::max(gpu.high.y, high.y),
                                        std::max(gpu.high.z, high.z)};
                        }
                        gpu.radius = std::max(gpu.radius, radius);
                    }
                } else {
                    const auto& root = modelRecord(part.settings);
                    gpuSkinning_.skin(mesh.model,
                                      part,
                                      root,
                                      *animation,
                                      gpu.vertexBuffer,
                                      gpu.low,
                                      gpu.high,
                                      gpu.radius);
                }
                gpu.poseThrottle.mark(*animation, poseNow, rate);
                ++poseUpdates;
            }
            mesh.mesh = found->second;
            modelBudget_.report(modelBudgetUsage());
        } catch (const ResourceBudget::Deferred&) {
            // Keep the previously drawable mesh/pose while source copies resume.
            modelBudget_.report(modelBudgetUsage());
        } catch (const std::exception& e) {
            modelBudget_.report(modelBudgetUsage());
            modelError = mesh.model + ": " + e.what();
            mesh.mesh = {};
        }
    });
    world.eachMutable<MeshRenderer>([&](Entity entity, MeshRenderer& mesh) {
        if (mesh.model.empty() || demandedModels.count(RenderVisibility::key(entity))) {
            bindMeshLease(mesh);
        }
    });

    glDisable(GL_SCISSOR_TEST);
    world.eachReadOnly<SpotLight>([&](Entity, const SpotLight& light) {
        materialTextures_.retainTexture(light.cookieLease, light.cookie, true);
    });
    glViewport(x, y, width, height);
    if (clearWithinViewport) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(x, y, width, height);
    }
    glClearColor(0.10f, 0.11f, 0.13f, 1.0f);
    glStencilMask(0xff);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);

    {
        ProfileScope scope(ProfilePart::Lights);
        prepareLighting(
            world, viewProjection, cameraPosition, prefabPreview && editorView, previewLighting);
    }
    glViewport(x, y, width, height);
    const Skybox* activeSky = nullptr;
    const SkyboxTransition* skyFade = nullptr;
    world.eachReadOnly<Skybox>([&](Entity e, const Skybox& sky) {
        sky.reconcileAssetSelection();
        if (!activeSky && sky.enabled && isActive(world, e)) {
            activeSky = &sky;
            skyFade = world.has<SkyboxTransition>(e) ? world.tryGet<SkyboxTransition>(e) : nullptr;
        }
    });
    {
        ProfileScope scope(ProfilePart::Skybox);
        if (activeSky) {
            skyboxRenderer_.draw(
                skyFade ? skyFade->from : *activeSky, materialAssets_, viewProjection);
            if (skyFade) {
                glEnable(GL_BLEND);
                glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
                skyboxFadeRenderer_.draw(
                    skyFade->to, materialAssets_, viewProjection, skyFade->weight());
                glDisable(GL_BLEND);
            }
        }
    }
    auto ambientFor = [&](const Skybox* sky, const SkyboxRenderer& renderer) {
        return sky && sky->affectEnvironment
                   ? renderer.ambient() * sky->color * (.35f * sky->environmentIntensity)
                   : Vec3{.12f, .12f, .12f};
    };
    glUseProgram(litProgram_);
    Winds::upload(litProgram_, Winds::active(world));
    glUniformMatrix4fv(
        glGetUniformLocation(litProgram_, "uWindViewProjection"), 1, GL_FALSE, viewProjection.m);
    Vec3 skyAmbient = ambientFor(activeSky, skyboxRenderer_);
    if (skyFade) {
        skyAmbient = ambientFor(&skyFade->from, skyboxRenderer_) * (1 - skyFade->weight()) +
                     ambientFor(&skyFade->to, skyboxFadeRenderer_) * skyFade->weight();
    }
    if (prefabPreview && editorView) {
        skyAmbient = {std::max(skyAmbient.x, .20f),
                      std::max(skyAmbient.y, .20f),
                      std::max(skyAmbient.z, .22f)};
    }
    glUseProgram(litProgram_);
    glUniform3f(
        glGetUniformLocation(litProgram_, "uSkyAmbient"), skyAmbient.x, skyAmbient.y, skyAmbient.z);
    ProfileScope surfaces(ProfilePart::Surfaces);
    glUseProgram(litProgram_);
    const Skybox* environment = activeSky ? (skyFade ? &skyFade->from : activeSky) : nullptr;
    glUniform1i(environmentCube_, 7);
    glUniform1i(environmentPanorama_, 8);
    const auto environmentTexture = environment ? skyboxRenderer_.texture() : 0;
    glUniform1i(environmentType_, environmentTexture ? environment->type : -1);
    const Vec3 environmentColor = environment ? environment->color : Vec3{1, 1, 1};
    glUniform3f(environmentColor_, environmentColor.x, environmentColor.y, environmentColor.z);

    glActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_CUBE_MAP,
                  environment && environment->type == 0 ? environmentTexture : 0);
    glActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, environment && environment->type == 1 ? environmentTexture : 0);
    glActiveTexture(GL_TEXTURE0);
    glUniform3f(litCameraPosition_, cameraPosition.x, cameraPosition.y, cameraPosition.z);
    glUniform1i(litCheckerTexture_, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTexture_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, checkerTexture_);

    auto resolveMaterial = [&](const MeshRenderer& renderer) {
        MaterialProperties material;
        material.color = renderer.color;
        material.specular = renderer.specular;
        if (!renderer.material.empty()) {
            try {
                if (auto ready = materialCache_.request(materialAssets_, renderer.material)) {
                    material = *ready;
                }
                const auto& error = materialCache_.requestError(renderer.material);
                if (!error.empty()) {
                    materialError = error;
                }
            } catch (const std::exception& e) {
                materialError = e.what();
            }
        }
        material =
            applyMaterialOverrides(material, renderer.materialValues, renderer.materialOverrides);
        if (!validMaterial(material)) {
            materialError = "Invalid material overrides";
            material = MaterialProperties{};
        }
        return material;
    };
    const auto* visibilityPose = world.tryGet<Transform>(visibilityCamera);
    const auto* visibilityLens = world.tryGet<Camera>(visibilityCamera);
    const bool visibilityPreview = visibilityPose && visibilityLens && validCamera(*visibilityLens);
    const Mat4 cullVP =
        visibilityPreview ? cameraMatrix(*visibilityPose, *visibilityLens) : viewProjection;
    const Vec3 cullEye =
        visibilityPreview ? cameraEye(*visibilityPose, *visibilityLens) : cameraPosition;
    occlusion.begin(world, modelAssetRevision, cullVP, [&](const MeshRenderer& r) {
        return opaqueOcclusionMaterial(r);
    });
    // Never let a pending model act as an invisible baked occluder.
    if (occlusion.valid) {
        world.eachReadOnly<Transform, MeshRenderer>(
            [&](Entity e, const Transform& t, const MeshRenderer& r) {
                if (Occlusion::eligible(world, e, t, r) &&
                    (!validMesh(r.mesh) || (!r.model.empty() && !modelMeshes_.count(r.model)))) {
                    occlusion.valid = false;
                }
            });
    }
    const ViewFrustum selectedFrustum(cullVP);
    RenderVisibility::Bounds visibleBounds =
        [&](Entity e, const Transform& t, Vec3 low, Vec3 high) {
            if (!selectedFrustum.visibleBox((low + high) * .5f,
                                            (high - low) * .5f,
                                            transformMatrix(t.position, t.rotation, t.scale))) {
                return false;
            }
            return !occlusion.hidden(e, t, low, high, cullEye);
        };
    auto& hiddenEntities = hiddenVisibility_;
    hiddenEntities.clear();
    if (visibilityPreview) {
        world.eachReadOnly<Transform>([&](Entity e, const Transform& t) {
            // Chunk/instance renderers use the same selected-camera bounds predicate
            // individually. Global sky/fog and light sources are not geometry.
            if (world.has<Terrain>(e) || world.has<ParticleSystem>(e)) {
                return;
            }
            Vec3 low{-.5f, -.5f, -.5f}, high{.5f, .5f, .5f};
            bool geometry = false;
            Transform pose = t;
            if (const auto* r = world.tryGet<MeshRenderer>(e)) {
                geometry = meshBounds(r->mesh, low, high);
            }
            if (const auto* c = world.tryGet<CloudSystem>(e)) {
                low = c->size * -.5f;
                high = c->size * .5f;
                geometry = true;
            }
            if (const auto* r = world.tryGet<River>(e)) {
                float radius = r->width;
                for (auto point : r->points) {
                    radius = std::max(radius, std::sqrt(dot(point, point)) + r->width);
                }
                low = {-radius, -radius, -radius};
                high = {radius, radius, radius};
                geometry = true;
            }
            if (const auto* l = world.tryGet<Laser>(e)) {
                pose = Transform{};
                const float radius = std::max(l->glowWidth, l->impactSize);
                low = {std::min(t.position.x, l->end.x) - radius,
                       std::min(t.position.y, l->end.y) - radius,
                       std::min(t.position.z, l->end.z) - radius};
                high = {std::max(t.position.x, l->end.x) + radius,
                        std::max(t.position.y, l->end.y) + radius,
                        std::max(t.position.z, l->end.z) + radius};
                geometry = true;
            }
            if (const auto* shaft = world.tryGet<LightShafts>(e)) {
                float radius = shaft->height + std::max(shaft->width, shaft->endWidth);
                low = {-radius, -radius, -radius};
                high = {radius, radius, radius};
                geometry = true;
            }
            if (geometry && !visibleBounds(e, pose, low, high)) {
                hiddenEntities.insert(RenderVisibility::key(e));
            }
        });
    }
    hiddenEntities.seal();
    RenderVisibility::Scope visibilityScope(visibilityPreview ? &world : nullptr,
                                            visibilityPreview ? &hiddenEntities : nullptr,
                                            visibilityPreview ? &visibleBounds : nullptr);
    glEnable(GL_STENCIL_TEST);
    glStencilMask(0xff);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glUniform1i(glGetUniformLocation(litProgram_, "uWindTree"), false);
    terrainRenderer_.draw(
        world, materialAssets_, viewProjection, cameraPosition, litProgram_, lights_, &occlusion);
    glUseProgram(litProgram_);
    const auto frameWind = Winds::active(world);
    const float windBounds = 1 + frameWind.strength * frameWind.treeStrength * 4;
    const ViewFrustum frustum(viewProjection);
    auto visibleMesh = [&](const Transform& transform, const MeshRenderer& renderer) {
        if (!validMesh(renderer.mesh)) {
            return false;
        }
        const auto& mesh = meshes_[renderer.mesh.index()];
        const float bound = mesh.radius * std::max({std::abs(transform.scale.x),
                                                    std::abs(transform.scale.y),
                                                    std::abs(transform.scale.z)});
        return frustum.visible(transform.position, bound * windBounds);
    };
    visibilityItems_.clear();
    visibilityCandidates_.clear();
    world.eachReadOnly<Transform, MeshRenderer>(
        [&](Entity entity, const Transform& transform, const MeshRenderer& renderer) {
            if (!validMesh(renderer.mesh)) {
                return;
            }
            const auto& mesh = meshes_[renderer.mesh.index()];
            const auto radius = mesh.radius * std::max({std::abs(transform.scale.x),
                                                        std::abs(transform.scale.y),
                                                        std::abs(transform.scale.z)});
            const auto key = RenderVisibility::key(entity);
            const auto& p = transform.position;
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
                !std::isfinite(radius)) {
                visibilityCandidates_.insert(key);
                return; // Never reject uncertain bounds.
            }
            visibilityItems_.push_back({key, p, radius * windBounds});
        });
    meshVisibility_.update(visibilityItems_);
    visibilityStats = meshVisibility_.query(
        frustum, [&](std::uint64_t key) { visibilityCandidates_.insert(key); });
    visibilityCandidates_.seal();
    visibilityTotal = visibilityItems_.size();
    // Bake validity is manifest/assignment based; a full scene fingerprint here
    // was unused and repeated for every viewport render.
    const std::string staticState;
    // All callers cull first, before resolving materials or building draw packets.
    using InstanceKey = std::tuple<unsigned,
                                   int,
                                   bool,
                                   bool,
                                   int,
                                   std::string_view,
                                   std::string_view,
                                   std::array<float, 8>>;
    auto instanceKey = [](MeshHandle mesh,
                          int layer,
                          bool checker,
                          bool mirrored,
                          const MaterialProperties& material) -> InstanceKey {
        return {mesh.id,
                layer,
                checker,
                mirrored,
                material.shader,
                material.texture,
                material.normalMap,
                {material.color.x,
                 material.color.y,
                 material.color.z,
                 material.alpha,
                 material.normalStrength,
                 material.tilingX,
                 material.tilingY,
                 material.specular}};
    };
    auto& batches = instanceBatches_;
    for (auto& batch : batches) {
        batch.instances.clear();
        batch.renderer = nullptr;
    }
    instancedDrawCalls = instancedObjects = 0;
    treeLods_.begin(materialAssets_);
    std::set<const MeshRenderer*> treeMeshes;
    world.eachReadOnly<MeshRenderer>([&](Entity e, const MeshRenderer& mesh) {
        if (!world.has<Animation>(e) && world.has<TerrainTreeMember>(e)) {
            treeMeshes.insert(&mesh);
        }
    });
    auto drawMesh = [&](const Transform& transform,
                        const MeshRenderer& renderer,
                        const MaterialProperties& material,
                        bool collect = false,
                        int layer = 0,
                        const std::vector<InstanceData>* instances = nullptr,
                        MeshHandle forcedMesh = MeshHandle{}) {
        MeshHandle selectedMesh = forcedMesh.id == UINT32_MAX ? renderer.mesh : forcedMesh;
        // Per-view selection, never mutate the component: shadows/physics/bakes
        // always retain the full-resolution mesh. Animated clones bypass LODs.
        if (forcedMesh.id == UINT32_MAX && !renderer.model.empty() && renderer.lightmap.empty() &&
            !(occlusion.valid && transform.isStatic)) {
            const auto base = modelMeshes_.find(renderer.model);
            if (base != modelMeshes_.end() && base->second.id == renderer.mesh.id) {
                try {
                    const auto& doc = modelRecord(renderer.model);
                    float sourceScale = doc.scale;
                    if (!doc.settings.empty()) {
                        sourceScale *= modelRecord(doc.settings).scale;
                    }
                    if (!doc.lods.empty() && doc.lodSourceScale == sourceScale) {
                        const auto delta = transform.position - cameraPosition;
                        const float scale = std::max({std::abs(transform.scale.x),
                                                      std::abs(transform.scale.y),
                                                      std::abs(transform.scale.z),
                                                      .001f});
                        const float distance = std::sqrt(dot(delta, delta)) / scale;
                        float chosen = -1;
                        for (const auto& level : doc.lods) {
                            const float threshold = level.distance;
                            const auto path = level.mesh;
                            if (std::isfinite(threshold) && threshold > 0 &&
                                distance >= threshold && threshold > chosen &&
                                path != renderer.model && modelAsset(path) && requestModel(path)) {
                                selectedMesh = modelMeshes_.at(path);
                                chosen = threshold;
                            }
                        }
                    }
                } catch (const std::exception& e) {
                    modelError = e.what();
                }
            }
        }
        if (!validMesh(selectedMesh)) {
            return;
        }
        const bool windTree = material.shader == 5 || treeMeshes.count(&renderer);
        if (forcedMesh.id == UINT32_MAX && !instances && !renderer.model.empty() &&
            renderer.lightmap.empty() && treeMeshes.count(&renderer)) {
            const auto delta = transform.position - cameraPosition;
            const float radius =
                meshes_[selectedMesh.index()].radius * std::max({std::abs(transform.scale.x),
                                                                 std::abs(transform.scale.y),
                                                                 std::abs(transform.scale.z),
                                                                 .001f});
            selectedMesh = treeLods_.select(
                materialAssets_,
                renderer.model,
                selectedMesh,
                std::sqrt(dot(delta, delta)) / std::max(radius, .1f),
                [&](const MeshData& data) { return createMesh(data); },
                [&](MeshHandle handle) { return retainMesh(handle); });
        }
        const GpuMesh& mesh = meshes_[selectedMesh.index()];
        if (collect && gpuInstancing && instanceBuffer_ && !mesh.lines &&
            renderer.lightmap.empty() && material.shader != 2 && validMaterial(material) &&
            std::abs(transform.scale.x) > 1e-8f && std::abs(transform.scale.y) > 1e-8f &&
            std::abs(transform.scale.z) > 1e-8f) {
            const bool mirrored = transform.scale.x * transform.scale.y * transform.scale.z < 0;
            const auto key =
                instanceKey(selectedMesh, layer, renderer.checkerboard, mirrored, material);
            InstanceBatch* target = nullptr;
            for (auto& batch : batches) {
                if (batch.wind == windTree && instanceKey(batch.mesh,
                                                          batch.layer,
                                                          batch.checkerboard,
                                                          batch.mirrored,
                                                          batch.material) == key) {
                    target = &batch;
                    break;
                }
            }
            if (!target) {
                if (batches.size() < 64) {
                    batches.emplace_back();
                    target = &batches.back();
                } else {
                    for (auto& batch : batches) {
                        if (batch.instances.empty()) {
                            target = &batch;
                            break;
                        }
                    }
                }
                if (target) {
                    target->material = material;
                    target->mesh = selectedMesh;
                    target->layer = layer;
                    target->checkerboard = renderer.checkerboard;
                    target->mirrored = mirrored;
                    target->wind = windTree;
                }
            }
            if (target && target->instances.size() < 256) {
                if (target->instances.empty()) {
                    target->transform = transform;
                    target->renderer = &renderer;
                }
                target->instances.push_back(
                    {transformMatrix(transform.position, transform.rotation, transform.scale),
                     normalMatrix(transform.rotation, transform.scale)});
                return;
            }
            // Bounded bins/records exhausted: preserve rendering via direct draw.
        }
        const Mat4 model = transformMatrix(transform.position, transform.rotation, transform.scale);
        const Mat4 modelViewProjection = multiply(viewProjection, model);

        if (mesh.lines) {
            glUseProgram(unlitProgram_);
            glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), false);
            glUniformMatrix4fv(unlitModelViewProjection_, 1, GL_FALSE, modelViewProjection.m);
            glUniform3f(unlitColor_, renderer.color.x, renderer.color.y, renderer.color.z);
        } else {
            // A negative scale on one axis (or on all three) mirrors the
            // object, which turns the outside of its triangles from
            // counter-clockwise to clockwise.
            const Vec3& scale = transform.scale;
            const bool mirrored = scale.x * scale.y * scale.z < 0.0f;
            glFrontFace(mirrored ? GL_CW : GL_CCW);

            const Mat3 normals = normalMatrix(transform.rotation, transform.scale);
            glUseProgram(litProgram_);
            glUniform1i(litInstanced_, instances != nullptr);
            if (instances) {
                glUniformMatrix4fv(litInstanceViewProjection_, 1, GL_FALSE, viewProjection.m);
            }
            glUniformMatrix4fv(litModel_, 1, GL_FALSE, model.m);
            glUniform1i(litCheckerboard_, renderer.checkerboard ? 1 : 0);
            const auto texture = materialTextures_.get(
                materialAssets_, material.texture, materialError, false, false);
            const auto normal =
                (material.shader == 1 || material.shader == 4 || material.shader == 5)
                    ? materialTextures_.get(
                          materialAssets_, material.normalMap, materialError, false, false, false)
                    : 0;
            glActiveTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_2D, texture);
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, normal);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, checkerTexture_);
            const auto lightmap =
                transform.isStatic &&
                        lightmapValidation_.valid(materialAssets_, renderer, staticState)
                    ? materialTextures_.get(
                          materialAssets_, renderer.lightmap, materialError, true, false)
                    : 0;
            const auto indirectPath =
                lightmap ? lightmapValidation_.indirect(materialAssets_, renderer, staticState)
                         : std::string{};
            const auto indirect =
                materialTextures_.get(materialAssets_, indirectPath, materialError, true, false);
            static const std::string noTexture;
            materialTextures_.retainMaterial(renderer.textureLease,
                                             texture ? material.texture : noTexture,
                                             normal ? material.normalMap : noTexture,
                                             lightmap ? renderer.lightmap : noTexture,
                                             indirect ? indirectPath : noTexture);
            glActiveTexture(GL_TEXTURE5);
            glBindTexture(GL_TEXTURE_2D, indirect);
            glActiveTexture(GL_TEXTURE4);
            glBindTexture(GL_TEXTURE_2D, lightmap);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, checkerTexture_);
            glUniform1i(indirectLocation_, 5);
            glUniform1i(hasIndirectLocation_, lightmap && indirect);
            glUniform1i(lightmapLocation_, 4);
            glUniform1i(lightmapGridLocation_, lightmap ? renderer.lightmapGrid : 0);
            glUniform1i(bakedSoft_, lightmap && lightmapValidation_.softDirect(renderer));
            const auto manifest =
                (std::filesystem::path(renderer.lightmap).parent_path() / "bake.json")
                    .generic_string();
            for (std::size_t i = 0; i < lights_.size(); ++i) {
                const auto& l = lights_[i].settings;
                glUniform1i(lightBakedLocations_[i],
                            lightmap && l.mode == 1 &&
                                (l.bake == manifest ||
                                 (l.bake == "@legacy" && lightmapValidation_.legacy(renderer))));
            }
            glUniform1i(litReflective_, material.shader == 3);
            glUniform1i(litTransparent_, material.shader == 2);
            glUniform1i(litTree_, material.shader == 5);
            glUniform1i(glGetUniformLocation(litProgram_, "uWindTree"), windTree);
            glUniform1f(litAlpha_, material.alpha);
            glUniform1i(litTexture_, 2);
            glUniform1i(litNormalTexture_, 3);
            glUniform1i(litHasTexture_, texture != 0);
            glUniform1i(litBumped_, normal != 0);
            glUniform1i(litStochastic_, material.shader == 4);
            glUniform1f(litStrength_, material.normalStrength);
            glUniform2f(litTiling_, material.tilingX, material.tilingY);
            glUniform1f(litSpecular_, material.specular);
            glUniformMatrix4fv(litModelViewProjection_, 1, GL_FALSE, modelViewProjection.m);
            glUniformMatrix3fv(litNormalMatrix_, 1, GL_FALSE, normals.m);
            glUniform3f(litColor_, material.color.x, material.color.y, material.color.z);
        }

        const bool treeCull = material.shader == 5 && glIsEnabled(GL_CULL_FACE);
        if (treeCull) {
            glDisable(GL_CULL_FACE);
        }
        glBindVertexArray(mesh.vertexArray);
        if (instances) {
            glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer_);
            for (std::size_t start = 0; start < instances->size(); start += 1024) {
                const auto count = std::min<std::size_t>(1024, instances->size() - start);
                glBufferData(GL_ARRAY_BUFFER,
                             GLsizeiptr(count * sizeof(InstanceData)),
                             instances->data() + start,
                             GL_STREAM_DRAW);
                for (unsigned column = 0; column < 7; ++column) {
                    const unsigned attribute = 3 + column;
                    glEnableVertexAttribArray(attribute);
                    const std::size_t offset =
                        column < 4
                            ? offsetof(InstanceData, model) + column * 4 * sizeof(float)
                            : offsetof(InstanceData, normal) + (column - 4) * 3 * sizeof(float);
                    glVertexAttribPointer(attribute,
                                          column < 4 ? 4 : 3,
                                          GL_FLOAT,
                                          GL_FALSE,
                                          sizeof(InstanceData),
                                          reinterpret_cast<void*>(offset));
                    glVertexAttribDivisor(attribute, 1);
                }
                if (mesh.indexBuffer) {
                    glDrawElementsInstanced(
                        GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr, GLsizei(count));
                } else {
                    glDrawArraysInstanced(GL_TRIANGLES, 0, mesh.vertexCount, GLsizei(count));
                }
                ++instancedDrawCalls;
                instancedObjects += unsigned(count);
            }
            for (unsigned attribute = 3; attribute < 10; ++attribute) {
                glDisableVertexAttribArray(attribute);
                glVertexAttribDivisor(attribute, 0);
            }
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glUniform1i(litInstanced_, 0);
        } else {
            if (mesh.indexBuffer) {
                glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr);
            } else {
                glDrawArrays(mesh.lines ? GL_LINES : GL_TRIANGLES, 0, mesh.vertexCount);
            }
        }
        if (treeCull) {
            glEnable(GL_CULL_FACE);
        }
    };
    auto& transparent = transparentDraws_;
    transparent.clear();
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    world.eachReadOnly<Transform, MeshRenderer>(
        [&](Entity e, const Transform& t, const MeshRenderer& r) {
            if (!isActive(world, e) || !validMesh(r.mesh) || world.has<Water>(e) ||
                world.has<Camera>(e) || !visibilityCandidates_.count(RenderVisibility::key(e))) {
                return;
            }
            if (!visibilityPreview && occlusion.valid && Occlusion::eligible(world, e, t, r) &&
                opaqueOcclusionMaterial(r)) {
                const auto& gpu = meshes_[r.mesh.index()];
                if (occlusion.hidden(e, t, gpu.low, gpu.high, cameraPosition)) {
                    return;
                }
            }
            auto material = resolveMaterial(r);
            if (material.shader == 2) {
                auto delta = t.position - cameraPosition;
                transparent.push_back(
                    {t, &r, std::move(material), dot(delta, delta), transparent.size()});
            } else {
                glStencilFunc(GL_ALWAYS, LayerSettings::effective(world, e), 0xff);
                drawMesh(t,
                         r,
                         material,
                         !world.has<Animation>(e) && !world.has<Animator>(e),
                         LayerSettings::effective(world, e));
            }
        });
    // Only opaque compatible packets reorder. Per-object culling/LOD and stencil
    // layer selection have already happened; transparent ordering stays unchanged.
    for (const auto& batch : batches) {
        if (batch.instances.empty()) {
            continue;
        }
        glStencilFunc(GL_ALWAYS, batch.layer, 0xff);
        drawMesh(batch.transform,
                 *batch.renderer,
                 batch.material,
                 false,
                 batch.layer,
                 batch.instances.size() > 1 ? &batch.instances : nullptr,
                 batch.mesh);
    }
    for (auto& batch : batches) {
        batch.renderer = nullptr;
    }
    // Explicit insertion order preserves equal-depth behavior without stable_sort's temporary
    // buffer.
    foliage_.draw(world, materialAssets_, viewProjection, cameraPosition, skyAmbient);
    glDisable(GL_STENCIL_TEST);
    glStencilMask(0xff);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    decals_.draw(world, materialAssets_, viewProjection);
    std::sort(transparent.begin(), transparent.end(), [](const auto& a, const auto& b) {
        return a.distance == b.distance ? a.order < b.order : a.distance > b.distance;
    });
    if (!transparent.empty()) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
        for (const auto& item : transparent) {
            drawMesh(item.transform, *item.renderer, item.material);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    transparent.clear(); // Do not retain ECS references beyond this view.
    environment_.draw(world, materialAssets_, viewProjection, cameraPosition);
    shafts_.draw(world, materialAssets_, viewProjection, cameraPosition);
    lasers_.draw(world, viewProjection, cameraPosition);
    particles_.draw(world, materialAssets_, viewProjection, cameraPosition, editorView);
}

void Renderer::drawCollider(const Transform& transform,
                            const Collider& collider,
                            const Mat4& viewProjection,
                            float opacity) {
    const MeshOwnedArray<Vec3>* triangles = nullptr;
    if (collider.shape == ColliderShape::Mesh) {
        if (collider.model.empty()) {
            return;
        }
        const auto detail = std::clamp(collider.meshDetail, 2, 15);
        // Avoid allocating a temporary owning path key for every debug draw.
        auto found = std::find_if(
            colliderTriangles_.begin(), colliderTriangles_.end(), [&](const auto& item) {
                return item.first.first == collider.model && item.first.second == detail;
            });
        if (found == colliderTriangles_.end()) {
            if (colliderTriangles_.size() >= 4) {
                auto oldest = colliderTriangles_.end();
                for (auto it = colliderTriangles_.begin(); it != colliderTriangles_.end(); ++it) {
                    if (!it->second.pending.valid() &&
                        (oldest == colliderTriangles_.end() ||
                         it->second.touched < oldest->second.touched)) {
                        oldest = it;
                    }
                }
                if (oldest == colliderTriangles_.end()) {
                    return;
                }
                colliderTriangles_.erase(oldest);
            }
            auto job = WorkerPool::shared().submit(
                [assets = materialAssets_, path = collider.model, detail]() {
                    return simplifyMeshTriangles(loadModelAsset(assets, path), detail);
                });
            if (!job) {
                return;
            }
            found = colliderTriangles_.try_emplace(std::make_pair(collider.model, detail)).first;
            found->second.pending = std::move(*job);
        }
        auto& entry = found->second;
        entry.touched = ++colliderClock_;
        if (entry.pending.valid() &&
            entry.pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                entry.triangles = entry.pending.get();
            } catch (const std::exception& e) {
                modelError = "Mesh collider: " + std::string(e.what());
            }
            entry.ready = true; // Negative cache: do not recook a failed asset every frame.
        }
        if (!entry.ready) {
            return; // Native package resolve/import/cook stays on a CPU worker.
        }
        triangles = &entry.triangles;
    }
    drawWire(colliderWireframe(collider, transform.scale, triangles),
             transform,
             viewProjection,
             {0, 1, 0},
             opacity);
}
bool Renderer::drawOcclusionCamera(
    World& world, Entity entity, const Mat4& sceneVP, std::size_t& culled, std::size_t& tested) {
    culled = tested = 0;
    const auto* camera = world.tryGet<Camera>(entity);
    const auto* pose = world.tryGet<Transform>(entity);
    if (!camera || !pose || !validCamera(*camera)) {
        return false;
    }
    drawCamera(*pose, *camera, sceneVP);
    const auto vp = cameraMatrix(*pose, *camera);
    // A separate bake view avoids corrupting game/scene culling counters and pointers.
    Occlusion::Bake preview;
    preview.enabled = occlusion.enabled;
    preview.signature = occlusion.signature;
    preview.triangles = occlusion.triangles;
    preview.begin(world, modelAssetRevision, vp, [&](const MeshRenderer& r) {
        return opaqueOcclusionMaterial(r);
    });
    if (!preview.valid) {
        return false;
    }
    MeshData occluders;
    occluders.topology = MeshData::Topology::Lines;
    for (const auto* triangle : preview.viewTriangles) {
        for (auto pair : {std::pair<Vec3, Vec3>{triangle->a, triangle->b},
                          {triangle->b, triangle->c},
                          {triangle->c, triangle->a}}) {
            occluders.vertices.push_back({pair.first, {}});
            occluders.vertices.push_back({pair.second, {}});
        }
    }
    drawWire(occluders, Transform{}, sceneVP, {.1f, .8f, 1.f}, .35f);
    const ViewFrustum frustum(vp);
    auto bounds = [&](Entity e, const Transform& t, Vec3 low, Vec3 high) {
        if (!frustum.visibleBox((low + high) * .5f,
                                (high - low) * .5f,
                                transformMatrix(t.position, t.rotation, t.scale))) {
            return;
        }
        const bool hidden = preview.hidden(e, t, low, high, cameraEye(*pose, *camera));
        MeshData box;
        box.topology = MeshData::Topology::Lines;
        for (int i = 0; i < 8; ++i) {
            for (int axis : {1, 2, 4}) {
                if (!(i & axis)) {
                    auto corner = [&](int k) {
                        return Occlusion::point(t,
                                                {k & 1 ? high.x : low.x,
                                                 k & 2 ? high.y : low.y,
                                                 k & 4 ? high.z : low.z});
                    };
                    box.vertices.push_back({corner(i), {}});
                    box.vertices.push_back({corner(i | axis), {}});
                }
            }
        }
        drawWire(
            box, Transform{}, sceneVP, hidden ? Vec3{1, .2f, .15f} : Vec3{.2f, 1, .35f}, .85f, 2);
    };
    world.eachReadOnly<Transform, MeshRenderer>(
        [&](Entity e, const Transform& t, const MeshRenderer& r) {
            if (!Occlusion::eligible(world, e, t, r) || !opaqueOcclusionMaterial(r)) {
                return;
            }
            Vec3 low, high;
            if (meshBounds(r.mesh, low, high)) {
                bounds(e, t, low, high);
            }
        });
    world.eachReadOnly<Transform, Terrain>(
        [&](Entity e, const Transform& t, const Terrain& terrain) {
            if (!terrain.data || !Occlusion::eligible(world, e, t, MeshRenderer{})) {
                return;
            }
            const auto& d = *terrain.data;
            for (int z = 0; z < Terrains::chunkCount(d); ++z) {
                for (int x = 0; x < Terrains::chunkCount(d); ++x) {
                    const auto& b = Terrains::chunkBounds(d, x, z);
                    bounds(e, t, b.center - b.extent, b.center + b.extent);
                }
            }
        });
    culled = preview.culled;
    tested = preview.tested;
    return true;
}
void Renderer::drawCamera(const Transform& transform,
                          const Camera& camera,
                          const Mat4& viewProjection) {
    drawWire(cameraFrustumWire(camera), transform, viewProjection, {.92f, .94f, .98f});
}
void Renderer::drawVehicle(const Transform& transform, const Vehicle& v, const Mat4& vp) {
    if (!Vehicles::valid(v)) {
        return;
    }
    MeshData wire;
    wire.topology = MeshData::Topology::Lines;
    auto line = [&](Vec3 a, Vec3 b) {
        wire.vertices.push_back({a, {}});
        wire.vertices.push_back({b, {}});
    };
    for (int i = 0; i < 4; ++i) {
        const bool front = i < 2;
        const Vec3 mount{(i % 2 ? 1.f : -1.f) * v.trackWidth * .5f,
                         v.mountHeight,
                         (front ? -1.f : 1.f) * v.wheelBase * .5f};
        const auto center =
            mount - Vec3{0, v.suspensionLength * (1 - std::clamp(v.compression[i], 0.f, 1.f)), 0};
        line(mount, center);
        const float angle =
            front ? std::clamp(v.steering, -1.f, 1.f) * radians(v.maxSteerAngle) : 0;
        const Vec3 forward{std::sin(angle), 0, -std::cos(angle)};
        for (int segment = 0; segment < 20; ++segment) {
            auto point = [&](int n) {
                float a = 2 * kPi * float(n) / 20;
                return center + forward * (std::cos(a) * v.wheelRadius) +
                       Vec3{0, std::sin(a) * v.wheelRadius, 0};
            };
            line(point(segment), point(segment + 1));
        }
    }
    drawWire(wire, transform, vp, {1, .65f, .15f}, 1, 2);
}

void Renderer::drawRaycast(const Transform& transform,
                           const Raycast& query,
                           const Mat4& viewProjection,
                           float thickness) {
    MeshData wire;
    wire.topology = MeshData::Topology::Lines;
    auto line = [&](Vec3 a, Vec3 b) {
        wire.vertices.push_back({a + query.offset, {}});
        wire.vertices.push_back({b + query.offset, {}});
    };
    if (query.type == 2) {
        for (int axis = 0; axis < 3; ++axis) {
            for (int i = 0; i < 24; ++i) {
                auto point = [&](int j) {
                    float a = 2 * kPi * j / 24, u = query.radius * std::cos(a),
                          v = query.radius * std::sin(a);
                    return axis == 0 ? Vec3{0, u, v} : axis == 1 ? Vec3{u, 0, v} : Vec3{u, v, 0};
                };
                line(point(i), point(i + 1));
            }
        }
    } else {
        int count = query.type == 1 ? std::clamp(query.samples, 2, 181) : 1;
        Vec3 previous;
        for (int i = 0; i < count; ++i) {
            float a = count == 1 ? 0 : radians(-query.angle * .5f + query.angle * i / (count - 1));
            Vec3 end{query.distance * std::sin(a), 0, -query.distance * std::cos(a)};
            line({}, end);
            if (i) {
                line(previous, end);
            }
            previous = end;
        }
    }
    drawWire(wire, transform, viewProjection, {1, .75f, .2f}, 1.f, std::clamp(thickness, 1.f, 8.f));
}
void Renderer::drawAudioSource(const Transform& transform,
                               const AudioSource& source,
                               const Mat4& viewProjection) {
    drawWire(audioSourceRange(source), transform, viewProjection, audioSourceGizmoColor);
}
void Renderer::drawWire(const MeshData& wire,
                        const Transform& transform,
                        const Mat4& viewProjection,
                        Vec3 color,
                        float opacity,
                        float thickness) {
    if (wire.vertices.empty()) {
        return;
    }
    if (!colliderVertexArray_) {
        glGenVertexArrays(1, &colliderVertexArray_);
        glGenBuffers(1, &colliderVertexBuffer_);
        glBindVertexArray(colliderVertexArray_);
        glBindBuffer(GL_ARRAY_BUFFER, colliderVertexBuffer_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0,
                              3,
                              GL_FLOAT,
                              GL_FALSE,
                              sizeof(Vertex),
                              reinterpret_cast<const void*>(offsetof(Vertex, position)));
    }
    glBindVertexArray(colliderVertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, colliderVertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(wire.vertices.size() * sizeof(Vertex)),
                 wire.vertices.data(),
                 GL_STREAM_DRAW);
    const Mat4 mvp = multiply(viewProjection,
                              transformMatrix(transform.position, transform.rotation, {1, 1, 1}));
    if (thickness <= 1 || !editorLines_.bind(mvp, color, thickness)) {
        glUseProgram(unlitProgram_);
        glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), false);
        glUniformMatrix4fv(unlitModelViewProjection_, 1, GL_FALSE, mvp.m);
        glUniform3f(unlitColor_, color.x, color.y, color.z);
    }
    const bool cull = glIsEnabled(GL_CULL_FACE);
    if (thickness > 1) {
        glDisable(GL_CULL_FACE);
    }
    // Show the entire collider, including the back and the plane's hidden slab.
    const bool depthTest = glIsEnabled(GL_DEPTH_TEST);
    glDisable(GL_DEPTH_TEST);
    const bool blend = glIsEnabled(GL_BLEND);
    if (opacity < 1) {
        glEnable(GL_BLEND);
        glBlendColor(0, 0, 0, opacity);
        glBlendFuncSeparate(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA, GL_ZERO, GL_ONE);
    }
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(wire.vertices.size()));
    if (thickness > 1 && cull) {
        glEnable(GL_CULL_FACE);
    }
    if (opacity < 1) {
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        if (!blend) {
            glDisable(GL_BLEND);
        }
    }
    if (depthTest) {
        glEnable(GL_DEPTH_TEST);
    }
    glBindVertexArray(0);
}

void Renderer::drawEditorLines(const MeshData& lines,
                               const Mat4& viewProjection,
                               Vec3 color,
                               float thickness) {
    drawWire(lines, Transform{}, viewProjection, color, 1.0f, std::clamp(thickness, 1.0f, 12.0f));
}

void Renderer::prepareLighting(World& world,
                               const Mat4& viewProjection,
                               Vec3 cameraPosition,
                               bool prefabPreview,
                               bool previewLighting) {
    if (backfaceCulling) {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
    } else {
        glDisable(GL_CULL_FACE);
    }
    auto& lights = lights_;
    Lighting::gather(
        world, viewProjection, cameraPosition, lights, shadowSettings_.mode == 0, &materialAssets_);
    if (prefabPreview || (previewLighting && lights.empty())) {
        // Render-only studio rig: no ECS entities, hierarchy entries, undo records,
        // prefab serialization, baked lighting or gameplay state are modified.
        if (lights.size() > Lighting::maxLights - 2) {
            lights.resize(Lighting::maxLights - 2);
        }
        Lighting::Light key, fill;
        key.settings.shadows = fill.settings.shadows = false;
        key.settings.intensity = 1.2f;
        key.settings.color = {1.f, .95f, .88f};
        key.direction = normalize(Vec3{-.5f, -1.f, -.6f});
        fill.settings.intensity = .65f;
        fill.settings.color = {.78f, .86f, 1.f};
        fill.direction = normalize(Vec3{.7f, -.35f, .5f});
        lights.push_back(key);
        lights.push_back(fill);
    }
    std::array<Lighting::Cascades, Lighting::maxLights> cascades{};
    Vec3 shadowOrigin{}, shadowForward{0, 0, -1};
    for (std::size_t i = 0; i < lights.size(); ++i) {
        if (lights[i].type == 0 && lights[i].shadowCount == 4 && lights[i].shadowLayer >= 0) {
            try {
                cascades[i] = Lighting::buildCascades(
                    viewProjection,
                    cameraPosition,
                    lights[i].direction,
                    lights[i].settings.shadowDistance * 2,
                    shadowSettings_.lightResolution(lights[i].settings.shadowQuality));
                shadowOrigin = cascades[i].origin;
                shadowForward = cascades[i].forward;
            } catch (const std::exception& e) {
                SDL_LogWarn(
                    SDL_LOG_CATEGORY_RENDER, "CSM disabled for invalid frustum: %s", e.what());
                lights[i].shadowLayer = -1;
            }
        }
    }
    GLint framebuffer = 0, readFramebuffer = 0, frontFace = GL_CCW;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
    glGetIntegerv(GL_FRONT_FACE, &frontFace);
    bool needsShadows = false;
    for (const auto& l : lights) {
        needsShadows |= l.shadowLayer >= 0;
    }
    if (needsShadows && shadowAtlasResolution_ != shadowSettings_.resolution) {
        if (shadowTexture_) {
            glDeleteTextures(1, &shadowTexture_);
        }
        if (shadowFramebuffer_) {
            glDeleteFramebuffers(1, &shadowFramebuffer_);
        }
        shadowTexture_ = shadowFramebuffer_ = 0;
        shadowAtlasResolution_ = shadowSettings_.resolution;
    }
    if (needsShadows && !shadowTexture_) {
        glGenTextures(1, &shadowTexture_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTexture_);
        glTexImage3D(GL_TEXTURE_2D_ARRAY,
                     0,
                     GL_DEPTH_COMPONENT24,
                     shadowAtlasResolution_,
                     shadowAtlasResolution_,
                     Lighting::maxShadowLayers,
                     0,
                     GL_DEPTH_COMPONENT,
                     GL_FLOAT,
                     nullptr);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        const float border[]{1, 1, 1, 1};
        glTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_BORDER_COLOR, border);
        glGenFramebuffers(1, &shadowFramebuffer_);
    }
    auto& casters = shadowCasters_;
    casters.clear();
    if (needsShadows) {
        world.eachReadOnly<Transform, MeshRenderer>([&](Entity e,
                                                        const Transform& t,
                                                        const MeshRenderer& r) {
            if (!r.castShadow || !isActive(world, e) || world.has<Water>(e) ||
                world.has<Camera>(e) || !validMesh(r.mesh)) {
                return;
            }
            const auto& mesh = meshes_[r.mesh.index()];
            if (mesh.lines) {
                return;
            }
            MaterialProperties material;
            if (!r.material.empty()) {
                try {
                    const auto ready = materialCache_.request(materialAssets_, r.material);
                    if (!ready) {
                        return; // no opaque shadow for an unknown material
                    }
                    material = *ready;
                } catch (const std::exception& e) {
                    materialError = e.what();
                }
            }
            material = applyMaterialOverrides(material, r.materialValues, r.materialOverrides);
            if (material.shader == 2) {
                return; // alpha-blended surfaces do not cast opaque shadow silhouettes
            }

            casters.push_back(
                {&mesh,
                 transformMatrix(t.position, t.rotation, t.scale),
                 t.position,
                 mesh.radius *
                     std::max({std::abs(t.scale.x), std::abs(t.scale.y), std::abs(t.scale.z)}) *
                     (1 + Winds::active(world).strength * Winds::active(world).treeStrength * 4),
                 t.scale.x * t.scale.y * t.scale.z < 0,
                 material.shader == 5 || world.has<TerrainTreeMember>(e) || !t.isStatic ||
                     world.has<Animation>(e) ||
                     (world.has<RigidBody>(e) && world.get<RigidBody>(e).mass > 0) ||
                     world.has<CharacterController>(e),
                 material.shader == 5,
                 material.shader == 5
                     ? materialTextures_.get(
                           materialAssets_, material.texture, materialError, false, false)
                     : 0,
                 material.alpha,
                 material.tilingX,
                 material.tilingY,
                 material.shader == 5 || world.has<TerrainTreeMember>(e)});
        });
    }
    // Use spare layers for dynamic-only occluders over soft direct bakes.
    // Reapplying the full (hard-centre) static shadow would destroy the penumbra.
    int usedLayers = 0;
    for (const auto& l : lights) {
        if (l.shadowLayer >= 0) {
            usedLayers = std::max(usedLayers, l.shadowLayer + l.shadowCount);
        }
    }
    if (std::any_of(casters.begin(), casters.end(), [](const auto& c) { return c.dynamic; })) {
        for (auto& l : lights) {
            if (l.shadowLayer >= 0 && l.settings.mode == 1 && !l.settings.bake.empty() &&
                usedLayers + l.shadowCount <= Lighting::maxShadowLayers) {
                l.dynamicShadowLayer = usedLayers;
                usedLayers += l.shadowCount;
            }
        }
    }
    std::array<Mat4, Lighting::maxShadowLayers> matrices{};
    if (needsShadows) {
        glBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer_);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTexture_, 0, 0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            SDL_LogError(SDL_LOG_CATEGORY_RENDER,
                         "Shadow framebuffer incomplete; rendering lights without shadows");
            for (auto& l : lights) {
                l.shadowLayer = l.dynamicShadowLayer = -1;
            }
        }
        glUseProgram(unlitProgram_);
        glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), false);
        Winds::upload(unlitProgram_, Winds::active(world));
        glViewport(0, 0, shadowAtlasResolution_, shadowAtlasResolution_);
        glPolygonOffset(2, 4);
        for (std::size_t lightIndex = 0; lightIndex < lights.size(); ++lightIndex) {
            const auto& light = lights[lightIndex];
            for (int pass = 0; pass < 2; ++pass) {
                const int base = pass == 0 ? light.shadowLayer : light.dynamicShadowLayer;
                if (base < 0) {
                    continue;
                }
                for (int face = 0; face < light.shadowCount; ++face) {
                    const int resolution =
                        shadowSettings_.lightResolution(light.settings.shadowQuality);
                    glViewport(0, 0, resolution, resolution);
                    const int layer = base + face;
                    const Mat4 vp =
                        light.type == 0 && light.shadowCount == 4
                            ? cascades[lightIndex].matrices[face]
                            : Lighting::shadowMatrix(light, cameraPosition, face, resolution);
                    matrices[layer] = vp;
                    glFramebufferTextureLayer(
                        GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, shadowTexture_, 0, layer);
                    glClear(GL_DEPTH_BUFFER_BIT);
                    glUniform1i(shadowCutout_, false);
                    glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), false);
                    terrainRenderer_.drawDepth(world, vp, unlitModelViewProjection_, pass == 1);
                    const ViewFrustum shadowFrustum(vp);
                    for (const auto& caster : casters) {
                        if (pass == 1 && !caster.dynamic) {
                            continue;
                        }
                        if (!shadowFrustum.visible(caster.position, caster.radius)) {
                            continue;
                        }
                        const Mat4 mvp = multiply(vp, caster.model);
                        glUniformMatrix4fv(unlitModelViewProjection_, 1, GL_FALSE, mvp.m);
                        glUniform1i(shadowCutout_, caster.tree);
                        glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), caster.wind);
                        if (caster.wind) {
                            glUniformMatrix4fv(glGetUniformLocation(unlitProgram_, "uWindModel"),
                                               1,
                                               GL_FALSE,
                                               caster.model.m);
                            glUniformMatrix4fv(
                                glGetUniformLocation(unlitProgram_, "uWindViewProjection"),
                                1,
                                GL_FALSE,
                                vp.m);
                        }
                        if (caster.tree) {
                            glUniform1i(shadowAlphaTexture_, 2);
                            glUniform1i(shadowTextured_, caster.alphaTexture != 0);
                            glUniform1f(shadowAlpha_, caster.alpha);
                            glUniform2f(shadowTiling_, caster.tilingX, caster.tilingY);
                            glActiveTexture(GL_TEXTURE2);
                            glBindTexture(GL_TEXTURE_2D, caster.alphaTexture);
                            glActiveTexture(GL_TEXTURE0);
                        }
                        const bool restoreCull = caster.tree && glIsEnabled(GL_CULL_FACE);
                        if (restoreCull) {
                            glDisable(GL_CULL_FACE);
                        }
                        glFrontFace(caster.mirrored ? GL_CW : GL_CCW);
                        glBindVertexArray(caster.mesh->vertexArray);
                        if (caster.mesh->indexBuffer) {
                            glDrawElements(
                                GL_TRIANGLES, caster.mesh->indexCount, GL_UNSIGNED_INT, nullptr);
                        } else {
                            glDrawArrays(GL_TRIANGLES, 0, caster.mesh->vertexCount);
                        }
                        if (restoreCull) {
                            glEnable(GL_CULL_FACE);
                        }
                    }
                }
            }
        }
        glUniform1i(shadowCutout_, false);
        glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), false);
        glPolygonOffset(1, 1);
        glFrontFace(frontFace);
        glBindVertexArray(0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, readFramebuffer);
    }
    casters.clear();
    const auto cookieEnabled =
        cookies_.update(materialAssets_, materialTextures_, lights, materialError);
    glActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D_ARRAY, cookies_.texture());
    glActiveTexture(GL_TEXTURE0);
    glUseProgram(litProgram_);
    glUniform1i(cookieSampler_, 6);
    glUniform1i(lightCountLocation_, static_cast<int>(lights.size()));
    glUniform1i(shadowSamplerLocation_, 1);
    glUniform1i(softShadowLocation_, shadowSettings_.soft);
    if (shadowTexture_) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D_ARRAY, shadowTexture_);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,
                        GL_TEXTURE_MIN_FILTER,
                        shadowSettings_.soft ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY,
                        GL_TEXTURE_MAG_FILTER,
                        shadowSettings_.soft ? GL_LINEAR : GL_NEAREST);
        glActiveTexture(GL_TEXTURE0);
    }
    glUniform4f(shadowViewLocation_,
                shadowForward.x,
                shadowForward.y,
                shadowForward.z,
                -dot(shadowOrigin, shadowForward));
    for (std::size_t i = 0; i < lights.size(); ++i) {
        const auto& l = lights[i];
        const auto& s = l.settings;
        glUniform4f(cookieRight_[i],
                    l.right.x,
                    l.right.y,
                    l.right.z,
                    cookieEnabled[i] ? 1.f / std::tan(radians(s.outerAngle)) : 0.f);
        glUniform3f(cookieUp_[i], l.up.x, l.up.y, l.up.z);
        glUniform1i(dynamicShadow_[i], l.dynamicShadowLayer);
        glUniform1i(lightBakedLocations_[i], false); // receiver/bake-specific, set per draw
        const bool csm = l.type == 0 && l.shadowCount == 4 && l.shadowLayer >= 0;
        glUniform1i(cascadeCountLocations_[i], csm ? 4 : 1);
        const auto& splits = cascades[i].splits;
        glUniform4f(cascadeSplitLocations_[i], splits[0], splits[1], splits[2], splits[3]);
        glUniform4f(lightLocations_[i][0], l.position.x, l.position.y, l.position.z, float(l.type));
        glUniform4f(lightLocations_[i][1],
                    s.color.x * s.intensity,
                    s.color.y * s.intensity,
                    s.color.z * s.intensity,
                    s.range);
        glUniform4f(lightLocations_[i][2],
                    l.direction.x,
                    l.direction.y,
                    l.direction.z,
                    std::cos(s.outerAngle * kPi / 180));
        glUniform4f(lightLocations_[i][3],
                    float(l.shadowLayer),
                    s.shadowBias,
                    std::cos(s.innerAngle * kPi / 180),
                    float(shadowSettings_.lightResolution(s.shadowQuality)) /
                        shadowAtlasResolution_);
    }
    for (int i = 0; i < Lighting::maxShadowLayers; ++i) {
        glUniformMatrix4fv(shadowMatrixLocations_[i], 1, GL_FALSE, matrices[i].m);
    }
}

void Renderer::drawEditorGrid(const GridSettings& settings, const Mat4& vp) {
    if (!settings.visible || !settings.valid()) {
        return;
    }
    if (gridCells_ != settings.cells || gridSpacing_ != settings.spacing) {
        auto data = makeGrid(settings.cells, settings.spacing);
        if (editorGrid_.id == UINT32_MAX) {
            editorGrid_ = createMesh(data);
        } else {
            auto& mesh = meshes_[editorGrid_.index()];
            glBindBuffer(GL_ARRAY_BUFFER, mesh.vertexBuffer);
            glBufferData(GL_ARRAY_BUFFER,
                         data.vertices.size() * sizeof(Vertex),
                         data.vertices.data(),
                         GL_STATIC_DRAW);
            mesh.vertexCount = int(data.vertices.size());
            if (glObjects_) {
                glObjects_->resized(mesh.vertexBufferOwner, data.vertices.size() * sizeof(Vertex));
            }
        }
        gridCells_ = settings.cells;
        gridSpacing_ = settings.spacing;
    }
    Quat rotation{};
    if (settings.plane == 1) {
        rotation = axisAngle({1, 0, 0}, kPi * .5f);
    } else if (settings.plane == 2) {
        rotation = axisAngle({0, 0, 1}, kPi * .5f);
    }
    const auto mvp = multiply(vp, transformMatrix(settings.position, rotation, {1, 1, 1}));
    glUseProgram(unlitProgram_);
    glUniform1i(glGetUniformLocation(unlitProgram_, "uWindTree"), false);
    glUniformMatrix4fv(unlitModelViewProjection_, 1, GL_FALSE, mvp.m);
    glUniform3f(unlitColor_, settings.color.x, settings.color.y, settings.color.z);
    glDepthMask(GL_FALSE);
    glBindVertexArray(meshes_[editorGrid_.index()].vertexArray);
    glDrawArrays(GL_LINES, 0, meshes_[editorGrid_.index()].vertexCount);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE);
}

void Renderer::updateSkyboxFades(World& world, float dt) {
    bool waiting = false;
    world.each<SkyboxTransition>([&](Entity entity, const SkyboxTransition& fade) {
        if (!skyboxRenderer_.prepare(fade.from, materialAssets_) ||
            !skyboxFadeRenderer_.prepare(fade.to, materialAssets_)) {
            world.remove<SkyboxTransition>(entity);
        } else if (!skyboxRenderer_.ready() || !skyboxFadeRenderer_.ready()) {
            waiting = true;
        }
    });
    updateSkyboxTransitions(world, waiting ? 0.f : dt);
}
