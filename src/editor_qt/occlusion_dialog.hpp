#pragma once
#include "assets/asset_revision.hpp"
#include "models/model_asset.hpp"
#include "project/json_io.hpp"
#include "rendering/renderer.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <cmath>
#include <filesystem>
#include <string>

// Native occlusion bake. The bake lives in the renderer's occlusion state and is
// persisted per level under Settings/Occlusion_<hash>.json, exactly like the
// legacy window, so a bake made in either editor loads in the other.
class QtOcclusionDialog final : public QDialog {
  public:
    QtOcclusionDialog(QWidget* parent,
                      World& world,
                      AssetManager assets,
                      ProjectIO::Meshes meshes,
                      Renderer& renderer,
                      std::string level)
        : QDialog(parent), world_(world), assets_(std::move(assets)), meshes_(meshes),
          renderer_(renderer), level_(std::move(level)) {
        setWindowTitle("Occlusion culling");
        resize(560, 380);
        auto* layout = new QVBoxLayout(this);
        auto* hint = new QLabel(
            "Bakes static opaque mesh and terrain surface triangles. Only objects marked "
            "Static are tested; dynamic objects, water, animated hierarchies, transparent "
            "materials and material overrides are excluded conservatively.");
        hint->setWordWrap(true);
        hint->setTextFormat(Qt::PlainText);
        layout->addWidget(hint);
        enabled_ = new QCheckBox("Enable baked occlusion");
        layout->addWidget(enabled_);
        counts_ = new QLabel;
        counts_->setTextFormat(Qt::PlainText);
        layout->addWidget(counts_);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        layout->addStretch();
        auto* buttons = new QHBoxLayout;
        auto* bake = new QPushButton("Bake static objects");
        auto* clear = new QPushButton("Clear bake");
        auto* close = new QPushButton("Close");
        buttons->addWidget(bake);
        buttons->addWidget(clear);
        buttons->addStretch();
        buttons->addWidget(close);
        layout->addLayout(buttons);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(enabled_, &QCheckBox::toggled, this, [this](bool checked) {
            renderer_.occlusion.enabled = checked;
        });
        connect(bake, &QPushButton::clicked, this, [this] { bakeScene(); });
        connect(clear, &QPushButton::clicked, this, [this] { clearBake(); });
        file_ = assets_.root.parent_path() / "Settings" / ("Occlusion_" + key(level_) + ".json");
        renderer_.setAssetRoot(assets_.root);
        loadBake();
        refresh();
    }

  private:
    World& world_;
    AssetManager assets_;
    ProjectIO::Meshes meshes_;
    Renderer& renderer_;
    std::string level_;
    std::filesystem::path file_;
    QCheckBox* enabled_ = nullptr;
    QLabel *counts_ = nullptr, *status_ = nullptr;
    static std::string key(const std::string& level) {
        std::uint64_t hash = 14695981039346656037ull;
        for (unsigned char c : level) {
            hash ^= c;
            hash *= 1099511628211ull;
        }
        return std::to_string(hash);
    }
    static Json vec(Vec3 p) {
        return {p.x, p.y, p.z};
    }
    static Vec3 vector(const Json& j) {
        if (!j.is_array() || j.size() != 3) {
            throw std::runtime_error("Invalid occlusion vertex");
        }
        Vec3 p{j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>()};
        for (float v : {p.x, p.y, p.z}) {
            if (!std::isfinite(v) || std::abs(v) > 1e7f) {
                throw std::runtime_error("Invalid occlusion coordinate");
            }
        }
        return p;
    }
    void loadBake() {
        auto& bake = renderer_.occlusion;
        try {
            if (!std::filesystem::is_regular_file(file_)) {
                bake.clear();
                status_->setText("No bake for this level yet.");
                return;
            }
            const auto doc = readJsonFile(file_, 4 * 1024 * 1024);
            if (doc.at("version") != 1 || doc.at("level") != level_ ||
                !doc.at("triangles").is_array() || doc.at("triangles").size() > 2048) {
                throw std::runtime_error("Invalid occlusion bake");
            }
            std::vector<Occlusion::Triangle> triangles;
            for (const auto& t : doc.at("triangles")) {
                triangles.push_back({vector(t.at("a")),
                                     vector(t.at("b")),
                                     vector(t.at("c")),
                                     {t.at("index").get<std::uint32_t>(),
                                      t.at("generation").get<std::uint32_t>()}});
            }
            bake.signature = doc.at("signature").get<std::string>();
            bake.triangles = std::move(triangles);
            bake.enabled = true;
            status_->setText("Loaded bake; stale data is bypassed automatically. Re-bake if the "
                             "level changed.");
        } catch (const std::exception& error) {
            bake.clear();
            status_->setText(QString::fromUtf8(error.what()));
        }
    }
    void bakeScene() {
        auto& bake = renderer_.occlusion;
        try {
            world_.eachMutable<Terrain>(
                [&](Entity, Terrain& terrain) { Terrains::load(terrain, assets_); });
            bake.generate(
                world_,
                modelAssetRevision,
                [&](const MeshRenderer& r) {
                    if (!r.model.empty()) {
                        return loadModelAsset(assets_, r.model);
                    }
                    if (r.mesh.id == meshes_[1].id) {
                        return makePlane(16, 16);
                    }
                    if (r.mesh.id == meshes_[2].id) {
                        return makeBox({1, 1, 1});
                    }
                    if (r.mesh.id == meshes_[3].id) {
                        return makeSphere(.5f);
                    }
                    if (r.mesh.id == meshes_[4].id) {
                        return makeCapsule(.5f, 1);
                    }
                    if (r.mesh.id == meshes_[5].id) {
                        return makeCone(.5f, 1);
                    }
                    return MeshData{}; // editor lines and unknown geometry never occlude
                },
                [&](const MeshRenderer& r) { return renderer_.opaqueOcclusionMaterial(r); });
            Json doc{{"version", 1},
                     {"level", level_},
                     {"signature", bake.signature},
                     {"triangles", Json::array()}};
            for (const auto& t : bake.triangles) {
                doc["triangles"].push_back({{"a", vec(t.a)},
                                            {"b", vec(t.b)},
                                            {"c", vec(t.c)},
                                            {"index", t.owner.index},
                                            {"generation", t.owner.generation}});
            }
            writeJsonFile(file_, doc);
            bake.enabled = true;
            status_->setText(QString::fromStdString(bake.status) + " Saved to " +
                             QString::fromStdString(file_.filename().string()));
        } catch (const std::exception& error) {
            bake.clear();
            status_->setText(QString::fromUtf8(error.what()));
        }
        refresh();
    }
    void clearBake() {
        try {
            std::filesystem::remove(file_);
            renderer_.occlusion.clear();
            status_->setText("Bake cleared.");
        } catch (const std::exception& error) {
            status_->setText(QString::fromUtf8(error.what()));
        }
        refresh();
    }
    void refresh() {
        const QSignalBlocker blocker(enabled_);
        enabled_->setChecked(renderer_.occlusion.enabled);
        counts_->setText(
            QString("Baked triangles: %1 / 2048").arg(renderer_.occlusion.triangles.size()));
    }
};
