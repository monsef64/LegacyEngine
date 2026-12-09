#pragma once
#include "animation/animation_clip.hpp"
#include "animation/animator_controller.hpp"
#include "editor_qt/animator_graph.hpp"
#include "project/json_io.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <filesystem>
#include <string>

// Native Animator controller editor. The controller stays a project asset:
// the dialog edits states, transitions, conditions and parameters, validates the
// resulting document with the engine's own parser and writes it back atomically.
class QtAnimatorDialog final : public QDialog {
  public:
    QtAnimatorDialog(
        QWidget* parent, AssetManager assets, std::string path, World* world, Entity owner)
        : QDialog(parent), assets_(std::move(assets)), path_(std::move(path)), world_(world),
          owner_(owner) {
        setWindowTitle("Animator controller");
        resize(980, 680);
        auto* layout = new QVBoxLayout(this);
        auto* bar = new QHBoxLayout;
        auto* save = new QPushButton("Save");
        auto* assign = new QPushButton("Save && assign to selection");
        auto* reload = new QPushButton("Reload");
        pathLabel_ = new QLabel;
        pathLabel_->setTextFormat(Qt::PlainText);
        bar->addWidget(new QLabel("Controller:"));
        bar->addWidget(pathLabel_, 1);
        bar->addWidget(save);
        bar->addWidget(assign);
        bar->addWidget(reload);
        layout->addLayout(bar);
        auto* entryRow = new QHBoxLayout;
        entryRow->addWidget(new QLabel("Entry state:"));
        entry_ = new QComboBox;
        entry_->setEditable(true);
        entryRow->addWidget(entry_, 1);
        layout->addLayout(entryRow);
        tabs_ = new QTabWidget;
        // State-machine canvas: nodes, arrows, linking and the live state.
        canvas_ = new QtAnimatorGraph;
        canvas_->graph = [this]() -> const AnimatorController& { return graph_; };
        canvas_->activeState = [this](const std::string& id) {
            const auto* animator =
                world_ && world_->alive(owner_) ? world_->tryGet<Animator>(owner_) : nullptr;
            return animator && animator->playing && animator->state == id;
        };
        canvas_->stateSelected = [this](int row) {
            canvas_->selectedState = row;
            if (row >= 0 && row < int(graph_.states.size())) {
                tabs_->setCurrentWidget(states_);
                states_->selectRow(row);
            } else {
                states_->setCurrentCell(-1, -1); // Keeps table and canvas selection in step.
            }
            canvas_->update();
        };
        canvas_->transitionSelected = [this](int row) {
            canvas_->selectedTransition = row;
            if (row >= 0 && row < int(graph_.transitions.size())) {
                tabs_->setCurrentWidget(transitions_);
                transitions_->selectRow(row);
            } else {
                transitions_->setCurrentCell(-1, -1);
            }
            canvas_->update();
        };
        canvas_->stateMoved = [this](int row, float x, float y) {
            if (row < 0 || row >= int(graph_.states.size())) {
                return;
            }
            graph_.states[size_t(row)].x = x;
            graph_.states[size_t(row)].y = y;
            markDirty();
        };
        canvas_->transitionCreated = [this](const std::string& from, const std::string& to) {
            if (graph_.transitions.size() >= 1024) {
                showError("Maximum 1024 transitions");
                return;
            }
            AnimatorTransition transition;
            transition.from = from;
            transition.to = to;
            graph_.transitions.push_back(transition);
            markDirty();
            refresh();
            // Show the new transition's fade and conditions right away.
            canvas_->selectedState = -1;
            canvas_->selectedTransition = int(graph_.transitions.size()) - 1;
            tabs_->setCurrentWidget(transitions_);
            transitions_->selectRow(canvas_->selectedTransition);
        };
        canvas_->entryChanged = [this](const std::string& id) {
            graph_.entry = id;
            markDirty();
            refresh();
        };
        canvas_->stateCreateRequested = [this](float x, float y) { addStateAt({}, x, y); };
        tabs_->addTab(canvas_, "Graph");
        states_ = new QTableWidget(0, 4);
        states_->setHorizontalHeaderLabels({"State id", "Display name", "Clip", "Loop"});
        transitions_ = new QTableWidget(0, 6);
        transitions_->setHorizontalHeaderLabels(
            {"From", "To", "Fade", "Exit time", "Has exit time", "Conditions"});
        parameters_ = new QTableWidget(0, 3);
        parameters_->setHorizontalHeaderLabels({"Name", "Type", "Default"});
        for (auto* table : {states_, transitions_, parameters_}) {
            table->horizontalHeader()->setStretchLastSection(true);
            table->verticalHeader()->setVisible(false);
            table->setAlternatingRowColors(true);
        }
        tabs_->addTab(states_, "States");
        tabs_->addTab(transitions_, "Transitions");
        tabs_->addTab(parameters_, "Parameters");
        layout->addWidget(tabs_, 1);
        auto* stateButtons = new QHBoxLayout;
        auto* addState = new QPushButton("Add state");
        auto* removeState = new QPushButton("Remove selected state");
        auto* chooseClip = new QPushButton("Choose clip for selected state…");
        stateButtons->addWidget(addState);
        stateButtons->addWidget(removeState);
        stateButtons->addWidget(chooseClip);
        stateButtons->addStretch();
        layout->addLayout(stateButtons);
        auto* transitionButtons = new QHBoxLayout;
        auto* addTransition = new QPushButton("Add transition");
        auto* removeTransition = new QPushButton("Remove selected transition");
        transitionButtons->addWidget(addTransition);
        transitionButtons->addWidget(removeTransition);
        transitionButtons->addStretch();
        layout->addLayout(transitionButtons);
        auto* parameterButtons = new QHBoxLayout;
        auto* addParameter = new QPushButton("Add parameter");
        auto* removeParameter = new QPushButton("Remove selected parameter");
        parameterButtons->addWidget(addParameter);
        parameterButtons->addWidget(removeParameter);
        parameterButtons->addStretch();
        layout->addLayout(parameterButtons);
        status_ = new QLabel;
        status_->setTextFormat(Qt::PlainText);
        status_->setWordWrap(true);
        layout->addWidget(status_);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(save, &QPushButton::clicked, this, [this] { saveController(false); });
        connect(assign, &QPushButton::clicked, this, [this] { saveController(true); });
        connect(reload, &QPushButton::clicked, this, [this] { load(); });
        connect(entry_, &QComboBox::currentTextChanged, this, [this](const QString& text) {
            graph_.entry = text.toStdString();
            markDirty();
        });
        connect(addState, &QPushButton::clicked, this, [this] { addStateAt({}, 220.f, 0.f); });
        connect(removeState, &QPushButton::clicked, this, [this] {
            const int row = states_->currentRow();
            if (row < 0 || row >= int(graph_.states.size())) {
                return;
            }
            const auto id = graph_.states[size_t(row)].id;
            graph_.states.erase(graph_.states.begin() + row);
            graph_.transitions.erase(std::remove_if(graph_.transitions.begin(),
                                                    graph_.transitions.end(),
                                                    [&](const AnimatorTransition& transition) {
                                                        return transition.from == id ||
                                                               transition.to == id;
                                                    }),
                                     graph_.transitions.end());
            if (graph_.entry == id) {
                graph_.entry = graph_.states.empty() ? "" : graph_.states.front().id;
            }
            markDirty();
            refresh();
        });
        connect(chooseClip, &QPushButton::clicked, this, [this] {
            const int row = states_->currentRow();
            if (row < 0 || row >= int(graph_.states.size())) {
                status_->setText("Select a state first.");
                return;
            }
            const auto chosen =
                QFileDialog::getOpenFileName(this,
                                             "Choose animation clip",
                                             QString::fromStdString(assets_.root.u8string()),
                                             "Animation clip (*.leanim)");
            if (chosen.isEmpty()) {
                return;
            }
            const auto relative =
                std::filesystem::weakly_canonical(std::filesystem::u8path(chosen.toStdString()))
                    .lexically_relative(std::filesystem::weakly_canonical(assets_.root));
            if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
                status_->setText("Choose a clip inside this project's Assets folder.");
                return;
            }
            const auto path = relative.generic_string();
            if (!animationAsset(path)) {
                status_->setText("Unsupported animation asset.");
                return;
            }
            graph_.states[size_t(row)].clip = path;
            markDirty();
            refresh();
            states_->selectRow(row);
        });
        connect(addTransition, &QPushButton::clicked, this, [this] {
            if (graph_.transitions.size() >= 1024) {
                showError("Maximum 1024 transitions");
                return;
            }
            AnimatorTransition transition;
            if (!graph_.states.empty()) {
                transition.from = graph_.states.front().id;
                transition.to = graph_.states.front().id;
            }
            graph_.transitions.push_back(transition);
            markDirty();
            refresh();
            transitions_->selectRow(int(graph_.transitions.size()) - 1);
        });
        connect(removeTransition, &QPushButton::clicked, this, [this] {
            const int row = transitions_->currentRow();
            if (row < 0 || row >= int(graph_.transitions.size())) {
                return;
            }
            graph_.transitions.erase(graph_.transitions.begin() + row);
            markDirty();
            refresh();
        });
        connect(addParameter, &QPushButton::clicked, this, [this] {
            AnimatorParameter parameter;
            parameter.name = "NewParameter";
            parameter.value.type = AnimatorParameterType::Float;
            graph_.parameters.push_back(parameter);
            markDirty();
            refresh();
            parameters_->selectRow(int(graph_.parameters.size()) - 1);
        });
        connect(removeParameter, &QPushButton::clicked, this, [this] {
            const int row = parameters_->currentRow();
            if (row < 0 || row >= int(graph_.parameters.size())) {
                return;
            }
            graph_.parameters.erase(graph_.parameters.begin() + row);
            markDirty();
            refresh();
        });
        connect(states_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            const int row = item->row();
            if (row < 0 || row >= int(graph_.states.size())) {
                return;
            }
            auto& state = graph_.states[size_t(row)];
            if (item->column() == 0) {
                state.id = item->text().toStdString();
                markDirty();
                refresh();
                return;
            }
            if (item->column() == 1) {
                state.name = item->text().toStdString();
            } else if (item->column() == 2) {
                state.clip = item->text().toStdString();
            } else if (item->column() == 3) {
                state.loop = item->checkState() == Qt::Checked;
            }
            markDirty();
        });
        connect(states_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
            canvas_->selectedState = row;
            canvas_->update();
        });
        connect(
            transitions_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
                canvas_->selectedTransition = row;
                canvas_->update();
            });
        connect(transitions_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            const int row = item->row();
            if (row < 0 || row >= int(graph_.transitions.size())) {
                return;
            }
            auto& transition = graph_.transitions[size_t(row)];
            switch (item->column()) {
            case 2:
                transition.fade = float(item->text().toDouble());
                break;
            case 3:
                transition.exitTime = float(item->text().toDouble());
                break;
            case 4:
                transition.hasExitTime = item->checkState() == Qt::Checked;
                break;
            case 5:
                transition.conditions = parseConditions(item->text());
                break;
            default:
                return;
            }
            markDirty();
        });
        connect(parameters_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
            const int row = item->row();
            if (row < 0 || row >= int(graph_.parameters.size())) {
                return;
            }
            auto& parameter = graph_.parameters[size_t(row)];
            if (item->column() == 0) {
                parameter.name = item->text().toStdString();
            } else if (item->column() == 2) {
                parameter.value.number = item->text().toDouble();
            } else {
                return;
            }
            markDirty();
        });
        // While Play runs behind this dialog, keep the active state highlighted.
        if (world_ && world_->alive(owner_) && world_->has<Animator>(owner_)) {
            auto* live = new QTimer(this);
            live->setInterval(120);
            connect(live, &QTimer::timeout, this, [this] { canvas_->update(); });
            live->start();
        }
        load();
    }

  private:
    AssetManager assets_;
    AnimatorController graph_;
    QtAnimatorGraph* canvas_ = nullptr;
    std::string path_, error_;
    World* world_ = nullptr;
    Entity owner_{};
    bool dirty_ = false;
    QLabel *status_ = nullptr, *pathLabel_ = nullptr;
    QComboBox* entry_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    QTableWidget *states_ = nullptr, *transitions_ = nullptr, *parameters_ = nullptr;
    void addStateAt(const std::string& clip, float x, float y) {
        if (graph_.states.size() >= 256) {
            showError("Maximum 256 states");
            return;
        }
        const auto id = uniqueStateId();
        graph_.states.push_back({id, id, clip, true, x, y});
        markDirty();
        refresh();
        canvas_->selectedState = int(graph_.states.size()) - 1;
        states_->selectRow(canvas_->selectedState);
        canvas_->update();
    }
    std::string uniqueStateId() const {
        for (int index = 1; index < 100000; ++index) {
            const auto candidate = "State" + std::to_string(index);
            if (!Animators::findState(graph_, candidate)) {
                return candidate;
            }
        }
        return "State";
    }
    static std::vector<AnimatorCondition> parseConditions(const QString& text) {
        std::vector<AnimatorCondition> result;
        for (const auto& part : text.split(';', Qt::SkipEmptyParts)) {
            const auto tokens = part.simplified().split(' ');
            if (tokens.size() != 3) {
                continue;
            }
            AnimatorCondition condition;
            condition.parameter = tokens[0].toStdString();
            condition.comparison = tokens[1].toStdString();
            condition.value = tokens[2].toDouble();
            result.push_back(condition);
        }
        return result;
    }
    static QString conditionText(const std::vector<AnimatorCondition>& conditions) {
        QStringList parts;
        for (const auto& condition : conditions) {
            parts << QString("%1 %2 %3")
                         .arg(QString::fromStdString(condition.parameter),
                              QString::fromStdString(condition.comparison))
                         .arg(condition.value);
        }
        return parts.join("; ");
    }
    static QTableWidgetItem* textItem(const std::string& value) {
        auto* item = new QTableWidgetItem(QString::fromStdString(value));
        item->setFlags(Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        return item;
    }
    static QTableWidgetItem* checkItem(bool checked) {
        auto* item = new QTableWidgetItem;
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        return item;
    }
    void showError(const std::string& text) {
        error_ = text;
        status_->setText(QString::fromUtf8(text.c_str()));
    }
    void markDirty() {
        dirty_ = true;
        status_->setText("Unsaved controller changes.");
    }
    void load() {
        try {
            if (path_.empty()) {
                graph_ = {};
                path_ = "Animations/NewAnimator.controller";
                dirty_ = true;
            } else {
                graph_ =
                    Animators::parseController(readJsonFile(assets_.resolve(path_), 1024 * 1024));
                dirty_ = false;
            }
            error_.clear();
            refresh();
            status_->setText(dirty_ ? "New controller — save it to create the asset."
                                    : "Loaded " + QString::fromStdString(path_));
        } catch (const std::exception& failure) {
            showError(failure.what());
        }
    }
    void refresh() {
        const QSignalBlocker a(states_), b(transitions_), c(parameters_), d(entry_);
        pathLabel_->setText(QString::fromStdString(path_));
        states_->setRowCount(int(graph_.states.size()));
        for (int row = 0; row < int(graph_.states.size()); ++row) {
            const auto& state = graph_.states[size_t(row)];
            states_->setItem(row, 0, textItem(state.id));
            states_->setItem(row, 1, textItem(state.name));
            states_->setItem(row, 2, textItem(state.clip));
            states_->setItem(row, 3, checkItem(state.loop));
        }
        transitions_->setRowCount(int(graph_.transitions.size()));
        for (int row = 0; row < int(graph_.transitions.size()); ++row) {
            const auto& transition = graph_.transitions[size_t(row)];
            for (int column = 0; column < 2; ++column) {
                auto* combo = new QComboBox;
                for (const auto& state : graph_.states) {
                    combo->addItem(QString::fromStdString(state.id));
                }
                combo->setCurrentText(
                    QString::fromStdString(column == 0 ? transition.from : transition.to));
                connect(combo,
                        &QComboBox::currentTextChanged,
                        this,
                        [this, row, column](const QString& text) {
                            if (row >= int(graph_.transitions.size())) {
                                return;
                            }
                            auto& target = graph_.transitions[size_t(row)];
                            (column == 0 ? target.from : target.to) = text.toStdString();
                            markDirty();
                        });
                transitions_->setCellWidget(row, column, combo);
            }
            auto* fade = textItem(QString::number(transition.fade).toStdString());
            fade->setText(QString::number(transition.fade));
            transitions_->setItem(row, 2, fade);
            transitions_->setItem(
                row, 3, textItem(QString::number(transition.exitTime).toStdString()));
            transitions_->setItem(row, 4, checkItem(transition.hasExitTime));
            transitions_->setItem(
                row, 5, textItem(conditionText(transition.conditions).toStdString()));
        }
        parameters_->setRowCount(int(graph_.parameters.size()));
        for (int row = 0; row < int(graph_.parameters.size()); ++row) {
            const auto& parameter = graph_.parameters[size_t(row)];
            parameters_->setItem(row, 0, textItem(parameter.name));
            auto* type = new QComboBox;
            type->addItems({"Bool", "Int", "Float"});
            type->setCurrentIndex(parameter.value.type == AnimatorParameterType::Bool  ? 0
                                  : parameter.value.type == AnimatorParameterType::Int ? 1
                                                                                       : 2);
            connect(type, &QComboBox::currentIndexChanged, this, [this, row](int index) {
                if (row >= int(graph_.parameters.size())) {
                    return;
                }
                graph_.parameters[size_t(row)].value.type = index == 0 ? AnimatorParameterType::Bool
                                                            : index == 1
                                                                ? AnimatorParameterType::Int
                                                                : AnimatorParameterType::Float;
                markDirty();
            });
            parameters_->setCellWidget(row, 1, type);
            parameters_->setItem(
                row, 2, textItem(QString::number(parameter.value.number).toStdString()));
        }
        entry_->clear();
        for (const auto& state : graph_.states) {
            entry_->addItem(QString::fromStdString(state.id));
        }
        entry_->setCurrentText(QString::fromStdString(graph_.entry));
        if (canvas_) {
            canvas_->update();
        }
    }
    void saveController(bool assign) {
        try {
            if (!Animators::controllerAsset(path_)) {
                throw std::runtime_error(
                    "Controller path must be project-relative and end in .controller");
            }
            const auto document = Animators::document(graph_);
            (void)Animators::parseController(document);
            writeJsonFile(assets_.resolve(path_), document);
            if (assign && world_ && world_->alive(owner_)) {
                if (auto* animator = world_->tryGet<Animator>(owner_)) {
                    animator->controller = path_;
                }
            }
            dirty_ = false;
            error_.clear();
            status_->setText("Saved " + QString::fromStdString(path_));
        } catch (const std::exception& failure) {
            showError(failure.what());
        }
    }
};
