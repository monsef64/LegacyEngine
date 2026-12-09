#pragma once
#include "audio/audio_preview.hpp"
#include "gameplay/raycast.hpp"
#include "physics/collider_debug.hpp"
#include "project/project_io.hpp"
#include <QBrush>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QLabel>
#include <QPen>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

inline void
auditionQtClip(QWidget* parent, const std::filesystem::path& root, const std::string& clip) {
    if (root.empty() || !audioAsset(clip)) {
        throw std::runtime_error("Choose a project WAV or MP3 clip first");
    }
    AssetManager assets;
    assets.root = root;
    (void)assets.resolve(clip);
    QDialog dialog(parent);
    dialog.setWindowTitle("Audio clip audition");
    auto* layout = new QVBoxLayout(&dialog);
    auto* note = new QLabel(
        QString::fromStdString(clip) +
        "\nRaw clip audition only; does not run scene audio, spatialization, looping or scripts.");
    note->setWordWrap(true);
    layout->addWidget(note);
    AudioPreview preview;
    auto* play = new QPushButton("Play / Stop");
    layout->addWidget(play);
    auto* state = new QLabel("Stopped");
    layout->addWidget(state);
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
        preview.update();
        state->setText(!preview.error.empty()  ? QString::fromStdString(preview.error)
                       : preview.playing(clip) ? "Playing"
                                               : "Stopped");
    });
    QObject::connect(play, &QPushButton::clicked, &dialog, [&] { preview.toggle(assets, clip); });
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    timer.start(20);
    dialog.exec();
    timer.stop();
    preview.stop();
}

// The caller owns an isolated World. Synchronize actors with dt=0: no solver,
// scripts, contacts, scene events or original-world transforms are advanced.
inline void previewQtPhysics(QWidget* parent,
                             World& isolated,
                             Entity owner,
                             const std::filesystem::path& root) {
    Physics physics;
    physics.setAssetRoot(root);
    physics.update(isolated, 0);
    if (physics.fault() != Physics::Fault::None) {
        throw std::runtime_error(physics.faultMessage());
    }
    QDialog dialog(parent);
    dialog.resize(900, 650);
    dialog.setWindowTitle("Inspector physics/query snapshot");
    auto* layout = new QVBoxLayout(&dialog);
    auto* note = new QLabel(
        "Frozen scene + current component draft. Top-down XZ view (metres), green authored primitive colliders, blue query, red hits. Mesh colliders participate in native queries but are not wire-drawn here. No simulation steps or scene changes.");
    note->setWordWrap(true);
    layout->addWidget(note);
    QGraphicsScene scene;
    auto* view = new QGraphicsView(&scene);
    layout->addWidget(view);
    view->setDragMode(QGraphicsView::ScrollHandDrag);
    auto line = [&](Vec3 a, Vec3 b, QColor color) {
        if (std::isfinite(a.x) && std::isfinite(a.z) && std::isfinite(b.x) && std::isfinite(b.z)) {
            scene.addLine(a.x, a.z, b.x, b.z, QPen(color, 0));
        }
    };
    isolated.each<Collider, Transform>(
        [&](Entity entity, const Collider& collider, const Transform& pose) {
            if (!isActive(isolated, entity)) {
                return;
            }
            const auto mesh = colliderWireframe(collider, pose.scale);
            for (std::size_t i = 0; i + 1 < mesh.vertices.size(); i += 2) {
                line(pose.position + rotateVector(pose.rotation, mesh.vertices[i].position),
                     pose.position + rotateVector(pose.rotation, mesh.vertices[i + 1].position),
                     QColor(30, 150, 80));
            }
        });
    std::vector<RayHit> hits;
    if (const auto* query = isolated.tryGet<Raycast>(owner)) {
        const auto pose = isolated.get<Transform>(owner);
        const auto origin = pose.position + rotateVector(pose.rotation, query->offset);
        if (query->type == 2) {
            scene.addEllipse(origin.x - query->radius,
                             origin.z - query->radius,
                             query->radius * 2,
                             query->radius * 2,
                             QPen(Qt::blue, 0));
        } else {
            const int count = query->type == 1 ? std::clamp(query->samples, 2, 181) : 1;
            for (int i = 0; i < count; ++i) {
                const float angle =
                    count == 1 ? 0 : radians(-query->angle * .5f + query->angle * i / (count - 1));
                line(origin,
                     origin + rotateVector(pose.rotation, {std::sin(angle), 0, -std::cos(angle)}) *
                                  query->distance,
                     Qt::blue);
            }
        }
        hits = queryScene(isolated, physics, owner, *query);
    }
    auto* table = new QTableWidget(int(hits.size()), 3);
    table->setHorizontalHeaderLabels({"Hit object", "Distance (m)", "Point XYZ"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const auto& hit = hits[i];
        const auto* name = isolated.tryGet<ObjectName>(hit.entity);
        table->setItem(int(i),
                       0,
                       new QTableWidgetItem(
                           QString("%1 [%2:%3]")
                               .arg(name ? QString::fromStdString(name->value) : QString("Object"))
                               .arg(hit.entity.index)
                               .arg(hit.entity.generation)));
        table->setItem(int(i), 1, new QTableWidgetItem(QString::number(hit.distance)));
        table->setItem(
            int(i),
            2,
            new QTableWidgetItem(
                QString("%1, %2, %3").arg(hit.point.x).arg(hit.point.y).arg(hit.point.z)));
        const float radius = .08f;
        scene.addEllipse(hit.point.x - radius,
                         hit.point.z - radius,
                         radius * 2,
                         radius * 2,
                         QPen(Qt::red, 0),
                         QBrush(Qt::red));
    }
    layout->addWidget(
        new QLabel(QString("%1 native query hits. Close and reopen to refresh after edits.")
                       .arg(qulonglong(hits.size()))));
    layout->addWidget(table);
    auto* fit = new QPushButton("Fit view");
    layout->addWidget(fit);
    auto fitScene = [&] {
        view->fitInView(scene.itemsBoundingRect().adjusted(-1, -1, 1, 1), Qt::KeepAspectRatio);
    };
    QObject::connect(fit, &QPushButton::clicked, &dialog, fitScene);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(close);
    QObject::connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QTimer::singleShot(0, &dialog, fitScene);
    dialog.exec();
    view->setScene(nullptr);
}
