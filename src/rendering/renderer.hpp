// Draws the world with OpenGL 3.3.

#pragma once
#include "core/upload_progress.hpp"
#include "memory/pending_resource.hpp"
#include "rendering/indexed_geometry.hpp"
#include <glad/gl.h>

#include "animation/pose_throttle.hpp"
#include "core/components.hpp"
#include "core/ecs.hpp"
#include "core/math.hpp"
#include "core/resource_budget.hpp"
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
#include "rendering/gl_object_cache.hpp"
#include "rendering/gpu_skinning.hpp"
#include "rendering/material_textures.hpp"
#include "rendering/mesh.hpp"
#include "rendering/occlusion_bake.hpp"
#include "rendering/scene_bvh.hpp"
#include "rendering/skybox_renderer.hpp"
#include "rendering/tree_lod_cache.hpp"
#include "scene/editor_grid.hpp"
#include "terrain/foliage_renderer.hpp"
#include "terrain/terrain_renderer.hpp"

#include <future>
#include <map>
#include <vector>

class Renderer {
  public:
    struct MemoryUsage {
        std::size_t meshGpu = 0, textureGpu = 0, shadowGpu = 0, colliderCpu = 0,
                    modelRuntimeCpu = 0;
        std::size_t meshCount = 0, modelRecordCount = 0;
    };
    MemoryUsage memoryUsage() const {
        MemoryUsage usage;
        for (const auto& mesh : meshes_) {
            if (mesh.vertexBuffer) {
                usage.meshGpu += std::size_t(mesh.vertexCount) * sizeof(Vertex) +
                                 std::size_t(mesh.indexCount) * sizeof(std::uint32_t);
                ++usage.meshCount;
            }
        }
        usage.meshGpu += gpuSkinning_.gpuBytes();
        usage.modelRuntimeCpu += gpuSkinning_.cpuBytes();
        usage.textureGpu = materialTextures_.gpuBytes();
        // Depth24 commonly occupies four bytes per texel on the driver.
        if (shadowTexture_) {
            usage.shadowGpu = std::size_t(shadowAtlasResolution_) * shadowAtlasResolution_ *
                              Lighting::maxShadowLayers * 4;
        }
        for (const auto& item : colliderTriangles_) {
            usage.colliderCpu += item.second.triangles.capacity() * sizeof(Vec3);
        }
        for (const auto& item : modelRecords_) {
            usage.modelRuntimeCpu += item.second->storageBytes();
        }
        usage.modelRecordCount = modelRecords_.size();
        return usage;
    }
    const Cdlod::Counters& terrainCounters() const {
        return terrainRenderer_.cdlodStats();
    }
    std::string materialError, modelError;
    unsigned poseUpdates = 0, poseReused = 0;
    SceneBvh::Stats visibilityStats;
    std::size_t visibilityTotal = 0;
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
            const auto material = materialCache_.request(materialAssets_, r.material);
            return material && material->shader != 2 &&
                   material->shader != 5; // blended/cutout cards cannot be solid occluders

        } catch (const std::exception&) {
            return false;
        }
    }
    const std::string& foliageError() const {
        return foliage_.error;
    }
    bool streaming() const {
        return !pendingModels_.empty() || materialCache_.streaming() ||
               materialTextures_.streaming() || foliage_.streaming();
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
            materialAssets_.runtimeFiles = RuntimeFiles::find(root);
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
        if (modelMetadataBounds(assets, path, low, high, depth)) {
            return true;
        }
        if (!requestModel(path, !asynchronous)) {
            if (failedModels_.count(path)) {
                throw std::runtime_error(modelError);
            }
            return false; // Asynchronous decode/upload is pending, not empty geometry.
        }
        if (!meshBounds(modelMeshes_.at(path), low, high)) {
            throw std::runtime_error("Loaded model GPU mesh has no geometry: " + path);
        }
        return true;
    }

    // Call once, after the window's OpenGL context has been created. Returns
    // false, with the reason logged, if OpenGL cannot be set up.
    bool init();
    bool init(GLADloadfunc loader); // Current context/proc loader owned by the host.

    // Frees what init() and createMesh() created. Call it if init() succeeded,
    // before the OpenGL context is destroyed.
    // Call once per application frame, not once per viewport.
    void beginFrame();
    bool preloadAssets(const std::set<std::string>& paths);
    void prepareParticles(const World& world) {
        particles_.prepare(world);
    }
    void shutdown();

    // Copies a mesh to the graphics card. Put the returned handle in the
    // MeshRenderer of every entity that should be drawn with it.
    MeshHandle createMesh(const MeshData& data, bool allowIndexing = true);
    // Main-thread explicit binding for custom C++ consumers. Raw handles remain
    // renderer-local borrows; returned leases can safely outlive shutdown.
    LowMemory::ResourceLease retainMesh(MeshHandle);
    void assignMesh(MeshRenderer&, MeshHandle);
    // Owner-thread assignment boundaries for custom/editor consumers. Acquire the
    // replacement before publishing it; snapshots retain the previous revision.
    void assignModel(MeshRenderer&, const std::string& path);
    void assignMaterial(MeshRenderer&, const std::string& path);
    std::shared_ptr<const ModelAssetOwnership> retainModel(const std::string& path);
    std::shared_ptr<const MaterialProperties> retainMaterial(const std::string& path);
    void refreshAssetOwnership(MeshRenderer& component) {
        bindMeshLease(component);
    }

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
              bool prefabPreview = false,
              bool previewLighting = false,
              bool clearWithinViewport = false);

    bool meshBounds(MeshHandle handle, Vec3& low, Vec3& high) const {
        if (!validMesh(handle)) {
            return false;
        }
        low = meshes_[handle.index()].low;
        high = meshes_[handle.index()].high;
        return true;
    }
    void updateSkyboxFades(World& world, float dt);
    void drawEditorGrid(const GridSettings& settings, const Mat4& viewProjection);
    void drawEditorLines(const MeshData& lines,
                         const Mat4& viewProjection,
                         Vec3 color,
                         float thickness = 1.0f);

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
    struct ColliderGeometry {
        MeshOwnedArray<Vec3> triangles;
        std::future<MeshOwnedArray<Vec3>> pending;
        std::uint64_t touched = 0;
        bool ready = false;
    };
    std::map<std::pair<std::string, int>, ColliderGeometry> colliderTriangles_;
    std::uint64_t colliderClock_ = 0;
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
    int litTree_ = -1, litTransparent_ = -1, litAlpha_ = -1;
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
                         bool prefabPreview,
                         bool previewLighting);
    unsigned int colliderVertexArray_ = 0;
    unsigned int colliderVertexBuffer_ = 0;
    struct GpuMesh : MeshSlotIdentity {
        PoseThrottling::State poseThrottle;
        // GLuint fields below are borrows. These handles own the GL objects.
        LowMemory::Handle vertexArrayOwner, vertexBufferOwner, indexBufferOwner;
        unsigned int vertexArray = 0;
        unsigned int vertexBuffer = 0;
        unsigned int indexBuffer = 0;
        int indexCount = 0;
        int vertexCount = 0;
        float radius = 0;
        Vec3 low{}, high{};
        bool lines = false;
    };

    struct InstanceData {
        Mat4 model;
        Mat3 normal;
    };
    struct InstanceBatch {
        Transform transform;
        const MeshRenderer* renderer = nullptr;
        MaterialProperties material;
        MeshHandle mesh;
        int layer = 0;
        bool checkerboard = false, mirrored = false, wind = false;
        std::vector<InstanceData> instances;
    };
    // Reusable, bounded bin membership. Overflow draws directly, not invisibly.
    std::vector<InstanceBatch> instanceBatches_;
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
        bool tree = false;
        GLuint alphaTexture = 0;
        float alpha = 1, tilingX = 1, tilingY = 1;
        bool wind = false;
    };
    // Reused across Scene/Game views. Entries are valid only during draw();
    // clear keeps capacity, so steady-state frames do not rebuild these arrays.
    SceneBvh meshVisibility_;
    std::vector<SceneBvh::Item> visibilityItems_;
    FrameIdSet visibilityCandidates_;
    FrameIdSet hiddenVisibility_;
    std::vector<TransparentDraw> transparentDraws_;
    std::vector<ShadowCaster> shadowCasters_;
    std::vector<Lighting::Light> lights_;

    MeshHandle
    createPreparedMesh(const MeshData&, const PreparedMeshUpload&, bool allocateOnly = false);
    struct PartialModelUpload {
        MeshHandle mesh;
        UploadProgress progress;
        std::size_t bytes = 0;
    };
    std::map<std::string, PartialModelUpload> partialModelUploads_;
    void cancelModelUpload(const std::string& path) noexcept;
    void cancelModelUploads() noexcept;
    struct StreamedModel {
        MeshData mesh;
        PreparedMeshUpload upload;
        std::map<std::string, RuntimeModel> records;
        bool animated = false;
        std::map<std::string, GpuSkinning::PreparedSource> skinSources;
    };
    std::map<std::string, LowMemory::PendingResource<StreamedModel>> pendingModels_;
    std::map<std::string, std::chrono::steady_clock::time_point> failedModels_;
    std::string modelAttemptCursor_;
    unsigned modelUploads_ = 0;
    void pumpModels(bool blocking = false);
    bool queueModel(const std::string& path);
    bool requestModel(const std::string& path, bool waitForReady = false);
    MeshHandle cloneModelMesh(MeshHandle source);
    void clearModelCache();
    void syncAssetChanges();
    TreeLodCache treeLods_;
    unsigned modelRevision_ = 0, assetCleanupRevision_ = 0;
    std::map<std::string, MeshHandle> modelMeshes_;
    std::map<std::string, std::shared_ptr<const RuntimeModel>> modelRecords_;
    struct StreamBounds {
        Vec3 low{}, high{};
        bool available = false;
        ModelOwnedArray<RuntimeModel::Lod> lods;
    };
    using StreamBoundsNode = std::pair<const std::string, StreamBounds>;
    std::map<std::string,
             StreamBounds,
             std::less<std::string>,
             LowMemory::TrackedAllocator<StreamBoundsNode, LowMemory::Tag::Meshes>>
        modelStreamBounds_;
    bool streamedModelBounds(const std::string& path, Vec3& low, Vec3& high);
    bool selectStreamedLod(const std::string& path,
                           const Transform& transform,
                           Vec3 eye,
                           MeshHandle& selected);

    std::map<std::string, std::shared_ptr<const ModelAssetOwnership>> modelAssets_;
    const RuntimeModel& modelRecord(const std::string& path) const {
        return *modelRecords_.at(path);
    }
    bool modelPinned(const std::string&) const;
    GpuSkinning gpuSkinning_;
    std::unique_ptr<GlObjectCache> glObjects_; // lazy, must die with current GL context
    LowMemory::Handle unlitProgramOwner_, litProgramOwner_;
    bool validMesh(MeshHandle h) const noexcept {
        return h && h.index() < meshes_.size() && meshes_[h.index()].matches(h, h.index()) &&
               meshes_[h.index()].vertexArray;
    }
    MeshHandle publishMesh(const GpuMesh&);
    std::uint32_t meshEpoch_ = 0; // survives shutdown/reinitialization; never wraps
    void bindMeshLease(MeshRenderer&);
    void ownMesh(GpuMesh&);
    void destroyMesh(GpuMesh&) noexcept;
    void destroyProgram(unsigned&, LowMemory::Handle&) noexcept;
    std::vector<GpuMesh, LowMemory::TrackedAllocator<GpuMesh, LowMemory::Tag::Meshes>>
        meshes_; // indexed only after generation validation
    std::set<std::string> protectedModels_;
    ResourceBudget::Usage modelBudgetUsage() const;
    ResourceBudget::Usage trimModelBudget();
    void protectModel(const std::string& path);
    // Model/mesh residency is accounting-only in both CPU and GPU domains.
    ResourceBudget::Client modelBudget_{
        "models", [this] { return trimModelBudget(); }, false, false};

    // Flat colour, for lines.
    unsigned int unlitProgram_ = 0;
    int unlitModelViewProjection_ = -1;
    int unlitColor_ = -1;
    int shadowCutout_ = -1, shadowAlphaTexture_ = -1, shadowAlpha_ = -1, shadowTiling_ = -1,
        shadowTextured_ = -1;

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
