#pragma once
#include "assets/asset_revision.hpp"
#include "lighting/lightmap_baker.hpp"
#include "models/model_asset.hpp"
#include "navigation/navigation.hpp"
#include "project/json_io.hpp"
#include "rendering/mesh.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <string>

// Native navmesh baking (Recast). The bake is stored in the editor-owned
// navigation system, persisted under Settings/Navigation_<hash>.json and reused
// by gameplay while the system stays valid for the current static geometry.
class QtNavigationDialog final : public QDialog {
  public:
    QtNavigationDialog(QWidget* parent,
                       World& world,
                       AssetManager assets,
                       ProjectIO::Meshes meshes,
                       Navigation::System& system,
                       std::string level)
        : QDialog(parent), world_(world), assets_(std::move(assets)), meshes_(meshes),
          system_(system), level_(std::move(level)) {
        setWindowTitle("Navigation");
        resize(560, 460);
        auto* layout = new QVBoxLayout(this);
        auto* hint = new QLabel(
            "Recast navmesh. Mark floors, obstacles and terrains Static; agent origins are at "
            "their feet. Dynamic bodies, water and animated hierarchies are excluded. Changes "
            "to static geometry require rebaking.");
        hint->setWordWrap(true);
        hint->setTextFormat(Qt::PlainText);
        layout->addWidget(hint);
        auto* form = new QFormLayout;
        cellSize_ = spin(.05, 5, .05, 2, system_.settings.cellSize);
        cellHeight_ = spin(.05, 1, .05, 2, system_.settings.cellHeight);
        radius_ = spin(.05, 5, .05, 2, system_.settings.radius);
        height_ = spin(.2, 10, .1, 2, system_.settings.height);
        climb_ = spin(0, 2, .05, 2, system_.settings.climb);
        slope_ = spin(0, 80, 1, 0, system_.settings.slope);
        form->addRow("Cell size", cellSize_);
        form->addRow("Cell height", cellHeight_);
        form->addRow("Agent radius", radius_);
        form->addRow("Agent height", height_);
        form->addRow("Max climb", climb_);
        form->addRow("Max slope", slope_);
        layout->addLayout(form);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        layout->addStretch();
        auto* buttons = new QHBoxLayout;
        auto* bake = new QPushButton("Bake navmesh");
        auto* clear = new QPushButton("Clear navmesh");
        auto* close = new QPushButton("Close");
        buttons->addWidget(bake);
        buttons->addWidget(clear);
        buttons->addStretch();
        buttons->addWidget(close);
        layout->addLayout(buttons);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(bake, &QPushButton::clicked, this, [this] { bakeNavmesh(); });
        connect(clear, &QPushButton::clicked, this, [this] { clearNavmesh(); });
        file_ = assets_.root.parent_path() / "Settings" / ("Navigation_" + key(level_) + ".json");
        loadBake();
    }

  private:
    World& world_;
    AssetManager assets_;
    ProjectIO::Meshes meshes_;
    Navigation::System& system_;
    std::string level_, signature_, status_;
    std::set<std::string> dependencies_;
    struct TerrainHash {
        unsigned revision = ~0u;
        std::uint64_t value = 0;
    };
    std::map<unsigned, TerrainHash> terrainHashes_;
    std::filesystem::path file_;
    QDoubleSpinBox *cellSize_ = nullptr, *cellHeight_ = nullptr, *radius_ = nullptr,
                   *height_ = nullptr, *climb_ = nullptr, *slope_ = nullptr;
    QLabel* status_ = nullptr;
    static QDoubleSpinBox* spin(double low, double high, double step, int decimals, double value) {
        auto* result = new QDoubleSpinBox;
        result->setRange(low, high);
        result->setSingleStep(step);
        result->setDecimals(decimals);
        result->setValue(value);
        result->setKeyboardTracking(false);
        return result;
    }
    static std::string key(const std::string& text) {
        std::uint64_t value = 14695981039346656037ull;
        for (unsigned char c : text) {
            value ^= c;
            value *= 1099511628211ull;
        }
        return std::to_string(value);
    }
    static bool eligible(World& world, Entity e, const Transform& t) {
        if (!t.isStatic || !isActive(world, e) || world.has<Water>(e) || world.has<River>(e) ||
            world.has<Camera>(e) || world.has<NavMeshObstacle>(e)) {
            return false;
        }
        if (const auto* collider = world.tryGet<Collider>(e); collider && collider->isTrigger) {
            return false;
        }
        for (unsigned depth = 0; world.alive(e); ++depth, e = getParent(world, e)) {
            if (depth >= 128 || world.has<Animation>(e) || world.has<NavMeshObstacle>(e) ||
                (world.has<RigidBody>(e) && world.get<RigidBody>(e).mass > 0) ||
                world.has<CharacterController>(e) || world.has<NavMeshAgent>(e) ||
                world.has<BoneAttachment>(e)) {
                return false;
            }
        }
        return std::abs(t.scale.x * t.scale.y * t.scale.z) > 1e-10f;
    }
    std::string signature() {
        std::vector<std::string> objects;
        world_.eachReadOnly<Transform>([&](Entity e, const Transform& t) {
            if (!eligible(world_, e, t)) {
                return;
            }
            const auto* terrain = world_.tryGet<Terrain>(e);
            const auto* mesh = world_.tryGet<MeshRenderer>(e);
            const auto* collider = world_.tryGet<Collider>(e);
            if (!terrain && !mesh && !collider) {
                return;
            }
            std::ostringstream out;
            out << std::hexfloat << t.position.x << ',' << t.position.y << ',' << t.position.z
                << ',' << t.rotation.x << ',' << t.rotation.y << ',' << t.rotation.z << ','
                << t.rotation.w << ',' << t.scale.x << ',' << t.scale.y << ',' << t.scale.z << ':';
            if (terrain && terrain->data) {
                const auto& d = *terrain->data;
                auto& hash = terrainHashes_[d.identity];
                if (hash.revision != d.shapeRevision) {
                    hash.revision = d.shapeRevision;
                    hash.value = 14695981039346656037ull;
                    const auto* bytes = reinterpret_cast<const unsigned char*>(d.heights.data());
                    for (std::size_t i = 0; i < d.heights.size() * sizeof(float); ++i) {
                        hash.value ^= bytes[i];
                        hash.value *= 1099511628211ull;
                    }
                }
                out << "T" << d.size << ':' << d.resolution << ':' << hash.value;
            } else if (mesh) {
                out << "M" << mesh->model.size() << ':' << mesh->model << ':'
                    << (mesh->model.empty() ? mesh->mesh.id : 0);
            } else {
                out << "C" << int(collider->shape) << ':' << collider->isTrigger << ':'
                    << collider->size.x << ',' << collider->size.y << ',' << collider->size.z << ':'
                    << collider->center.x << ',' << collider->center.y << ',' << collider->center.z;
            }
            objects.push_back(out.str());
        });
        std::sort(objects.begin(), objects.end());
        Json result{{"objects", objects}, {"files", Json::object()}};
        for (const auto& path : dependencies_) {
            const auto file = assets_.resolve(path);
            result["files"][path] = {
                std::filesystem::last_write_time(file).time_since_epoch().count(),
                std::filesystem::file_size(file)};
        }
        return result.dump();
    }
    void loadBake() {
        try {
            if (!std::filesystem::is_regular_file(file_)) {
                system_.clear();
                status_->setText("No navmesh for this level yet.");
                return;
            }
            signature_ = system_.load(file_);
            const auto doc = parseJson(signature_);
            for (const auto& item : doc.at("files").items()) {
                dependencies_.insert(item.key());
            }
            system_.valid = signature() == signature_;
            status_->setText(system_.valid ? "Loaded navmesh."
                                           : "Saved navmesh is stale; bake again.");
        } catch (const std::exception& error) {
            system_.clear();
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void bakeNavmesh() {
        try {
            auto& settings = system_.settings;
            settings.cellSize = float(cellSize_->value());
            settings.cellHeight = float(cellHeight_->value());
            settings.radius = float(radius_->value());
            settings.height = float(height_->value());
            settings.climb = float(climb_->value());
            settings.slope = float(slope_->value());
            world_.eachMutable<Terrain>(
                [&](Entity, Terrain& terrain) { Terrains::load(terrain, assets_); });
            Navigation::Geometry geometry;
            ModelDocumentCache cache;
            world_.eachReadOnly<Transform>([&](Entity e, const Transform& t) {
                if (!eligible(world_, e, t)) {
                    return;
                }
                MeshData mesh;
                if (const auto* terrain = world_.tryGet<Terrain>(e); terrain && terrain->data) {
                    mesh = Terrains::bakeMesh(*terrain->data);
                } else if (const auto* renderer = world_.tryGet<MeshRenderer>(e)) {
                    if (!renderer->model.empty()) {
                        mesh = loadModelAsset(assets_, renderer->model, 0, -1, 0, &cache);
                    } else {
                        mesh = Lightmapping::geometry({e, t, *renderer, {}}, assets_, meshes_);
                    }
                } else if (const auto* collider = world_.tryGet<Collider>(e);
                           collider && !collider->isTrigger) {
                    if (collider->shape != ColliderShape::Box) {
                        throw std::runtime_error(
                            "Collider-only navigation geometry currently supports boxes; use a "
                            "visible mesh for other shapes");
                    }
                    mesh = makeBox(collider->size);
                    for (auto& vertex : mesh.vertices) {
                        vertex.position = vertex.position + collider->center;
                    }
                }
                geometry.append(mesh, t);
            });
            for (const auto& entry : cache) {
                dependencies_.insert(entry.first);
            }
            system_.bake(geometry, settings);
            signature_ = signature();
            system_.save(file_, signature_);
            status_->setText(QString::fromStdString(system_.status) + " Saved to " +
                             QString::fromStdString(file_.filename().string()));
        } catch (const std::exception& error) {
            system_.clear();
            signature_.clear();
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void clearNavmesh() {
        try {
            std::filesystem::remove(file_);
            system_.clear();
            signature_.clear();
            status_->setText("Cleared navmesh.");
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
};
