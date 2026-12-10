#pragma once
#include "core/components.hpp"
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <functional>

// Preview transport for the selected particle emitter, the legacy editor's
// "Particle Effect" panel. The host steps the selected system while Play is
// not running; the panel only edits the component's playback state and the
// preview speed. Nothing here is authored data, so it never dirties the scene.
class QtParticlePanel final : public QFrame {
  public:
    // The selected emitter, or nullptr when the selection is not one.
    std::function<ParticleSystem*()> system;

    explicit QtParticlePanel(QWidget* parent) : QFrame(parent) {
        setObjectName("qtParticlePanel");
        setFrameShape(QFrame::StyledPanel);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(10, 8, 10, 8);
        layout->addWidget(new QLabel("PARTICLE PREVIEW"));
        auto* transport = new QHBoxLayout;
        toggle_ = new QPushButton("Play");
        stop_ = new QPushButton("Stop");
        restart_ = new QPushButton("Restart");
        for (auto* button : {toggle_, stop_, restart_}) {
            transport->addWidget(button);
        }
        layout->addLayout(transport);
        speed_ = new QDoubleSpinBox;
        speed_->setAccessibleName("Playback speed");
        speed_->setRange(.05, 4);
        speed_->setSingleStep(.05);
        speed_->setValue(1);
        speed_->setPrefix("Playback speed × ");
        layout->addWidget(speed_);
        time_ = new QLabel;
        count_ = new QLabel;
        layout->addWidget(time_);
        layout->addWidget(count_);
        connect(toggle_, &QPushButton::clicked, this, [this] {
            if (auto* particles = current()) {
                if (particles->paused) {
                    particles->resume();
                } else if (particles->playing) {
                    particles->pause();
                } else {
                    particles->play();
                }
            }
            refresh();
        });
        connect(stop_, &QPushButton::clicked, this, [this] {
            if (auto* particles = current()) {
                particles->stop();
            }
            refresh();
        });
        connect(restart_, &QPushButton::clicked, this, [this] {
            if (auto* particles = current()) {
                particles->restart();
            }
            refresh();
        });
    }
    float speed() const {
        return float(speed_->value());
    }
    // Transport label, elapsed time and live/max particle counts.
    void refresh() {
        const auto* particles = current();
        if (!particles) {
            hide();
            return;
        }
        toggle_->setText(particles->paused ? "Resume" : particles->playing ? "Pause" : "Play");
        time_->setText(QString("Time: %1 s").arg(double(particles->time), 0, 'f', 2));
        count_->setText(QString("Particles: %1 / %2")
                            .arg(qulonglong(particles->particles.size()))
                            .arg(particles->maxParticles));
    }

  private:
    ParticleSystem* current() const {
        return system ? system() : nullptr;
    }
    QPushButton *toggle_ = nullptr, *stop_ = nullptr, *restart_ = nullptr;
    QDoubleSpinBox* speed_ = nullptr;
    QLabel *time_ = nullptr, *count_ = nullptr;
};
