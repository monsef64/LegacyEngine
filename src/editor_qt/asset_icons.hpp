#pragma once
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QMap>
#include <QPainter>
#include <QPixmap>
#include <QString>
#include <algorithm>

// Static type glyphs for the Assets dock. These are fixed, drawn-on-demand
// icons — no generated thumbnails or previews are produced for project assets.
class QtAssetIconProvider final : public QFileIconProvider {
  public:
    explicit QtAssetIconProvider(QObject* parent = nullptr) : QFileIconProvider(parent) {}
    QIcon icon(const QFileInfo& info) const override {
        if (info.isDir()) {
            return QFileIconProvider::icon(info);
        }
        const auto suffix = info.suffix().toLower();
        QColor color(120, 130, 145);
        QString letter = "?";
        auto assign = [&](const char* glyph, int r, int g, int b) {
            letter = QString::fromUtf8(glyph);
            color = QColor(r, g, b);
        };
        if (suffix == "mat") {
            assign("M", 214, 138, 62);
        } else if (suffix == "png" || suffix == "jpg" || suffix == "jpeg" || suffix == "bmp" ||
                   suffix == "tga" || suffix == "hdr" || suffix == "lehdr" || suffix == "letex") {
            assign("T", 168, 108, 200);
        } else if (suffix == "prefab") {
            assign("P", 96, 170, 110);
        } else if (suffix == "lemesh" || suffix == "mesh" || suffix == "model" || suffix == "obj" ||
                   suffix == "fbx" || suffix == "m3d" || suffix == "vox") {
            assign("D", 84, 140, 205);
        } else if (suffix == "leanim") {
            assign("A", 210, 96, 140);
        } else if (suffix == "controller") {
            assign("C", 70, 180, 180);
        } else if (suffix == "luau" || suffix == "lua" || suffix == "ls") {
            assign("S", 200, 180, 70);
        } else if (suffix == "level" || suffix == "legacy") {
            assign("L", 110, 130, 190);
        } else if (suffix == "terrain") {
            assign("R", 150, 120, 80);
        } else if (suffix == "ogg" || suffix == "wav" || suffix == "mp3" || suffix == "flac") {
            assign("\xE2\x99\xAA", 90, 190, 200);
        } else if (suffix == "json") {
            assign("{}", 140, 140, 150);
        }
        QPixmap pixmap(16, 16);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(color);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(0, 0, 16, 16, 3, 3);
        painter.setPen(Qt::white);
        QFont font;
        font.setPixelSize(letter.size() > 1 ? 8 : 10);
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(pixmap.rect(), Qt::AlignCenter, letter);
        return QIcon(pixmap);
    }
};
