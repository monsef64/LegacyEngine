#pragma once
#include "assets/assets.hpp"
#include "effects/camera_effects.hpp"
#include "effects/recoil.hpp"
#include "effects/wind.hpp"
#include "project/json_io.hpp"
#include "project/layers.hpp"
#include "project/tags.hpp"
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>

// Draft-only native property widgets. Applying and validating is the
// component panel's responsibility. Unsupported values remain unchanged in the draft.
class QtPropertyForm final : public QScrollArea {
    Json draft_;
    std::filesystem::path assetRoot_;
    QString component_;
    QWidget* body_ = nullptr;
    unsigned fields_ = 0;
    bool rebuilding_ = false;
    using Path = Json::json_pointer;
    static std::string escape(const std::string& key) {
        std::string result;
        for (char c : key) {
            if (c == '~') {
                result += "~0";
            } else if (c == '/') {
                result += "~1";
            } else {
                result += c;
            }
        }
        return result;
    }
    static bool assetField(const std::string& key) {
        const std::string keys =
            "|texture|normalMap|material|model|mesh|clip|controller|asset|path|cookie|bake|hdr|cubemap|right|left|top|bottom|front|back|lightmap|";
        return keys.find("|" + key + "|") != std::string::npos;
    }
    void changed() {
        if (!rebuilding_ && onDraftChanged) {
            onDraftChanged();
        }
    }
    void build(QFormLayout* layout,
               const Json& value,
               const std::string& pointer,
               const std::string& key,
               unsigned depth) {
        if ((component_ == "Camera" && pointer == "/targetEntity") ||
            (component_ == "TPSCamera" && pointer == "/target") ||
            (component_ == "BoneAttachment" && pointer == "/source")) {
            layout->addRow(new QLabel(
                "Level reference: use the object selector above. Raw wire indices are ignored on Apply."));
            return;
        }
        if (++fields_ > 256 || depth > 10) {
            layout->addRow(new QLabel("Additional authored properties are retained; the native form is at its size limit."));
            return;
        }
        auto label = QString::fromStdString(key);
        if ((component_ == "River" || component_ == "Water") && key == "editCurve") {
            label = "Edit curve in viewport (drag points, Shift-click inserts, "
                    "right-click deletes; right-drag free-look)";
        }
        if (component_ == "CameraEffects") {
            for (const auto& spec : CameraFx::boolFields) {
                if (key == spec.name) {
                    label = QString::fromUtf8(spec.label);
                }
            }
            for (const auto& spec : CameraFx::floatFields) {
                if (key == spec.name) {
                    label = QString::fromUtf8(spec.label);
                }
            }
        }
        const Path path(pointer);
        if (component_ == "ObjectLayer" && pointer == "/value" && value.is_number_integer()) {
            auto* field = new QComboBox;
            const auto current = value.get<std::int64_t>();
            for (int index = 0; index < 32; ++index) {
                const auto& name = LayerSettings::names[std::size_t(index)];
                // Empty slots are not new assignments, but existing values
                // remain visible until the user deliberately changes them.
                if (name.empty() && current != index) {
                    continue;
                }
                field->addItem(QString("%1: %2").arg(index).arg(name.empty()
                                                                    ? QString("Unnamed (retained)")
                                                                    : QString::fromStdString(name)),
                               index);
            }
            auto selected = field->findData(qlonglong(current));
            if (selected < 0) {
                field->addItem(QString("Unknown (%1) — retained").arg(qlonglong(current)));
                selected = field->count() - 1;
            }
            field->setCurrentIndex(selected);
            field->setToolTip(
                "Project layer indices are stable. Edit names in Project Layers; this changes only the object assignment.");
            layout->addRow(label, field);
            connect(field,
                    qOverload<int>(&QComboBox::currentIndexChanged),
                    field,
                    [this, path, field](int index) {
                        if (rebuilding_ || !field->itemData(index).isValid()) {
                            return;
                        }
                        draft_.at(path) = field->itemData(index).toInt();
                        changed();
                    });
            return;
        }
        if (component_ == "ObjectTag" && pointer == "/value" && value.is_string()) {
            auto* field = new QComboBox;
            const auto current = QString::fromStdString(value.get<std::string>());
            for (const auto& name : TagSettings::names) {
                const auto text = QString::fromStdString(name);
                field->addItem(text, text);
            }
            auto selected = field->findData(current);
            if (selected < 0) {
                field->addItem(current + " (unregistered — retained)", current);
                selected = field->count() - 1;
            }
            field->setCurrentIndex(selected);
            field->setToolTip(
                "Tags are stored by name. This selector never edits the project tag registry.");
            layout->addRow(label, field);
            connect(field,
                    qOverload<int>(&QComboBox::currentIndexChanged),
                    field,
                    [this, path, field](int index) {
                        if (rebuilding_ || index < 0) {
                            return;
                        }
                        draft_.at(path) = field->itemData(index).toString().toStdString();
                        changed();
                    });
            return;
        }
        if (((component_ == "Raycast" && pointer == "/layerMask") ||
             (component_ == "Decal" && pointer == "/settings/layerMask")) &&
            value.is_number_integer()) {
            const auto current = value.get<std::int64_t>();
            // Leave malformed values to the validated Apply path instead of
            // truncating/wrapping them merely by displaying the inspector.
            if (current >= 0 && std::uint64_t(current) <= 0xffffffffull) {
                auto* group = new QGroupBox("Query layers");
                auto* vertical = new QVBoxLayout(group);
                auto* actions = new QHBoxLayout;
                auto* all = new QPushButton("All");
                auto* none = new QPushButton("None");
                actions->addWidget(all);
                actions->addWidget(none);
                vertical->addLayout(actions);
                std::vector<QCheckBox*> fields;
                for (unsigned index = 0; index < 32; ++index) {
                    const auto& name = LayerSettings::names[index];
                    auto* field = new QCheckBox(QString("%1: %2").arg(index).arg(
                        name.empty() ? QString("Unnamed") : QString::fromStdString(name)));
                    field->setChecked((std::uint32_t(current) & (std::uint32_t(1) << index)) != 0);
                    vertical->addWidget(field);
                    fields.push_back(field);
                    connect(field, &QCheckBox::toggled, field, [this, path, index](bool checked) {
                        if (rebuilding_) {
                            return;
                        }
                        auto mask = draft_.at(path).get<std::uint32_t>();
                        const auto bit = std::uint32_t(1) << index;
                        draft_.at(path) = checked ? mask | bit : mask & ~bit;
                        changed();
                    });
                }
                connect(all, &QPushButton::clicked, all, [fields] {
                    for (auto* field : fields) {
                        field->setChecked(true);
                    }
                });
                connect(none, &QPushButton::clicked, none, [fields] {
                    for (auto* field : fields) {
                        field->setChecked(false);
                    }
                });
                group->setToolTip(
                    "Query mask only; does not modify the physics collision matrix. Unnamed bits are retained, including bit 31.");
                layout->addRow(group);
                return;
            }
        }
        if (component_ == "MeshRenderer" && pointer == "/materialOverrides" &&
            value.is_number_integer()) {
            const auto mask = value.get<std::int64_t>();
            if (mask >= 0 && mask <= 255) {
                auto* group = new QGroupBox("Instance material overrides");
                auto* vertical = new QVBoxLayout(group);
                const char* names[]{"Color",
                                    "Texture",
                                    "Normal map",
                                    "Shader",
                                    "Normal strength",
                                    "Tiling",
                                    "Specular",
                                    "Opacity"};
                for (unsigned index = 0; index < 8; ++index) {
                    auto* field = new QCheckBox(QString::fromLatin1(names[index]));
                    field->setChecked((unsigned(mask) & (1u << index)) != 0);
                    vertical->addWidget(field);
                    connect(field, &QCheckBox::toggled, field, [this, path, index](bool checked) {
                        if (rebuilding_) {
                            return;
                        }
                        auto mask = draft_.at(path).get<unsigned>();
                        draft_.at(path) = checked ? mask | (1u << index) : mask & ~(1u << index);
                        changed();
                    });
                }
                auto* help = new QLabel(
                    "Only checked channels use materialValues below. Unchecked channels inherit the assigned material. This never writes the shared .mat asset.");
                help->setWordWrap(true);
                vertical->addWidget(help);
                layout->addRow(group);
                return;
            }
        }
        if (((component_ == "MeshRenderer" && pointer == "/materialValues/shader") ||
             (component_ == "MaterialAsset" && pointer == "/shader")) &&
            value.is_string()) {
            auto* field = new QComboBox;
            field->addItems({"Diffuse",
                             "Diffuse Bumped",
                             "Diffuse Transparent",
                             "Diffuse Reflection",
                             "Stochastic Texture Sampling",
                             "Trees"});
            const auto text = QString::fromStdString(value.get<std::string>());
            int selected = field->findText(text);
            if (selected < 0) {
                field->addItem(text);
                selected = field->count() - 1;
            }
            field->setCurrentIndex(selected);
            layout->addRow("Shader", field);
            connect(
                field, &QComboBox::currentTextChanged, field, [this, path](const QString& text) {
                    if (rebuilding_) {
                        return;
                    }
                    draft_.at(path) = text.toStdString();
                    changed();
                });
            return;
        }
        // Only schema-known fields get semantic controls. Nested/unknown
        // integers remain numeric, avoiding accidental reinterpretation.
        QStringList choices;
        if (pointer == "/shape" && component_ == "Collider") {
            choices = {"Box", "Sphere", "Capsule", "Cone", "Mesh"};
        } else if (pointer == "/mode" &&
                   (component_ == "DirectionalLight" || component_ == "PointLight" ||
                    component_ == "SpotLight")) {
            choices = {"Dynamic", "Static"};
        } else if (pointer == "/type" && component_ == "Raycast") {
            choices = {"Line", "Line of sight fan", "Sphere overlap"};
        }
        if (component_ == "ParticleSystem") {
            if (pointer == "/settings/shape") {
                choices = {"Point", "Box", "Sphere", "Cone"};
            }
            if (pointer == "/settings/blend") {
                choices = {"Alpha", "Additive"};
            }
            if (pointer == "/settings/sprite") {
                choices = {"Fire", "Smoke", "Sparkles"};
            }
        }
        if ((component_ == "River" || component_ == "Water") &&
            pointer == "/settings/shaderStyle") {
            choices = {
                "Classic", "Clear", "Ocean", "Lake", "Rapids", "Tropical", "Marsh", "Industrial"};
        }
        if (!choices.empty() && value.is_number_integer()) {
            auto* field = new QComboBox;
            for (int i = 0; i < choices.size(); ++i) {
                field->addItem(choices[i], i);
            }
            const auto current = value.get<std::int64_t>();
            if (current >= 0 && current < choices.size()) {
                field->setCurrentIndex(int(current));
            } else {
                field->addItem(
                    QString("Unknown (%1) — retained until edited").arg(qlonglong(current)));
                field->setCurrentIndex(field->count() - 1);
            }
            layout->addRow(label, field);
            connect(field,
                    qOverload<int>(&QComboBox::currentIndexChanged),
                    field,
                    [this, path, field](int index) {
                        if (rebuilding_ || !field->itemData(index).isValid()) {
                            return;
                        }
                        draft_.at(path) = field->itemData(index).toInt();
                        changed();
                    });
            return;
        }
        if ((component_ == "River" || component_ == "Water") && pointer == "/settings/points" &&
            value.is_array() && value.size() >= 2 && value.size() <= 64) {
            auto* group = new QGroupBox("Curve points — local XYZ (metres)");
            auto* vertical = new QVBoxLayout(group);
            auto* table = new QTableWidget(int(value.size()), 3);
            table->setHorizontalHeaderLabels({"X", "Y", "Z"});
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            table->setSelectionBehavior(QAbstractItemView::SelectRows);
            table->setSelectionMode(QAbstractItemView::SingleSelection);
            for (std::size_t row = 0; row < value.size(); ++row) {
                for (int column = 0; column < 3; ++column) {
                    table->setItem(int(row),
                                   column,
                                   new QTableWidgetItem(QString::number(
                                       value[row].at(column).get<double>(), 'g', 9)));
                }
            }
            vertical->addWidget(table);
            auto* actions = new QHBoxLayout;
            auto* add = new QPushButton("Append point");
            auto* remove = new QPushButton("Remove selected point");
            actions->addWidget(add);
            actions->addWidget(remove);
            vertical->addLayout(actions);
            connect(
                table, &QTableWidget::cellChanged, table, [this, path, table](int row, int column) {
                    if (rebuilding_ || row < 0 || column < 0 || column > 2) {
                        return;
                    }
                    auto* item = table->item(row, column);
                    if (!item) {
                        return;
                    }
                    bool valid = false;
                    double number = item->text().toDouble(&valid);
                    if (!valid || !std::isfinite(number)) {
                        number = 0;
                        const QSignalBlocker blocker(table);
                        item->setText("0");
                    }
                    draft_.at(path).at(std::size_t(row)).at(column) = number;
                    changed();
                });
            connect(add, &QPushButton::clicked, add, [this, path, table] {
                auto& points = draft_.at(path);
                if (points.size() >= 64) {
                    return;
                }
                auto point = points.back();
                const auto& previous = points.at(points.size() - 2);
                for (int column = 0; column < 3; ++column) {
                    point[column] =
                        2 * point[column].get<double>() - previous[column].get<double>();
                }
                points.push_back(point);
                {
                    const QSignalBlocker blocker(table);
                    const int row = table->rowCount();
                    table->insertRow(row);
                    for (int column = 0; column < 3; ++column) {
                        table->setItem(row,
                                       column,
                                       new QTableWidgetItem(
                                           QString::number(point[column].get<double>(), 'g', 9)));
                    }
                }
                changed();
            });
            connect(remove, &QPushButton::clicked, remove, [this, path, table] {
                auto& points = draft_.at(path);
                const int row = table->currentRow();
                if (points.size() <= 2 || row < 0 || std::size_t(row) >= points.size()) {
                    return;
                }
                points.erase(points.begin() + row);
                {
                    const QSignalBlocker blocker(table);
                    table->removeRow(row);
                }
                changed();
            });
            layout->addRow(group);
            return;
        }
        if (component_ == "Recoil" && pointer == "/settings/sequence" && value.is_array() &&
            value.size() <= 256) {
            auto* group = new QGroupBox("Recoil sequence keys");
            auto* vertical = new QVBoxLayout(group);
            auto* table = new QTableWidget(int(value.size()), 2);
            table->setHorizontalHeaderLabels({"Time (seconds)", "Strength"});
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            table->setSelectionBehavior(QAbstractItemView::SelectRows);
            table->setSelectionMode(QAbstractItemView::SingleSelection);
            for (std::size_t index = 0; index < value.size(); ++index) {
                table->setItem(int(index),
                               0,
                               new QTableWidgetItem(
                                   QString::number(value[index].at("time").get<double>(), 'g', 9)));
                table->setItem(int(index),
                               1,
                               new QTableWidgetItem(
                                   QString::number(value[index].value("strength", 1.), 'g', 9)));
            }
            vertical->addWidget(table);
            auto* actions = new QHBoxLayout;
            auto* add = new QPushButton("Add key");
            auto* remove = new QPushButton("Remove selected key");
            actions->addWidget(add);
            actions->addWidget(remove);
            vertical->addLayout(actions);
            auto* help = new QLabel(
                "Keys must stay in nondecreasing time order (0–3600 seconds); strength 0–10. Apply validates the complete sequence. Invalid numeric text becomes zero.");
            help->setWordWrap(true);
            vertical->addWidget(help);
            connect(
                table, &QTableWidget::cellChanged, table, [this, path, table](int row, int column) {
                    if (rebuilding_ || row < 0 || column < 0 || column > 1) {
                        return;
                    }
                    auto* item = table->item(row, column);
                    if (!item) {
                        return;
                    }
                    bool valid = false;
                    double number = item->text().toDouble(&valid);
                    if (!valid || !std::isfinite(number)) {
                        number = 0;
                        const QSignalBlocker blocker(table);
                        item->setText("0");
                    }
                    draft_.at(path).at(std::size_t(row))[column == 0 ? "time" : "strength"] =
                        number;
                    changed();
                });
            connect(add, &QPushButton::clicked, add, [this, path, table] {
                auto& keys = draft_.at(path);
                if (keys.size() >= 256) {
                    return;
                }
                const auto time = keys.empty() ? 0. : keys.back().at("time").get<double>();
                keys.push_back(Json{{"time", time}, {"strength", 1}});
                {
                    const QSignalBlocker blocker(table);
                    const int row = table->rowCount();
                    table->insertRow(row);
                    table->setItem(row, 0, new QTableWidgetItem(QString::number(time, 'g', 9)));
                    table->setItem(row, 1, new QTableWidgetItem("1"));
                }
                changed();
            });
            connect(remove, &QPushButton::clicked, remove, [this, path, table] {
                const int row = table->currentRow();
                if (row < 0) {
                    return;
                }
                auto& keys = draft_.at(path);
                if (std::size_t(row) >= keys.size()) {
                    return;
                }
                keys.erase(keys.begin() + row);
                {
                    const QSignalBlocker blocker(table);
                    table->removeRow(row);
                }
                changed();
            });
            layout->addRow(group);
            return;
        }
        const bool vector = value.is_array() && value.size() >= 2 && value.size() <= 4 &&
                            std::all_of(value.begin(), value.end(), [](const Json& item) {
                                return item.is_number();
                            });
        if (vector) {
            auto* row = new QWidget;
            auto* horizontal = new QHBoxLayout(row);
            horizontal->setContentsMargins(0, 0, 0, 0);
            const char* axes[]{"X", "Y", "Z", "W"};
            const bool color =
                (key == "color" || key == "endColor") && (value.size() == 3 || value.size() == 4);
            std::vector<QDoubleSpinBox*> channels;
            for (std::size_t i = 0; i < value.size(); ++i) {
                auto* field = new QDoubleSpinBox;
                field->setDecimals(6);
                const double current = value[i].get<double>();
                field->setRange(std::min(-1000000., std::isfinite(current) ? current : 0.),
                                std::max(1000000., std::isfinite(current) ? current : 0.));
                field->setSingleStep(.05);
                field->setKeyboardTracking(false);
                field->setPrefix(QString::fromLatin1(color ? (i == 0   ? "R "
                                                              : i == 1 ? "G "
                                                              : i == 2 ? "B "
                                                                       : "A ")
                                                           : axes[i]) +
                                 (color ? "" : " "));
                field->setValue(current);
                horizontal->addWidget(field);
                channels.push_back(field);
                connect(field,
                        qOverload<double>(&QDoubleSpinBox::valueChanged),
                        field,
                        [this, path, i](double number) {
                            if (rebuilding_) {
                                return;
                            }
                            draft_.at(path).at(i) = std::isfinite(number) ? number : 0.;
                            changed();
                        });
            }
            if (color) {
                auto* choose = new QPushButton("Color…");
                choose->setToolTip(
                    "Normalized RGB picker; numeric channels retain HDR values. Cancel preserves the draft.");
                horizontal->addWidget(choose);
                connect(choose, &QPushButton::clicked, choose, [this, path, channels] {
                    const auto& value = draft_.at(path);
                    auto channel = [&value](std::size_t i) {
                        const double n = value.at(i).get<double>();
                        return std::isfinite(n) ? std::clamp(n, 0., 1.) : 0.;
                    };
                    const auto initial = QColor::fromRgbF(
                        channel(0), channel(1), channel(2), channels.size() == 4 ? channel(3) : 1.);
                    const auto selected = QColorDialog::getColor(
                        initial,
                        this,
                        "Choose normalized color",
                        channels.size() == 4 ? QColorDialog::ShowAlphaChannel
                                             : QColorDialog::ColorDialogOptions{});
                    if (!selected.isValid()) {
                        return;
                    }
                    const double values[]{
                        selected.redF(), selected.greenF(), selected.blueF(), selected.alphaF()};
                    for (std::size_t i = 0; i < channels.size(); ++i) {
                        channels[i]->setValue(values[i]);
                    }
                });
            }
            layout->addRow(label, row);
            return;
        }
        if (value.is_object() || value.is_array()) {
            auto* group = new QGroupBox(label);
            auto* form = new QFormLayout(group);
            layout->addRow(group);
            if (value.empty()) {
                form->addRow(new QLabel("Empty structure — no authored entries."));
                return;
            }
            if (value.is_object()) {
                for (auto it = value.begin(); it != value.end(); ++it) {
                    if (fields_ > 256) {
                        break;
                    }
                    build(form, it.value(), pointer + "/" + escape(it.key()), it.key(), depth + 1);
                }
            } else {
                const bool vector = value.size() >= 2 && value.size() <= 4 &&
                                    std::all_of(value.begin(), value.end(), [](const Json& item) {
                                        return item.is_number();
                                    });
                const char* axes[]{"X", "Y", "Z", "W"};
                for (std::size_t i = 0; i < value.size() && fields_ <= 256; ++i) {
                    build(form,
                          value[i],
                          pointer + "/" + std::to_string(i),
                          vector ? axes[i] : std::to_string(i),
                          depth + 1);
                }
            }
        } else if (value.is_boolean()) {
            auto* field = new QCheckBox;
            field->setChecked(value.get<bool>());
            layout->addRow(label, field);
            connect(field, &QCheckBox::toggled, field, [this, path](bool checked) {
                if (rebuilding_) {
                    return;
                }
                draft_.at(path) = checked;
                changed();
            });
        } else if (value.is_number()) {
            const bool integer = value.is_number_integer();
            const bool positive = value.is_number_unsigned();
            if (integer && std::abs(value.get<double>()) > 9007199254740991.) {
                layout->addRow(
                    label, new QLabel("Large integer is retained; this numeric control cannot represent it exactly."));
                return;
            }
            auto* field = new QDoubleSpinBox;
            field->setDecimals(integer ? 0 : 6);
            field->setRange(positive  ? 0
                            : integer ? -2147483648.
                                      : -1000000.,
                            integer ? 4294967295. : 1000000.);
            field->setKeyboardTracking(false);
            field->setSingleStep(integer ? 1 : .05);
            // Match the shared component validation table rather than inventing
            // different ranges for the native Wind controls.
            if (component_ == "Wind") {
                for (const auto& spec : Wind::fields) {
                    if (key == spec.name) {
                        field->setRange(spec.low, spec.high);
                        break;
                    }
                }
            }
            if (component_ == "CameraEffects") {
                for (const auto& spec : CameraFx::floatFields) {
                    if (key == spec.name) {
                        field->setRange(spec.low, spec.high);
                    }
                }
            }
            if (component_ == "Recoil") {
                for (const auto& spec : Recoils::fields) {
                    if (key == spec.name) {
                        field->setRange(spec.low, spec.high);
                    }
                }
            }
            auto range = [&](const char* name, double low, double high) {
                if (key == name) {
                    field->setRange(low, high);
                }
            };
            if (component_ == "Laser") {
                range("intensity", 0, 100);
                range("range", .01, 10000);
                range("width", .001, 10);
                range("glowWidth", .001, 100);
                range("impactSize", .001, 100);
            }
            if (component_ == "LightShafts") {
                range("height", .01, 1000);
                range("width", .001, 100);
                range("endWidth", .001, 500);
                range("intensity", 0, 100);
                range("density", 0, 1);
                range("falloff", .1, 8);
                range("streaks", 0, 64);
                range("fade", .01, 1);
                range("nearFade", .01, 100);
            }
            if (component_ == "Fog") {
                range("density", 0, 10);
                range("start", 0, 1000000);
                range("end", 0, 1000000);
            }
            if (component_ == "Decal") {
                range("opacity", 0, 1);
                range("width", .001, 1000);
                range("height", .001, 1000);
                range("depth", .001, 1000);
                range("sortingOrder", -10000, 10000);
            }
            if (component_ == "AudioSource") {
                if (key == "volume" || key == "spatialBlend") {
                    field->setRange(0, 1);
                }
                if (key == "pitch") {
                    field->setRange(.1, 4);
                }
                if (key == "pan") {
                    field->setRange(-1, 1);
                }
                if (key == "maxDistance") {
                    field->setRange(0, 10000);
                }
            }
            if (component_ == "RigidBody" &&
                (key == "mass" || key == "drag" || key == "angularDrag")) {
                field->setMinimum(0);
            }
            if (component_ == "Collider" && key == "meshDetail") {
                field->setRange(2, 15);
            }
            const double current = value.get<double>();
            // Preserve an existing out-of-widget-range value until explicitly edited.
            if (std::isfinite(current)) {
                field->setRange(std::min(field->minimum(), current),
                                std::max(field->maximum(), current));
            }
            field->setValue(current);
            layout->addRow(label, field);
            connect(field,
                    qOverload<double>(&QDoubleSpinBox::valueChanged),
                    field,
                    [this, path, integer, positive](double number) {
                        if (rebuilding_ || !std::isfinite(number)) {
                            return;
                        }
                        if (integer) {
                            if (positive) {
                                draft_.at(path) = std::uint64_t(number);
                            } else {
                                draft_.at(path) = std::int64_t(number);
                            }
                        } else {
                            draft_.at(path) = number;
                        }
                        changed();
                    });
        } else if (value.is_string()) {
            const auto text = value.get<std::string>();
            if (text.size() > 4096) {
                layout->addRow(label, new QLabel("Long text is retained; this field exceeds the native editor limit."));
                return;
            }
            auto* field = new QLineEdit(QString::fromStdString(text));
            field->setMaxLength(4096);
            connect(field, &QLineEdit::textEdited, field, [this, path](const QString& text) {
                if (rebuilding_) {
                    return;
                }
                draft_.at(path) = text.toStdString();
                changed();
            });
            if (assetField(key)) {
                auto* row = new QWidget;
                auto* horizontal = new QHBoxLayout(row);
                horizontal->setContentsMargins(0, 0, 0, 0);
                horizontal->addWidget(field);
                auto* browse = new QPushButton("...");
                browse->setMaximumWidth(32);
                horizontal->addWidget(browse);
                layout->addRow(label, row);
                connect(browse, &QPushButton::clicked, browse, [this, path, field] {
                    if (assetRoot_.empty()) {
                        if (onError) {
                            onError("Open a level to establish the project asset root first.");
                        }
                        return;
                    }
                    const auto chosen =
                        QFileDialog::getOpenFileName(this,
                                                     "Choose project asset",
                                                     QString::fromStdString(assetRoot_.u8string()));
                    if (chosen.isEmpty()) {
                        return;
                    }
                    try {
                        const auto root = std::filesystem::weakly_canonical(assetRoot_);
                        const auto absolute = std::filesystem::weakly_canonical(
                            std::filesystem::u8path(chosen.toStdString()));
                        const auto relative = absolute.lexically_relative(root);
                        if (relative.empty() || relative.is_absolute() ||
                            *relative.begin() == "..") {
                            throw std::runtime_error(
                                "Choose a file inside this project's Assets folder");
                        }
                        AssetManager assets;
                        assets.root = root;
                        (void)assets.resolve(relative.generic_string());
                        draft_.at(path) = relative.generic_string();
                        field->setText(QString::fromStdString(relative.generic_string()));
                        changed();
                    } catch (const std::exception& error) {
                        if (onError) {
                            onError(QString::fromUtf8(error.what()));
                        }
                    }
                });
            } else {
                layout->addRow(label, field);
            }
        } else {
            layout->addRow(label, new QLabel("Null or unsupported value is retained and cannot be edited in this form."));
        }
    }

  public:
    std::function<void()> onDraftChanged;
    std::function<void(const QString&)> onError;
    explicit QtPropertyForm(QWidget* parent = nullptr) : QScrollArea(parent) {
        setWidgetResizable(true);
        setAccessibleName("Component properties");
    }
    const Json& draft() const {
        return draft_;
    }
    void setAssetRoot(std::filesystem::path root) {
        assetRoot_ = std::move(root);
    }
    void setDocument(Json document, QString component) {
        rebuilding_ = true;
        delete takeWidget();
        body_ = nullptr;
        draft_ = std::move(document);
        component_ = std::move(component);
        fields_ = 0;
        body_ = new QWidget;
        auto* form = new QFormLayout(body_);
        if (draft_.is_object()) {
            for (auto it = draft_.begin(); it != draft_.end() && fields_ <= 256; ++it) {
                build(form, it.value(), "/" + escape(it.key()), it.key(), 0);
            }
        } else {
            build(form, draft_, "", "Value", 0);
        }
        setWidget(body_);
        rebuilding_ = false;
    }
};
