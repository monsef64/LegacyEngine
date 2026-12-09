#pragma once
#include "animation/animation_clip.hpp"
#include <QAction>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QTimer>
#include <QWheelEvent>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>

// Timeline (dope sheet) and curve canvas for an animation clip. The owning
// dialog keeps the clip; the widget only reads it through `clip` and reports
// edits through callbacks. Times stay clamped to the clip duration.
class QtAnimationTimeline final : public QWidget {
  public:
    std::function<const AnimationClip&()> clip;
    // A drag reports every intermediate time; keyMoveFinished lets the owner
    // sort the track again (keys must stay sorted for sampling).
    std::function<void(int track, int key, float time)> keyMoved;
    std::function<void(int track, int key)> keyMoveFinished;
    std::function<void(int track, int key)> keySelected;
    std::function<void(int track, float time)> keyCreated; // Double-click on a lane or the curves.
    std::function<void(int track, int key)> keyDeleted;
    std::function<void(int track)> trackSelected;
    std::function<void(float seconds)> playheadChanged;
    std::function<void(bool playing)> playingChanged;
    // false: one lane per track; true: the selected track's value curves.
    bool curves = false;
    bool loop = false;

    explicit QtAnimationTimeline(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(150);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setToolTip(
            "Click a key to select it, drag it to move in time. Double-click a lane to add a "
            "key there. Drag the ruler to scrub. Mouse wheel zooms, double-click the ruler to "
            "fit. Delete removes the selected key, Space plays.");
        playback_ = new QTimer(this);
        playback_->setInterval(16);
        connect(playback_, &QTimer::timeout, this, &QtAnimationTimeline::advance);
    }
    float playhead() const {
        return playhead_;
    }
    void setPlayhead(float seconds) {
        playhead_ = std::clamp(seconds, 0.f, duration());
        update();
        if (playheadChanged) {
            playheadChanged(playhead_);
        }
    }
    bool playing() const {
        return playing_;
    }
    void setPlaying(bool playing) {
        if (playing_ == playing) {
            return;
        }
        playing_ = playing;
        if (playing_) {
            if (playhead_ >= duration()) {
                playhead_ = 0;
            }
            clock_.start();
            playback_->start();
        } else {
            playback_->stop();
        }
        if (playingChanged) {
            playingChanged(playing_);
        }
        update();
    }
    void selectKey(int track, int key) {
        selectedTrack_ = track;
        selectedKey_ = key;
        update();
    }
    // Fit the clip duration to the widget width (the default view).
    void fit() {
        scale_ = 0;
        viewStart_ = 0;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        static const AnimationClip empty;
        const auto& data = clip ? clip() : empty;
        const float right = float(width()), bottom = float(height());
        const float plotWidth = std::max(1.f, right - headerWidth_);
        const int count = int(data.tracks.size());
        painter.fillRect(rect(), QColor(24, 28, 34));
        painter.setRenderHint(QPainter::Antialiasing);

        painter.setClipRect(QRectF(headerWidth_, 0, plotWidth, bottom));
        if (!curves) {
            for (int track = 0; track < count; ++track) {
                const float top = rulerHeight_ + track * laneHeight_;
                if (top > bottom) {
                    break;
                }
                if (track % 2) {
                    painter.fillRect(QRectF(headerWidth_, top, plotWidth, laneHeight_),
                                     QColor(255, 255, 255, 8));
                }
            }
        }
        const float end = xOf(data.duration);
        painter.setPen(QPen(QColor(120, 130, 145), 1, Qt::DashLine));
        painter.drawLine(QPointF(end, 0), QPointF(end, bottom));

        if (curves) {
            paintCurves(painter, data, bottom);
        } else {
            // Keys as diamonds on their lane.
            painter.setPen(QPen(QColor(15, 20, 28), 1));
            for (int track = 0; track < count; ++track) {
                const float top = rulerHeight_ + track * laneHeight_;
                if (top > bottom) {
                    break;
                }
                const auto& keys = data.tracks[size_t(track)].keys;
                for (int key = 0; key < int(keys.size()); ++key) {
                    const float x = xOf(keys[size_t(key)].time);
                    if (x < headerWidth_ - 8 || x > right + 8) {
                        continue;
                    }
                    const bool selected = track == selectedTrack_ && key == selectedKey_;
                    const bool hovered = track == hoverTrack_ && key == hoverKey_;
                    painter.setBrush(selected  ? QColor(255, 214, 90)
                                     : hovered ? QColor(215, 235, 255)
                                               : QColor(150, 205, 250));
                    painter.drawPolygon(
                        diamond(QPointF(x, top + laneHeight_ * .5f), selected ? 6.5f : 5.5f));
                }
            }
        }
        // Playhead.
        const float playheadX = xOf(playhead_);
        painter.setPen(QPen(QColor(245, 190, 70), 1.5));
        painter.drawLine(QPointF(playheadX, 0), QPointF(playheadX, bottom));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(245, 190, 70));
        painter.drawPolygon(
            QPolygonF{QPointF(playheadX - 6, 0), QPointF(playheadX + 6, 0), QPointF(playheadX, 9)});
        painter.setClipping(false);

        // Ruler and header column.
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(34, 40, 48));
        painter.drawRect(QRectF(0, 0, right, rulerHeight_));
        painter.setBrush(QColor(30, 35, 42));
        painter.drawRect(QRectF(0, rulerHeight_, headerWidth_, bottom - rulerHeight_));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(60, 70, 84), 1));
        painter.drawLine(QPointF(0, rulerHeight_), QPointF(right, rulerHeight_));
        painter.drawLine(QPointF(headerWidth_, 0), QPointF(headerWidth_, bottom));

        const double step = tickStep();
        const int decimals = step < .01 ? 3 : step < .1 ? 2 : step < 1 ? 1 : 0;
        painter.setPen(QColor(170, 180, 195));
        const double first = std::ceil(std::max(0., double(viewStart_)) / step) * step;
        for (double t = first, guard = 0;
             xOf(float(t)) <= right && t <= double(data.duration) + 3600 && guard < 400;
             t += step, ++guard) {
            const float x = xOf(float(t));
            painter.drawLine(QPointF(x, rulerHeight_ - 6), QPointF(x, rulerHeight_));
            painter.drawText(QRectF(x - 40, 1, 80, rulerHeight_ - 8),
                             Qt::AlignHCenter | Qt::AlignBottom,
                             QString::number(t, 'f', decimals));
        }
        painter.setPen(QColor(200, 210, 225));
        painter.drawText(
            QRectF(8, 0, headerWidth_ - 16, rulerHeight_),
            Qt::AlignVCenter | Qt::AlignLeft,
            QString("%1 / %2 s").arg(playhead_, 0, 'f', 3).arg(data.duration, 0, 'f', 3));
        if (curves) {
            paintCurveHeader(painter, data);
            return;
        }
        const auto metrics = painter.fontMetrics();
        for (int track = 0; track < count; ++track) {
            const float top = rulerHeight_ + track * laneHeight_;
            if (top > bottom) {
                break;
            }
            const auto& item = data.tracks[size_t(track)];
            if (track == selectedTrack_) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(55, 78, 110));
                painter.drawRect(QRectF(0, top, headerWidth_, laneHeight_));
                painter.setBrush(Qt::NoBrush);
            }
            painter.setPen(track == selectedTrack_ ? QColor(235, 242, 252) : QColor(180, 192, 208));
            const QString label =
                (item.target.empty() ? QString("(owner)") : QString::fromStdString(item.target)) +
                " · " + QString::fromStdString(item.property);
            painter.drawText(QRectF(8, top, headerWidth_ - 16, laneHeight_),
                             Qt::AlignVCenter | Qt::AlignLeft,
                             metrics.elidedText(label, Qt::ElideRight, int(headerWidth_) - 16));
            painter.setPen(QPen(QColor(60, 70, 84), 1));
            painter.drawLine(QPointF(0, top), QPointF(right, top));
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        setFocus(Qt::MouseFocusReason);
        const auto position = event->position();
        if (position.y() < rulerHeight_ && position.x() >= headerWidth_) {
            scrubbing_ = true;
            setPlaying(false);
            setPlayhead(timeAt(float(position.x())));
            return;
        }
        if (position.x() < headerWidth_) {
            if (!curves) {
                const int track = laneAt(position);
                if (track >= 0 && track < trackCount()) {
                    selectKey(track, -1);
                    if (trackSelected) {
                        trackSelected(track);
                    }
                }
            }
            return;
        }
        int track = -1, key = -1;
        if (keyAt(position, track, key)) {
            selectKey(track, key);
            if (keySelected) {
                keySelected(track, key);
            }
            dragging_ = true;
            return;
        }
        if (curves) {
            if (selectedKey_ >= 0) {
                selectKey(selectedTrack_, -1);
                if (keySelected) {
                    keySelected(selectedTrack_, -1);
                }
            }
            return;
        }
        const int lane = laneAt(position);
        const bool valid = lane >= 0 && lane < trackCount();
        selectKey(valid ? lane : -1, -1);
        if (valid && trackSelected) {
            trackSelected(lane);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        const auto position = event->position();
        if (scrubbing_) {
            setPlayhead(timeAt(float(position.x())));
            return;
        }
        if (dragging_) {
            if (keyMoved) {
                keyMoved(selectedTrack_, selectedKey_, timeAt(float(position.x())));
            }
            update();
            return;
        }
        int track = -1, key = -1;
        const bool over = keyAt(position, track, key);
        const int hoverTrack = over ? track : -1, hoverKey = over ? key : -1;
        if (hoverTrack != hoverTrack_ || hoverKey != hoverKey_) {
            hoverTrack_ = hoverTrack;
            hoverKey_ = hoverKey;
            update();
        }
        setCursor(over ? Qt::SizeHorCursor : Qt::ArrowCursor);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            scrubbing_ = false;
            if (dragging_) {
                dragging_ = false;
                if (keyMoveFinished) {
                    keyMoveFinished(selectedTrack_, selectedKey_);
                }
            }
        }
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        const auto position = event->position();
        if (position.y() < rulerHeight_ && position.x() >= headerWidth_) {
            fit();
            return;
        }
        if (position.x() < headerWidth_ || position.y() < rulerHeight_) {
            return;
        }
        int track = -1, key = -1;
        if (keyAt(position, track, key)) {
            return;
        }
        track = curves ? selectedTrack_ : laneAt(position);
        if (track >= 0 && track < trackCount() && keyCreated) {
            // A time that already has a key selects it instead of duplicating it.
            const float time = timeAt(float(position.x()));
            const auto& keys = clip().tracks[size_t(track)].keys;
            for (int existing = 0; existing < int(keys.size()); ++existing) {
                if (std::abs(keys[size_t(existing)].time - time) * scale() < 1.f) {
                    selectKey(track, existing);
                    if (keySelected) {
                        keySelected(track, existing);
                    }
                    return;
                }
            }
            keyCreated(track, time);
        }
    }
    void wheelEvent(QWheelEvent* event) override {
        const int delta = event->angleDelta().y();
        if (delta == 0) {
            return;
        }
        // Zoom around the time under the pointer.
        const float time = timeAt(float(event->position().x()));
        scale_ = std::clamp(scale() * (delta > 0 ? 1.25f : .8f), 1.f, 20000.f);
        viewStart_ = std::max(0.f, time - (float(event->position().x()) - headerWidth_) / scale_);
        event->accept();
        update();
    }
    void keyPressEvent(QKeyEvent* event) override {
        if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) &&
            selectedKey_ >= 0) {
            if (keyDeleted) {
                keyDeleted(selectedTrack_, selectedKey_);
            }
            event->accept();
            return;
        }
        if ((event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) && selectedKey_ >= 0) {
            const auto& keys = clip().tracks[size_t(selectedTrack_)].keys;
            const float step = (event->modifiers() & Qt::ShiftModifier ? 10.f : 1.f) / 60.f;
            const float time = std::clamp(keys[size_t(selectedKey_)].time +
                                              (event->key() == Qt::Key_Left ? -step : step),
                                          0.f,
                                          duration());
            if (keyMoved) {
                keyMoved(selectedTrack_, selectedKey_, time);
            }
            if (keyMoveFinished) {
                keyMoveFinished(selectedTrack_, selectedKey_);
            }
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Space) {
            setPlaying(!playing_);
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        int track = -1, key = -1;
        if (!keyAt(event->pos(), track, key)) {
            return;
        }
        selectKey(track, key);
        QMenu menu(this);
        auto* remove = menu.addAction("Delete key");
        connect(remove, &QAction::triggered, this, [this, track, key] {
            selectKey(track, -1);
            if (keyDeleted) {
                keyDeleted(track, key);
            }
        });
        menu.exec(event->globalPos());
    }

  private:
    static constexpr float headerWidth_ = 190, rulerHeight_ = 24, laneHeight_ = 26;
    float duration() const {
        return clip ? clip().duration : 1.f;
    }
    int trackCount() const {
        return clip ? int(clip().tracks.size()) : 0;
    }
    float scale() const {
        const float available = float(std::max(1, width() - int(headerWidth_)));
        return scale_ > 0 ? scale_ : available / std::max(.001f, duration());
    }
    float timeAt(float x) const {
        return std::clamp((x - headerWidth_) / scale() + viewStart_, 0.f, duration());
    }
    float xOf(float time) const {
        return headerWidth_ + (time - viewStart_) * scale();
    }
    int laneAt(QPointF position) const {
        return int(std::floor((float(position.y()) - rulerHeight_) / laneHeight_));
    }
    double tickStep() const {
        static const double steps[]{
            .001, .002, .005, .01, .02, .05, .1, .2, .5, 1, 2, 5, 10, 30, 60};
        for (auto candidate : steps) {
            if (candidate * scale() >= 70) {
                return candidate;
            }
        }
        return 60;
    }
    static QPolygonF diamond(QPointF center, float radius) {
        return QPolygonF{QPointF(center.x(), center.y() - radius),
                         QPointF(center.x() + radius, center.y()),
                         QPointF(center.x(), center.y() + radius),
                         QPointF(center.x() - radius, center.y())};
    }
    bool keyAt(QPointF position, int& track, int& key) const {
        track = key = -1;
        if (!clip) {
            return false;
        }
        const auto& data = clip();
        const float reach = 8.f;
        if (curves) {
            if (selectedTrack_ < 0 || selectedTrack_ >= int(data.tracks.size())) {
                return false;
            }
            const auto& item = data.tracks[size_t(selectedTrack_)];
            for (int index = 0; index < int(item.keys.size()); ++index) {
                for (int lane = 0; lane < laneCount(item); ++lane) {
                    const QPointF point(xOf(item.keys[size_t(index)].time),
                                        curveY(item.keys[size_t(index)].value[size_t(lane)]));
                    if (std::abs(point.x() - position.x()) <= reach &&
                        std::abs(point.y() - position.y()) <= reach) {
                        track = selectedTrack_;
                        key = index;
                        return true;
                    }
                }
            }
            return false;
        }
        for (int row = 0; row < int(data.tracks.size()); ++row) {
            const float center = rulerHeight_ + (row + .5f) * laneHeight_;
            if (std::abs(center - position.y()) > laneHeight_ * .5f) {
                continue;
            }
            const auto& keys = data.tracks[size_t(row)].keys;
            for (int index = 0; index < int(keys.size()); ++index) {
                if (std::abs(xOf(keys[size_t(index)].time) - position.x()) <= reach) {
                    track = row;
                    key = index;
                    return true;
                }
            }
        }
        return false;
    }
    static int laneCount(const AnimationTrack& track) {
        const auto* property = animationProperty(track.property);
        return property ? property->lanes() : 1;
    }
    // Curve mode value range comes from the selected track's keys (0..1 when empty).
    void computeCurveRange(const AnimationTrack& track) const {
        curveLow_ = 0;
        curveHigh_ = 1;
        bool any = false;
        for (const auto& item : track.keys) {
            for (int lane = 0; lane < laneCount(track); ++lane) {
                curveLow_ =
                    any ? std::min(curveLow_, item.value[size_t(lane)]) : item.value[size_t(lane)];
                curveHigh_ =
                    any ? std::max(curveHigh_, item.value[size_t(lane)]) : item.value[size_t(lane)];
                any = true;
            }
        }
        const float padding = (curveHigh_ - curveLow_) * .1f;
        curveLow_ -= padding;
        curveHigh_ += padding;
    }
    float curveY(float value) const {
        const float top = rulerHeight_ + 8, bottom = float(height()) - 10;
        return bottom -
               (value - curveLow_) / std::max(.0001f, curveHigh_ - curveLow_) * (bottom - top);
    }
    void paintCurves(QPainter& painter, const AnimationClip& data, float bottom) {
        if (selectedTrack_ < 0 || selectedTrack_ >= int(data.tracks.size())) {
            painter.setPen(QColor(180, 185, 195));
            painter.drawText(QRectF(headerWidth_,
                                    rulerHeight_,
                                    float(width()) - headerWidth_,
                                    bottom - rulerHeight_),
                             Qt::AlignCenter,
                             "Select a property track in the track list to view its curves.");
            return;
        }
        const auto& track = data.tracks[size_t(selectedTrack_)];
        computeCurveRange(track);
        static const QColor laneColors[]{QColor(235, 100, 100),
                                         QColor(115, 215, 145),
                                         QColor(100, 155, 245),
                                         QColor(215, 170, 240)};
        const int lanes = laneCount(track);
        const float left = std::max(headerWidth_, xOf(0)), right = float(width());
        const int steps = std::max(2, int((right - left) / 3));
        painter.setBrush(Qt::NoBrush);
        for (int lane = 0; lane < lanes; ++lane) {
            QPainterPath path;
            for (int step = 0; step <= steps; ++step) {
                const float time = timeAt(left + (right - left) * float(step) / float(steps));
                const float y = curveY(sampleAnimationTrack(track, time)[size_t(lane)]);
                if (step == 0) {
                    path.moveTo(left, y);
                } else {
                    path.lineTo(left + (right - left) * float(step) / float(steps), y);
                }
            }
            painter.setPen(QPen(laneColors[lane], 1.6));
            painter.drawPath(path);
        }
        // Keys sit on every lane of their track.
        for (int index = 0; index < int(track.keys.size()); ++index) {
            const float x = xOf(track.keys[size_t(index)].time);
            if (x < headerWidth_ - 8 || x > right + 8) {
                continue;
            }
            for (int lane = 0; lane < lanes; ++lane) {
                const bool selected = index == selectedKey_;
                painter.setPen(QPen(QColor(15, 20, 28), 1));
                painter.setBrush(selected ? QColor(255, 214, 90) : laneColors[lane]);
                painter.drawEllipse(
                    QPointF(x, curveY(track.keys[size_t(index)].value[size_t(lane)])),
                    selected ? 5.5f : 4.f,
                    selected ? 5.5f : 4.f);
            }
        }
        painter.setBrush(Qt::NoBrush);
    }
    void paintCurveHeader(QPainter& painter, const AnimationClip& data) {
        const float top = rulerHeight_ + 8, bottom = float(height()) - 10;
        painter.setPen(QColor(200, 210, 225));
        const auto metrics = painter.fontMetrics();
        painter.drawText(QRectF(8, top - 10, headerWidth_ - 16, 20),
                         Qt::AlignVCenter | Qt::AlignLeft,
                         metrics.elidedText(QString::number(curveHigh_, 'g', 5),
                                            Qt::ElideRight,
                                            int(headerWidth_) - 16));
        painter.drawText(QRectF(8, bottom - 10, headerWidth_ - 16, 20),
                         Qt::AlignVCenter | Qt::AlignLeft,
                         metrics.elidedText(QString::number(curveLow_, 'g', 5),
                                            Qt::ElideRight,
                                            int(headerWidth_) - 16));
        if (selectedTrack_ < 0 || selectedTrack_ >= int(data.tracks.size())) {
            return;
        }
        const auto& track = data.tracks[size_t(selectedTrack_)];
        painter.setPen(QColor(235, 242, 252));
        const QString label =
            (track.target.empty() ? QString("(owner)") : QString::fromStdString(track.target)) +
            " · " + QString::fromStdString(track.property);
        painter.drawText(QRectF(8, top + 10, headerWidth_ - 16, bottom - top - 20),
                         Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap,
                         label);
    }
    void advance() {
        if (!playing_) {
            return;
        }
        const float delta = float(clock_.nsecsElapsed()) / 1e9f;
        clock_.start();
        float next = playhead_ + delta;
        if (next >= duration()) {
            if (loop) {
                next = std::fmod(next, duration());
            } else {
                setPlayhead(duration());
                setPlaying(false);
                return;
            }
        }
        playhead_ = next;
        update();
        if (playheadChanged) {
            playheadChanged(playhead_);
        }
    }

    QTimer* playback_ = nullptr;
    QElapsedTimer clock_;
    float playhead_ = 0;
    bool playing_ = false, dragging_ = false, scrubbing_ = false;
    int selectedTrack_ = -1, selectedKey_ = -1, hoverTrack_ = -1, hoverKey_ = -1;
    float scale_ = 0, viewStart_ = 0; // scale 0 fits the clip to the width
    mutable float curveLow_ = 0, curveHigh_ = 1;
};
