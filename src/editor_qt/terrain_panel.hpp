#pragma once
#include "assets/assets.hpp"
#include "core/components.hpp"
#include "materials/material.hpp"
#include "materials/material_io.hpp"
#include "models/model_asset.hpp"
#include "prefabs/prefab.hpp"
#include "terrain/terrain_brushes.hpp"
#include "terrain/terrain_io.hpp"
#include "terrain/terrain_tools.hpp"
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>
#include <array>
#include <functional>
#include <memory>

// Native Terrain Inspector. Tools act on the selected Terrain component in the
// open scene; strokes are committed to scene Undo once at press and once at
// release, matching the legacy editor's history behavior.
class QtTerrainPanel final : public QWidget {
    std::function<World&()> world_;
    std::function<Entity()> selected_;
    std::function<void()> commit_, changed_;
    std::filesystem::path assetRoot_;

    QTabWidget* tabs_ = nullptr;
    QLabel* status_ = nullptr;
    QCheckBox* brushEnabled_ = nullptr;
    QComboBox* tool_ = nullptr;
    QComboBox* shape_ = nullptr;
    QDoubleSpinBox* radius_ = nullptr;
    QDoubleSpinBox* strength_ = nullptr;
    QDoubleSpinBox* falloff_ = nullptr;
    QDoubleSpinBox* flatten_ = nullptr;
    QComboBox* layer_ = nullptr;

    QDoubleSpinBox* size_ = nullptr;
    QLabel* resolution_ = nullptr;
    QLabel* textureSize_ = nullptr;
    QLabel* lightmap_ = nullptr;
    QLabel* terrainAsset_ = nullptr;
    std::array<QDoubleSpinBox*, 4> edges_{};
    QLabel* heightmapPath_ = nullptr;
    QDoubleSpinBox* importScale_ = nullptr;
    QDoubleSpinBox* importOffset_ = nullptr;
    QComboBox* flatResolution_ = nullptr;
    QDoubleSpinBox* flatSize_ = nullptr;

    struct LayerWidgets {
        QComboBox* list = nullptr;
        QPushButton *material = nullptr, *albedo = nullptr, *normal = nullptr, *tint = nullptr;
        QLabel *materialLabel = nullptr, *albedoLabel = nullptr, *normalLabel = nullptr;
        QDoubleSpinBox *strength = nullptr, *tiling = nullptr;
    };
    LayerWidgets layers_;
    int layerEdit_ = 0;

    struct FoliageWidgets {
        QComboBox* list = nullptr;
        QPushButton *add = nullptr, *remove = nullptr, *asset = nullptr, *tint = nullptr;
        QLabel* assetLabel = nullptr;
        QCheckBox* billboard = nullptr;
        QDoubleSpinBox *width = nullptr, *height = nullptr, *minScale = nullptr,
                       *maxScale = nullptr, *distance = nullptr, *rate = nullptr;
    };
    FoliageWidgets grass_{}, trees_{};

    int tab_ = 0;
    int toolIndex_ = 0, shapeIndex_ = 0, layerIndex_ = 0;
    float radiusValue_ = 5, strengthValue_ = 5, falloffValue_ = .5f, flattenValue_ = 0;
    int grassType_ = 0, treeType_ = 0;
    float foliageRate_ = 100, accumulator_ = 0;
    unsigned random_ = 1337;
    bool stroking_ = false;
    QElapsedTimer strokeClock_;

    float random() {
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return float(random_ >> 8) / 16777216.f;
    }
    float value(const QDoubleSpinBox* spin) const {
        return float(spin->value());
    }
    static QLabel* label(QWidget* parent) {
        auto* result = new QLabel(parent);
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        return result;
    }
    static QDoubleSpinBox*
    spin(QWidget* parent, double minimum, double maximum, double step, int decimals) {
        auto* result = new QDoubleSpinBox(parent);
        result->setRange(minimum, maximum);
        result->setSingleStep(step);
        result->setDecimals(decimals);
        result->setKeyboardTracking(false);
        return result;
    }
    FoliageWidgets buildFoliage(QVBoxLayout* layout, bool trees) {
        FoliageWidgets widgets;
        auto* controls = new QFormLayout;
        widgets.list = new QComboBox;
        controls->addRow("Prototype", widgets.list);
        auto* buttons = new QHBoxLayout;
        widgets.add = new QPushButton(trees ? "Add tree prototype" : "Add grass prototype");
        widgets.remove = new QPushButton("Remove prototype");
        buttons->addWidget(widgets.add);
        buttons->addWidget(widgets.remove);
        controls->addRow(buttons);
        widgets.asset = new QPushButton("Choose asset…");
        widgets.assetLabel = new QLabel("Unassigned");
        widgets.assetLabel->setTextFormat(Qt::PlainText);
        controls->addRow(widgets.asset, widgets.assetLabel);
        widgets.billboard = new QCheckBox("Billboard");
        widgets.billboard->setVisible(!trees);
        controls->addRow(widgets.billboard);
        widgets.tint = new QPushButton("Tint…");
        controls->addRow(widgets.tint);
        widgets.width = spin(this, .01, 100, .05, 2);
        widgets.height = spin(this, .01, 100, .05, 2);
        widgets.minScale = spin(this, .01, 100, .05, 2);
        widgets.maxScale = spin(this, .01, 100, .05, 2);
        widgets.distance = spin(this, 1, 1000, 1, 0);
        widgets.rate = spin(this, 1, 5000, 10, 0);
        widgets.rate->setValue(foliageRate_);
        controls->addRow("Width multiplier", widgets.width);
        controls->addRow("Height multiplier", widgets.height);
        controls->addRow("Min random scale", widgets.minScale);
        controls->addRow("Max random scale", widgets.maxScale);
        controls->addRow("Draw distance (m)", widgets.distance);
        controls->addRow("Placement rate", widgets.rate);
        layout->addLayout(controls);
        auto* hint = label(this);
        hint->setText(
            "Paint in the viewport with the Scene brush enabled. Hold Shift to erase the "
            "selected prototype. Tree prefabs keep their authored colliders; none are added "
            "automatically.");
        layout->addWidget(hint);
        return widgets;
    }
    void buildUi() {
        auto* layout = new QVBoxLayout(this);
        status_ = label(this);
        layout->addWidget(status_);
        tabs_ = new QTabWidget;
        tabs_->setAccessibleName("Terrain tools");
        layout->addWidget(tabs_);

        auto* terrainTab = new QWidget;
        auto* terrainLayout = new QVBoxLayout(terrainTab);
        brushEnabled_ = new QCheckBox("Enable Scene brush");
        terrainLayout->addWidget(brushEnabled_);
        auto* controls = new QFormLayout;
        tool_ = new QComboBox;
        tool_->addItems({"Raise", "Lower", "Smooth", "Flatten", "Paint"});
        controls->addRow("Tool", tool_);
        shape_ = new QComboBox;
        for (const auto* name : Terrains::brushNames) {
            shape_->addItem(QString::fromUtf8(name));
        }
        controls->addRow("Brush shape", shape_);
        radius_ = spin(this, .1, 500, .1, 1);
        radius_->setValue(radiusValue_);
        controls->addRow("Brush radius (m)", radius_);
        strength_ = spin(this, .01, 100, .1, 2);
        strength_->setValue(strengthValue_);
        controls->addRow("Strength", strength_);
        falloff_ = spin(this, 0, 1, .05, 2);
        falloff_->setValue(falloffValue_);
        controls->addRow("Falloff", falloff_);
        flatten_ = spin(this, -10000, 10000, .1, 1);
        controls->addRow("Flatten height", flatten_);
        layer_ = new QComboBox;
        layer_->addItems({"Layer 1", "Layer 2", "Layer 3", "Layer 4"});
        controls->addRow("Paint layer", layer_);
        terrainLayout->addLayout(controls);
        auto* brushHint = label(this);
        brushHint->setText(
            "Left-drag the viewport to sculpt or paint. Alt+left remains camera orbit. "
            "Release commits one undo step and updates collision.");
        terrainLayout->addWidget(brushHint);

        auto* layerBox = new QGroupBox("Material layers");
        auto* layerForm = new QFormLayout(layerBox);
        layers_.list = new QComboBox;
        layers_.list->addItems({"Layer 1", "Layer 2", "Layer 3", "Layer 4"});
        layerForm->addRow("Layer", layers_.list);
        layers_.material = new QPushButton("Material asset…");
        layers_.materialLabel = new QLabel("(none)");
        layers_.materialLabel->setTextFormat(Qt::PlainText);
        layerForm->addRow(layers_.material, layers_.materialLabel);
        layers_.albedo = new QPushButton("Albedo texture…");
        layers_.albedoLabel = new QLabel("(none)");
        layers_.albedoLabel->setTextFormat(Qt::PlainText);
        layerForm->addRow(layers_.albedo, layers_.albedoLabel);
        layers_.normal = new QPushButton("Normal map…");
        layers_.normalLabel = new QLabel("(none)");
        layers_.normalLabel->setTextFormat(Qt::PlainText);
        layerForm->addRow(layers_.normal, layers_.normalLabel);
        layers_.strength = spin(layerBox, 0, 4, .05, 2);
        layerForm->addRow("Normal strength", layers_.strength);
        layers_.tiling = spin(layerBox, .1, 1000, .1, 1);
        layerForm->addRow("Tiles per reference span", layers_.tiling);
        layers_.tint = new QPushButton("Tint…");
        layerForm->addRow(layers_.tint);
        auto* layerHint = label(layerBox);
        layerHint->setText("A material asset supplies albedo and normal maps; the direct map "
                           "fields apply when no material is selected. Tint, strength and "
                           "tiling multiply the material settings.");
        layerForm->addRow(layerHint);
        terrainLayout->addWidget(layerBox);

        auto* settings = new QGroupBox("Terrain asset");
        auto* settingsForm = new QFormLayout(settings);
        size_ = spin(settings, 1, 10000, 1, 1);
        settingsForm->addRow("Size (m)", size_);
        auto* applySize = new QPushButton("Apply terrain size");
        settingsForm->addRow(applySize);
        resolution_ = new QLabel;
        settingsForm->addRow("Height samples", resolution_);
        textureSize_ = new QLabel;
        settingsForm->addRow("Texture reference span", textureSize_);
        terrainAsset_ = new QLabel;
        settingsForm->addRow("Asset", terrainAsset_);
        lightmap_ = new QLabel;
        settingsForm->addRow("Baked atlas", lightmap_);
        auto* clearBake = new QPushButton("Clear terrain bake");
        settingsForm->addRow(clearBake);
        auto* save = new QPushButton("Save .terrain asset");
        settingsForm->addRow(save);
        terrainLayout->addWidget(settings);

        auto* edgeBox = new QGroupBox("Perimeter edges (outward metres)");
        auto* edgeForm = new QFormLayout(edgeBox);
        const char* names[]{"-Z edge", "+X edge", "+Z edge", "-X edge"};
        for (int i = 0; i < 4; ++i) {
            edges_[i] = spin(edgeBox, -10000, 10000, .1, 1);
            edgeForm->addRow(names[i], edges_[i]);
        }
        auto* edgeHint = label(edgeBox);
        edgeHint->setText("Each edge moves only its perimeter row from the existing geometry. "
                          "Dragging inward stops at the adjacent row to avoid folded cells.");
        edgeForm->addRow(edgeHint);
        terrainLayout->addWidget(edgeBox);

        auto* importBox = new QGroupBox("Heightmap import");
        auto* importForm = new QFormLayout(importBox);
        heightmapPath_ = new QLabel("(not selected)");
        auto* chooseHeightmap = new QPushButton("Choose heightmap…");
        importForm->addRow(chooseHeightmap, heightmapPath_);
        importScale_ = spin(importBox, 0, 10000, .5, 1);
        importScale_->setValue(50);
        importForm->addRow("Height range (m)", importScale_);
        importOffset_ = spin(importBox, -10000, 10000, .1, 1);
        importForm->addRow("Height offset (m)", importOffset_);
        auto* importButton = new QPushButton("Import heightmap");
        importForm->addRow(importButton);
        terrainLayout->addWidget(importBox);

        auto* flatBox = new QGroupBox("New flat terrain");
        auto* flatForm = new QFormLayout(flatBox);
        flatResolution_ = new QComboBox;
        flatResolution_->addItems({"65", "129", "257"});
        flatForm->addRow("Resolution", flatResolution_);
        flatSize_ = spin(flatBox, 1, 10000, 1, 1);
        flatSize_->setValue(128);
        flatForm->addRow("Terrain size (m)", flatSize_);
        auto* replaceFlat = new QPushButton("Replace with flat terrain");
        flatForm->addRow(replaceFlat);
        terrainLayout->addWidget(flatBox);
        terrainLayout->addStretch();
        tabs_->addTab(terrainTab, "Terrain");

        auto* grassTab = new QWidget;
        grass_ = buildFoliage(new QVBoxLayout(grassTab), false);
        tabs_->addTab(grassTab, "Grass");
        auto* treeTab = new QWidget;
        trees_ = buildFoliage(new QVBoxLayout(treeTab), true);
        tabs_->addTab(treeTab, "Trees");

        connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
            tab_ = index;
            accumulator_ = 0;
        });
        connect(tool_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
            toolIndex_ = index;
            flatten_->setEnabled(index == 3);
            layer_->setEnabled(index == 4);
        });
        flatten_->setEnabled(false);
        layer_->setEnabled(false);
        connect(shape_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
            shapeIndex_ = index;
        });
        connect(radius_,
                qOverload<double>(&QDoubleSpinBox::valueChanged),
                this,
                [this](double value) { radiusValue_ = float(value); });
        connect(strength_,
                qOverload<double>(&QDoubleSpinBox::valueChanged),
                this,
                [this](double value) { strengthValue_ = float(value); });
        connect(falloff_,
                qOverload<double>(&QDoubleSpinBox::valueChanged),
                this,
                [this](double value) { falloffValue_ = float(value); });
        connect(flatten_,
                qOverload<double>(&QDoubleSpinBox::valueChanged),
                this,
                [this](double value) { flattenValue_ = float(value); });
        connect(layer_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
            layerIndex_ = index;
        });
        connect(brushEnabled_, &QCheckBox::toggled, this, [this] { accumulator_ = 0; });
        connect(
            layers_.list, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
                layerEdit_ = index;
                refreshLayers();
            });
        connect(layers_.material, &QPushButton::clicked, this, [this] { chooseLayerAsset(0); });
        connect(layers_.albedo, &QPushButton::clicked, this, [this] { chooseLayerAsset(1); });
        connect(layers_.normal, &QPushButton::clicked, this, [this] { chooseLayerAsset(2); });
        connect(layers_.strength, &QDoubleSpinBox::editingFinished, this, [this] {
            editLayer(
                [this](Terrains::Layer& layer) { layer.normalStrength = value(layers_.strength); });
        });
        connect(layers_.tiling, &QDoubleSpinBox::editingFinished, this, [this] {
            editLayer([this](Terrains::Layer& layer) { layer.tiling = value(layers_.tiling); });
        });
        connect(layers_.tint, &QPushButton::clicked, this, [this] {
            auto& world = world_();
            const auto entity = selected_();
            if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                return;
            }
            auto& terrain = world.get<Terrain>(entity);
            if (!terrain.data) {
                return;
            }
            const auto& current = terrain.data->layers[size_t(layerEdit_)].color;
            const QColor initial =
                QColorDialog::getColor(QColor::fromRgbF(std::clamp(current.x, 0.f, 1.f),
                                                        std::clamp(current.y, 0.f, 1.f),
                                                        std::clamp(current.z, 0.f, 1.f)),
                                       this,
                                       "Layer tint");
            if (!initial.isValid()) {
                return;
            }
            editLayer([initial](Terrains::Layer& layer) {
                layer.color = {
                    float(initial.redF()), float(initial.greenF()), float(initial.blueF())};
            });
        });

        connect(applySize, &QPushButton::clicked, this, [this] {
            auto& world = world_();
            const auto entity = selected_();
            if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                return;
            }
            try {
                auto& terrain = world.get<Terrain>(entity);
                commit_();
                Terrains::resize(terrain, float(size_->value()));
                commit_();
                changed_();
                refresh();
                status_->setText("Terrain resized; heights and texture density preserved.");
            } catch (const std::exception& error) {
                status_->setText("Resize failed: " + QString::fromUtf8(error.what()));
            }
        });
        for (int side = 0; side < 4; ++side) {
            connect(edges_[side], &QDoubleSpinBox::editingFinished, this, [this, side] {
                auto& world = world_();
                const auto entity = selected_();
                if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                    return;
                }
                try {
                    auto& terrain = world.get<Terrain>(entity);
                    commit_();
                    Terrains::moveEdge(terrain, side, float(edges_[side]->value()));
                    commit_();
                    changed_();
                } catch (const std::exception& error) {
                    status_->setText("Edge move failed: " + QString::fromUtf8(error.what()));
                }
            });
        }
        connect(clearBake, &QPushButton::clicked, this, [this] {
            auto& world = world_();
            const auto entity = selected_();
            if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                return;
            }
            auto& terrain = world.get<Terrain>(entity);
            if (!terrain.data || terrain.data->lightmap.empty()) {
                return;
            }
            commit_();
            Terrains::writable(terrain);
            terrain.data->lightmap.clear();
            terrain.data->lightmapLease = {};
            terrain.data->revision = Terrains::nextRevision();
            commit_();
            changed_();
            refresh();
        });
        connect(save, &QPushButton::clicked, this, [this] {
            auto& world = world_();
            const auto entity = selected_();
            if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                return;
            }
            try {
                auto& terrain = world.get<Terrain>(entity);
                AssetManager assets;
                assets.root = assetRoot_;
                commit_();
                Terrains::save(terrain, assets);
                commit_();
                ++modelAssetRevision;
                changed_();
                refresh();
                status_->setText("Saved terrain asset: " + QString::fromStdString(terrain.asset));
            } catch (const std::exception& error) {
                status_->setText("Save failed: " + QString::fromUtf8(error.what()));
            }
        });
        connect(chooseHeightmap, &QPushButton::clicked, this, [this] {
            const auto chosen = QFileDialog::getOpenFileName(
                this,
                "Choose heightmap",
                QString::fromStdString(assetRoot_.u8string()),
                "Images (*.png *.jpg *.jpeg *.bmp *.tga *.hdr *.lehdr *.letex)");
            if (chosen.isEmpty()) {
                return;
            }
            const auto relative =
                std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()))
                    .lexically_relative(std::filesystem::weakly_canonical(assetRoot_));
            if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
                status_->setText("Choose a heightmap inside this project's Assets folder");
                return;
            }
            const auto path = relative.generic_string();
            if (!materialTexturePath(path)) {
                status_->setText("Unsupported heightmap format");
                return;
            }
            heightmapPath_->setText(QString::fromStdString(path));
            heightmapPath_->setProperty("path", QString::fromStdString(path));
        });
        connect(importButton, &QPushButton::clicked, this, [this] {
            auto& world = world_();
            const auto entity = selected_();
            if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                return;
            }
            const auto path = heightmapPath_->property("path").toString();
            if (path.isEmpty()) {
                status_->setText("Choose a heightmap first");
                return;
            }
            try {
                auto& terrain = world.get<Terrain>(entity);
                AssetManager assets;
                assets.root = assetRoot_;
                commit_();
                Terrains::importHeightmap(terrain,
                                          assets,
                                          path.toStdString(),
                                          float(importScale_->value()),
                                          float(importOffset_->value()));
                commit_();
                changed_();
                refresh();
                status_->setText("Imported heightmap; image top maps to terrain Z=0.");
            } catch (const std::exception& error) {
                status_->setText("Import failed: " + QString::fromUtf8(error.what()));
            }
        });
        connect(replaceFlat, &QPushButton::clicked, this, [this] {
            auto& world = world_();
            const auto entity = selected_();
            if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                return;
            }
            auto& terrain = world.get<Terrain>(entity);
            commit_();
            auto data = Terrains::makeData();
            data->resolution = (1 << (flatResolution_->currentIndex() + 6)) + 1;
            data->size = float(flatSize_->value());
            data->textureSize = float(flatSize_->value());
            data->heights.assign(data->resolution * data->resolution, 0);
            data->weights.assign(data->resolution * data->resolution, {1, 0, 0, 0});
            Terrains::invalidate(*data);
            terrain.data = data;
            commit_();
            changed_();
            refresh();
        });
        for (bool trees : {false, true}) {
            auto& widgets = trees ? trees_ : grass_;
            connect(widgets.list,
                    qOverload<int>(&QComboBox::currentIndexChanged),
                    this,
                    [this, trees](int index) {
                        (trees ? treeType_ : grassType_) = index;
                        accumulator_ = 0;
                        refreshFoliageValues(trees);
                    });
            connect(widgets.add, &QPushButton::clicked, this, [this, trees] {
                auto& world = world_();
                const auto entity = selected_();
                if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                    return;
                }
                auto& terrain = world.get<Terrain>(entity);
                if (!terrain.data) {
                    return;
                }
                auto& source = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
                if (source.size() >= 16) {
                    status_->setText("At most 16 prototypes per foliage type are supported");
                    return;
                }
                commit_();
                Terrains::writable(terrain);
                auto& data = *terrain.data;
                auto& list = trees ? data.treeTypes : data.grassTypes;
                Terrains::FoliagePrototype prototype;
                if (trees) {
                    prototype.distance = 200;
                }
                list.push_back(prototype);
                (trees ? treeType_ : grassType_) = int(list.size()) - 1;
                data.revision = Terrains::nextRevision();
                commit_();
                changed_();
                rebuildFoliage(trees);
            });
            connect(widgets.remove, &QPushButton::clicked, this, [this, trees] {
                auto& world = world_();
                const auto entity = selected_();
                if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                    return;
                }
                auto& terrain = world.get<Terrain>(entity);
                if (!terrain.data) {
                    return;
                }
                auto& source = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
                auto& index = trees ? treeType_ : grassType_;
                if (index < 0 || index >= int(source.size())) {
                    return;
                }
                commit_();
                Terrains::writable(terrain);
                auto& data = *terrain.data;
                auto& list = trees ? data.treeTypes : data.grassTypes;
                list.erase(list.begin() + index);
                index = std::clamp(index, 0, int(list.size()) - 1);
                data.revision = Terrains::nextRevision();
                commit_();
                changed_();
                rebuildFoliage(trees);
            });
            connect(widgets.asset, &QPushButton::clicked, this, [this, trees] {
                chooseFoliageAsset(trees);
            });
            connect(widgets.billboard, &QCheckBox::toggled, this, [this, trees](bool checked) {
                editPrototype(trees, [checked](Terrains::FoliagePrototype& prototype) {
                    prototype.billboard = checked;
                });
            });
            connect(widgets.tint, &QPushButton::clicked, this, [this, trees] {
                auto& world = world_();
                const auto entity = selected_();
                if (!world.alive(entity) || !world.has<Terrain>(entity)) {
                    return;
                }
                auto& terrain = world.get<Terrain>(entity);
                if (!terrain.data) {
                    return;
                }
                auto& list = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
                const auto index = trees ? treeType_ : grassType_;
                if (index < 0 || index >= int(list.size())) {
                    return;
                }
                const auto& current = list[index].color;
                const auto color = QColorDialog::getColor(
                    QColor(int(current.x * 255), int(current.y * 255), int(current.z * 255)),
                    this,
                    "Foliage tint");
                if (!color.isValid()) {
                    return;
                }
                editPrototype(trees, [color](Terrains::FoliagePrototype& prototype) {
                    prototype.color = {
                        float(color.redF()), float(color.greenF()), float(color.blueF())};
                });
            });
            connect(widgets.width,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this,
                    [this, trees](double value) {
                        editPrototype(trees, [value](Terrains::FoliagePrototype& prototype) {
                            prototype.width = float(value);
                        });
                    });
            connect(widgets.height,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this,
                    [this, trees](double value) {
                        editPrototype(trees, [value](Terrains::FoliagePrototype& prototype) {
                            prototype.height = float(value);
                        });
                    });
            connect(widgets.minScale,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this,
                    [this, trees](double value) {
                        editPrototype(trees, [value](Terrains::FoliagePrototype& prototype) {
                            prototype.minScale = float(value);
                        });
                    });
            connect(widgets.maxScale,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this,
                    [this, trees](double value) {
                        editPrototype(trees, [value](Terrains::FoliagePrototype& prototype) {
                            prototype.maxScale = float(value);
                        });
                    });
            connect(widgets.distance,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this,
                    [this, trees](double value) {
                        editPrototype(trees, [value](Terrains::FoliagePrototype& prototype) {
                            prototype.distance = float(value);
                        });
                    });
            connect(widgets.rate,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this,
                    [this](double value) { foliageRate_ = float(value); });
        }
    }
    void chooseFoliageAsset(bool trees) {
        auto& world = world_();
        const auto entity = selected_();
        if (!world.alive(entity) || !world.has<Terrain>(entity)) {
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        if (!terrain.data) {
            return;
        }
        const auto& list = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
        const auto index = trees ? treeType_ : grassType_;
        if (index < 0 || index >= int(list.size())) {
            return;
        }
        const auto chosen = QFileDialog::getOpenFileName(
            this,
            trees ? "Choose tree mesh or prefab" : "Choose grass texture",
            QString::fromStdString(assetRoot_.u8string()),
            trees ? "Model or prefab (*.mesh *.model *.lemesh *.prefab *.obj *.fbx *.m3d *.vox)"
                  : "Texture (*.png *.jpg *.jpeg *.bmp *.tga *.hdr *.lehdr *.letex)");
        if (chosen.isEmpty()) {
            return;
        }
        const auto relative =
            std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()))
                .lexically_relative(std::filesystem::weakly_canonical(assetRoot_));
        if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
            status_->setText("Choose an asset inside this project's Assets folder");
            return;
        }
        const auto path = relative.generic_string();
        const bool valid =
            trees ? (modelAsset(path) || Prefabs::asset(path)) : materialTexturePath(path);
        if (!valid) {
            status_->setText("Unsupported foliage asset type");
            return;
        }
        editPrototype(trees,
                      [path](Terrains::FoliagePrototype& prototype) { prototype.asset = path; });
    }
    template <class Edit> void editPrototype(bool trees, Edit edit) {
        auto& world = world_();
        const auto entity = selected_();
        if (!world.alive(entity) || !world.has<Terrain>(entity)) {
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        if (!terrain.data) {
            return;
        }
        auto& source = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
        const auto index = trees ? treeType_ : grassType_;
        if (index < 0 || index >= int(source.size())) {
            return;
        }
        commit_();
        Terrains::writable(terrain);
        auto& data = *terrain.data;
        auto& list = trees ? data.treeTypes : data.grassTypes;
        edit(list[index]);
        data.revision = Terrains::nextRevision();
        commit_();
        changed_();
        refreshFoliageValues(trees);
    }
    void rebuildFoliage(bool trees) {
        auto& world = world_();
        const auto entity = selected_();
        auto& widgets = trees ? trees_ : grass_;
        const QSignalBlocker blocker(widgets.list);
        widgets.list->clear();
        if (!world.alive(entity) || !world.has<Terrain>(entity)) {
            refreshFoliageValues(trees);
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        if (!terrain.data) {
            refreshFoliageValues(trees);
            return;
        }
        auto& list = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
        auto& index = trees ? treeType_ : grassType_;
        index = std::clamp(index, 0, std::max(0, int(list.size()) - 1));
        for (int i = 0; i < int(list.size()); ++i) {
            widgets.list->addItem(QString("%1: %2").arg(i + 1).arg(
                list[i].asset.empty() ? QString("Unassigned")
                                      : QString::fromStdString(list[i].asset)));
        }
        if (!list.empty()) {
            widgets.list->setCurrentIndex(index);
        }
        refreshFoliageValues(trees);
    }
    void refreshFoliageValues(bool trees) {
        auto& world = world_();
        const auto entity = selected_();
        auto& widgets = trees ? trees_ : grass_;
        const bool valid =
            world.alive(entity) && world.has<Terrain>(entity) && world.get<Terrain>(entity).data;
        if (!valid) {
            widgets.assetLabel->setText("Unassigned");
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        auto& list = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
        auto& index = trees ? treeType_ : grassType_;
        if (index < 0 || index >= int(list.size())) {
            widgets.assetLabel->setText("Unassigned");
            return;
        }
        const auto& prototype = list[index];
        widgets.assetLabel->setText(
            prototype.asset.empty() ? "Unassigned" : QString::fromStdString(prototype.asset));
        const QSignalBlocker a(widgets.billboard), b(widgets.width), c(widgets.height),
            d(widgets.minScale), e(widgets.maxScale), f(widgets.distance);
        widgets.billboard->setChecked(prototype.billboard);
        widgets.width->setValue(prototype.width);
        widgets.height->setValue(prototype.height);
        widgets.minScale->setValue(prototype.minScale);
        widgets.maxScale->setValue(prototype.maxScale);
        widgets.distance->setValue(prototype.distance);
    }
    void refreshLayers() {
        auto& world = world_();
        const auto entity = selected_();
        const bool valid =
            world.alive(entity) && world.has<Terrain>(entity) && world.get<Terrain>(entity).data;
        if (!valid) {
            layers_.materialLabel->setText("(none)");
            layers_.albedoLabel->setText("(none)");
            layers_.normalLabel->setText("(none)");
            return;
        }
        const auto& layer = world.get<Terrain>(entity).data->layers[size_t(layerEdit_)];
        const QSignalBlocker a(layers_.list), b(layers_.strength), c(layers_.tiling);
        layers_.list->setCurrentIndex(layerEdit_);
        layers_.materialLabel->setText(
            layer.material.empty() ? "(none)" : QString::fromStdString(layer.material));
        layers_.albedoLabel->setText(layer.texture.empty() ? "(none)"
                                                           : QString::fromStdString(layer.texture));
        layers_.normalLabel->setText(
            layer.normalMap.empty() ? "(none)" : QString::fromStdString(layer.normalMap));
        layers_.strength->setValue(layer.normalStrength);
        layers_.tiling->setValue(layer.tiling);
    }
    void editLayer(const std::function<void(Terrains::Layer&)>& apply) {
        auto& world = world_();
        const auto entity = selected_();
        if (!world.alive(entity) || !world.has<Terrain>(entity)) {
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        if (!terrain.data) {
            return;
        }
        commit_();
        Terrains::writable(terrain);
        apply(terrain.data->layers[size_t(layerEdit_)]);
        terrain.data->revision = Terrains::nextRevision();
        commit_();
        changed_();
        refreshLayers();
    }
    void chooseLayerAsset(int field) {
        const auto chosen = QFileDialog::getOpenFileName(
            this,
            field == 0   ? "Choose material asset"
            : field == 1 ? "Choose albedo texture"
                         : "Choose normal map",
            QString::fromStdString(assetRoot_.u8string()),
            field == 0 ? "Material (*.mat)"
                       : "Texture (*.png *.jpg *.jpeg *.bmp *.tga *.hdr *.lehdr *.letex)");
        if (chosen.isEmpty()) {
            return;
        }
        const auto relative =
            std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()))
                .lexically_relative(std::filesystem::weakly_canonical(assetRoot_));
        if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
            status_->setText("Choose an asset inside this project's Assets folder");
            return;
        }
        const auto path = relative.generic_string();
        const bool valid = field == 0 ? materialAsset(path) : materialTexturePath(path);
        if (!valid) {
            status_->setText(field == 0 ? "Unsupported material asset"
                                        : "Unsupported texture format");
            return;
        }
        editLayer([field, path](Terrains::Layer& layer) {
            if (field == 0) {
                layer.material = path;
            } else if (field == 1) {
                layer.texture = path;
                layer.textureLease = {};
            } else {
                layer.normalMap = path;
            }
            layer.materialLease.reset();
        });
        status_->setText("Layer material updated; changes are saved with the .terrain asset.");
    }

  public:
    QtTerrainPanel(QWidget* parent,
                   std::function<World&()> world,
                   std::function<Entity()> selected,
                   std::function<void()> commit,
                   std::function<void()> changed,
                   std::filesystem::path assetRoot)
        : QWidget(parent), world_(std::move(world)), selected_(std::move(selected)),
          commit_(std::move(commit)), changed_(std::move(changed)),
          assetRoot_(std::move(assetRoot)) {
        buildUi();
        refresh();
    }
    void setAssetRoot(std::filesystem::path root) {
        assetRoot_ = std::move(root);
    }
    void refresh() {
        auto& world = world_();
        const auto entity = selected_();
        const bool valid = world.alive(entity) && world.has<Terrain>(entity);
        setEnabled(valid);
        if (!valid) {
            status_->setText("Select an object with a Terrain component.");
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        if (!terrain.data && !terrain.asset.empty()) {
            try {
                AssetManager assets;
                assets.root = assetRoot_;
                Terrains::load(terrain, assets);
            } catch (const std::exception& error) {
                status_->setText("Cannot load terrain: " + QString::fromUtf8(error.what()));
            }
        }
        if (terrain.data) {
            const auto& data = *terrain.data;
            const QSignalBlocker a(size_), b(resolution_), c(textureSize_), d(lightmap_),
                e(terrainAsset_);
            size_->setValue(data.size);
            resolution_->setText(QString("%1 × %1 samples").arg(data.resolution));
            textureSize_->setText(QString("%1 m").arg(data.textureSize));
            lightmap_->setText(data.lightmap.empty() ? "(none)"
                                                     : QString::fromStdString(data.lightmap));
            terrainAsset_->setText(terrain.asset.empty() ? "Unsaved terrain"
                                                         : QString::fromStdString(terrain.asset));
            for (int i = 0; i < 4; ++i) {
                const QSignalBlocker blocker(edges_[i]);
                edges_[i]->setValue(data.edges[i]);
            }
        }
        rebuildFoliage(false);
        rebuildFoliage(true);
        refreshLayers();
        status_->setText("Terrain tools apply to the selected object. Strokes are recorded in "
                         "scene Undo; the .terrain asset is saved explicitly.");
    }
    bool brushEnabled() const {
        return brushEnabled_ && brushEnabled_->isChecked();
    }
    bool pick(const Vec3& origin, const Vec3& direction, Vec3& hit) const {
        if (!brushEnabled()) {
            return false;
        }
        auto& world = world_();
        const auto entity = selected_();
        if (!world.alive(entity) || !world.has<Terrain>(entity)) {
            return false;
        }
        const auto& terrain = world.get<Terrain>(entity);
        const auto* transform = world.tryGet<Transform>(entity);
        if (!terrain.data || !transform ||
            std::abs(transform->scale.x * transform->scale.y * transform->scale.z) < 1e-8f) {
            return false;
        }
        const Quat inverse{-transform->rotation.x,
                           -transform->rotation.y,
                           -transform->rotation.z,
                           transform->rotation.w};
        auto localOrigin = rotateVector(inverse, origin - transform->position);
        auto localDirection = rotateVector(inverse, direction);
        localOrigin = {localOrigin.x / transform->scale.x,
                       localOrigin.y / transform->scale.y,
                       localOrigin.z / transform->scale.z};
        localDirection = {localDirection.x / transform->scale.x,
                          localDirection.y / transform->scale.y,
                          localDirection.z / transform->scale.z};
        Vec3 local;
        if (!Terrains::intersect(*terrain.data, localOrigin, localDirection, local)) {
            return false;
        }
        hit = transform->position + rotateVector(transform->rotation, local * transform->scale);
        return true;
    }
    std::vector<Vec3> ring(const Vec3& hit) const {
        std::vector<Vec3> result;
        if (!brushEnabled()) {
            return result;
        }
        auto& world = world_();
        const auto entity = selected_();
        if (!world.alive(entity) || !world.has<Terrain>(entity)) {
            return result;
        }
        const auto& terrain = world.get<Terrain>(entity);
        const auto* transform = world.tryGet<Transform>(entity);
        if (!terrain.data || !transform) {
            return result;
        }
        const auto& data = *terrain.data;
        const Quat inverse{-transform->rotation.x,
                           -transform->rotation.y,
                           -transform->rotation.z,
                           transform->rotation.w};
        auto local = rotateVector(inverse, hit - transform->position);
        local = {local.x / transform->scale.x,
                 local.y / transform->scale.y,
                 local.z / transform->scale.z};
        for (int i = 0; i <= 128; ++i) {
            const float angle = i * (2 * kPi / 128);
            const float x = local.x + std::cos(angle) * radiusValue_;
            const float z = local.z + std::sin(angle) * radiusValue_;
            if (!Terrains::contains(data, x, z)) {
                continue;
            }
            const float fx = Terrains::sampleIndex(data, x, false),
                        fz = Terrains::sampleIndex(data, z, true);
            const int ix = std::min(int(fx), data.resolution - 2),
                      iz = std::min(int(fz), data.resolution - 2);
            const float u = fx - ix, v = fz - iz;
            const auto a = Terrains::point(data, ix, iz), b = Terrains::point(data, ix + 1, iz),
                       c = Terrains::point(data, ix, iz + 1),
                       e = Terrains::point(data, ix + 1, iz + 1);
            const float y = u + v <= 1 ? a.y * (1 - u - v) + b.y * u + c.y * v
                                       : b.y * (1 - v) + c.y * (1 - u) + e.y * (u + v - 1);
            result.push_back(transform->position +
                             rotateVector(transform->rotation, Vec3{x, y, z} * transform->scale));
        }
        return result;
    }
    void stroke(const Vec3& hit, bool pressed, bool erase) {
        auto& world = world_();
        const auto entity = selected_();
        if (!brushEnabled() || !world.alive(entity) || !world.has<Terrain>(entity)) {
            return;
        }
        auto& terrain = world.get<Terrain>(entity);
        const auto* transform = world.tryGet<Transform>(entity);
        if (!terrain.data || !transform) {
            return;
        }
        const Quat inverse{-transform->rotation.x,
                           -transform->rotation.y,
                           -transform->rotation.z,
                           transform->rotation.w};
        auto local = rotateVector(inverse, hit - transform->position);
        local = {local.x / transform->scale.x,
                 local.y / transform->scale.y,
                 local.z / transform->scale.z};
        if (!stroking_) {
            stroking_ = true;
            strokeClock_.start();
            commit_();
            terrain.sculpting = true;
        }
        const float dt =
            pressed ? 1.f / 60.f : std::clamp(float(strokeClock_.restart()) / 1000.f, 0.f, .05f);
        if (tab_ > 0) {
            paintFoliage(terrain, local, dt, erase);
        } else {
            Terrains::brush(terrain,
                            local,
                            toolIndex_,
                            radiusValue_,
                            strengthValue_,
                            falloffValue_,
                            flattenValue_,
                            layerIndex_,
                            dt,
                            shapeIndex_);
        }
        changed_();
    }
    void release() {
        if (!stroking_) {
            return;
        }
        stroking_ = false;
        auto& world = world_();
        const auto entity = selected_();
        if (world.alive(entity)) {
            if (auto* terrain = world.tryGet<Terrain>(entity)) {
                terrain->sculpting = false;
            }
        }
        commit_();
        changed_();
    }

  private:
    void paintFoliage(Terrain& terrain, Vec3 hit, float dt, bool erase) {
        const bool trees = tab_ == 2;
        int& selected = trees ? treeType_ : grassType_;
        const auto& original = trees ? terrain.data->treeTypes : terrain.data->grassTypes;
        if (selected < 0 || selected >= int(original.size())) {
            return;
        }
        if (!erase && original[selected].asset.empty()) {
            return;
        }
        Terrains::writable(terrain);
        auto& data = *terrain.data;
        auto& placed = trees ? data.trees : data.grass;
        if (erase) {
            const auto before = placed.size();
            placed.erase(std::remove_if(placed.begin(),
                                        placed.end(),
                                        [&](const Terrains::FoliageInstance& instance) {
                                            const float x = instance.x - hit.x,
                                                        z = instance.z - hit.z;
                                            return instance.prototype == selected &&
                                                   x * x + z * z <= radiusValue_ * radiusValue_;
                                        }),
                         placed.end());
            if (before != placed.size()) {
                data.revision = Terrains::nextRevision();
            }
            return;
        }
        const auto& prototype = (trees ? data.treeTypes : data.grassTypes)[selected];
        accumulator_ += foliageRate_ * (trees ? .05f : 1.f) * std::clamp(dt, 0.f, .05f);
        int count = std::min(int(accumulator_), 256);
        accumulator_ -= count;
        bool changed = false;
        for (int i = 0; i < count && placed.size() < (trees ? 10000u : 100000u); ++i) {
            const float angle = random() * 2 * kPi, r = std::sqrt(random()) * radiusValue_,
                        x = hit.x + std::cos(angle) * r, z = hit.z + std::sin(angle) * r;
            if (!Terrains::contains(data, x, z)) {
                continue;
            }
            placed.push_back(
                {x,
                 z,
                 prototype.minScale + random() * (prototype.maxScale - prototype.minScale),
                 random() * 2 * kPi,
                 selected});
            changed = true;
        }
        if (changed) {
            data.revision = Terrains::nextRevision();
        }
    }
};
