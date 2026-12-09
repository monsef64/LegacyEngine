#pragma once
#include "animation/animator_controller.hpp"
#include <QAction>
#include <QContextMenuEvent>
#include <QCursor>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QWheelEvent>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

// State-machine canvas for an Animator controller, mirroring the legacy graph:
// states are nodes at persisted graph coordinates, transitions are straight
// boundary-to-boundary arrows (self-loops leave and return above the node) and
// the Entry / Any State pseudo-nodes sit at fixed positions. The dialog owns
// the controller; the canvas reads it through `graph` and reports edits.
class QtAnimatorGraph final : public QWidget {
  public:
    std::function<const AnimatorController&()> graph;
    // Live runtime: true while the Animator on the edited object plays `id`.
    std::function<bool(const std::string& id)> activeState;
    std::function<void(int state)> stateSelected;           // -1 clears
    std::function<void(int transition)> transitionSelected; // -1 clears
    std::function<void(int state, float x, float y)> stateMoved;
    std::function<void(const std::string& from, const std::string& to)> transitionCreated;
    std::function<void(const std::string& id)> entryChanged;
    std::function<void(float x, float y)> stateCreateRequested;
    // Set by the dialog from its tables; the canvas highlights them.
    int selectedState = -1, selectedTransition = -1;

    explicit QtAnimatorGraph(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(380, 260);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setToolTip("Click a state to select it, drag to move it. Click an arrow to select its "
                   "transition. Right-click a state to start a transition from it or make it the "
                   "entry. Mouse wheel zooms; middle-drag or Alt+right-drag pans. Right-click the "
                   "background to add a state or link from Any State.");
    }
    void resetView() {
        zoom_ = 1;
        pan_ = {220, 80};
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        static const AnimatorController empty;
        const auto& data = graph ? graph() : empty;
        const QRectF area(rect());
        painter.fillRect(area, QColor(44, 46, 49));
        painter.setRenderHint(QPainter::Antialiasing);
        const float grid = 24.f * zoom_;
        painter.setPen(QPen(QColor(61, 63, 66), 1));
        for (float x = std::fmod(float(pan_.x()), grid); x < float(area.right()); x += grid) {
            if (x >= 0) {
                painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            }
        }
        for (float y = std::fmod(float(pan_.y()), grid); y < float(area.bottom()); y += grid) {
            if (y >= 0) {
                painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            }
        }
        for (std::size_t i = 0; i < data.transitions.size(); ++i) {
            const auto& edge = data.transitions[i];
            drawConnection(painter,
                           edge.from,
                           edge.to,
                           data,
                           int(i) == selectedTransition ? QColor(255, 195, 65)
                                                        : QColor(195, 207, 225));
        }
        if (!data.entry.empty()) {
            drawConnection(painter, "", data.entry, data, QColor(225, 180, 55));
        }
        if (!linking_.empty()) {
            drawConnection(painter,
                           QPointF(mapFromGlobal(QCursor::pos())),
                           centre(linking_, data),
                           QColor(255, 210, 70));
        }
        struct Special {
            const char* title;
            float y;
            QColor color;
        };
        const Special specials[]{{"Entry", 0, QColor(30, 155, 65)},
                                 {"Any State", 110, QColor(45, 105, 165)}};
        for (const auto& special : specials) {
            const auto low = point(-180, special.y), high = point(-40, special.y + 60);
            painter.setPen(Qt::NoPen);
            painter.setBrush(special.color);
            painter.drawRoundedRect(QRectF(low, high), 6 * zoom_, 6 * zoom_);
            painter.setPen(Qt::white);
            painter.drawText(QPointF(low.x() + 20 * zoom_,
                                     low.y() + 20 * zoom_ + painter.fontMetrics().ascent()),
                             QString(special.title));
        }
        const auto ascent = painter.fontMetrics().ascent();
        for (std::size_t i = 0; i < data.states.size(); ++i) {
            const auto& state = data.states[i];
            const auto low = point(state.x, state.y), high = point(state.x + 170, state.y + 60);
            const QRectF box(low, high);
            const bool active = activeState && activeState(state.id);
            const bool entry = state.id == data.entry;
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 95));
            painter.drawRoundedRect(box.translated(4 * zoom_, 5 * zoom_), 7 * zoom_, 7 * zoom_);
            QLinearGradient fill(low, high);
            fill.setColorAt(0,
                            active  ? QColor(65, 145, 115)
                            : entry ? QColor(180, 124, 62)
                                    : QColor(100, 119, 148));
            fill.setColorAt(1,
                            active  ? QColor(28, 76, 65)
                            : entry ? QColor(101, 65, 33)
                                    : QColor(48, 60, 80));
            painter.setBrush(fill);
            painter.drawRoundedRect(box, 6 * zoom_, 6 * zoom_);
            painter.setPen(QPen(QColor(255, 255, 255, 65), 1));
            painter.drawLine(QPointF(low.x() + 2, low.y() + 2), QPointF(high.x() - 2, low.y() + 2));
            painter.setPen(QPen(QColor(0, 0, 0, 70), 1));
            painter.drawLine(QPointF(low.x() + 1, low.y() + 28 * zoom_),
                             QPointF(high.x() - 1, low.y() + 28 * zoom_));
            painter.setPen(
                QPen(int(i) == selectedState ? QColor(255, 210, 70) : QColor(175, 180, 185), 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(box, 6 * zoom_, 6 * zoom_);
            painter.setClipRect(box);
            painter.setPen(Qt::white);
            painter.drawText(QPointF(low.x() + 9 * zoom_, low.y() + 9 * zoom_ + ascent),
                             QString::fromStdString(state.name.empty() ? state.id : state.name));
            painter.setPen(QColor(220, 220, 225));
            painter.drawText(QPointF(low.x() + 9 * zoom_, low.y() + 32 * zoom_ + ascent),
                             state.loop ? "Loop" : "Once");
            painter.setClipping(false);
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        const auto position = QPointF(event->pos());
        if (event->button() == Qt::MiddleButton ||
            (event->button() == Qt::RightButton && (event->modifiers() & Qt::AltModifier))) {
            panning_ = true;
            last_ = position;
            return;
        }
        if (event->button() != Qt::LeftButton || !graph) {
            return;
        }
        setFocus(Qt::MouseFocusReason);
        const int node = nodeAt(position);
        if (node >= 0) {
            const auto id = graph().states[size_t(node)].id;
            if (!linking_.empty()) {
                // The second click of "Create transition" completes the link.
                const auto from = linking_;
                linking_.clear();
                if (transitionCreated) {
                    transitionCreated(from, id);
                }
                update();
                return;
            }
            if (stateSelected) {
                stateSelected(node);
            }
            dragging_ = true;
            last_ = position;
            update();
            return;
        }
        const int edge = edgeAt(position);
        if (stateSelected) {
            stateSelected(-1);
        }
        if (transitionSelected) {
            transitionSelected(edge);
        }
        if (edge < 0) {
            linking_.clear(); // A background click cancels a pending link.
        }
        update();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        const auto position = QPointF(event->pos());
        if (panning_) {
            pan_ += position - last_;
            last_ = position;
            update();
            return;
        }
        if (dragging_ && graph && selectedState >= 0 &&
            selectedState < int(graph().states.size())) {
            const auto delta = (position - last_) / zoom_;
            const auto& state = graph().states[size_t(selectedState)];
            if (stateMoved) {
                stateMoved(selectedState,
                           std::clamp(state.x + float(delta.x()), -100000.f, 100000.f),
                           std::clamp(state.y + float(delta.y()), -100000.f, 100000.f));
            }
            last_ = position;
            return;
        }
        setCursor(nodeAt(position) >= 0 ? Qt::SizeAllCursor : Qt::ArrowCursor);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton ||
            event->button() == Qt::LeftButton) {
            panning_ = false;
            dragging_ = false;
        }
    }
    void wheelEvent(QWheelEvent* event) override {
        const auto position = QPointF(event->position());
        const float next =
            std::clamp(zoom_ * std::pow(1.15f, float(event->angleDelta().y()) / 120.f), .25f, 2.5f);
        // Keep the graph point under the pointer fixed.
        pan_ = position - (position - pan_) * (next / zoom_);
        zoom_ = next;
        event->accept();
        update();
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        if ((event->modifiers() & Qt::AltModifier) || !graph) {
            event->ignore(); // Alt+right-drag pans; do not open a menu afterwards.
            return;
        }
        const auto position = QPointF(event->pos());
        QMenu menu(this);
        const int node = nodeAt(position);
        if (node >= 0) {
            const auto id = graph().states[size_t(node)].id;
            auto* link = menu.addAction("Create transition");
            auto* entry = menu.addAction("Set as entry");
            connect(link, &QAction::triggered, this, [this, id] {
                linking_ = id;
                update();
            });
            connect(entry, &QAction::triggered, this, [this, id] {
                if (entryChanged) {
                    entryChanged(id);
                }
            });
        } else {
            auto* add = menu.addAction("Add animation state");
            auto* any = menu.addAction("Link from Any State");
            menu.addSeparator();
            auto* unselect = menu.addAction("Unselect");
            auto* reset = menu.addAction("Reset graph view");
            auto* cancel = menu.addAction("Cancel transition");
            cancel->setEnabled(!linking_.empty());
            connect(add, &QAction::triggered, this, [this, position] {
                const auto local = toGraph(position);
                if (stateCreateRequested) {
                    stateCreateRequested(float(local.x()), float(local.y()));
                }
            });
            connect(any, &QAction::triggered, this, [this] {
                linking_ = "*";
                update();
            });
            connect(unselect, &QAction::triggered, this, [this] {
                linking_.clear();
                if (stateSelected) {
                    stateSelected(-1);
                }
                if (transitionSelected) {
                    transitionSelected(-1);
                }
                update();
            });
            connect(reset, &QAction::triggered, this, &QtAnimatorGraph::resetView);
            connect(cancel, &QAction::triggered, this, [this] {
                linking_.clear();
                update();
            });
        }
        menu.exec(event->globalPos());
    }

  private:
    QPointF point(float x, float y) const {
        return {pan_.x() + x * zoom_, pan_.y() + y * zoom_};
    }
    QPointF toGraph(QPointF position) const {
        return {(position.x() - pan_.x()) / zoom_, (position.y() - pan_.y()) / zoom_};
    }
    QPointF centre(const std::string& id, const AnimatorController& data) const {
        if (id.empty()) {
            return point(-110, 30);
        }
        if (id == "*") {
            return point(-110, 140);
        }
        const auto* state = Animators::findState(data, id);
        return state ? point(state->x + 85, state->y + 30) : point(-110, 30);
    }
    // Polyline drawn for a connection; empty when the nodes overlap. Opposing
    // directions get separate lanes so both stay visible.
    std::vector<QPointF>
    route(const AnimatorController& data, const std::string& from, const std::string& to) const {
        QPointF a = centre(from, data), b = centre(to, data);
        if (from == to) {
            const QPointF p{a.x() + 55 * zoom_, a.y() - 30 * zoom_};
            const QPointF q{p.x(), p.y() - 28 * zoom_};
            const QPointF r{a.x() - 55 * zoom_, q.y()};
            return {p, q, r, QPointF{r.x(), a.y() - 30 * zoom_}};
        }
        const float dx = float(b.x() - a.x()), dy = float(b.y() - a.y());
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 1) {
            return {};
        }
        const float ux = dx / length, uy = dy / length, lane = 5 * zoom_;
        a += QPointF(-uy * lane, ux * lane);
        b += QPointF(-uy * lane, ux * lane);
        auto inset = [&](bool special) {
            return std::min((special ? 70.f : 85.f) * zoom_ / std::max(std::abs(ux), .001f),
                            25.f * zoom_ / std::max(std::abs(uy), .001f));
        };
        const float start = inset(from.empty() || from == "*"), finish = inset(false);
        if (length <= start + finish) {
            return {};
        }
        a += QPointF(ux * start, uy * start);
        b -= QPointF(ux * finish, uy * finish);
        return {a, b};
    }
    void drawConnection(QPainter& painter,
                        const std::string& from,
                        const std::string& to,
                        const AnimatorController& data,
                        const QColor& color) const {
        drawPath(painter, route(data, from, to), color);
    }
    // A pending link follows the pointer: a plain arrow from the source centre.
    void
    drawConnection(QPainter& painter, QPointF pointer, QPointF source, const QColor& color) const {
        drawPath(painter, {source, pointer}, color);
    }
    void
    drawPath(QPainter& painter, const std::vector<QPointF>& points, const QColor& color) const {
        if (points.size() < 2) {
            return;
        }
        painter.setPen(QPen(color, 2));
        painter.setBrush(Qt::NoBrush);
        for (std::size_t i = 1; i < points.size(); ++i) {
            painter.drawLine(points[i - 1], points[i]);
        }
        // Arrowhead at the end, along the last segment (scaled with the view).
        const auto tip = points.back();
        const auto delta = tip - points[points.size() - 2];
        const float length = float(std::hypot(delta.x(), delta.y()));
        if (length < 1) {
            return;
        }
        const float ux = float(delta.x()) / length, uy = float(delta.y()) / length;
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPolygon(QPolygonF{
            tip,
            QPointF{tip.x() - ux * 10 * zoom_ - uy * 5 * zoom_,
                    tip.y() - uy * 10 * zoom_ + ux * 5 * zoom_},
            QPointF{tip.x() - ux * 10 * zoom_ + uy * 5 * zoom_,
                    tip.y() - uy * 10 * zoom_ - ux * 5 * zoom_},
        });
    }
    static float distanceToSegment(QPointF p, QPointF a, QPointF b) {
        const auto ab = b - a, ap = p - a;
        const float length = float(ab.x() * ab.x() + ab.y() * ab.y());
        const float t =
            length < 1e-6f
                ? 0.f
                : std::clamp(float(ap.x() * ab.x() + ap.y() * ab.y()) / length, 0.f, 1.f);
        const auto nearest = a + ab * t;
        return float(std::hypot(p.x() - nearest.x(), p.y() - nearest.y()));
    }
    int nodeAt(QPointF position) const {
        if (!graph) {
            return -1;
        }
        const auto local = toGraph(position);
        const auto& states = graph().states;
        for (int i = int(states.size()) - 1; i >= 0; --i) {
            const auto& state = states[size_t(i)];
            if (local.x() >= state.x && local.x() <= state.x + 170 && local.y() >= state.y &&
                local.y() <= state.y + 60) {
                return i;
            }
        }
        return -1;
    }
    int edgeAt(QPointF position) const {
        if (!graph) {
            return -1;
        }
        const auto& data = graph();
        for (std::size_t i = 0; i < data.transitions.size(); ++i) {
            const auto points = route(data, data.transitions[i].from, data.transitions[i].to);
            for (std::size_t k = 1; k < points.size(); ++k) {
                if (distanceToSegment(position, points[k - 1], points[k]) < 6) {
                    return int(i);
                }
            }
        }
        return -1;
    }

    QPointF pan_{220, 80}, last_{};
    float zoom_ = 1;
    bool panning_ = false, dragging_ = false;
    std::string linking_;
};
