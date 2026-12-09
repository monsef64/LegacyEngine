#pragma once
#include "editor_qt/editor_preferences.hpp"
#include "editor_qt/scene_view.hpp"
#include <QCloseEvent>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>

// Detached Play window, the legacy editor's "Separate Game window". The host
// configures the QtSceneView (world, Play runtime, game camera) and owns the
// Play session; the window only owns its chrome: close handling, the fullscreen
// shortcut and the editor's Play/Pause/Stop keys, which a separate top-level
// window would not otherwise route to the main window's menu actions.
class QtGameWindow final : public QWidget {
  public:
    // Closing the window asks the host to stop Play (the legacy editor quit
    // instead; stopping is the recoverable choice).
    std::function<void()> closeRequested;
    // F5 / F6 / F7 pressed inside the window: 0 Play, 1 Pause, 2 Stop.
    std::function<void(int)> playKey;

    QtGameWindow(World& world, QWidget* parent) : QWidget(parent, Qt::Window), world_(world) {
        setWindowTitle("LegacyEngine — Game");
        resize(1280, 720);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        // The view references this world: it is created after it and deleted
        // before it (see the destructor).
        view_ = new QtSceneView(world_, this);
        view_->installEventFilter(this);
        layout->addWidget(view_, 1);
        auto* hint = new QLabel(
            "Click to capture the gameplay cursor; Esc releases it. F11 or Alt+Enter toggles "
            "fullscreen, F5 / F6 / F7 are Play / Pause / Stop. Closing this window stops Play.");
        hint->setWordWrap(true);
        layout->addWidget(hint);
    }
    ~QtGameWindow() override {
        delete view_;
        view_ = nullptr;
    }
    QtSceneView* view() const {
        return view_;
    }

  protected:
    void closeEvent(QCloseEvent* event) override {
        event->accept();
        if (closeRequested) {
            closeRequested();
        }
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched != view_ || event->type() != QEvent::KeyPress) {
            return QWidget::eventFilter(watched, event);
        }
        auto* key = static_cast<QKeyEvent*>(event);
        const bool fullscreenKey =
            key->key() == Qt::Key_F11 ||
            (key->key() == Qt::Key_Return && (key->modifiers() & Qt::AltModifier));
        if (fullscreenKey) {
            if (isFullScreen()) {
                showNormal();
            } else {
                showFullScreen();
            }
            return true;
        }
        int action = -1;
        if (key->key() == Qt::Key_F5) {
            action = 0;
        } else if (key->key() == Qt::Key_F6) {
            action = 1;
        } else if (key->key() == Qt::Key_F7) {
            action = 2;
        }
        if (action >= 0 && playKey) {
            playKey(action);
            return true;
        }
        return QWidget::eventFilter(watched, event);
    }

  private:
    World& world_;
    QtSceneView* view_ = nullptr;
};
