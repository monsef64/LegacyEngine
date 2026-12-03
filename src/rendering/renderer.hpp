// Draws the world with OpenGL 3.3.

#pragma once

#include "core/components.hpp"
#include "core/ecs.hpp"
#include "core/math.hpp"
#include "effects/camera_effects_renderer.hpp"
#include "effects/decal_renderer.hpp"
#include "effects/environment_renderer.hpp"
#include "effects/laser_renderer.hpp"
#include "effects/light_shafts_renderer.hpp"
#include "lighting/cookie_atlas.hpp"
#include "lighting/lighting.hpp"
#include "lighting/lightmap_state.hpp"
#include "lighting/shadow_settings.hpp"
#include "materials/material_io.hpp"
#include "particles/particle_renderer.hpp"
#include "rendering/editor_lines.hpp"
#include "rendering/gpu_skinning.hpp"
#include "rendering/material_textures.hpp"
#include "rendering/mesh.hpp"
#include "rendering/occlusion_bake.hpp"
#include "rendering/skybox_renderer.hpp"
#include "scene/editor_grid.hpp"
#include "terrain/foliage_renderer.hpp"
#include "terrain/terrain_renderer.hpp"

#include <future>
#include <map>
#include <vector>

class Renderer {
  public:
    struct MemoryUsage {
        std::size_t meshGpu = 0, textureGpu = 0, shadowGpu = 0, colliderCpu = 0, modelJsonCpu = 0;
        std::size_t meshCount = 0, modelDocumentCount = 0;
    };
    MemoryUsage memoryUsage() const {
        MemoryUsage usage;
        for (const auto& mesh : meshes_) {
            if (mesh.vertexBuffer) {
                usage.meshGpu += std::size_t(mesh.vertexCount) * sizeof(Vertex);
                ++usage.meshCount;
            }
        }
        usage.textureGpu = materialTextures_.gpuBytes();
        // Depth24 commonly occupies four bytes per texel on the driver.
        if (shadowTexture_) {
            usage.shadowGpu = std::size_t(shadowAtlasResolution_) * shadowAtlasResolution_ *
                              Lighting::maxShadowLayers * 4;
        }
        for (const auto& item : colliderTriangles_) {
            usage.colliderCpu += item.second.capacity() * sizeof(Vec3);
        }
        // DOM estimate including vector capacity, string storage and typical
        // std::map node links. No temporary serialization of large mesh arrays.
        auto jsonBytes = [](const auto& self, const Json& value) -> std::size_t {
            std::size_t bytes = sizeof(Json);
            if (value.is_string()) {
                return bytes + value.get_ref<const std::string&>().capacity();
            }
            if (value.is_array()) {
                const auto& array = value.get_ref<const Json::array_t&>();
                bytes += array.capacity() * sizeof(Json);
                for (const auto& child : array) {
                    bytes += self(self, child) - sizeof(Json);
                }
            } else if (value.is_object()) {
                for (auto it = value.begin(); it != value.end(); ++it) {
                    bytes += sizeof(std::string) + it.key().capacity() + 4 * sizeof(void*) +
                             self(self, it.value());
                }
            }
            return bytes;
        };
        for (const auto& item : modelDocuments_) {
            usage.modelJsonCpu += jsonBytes(jsonBytes, item.second);
        }
        usage.modelDocumentCount = modelDocuments_.size();
        return usage;
    }
    std::string materialError, modelError;
    bool backfaceCulling =
        true; // Ordinary mesh/terrain faces; special two-sided passes retain their own policy.
    bool gpuInstancing = true; // Opaque compatible meshes batch automatically.
    unsigned instancedDrawCalls = 0, instancedObjects = 0;
    Occlusion::Bake occlusion;
    bool opaqueOcclusionMaterial(const MeshRenderer& r) {
        if (r.materialOverrides) {
            return false;
        }
        if (r.material.empty()) {
            return true;
        }
        try {
            return materialCache_.get(materialAssets_, r.material).shader != 2;
        } catch (const std::exception&) {
            return false;
        }
    }
    const std::string& foliageError() const {
        return foliage_.error;
    }
    bool streaming() const {
        return !pendingModels_.empty() || materialTextures_.streaming() || foliage_.streaming();
    }
    void setShadowSettings(ShadowSettings settings) {
        if (settings.valid()) {
            shadowSettings_ = settings;
        }
    }
    const std::string& skyboxError() const {
        return skyboxFadeRenderer_.error.empty() ? skyboxRenderer_.error
                                                 : skyboxFadeRenderer_.error;
    }
    void setAssetRoot(const std::filesystem::path& root) {
        if (materialAssets_.root != root) {
            clearModelCache();
            occlusion.clear();
            materialCache_.clear();
            materialTextures_.clear();
            skyboxRenderer_.clear();
            skyboxFadeRenderer_.clear();
            materialAssets_.root = root;
            materialError.clear();
        }
    }
    // Shared static GPU geometry/bounds are reused by thumbnails and editors.
    // Opening a second viewer must not parse and skin every vertex again.
    bool modelBounds(const AssetManager& assets,
                     const std::string& path,
                     Vec3& low,
                     Vec3& high,
                     unsigned depth = 0,
                     bool asynchronous = false) {
        if (depth > 2) {
            throw std::runtime_error("Cyclic model reference");
        }
        setAssetRoot(assets.root);
        if (modelRevision_ != modelAssetRevision) {
            clearModelCache();
            modelRevision_ = modelAssetRevision;
        }
        if (asynchronous) {
            if (!requestModel(path, false)) {
                return false;
            }
            return meshBounds(modelMeshes_.at(path), low, high);
        }
        const auto& doc = cachedModelDocument(materialAssets_, path, &modelDocuments_);
        if (doc.at("version") == 2) {
            bool any = false;
            const auto& parts = doc.at("parts");
            if (!parts.is_array() || parts.empty() || parts.size() > 1024) {
                throw std::runtime_error("Invalid model parts");
            }
            for (const auto& part : parts) {
                Vec3 a{}, b{};
                if (!modelBounds(assets,
                                 part.at("mesh").get<std::string>(),
                                 a,
                                 b,
                                 depth + 1,
                                 asynchronous)) {
                    continue;
                }
                if (!any) {
                    low = a;
                    high = b;
                    any = true;
                } else {
                    low = {std::min(low.x, a.x), std::min(low.y, a.y), std::min(low.z, a.z)};
                    high = {std::max(high.x, b.x), std::max(high.y, b.y), std::max(high.z, b.z)};
                }
            }
            return any;
        }
        auto found = modelMeshes_.find(path);
        if (found == modelMeshes_.end()) {
            found = modelMeshes_
                        .emplace(path,
                                 createMesh(loadModelAsset(
                                     materialAssets_, path, 0, -1, 0, &modelDocuments_)))
                        .first;
        }
        return meshBounds(found->second, low, high);
    }
    // Call once, after the window's OpenGL context has been created. Returns
    // false, with the reason logged, if OpenGL cannot be set up.
    bool init();

    // Frees what init() and createMesh() created. Call it if init() succeeded,
    // before the OpenGL context is destroyed.
    bool preloadAssets(const std::set<std::string>& paths);
    void shutdown();

    // Copies a mesh to the graphics card. Put the returned handle in the
    // MeshRenderer of every entity that should be drawn with it.
    MeshHandle createMesh(const MeshData& data);

    // Clears the picture, which is `width` x `height` pixels, and draws every
    // entity that has a Transform and a MeshRenderer.
    void draw(World& world,
              const Mat4& viewProjection,
              int width,
              int height,
              Vec3 cameraPosition,
              int x = 0,
              int y = 0,
              bool editorView = true,
              const CameraEffects* effects = nullptr,
              std::uint64_t cameraKey = 0,
              Entity visibilityCamera = {},
              bool prefabPreview = false);

    bool meshBounds(MeshHandle handle, Vec3& low, Vec3& high) const {
        if (handle.id >= meshes_.size() || !meshes_[handle.id].vertexCount) {
            return false;
        }
        low = meshes_[handle.id].low;
        high = meshes_[handle.id].high;
        return true;
    }
    void updateSkyboxFades(World& world, float dt);
    void drawEditorGrid(const GridSettings& settings, const Mat4& viewProjection);

    // Green collider overlay for a selected object, drawn over the scene.
    void drawCollider(const Transform& transform,
                      const Collider& collider,
                      const Mat4& viewProjection,
                      float opacity = 1.0f);

    void
    drawVehicle(const Transform& transform, const Vehicle& vehicle, const Mat4& viewProjection);
    void drawCamera(const Transform& transform, const Camera& camera, const Mat4& viewProjection);
    void drawRaycast(const Transform& transform,
                     const Raycast& query,
                     const Mat4& viewProjection,
                     float thickness = 2.f);
    void drawAudioSource(const Transform& transform,
                         const AudioSource& source,
                         const Mat4& viewProjection);

    // Debug-only selected-camera culling overlay; never changes render visibility.
    bool drawOcclusionCamera(
        World& world, Entity camera, const Mat4& sceneVP, std::size_t& culled, std::size_t& tested);
    void drawNavigation(const MeshData& lines, const Mat4& vp) {
        drawWire(lines, Transform{}, vp, {.1f, .9f, .75f}, .8f);
    }

  private:
    SkyboxRenderer skyboxRenderer_, skyboxFadeRenderer_;
    MeshHandle editorGrid_;
    int gridCells_ = 0;
    float gridSpacing_ = 0;
    AssetManager materialAssets_;
    std::map<std::pair<std::string, int>, std::vector<Vec3>> colliderTriangles_;
    MaterialAssetCache materialCache_;
    MaterialTextureCache materialTextures_;
    ParticleRenderer particles_;
    FoliageRenderer foliage_;
    LaserRenderer lasers_;
    DecalRenderer decals_;
    EnvironmentRenderer environment_;
    LightShaftsRenderer shafts_;
    CookieAtlas cookies_;
    int cookieSampler_ = -1, cookieRight_[16]{}, cookieUp_[16]{};
    Lightmapping::ValidationCache lightmapValidation_;
    int litReflective_ = -1, environmentCube_ = -1, environmentPanorama_ = -1,
        environmentType_ = -1, environmentColor_ = -1;
    Terrains::Renderer terrainRenderer_;
    CameraFx::Renderer cameraEffects_;
    bool composingEffects_ = false;
    EditorLines editorLines_;
    int litTransparent_ = -1, litAlpha_ = -1;
    int litTexture_ = -1, litNormalTexture_ = -1, litHasTexture_ = -1, litBumped_ = -1,
        litStochastic_ = -1, litStrength_ = -1, litTiling_ = -1;
    void drawWire(const MeshData& wire,
                  const Transform& transform,
                  const Mat4& viewProjection,
                  Vec3 color,
                  float opacity = 1.0f,
                  float thickness = 1.f);
    int softShadowLocation_ = -1;
    int bakedSoft_ = -1, dynamicShadow_[16]{};
    ShadowSettings shadowSettings_;
    int shadowAtlasResolution_ = 0;
    int cascadeCountLocations_[16]{}, cascadeSplitLocations_[16]{}, shadowViewLocation_ = -1;
    int lightCountLocation_ = -1, shadowSamplerLocation_ = -1;
    int lightLocations_[16][4]{}, shadowMatrixLocations_[12]{};
    int indirectLocation_ = -1, hasIndirectLocation_ = -1;
    int lightmapLocation_ = -1, lightmapGridLocation_ = -1, lightBakedLocations_[16]{};
    unsigned int shadowTexture_ = 0, shadowFramebuffer_ = 0;
    void prepareLighting(World& world,
                         const Mat4& viewProjection,
                         Vec3 cameraPosition,
                         bool prefabPreview);
    MeshHandle audioModel_;
    unsigned int colliderVertexArray_ = 0;
    unsigned int colliderVertexBuffer_ = 0;
    struct GpuMesh {
        unsigned int vertexArray = 0;
        unsigned int vertexBuffer = 0;
        int vertexCount = 0;
        float radius = 0;
        Vec3 low{}, high{};
        bool lines = false;
    };

    struct TransparentDraw {
        Transform transform;
        const MeshRenderer* renderer;
        MaterialProperties material;
        float distance;
        std::size_t order;
    };
    struct ShadowCaster {
        const GpuMesh* mesh;
        Mat4 model;
        Vec3 position;
        float radius;
        bool mirrored;
        bool dynamic;
    };
    // Reused across Scene/Game views. Entries are valid only during draw();
    // clear keeps capacity, so steady-state frames do not rebuild these arrays.
    std::vector<TransparentDraw> transparentDraws_;
    std::vector<ShadowCaster> shadowCasters_;
    std::vector<Lighting::Light> lights_;

    struct StreamedModel {
        MeshData mesh;
        std::map<std::string, Json> documents;
        std::map<std::string, GpuSkinning::PreparedSource> skinSources;
        std::map<std::string, std::shared_ptr<const SkeletonPose>> skeletons;
    };
    std::map<std::string, std::future<StreamedModel>> pendingModels_;
    std::map<std::string, std::chrono::steady_clock::time_point> failedModels_;
    void pumpModels();
    bool queueModel(const std::string& path);
    bool requestModel(const std::string& path, bool waitForReady = true);
    MeshHandle cloneModelMesh(MeshHandle source);
    void clearModelCache();
    unsigned modelRevision_ = 0;
    std::map<std::string, MeshHandle> modelMeshes_;
    std::map<std::string, Json> modelDocuments_;
    GpuSkinning gpuSkinning_;
    std::vector<GpuMesh> meshes_; // MeshHandle::id is an index into this

    // Flat colour, for lines.
    unsigned int unlitProgram_ = 0;
    int unlitModelViewProjection_ = -1;
    int unlitColor_ = -1;

    // Bounded dynamic directional/point/spot lighting and shadows for surfaces.
    unsigned int checkerTexture_ = 0;
    unsigned int litProgram_ = 0;
    unsigned instanceBuffer_ = 0;
    int litInstanced_ = -1, litInstanceViewProjection_ = -1;
    int litModel_ = -1;
    int litCameraPosition_ = -1;
    int litCheckerboard_ = -1;
    int litCheckerTexture_ = -1;
    int litSpecular_ = -1;
    int litModelViewProjection_ = -1;
    int litNormalMatrix_ = -1;
    int litColor_ = -1;
};
