#pragma once
#include "assets/assets.hpp"
#include "effects/wind.hpp"
#include "project/json_io.hpp"
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>

// Draft-only native property widgets. Applying/validating is the component
// panel's responsibility. Unknown/large structures remain intact in the draft
// and are available through the advanced JSON editor.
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
            "|texture|normalMap|material|model|clip|controller|asset|path|cookie|bake|hdr|cubemap|right|left|top|bottom|front|back|lightmap|";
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
        if (++fields_ > 256 || depth > 10) {
            layout->addRow(new QLabel("Additional properties are available in Advanced JSON."));
            return;
        }
        const auto label = QString::fromStdString(key);
        const Path path(pointer);
        if (value.is_object() || value.is_array()) {
            auto* group = new QGroupBox(label);
            auto* form = new QFormLayout(group);
            layout->addRow(group);
            if (value.empty()) {
                form->addRow(new QLabel("Empty structure — edit Advanced JSON to add entries."));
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
                    label, new QLabel("Large integer — edit Advanced JSON for exact precision."));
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
                layout->addRow(label, new QLabel("Long text — edit Advanced JSON."));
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
                            onError("Open a scene to establish the project asset root first.");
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
            layout->addRow(label, new QLabel("Null/unsupported property — edit Advanced JSON."));
        }
    }

  public:
    std::function<void()> onDraftChanged;
    std::function<void(const QString&)> onError;
    explicit QtPropertyForm(QWidget* parent = nullptr) : QScrollArea(parent) {
        setWidgetResizable(true);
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
