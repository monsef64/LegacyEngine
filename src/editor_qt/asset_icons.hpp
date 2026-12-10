#pragma once
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QString>
#include <algorithm>

// Type glyphs for the Project and Assets panels, drawn on demand in the sizes
// the views ask for. These are fixed icons — no generated thumbnails or previews
// are produced for project assets.
class QtAssetIconProvider final : public QFileIconProvider {
  public:
    QtAssetIconProvider() = default;
    QIcon icon(const QFileInfo& info) const override {
        QIcon icon;
        if (info.isDir()) {
            for (const int size : sizes) {
                icon.addPixmap(folder(size));
            }
            return icon;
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
        for (const int size : sizes) {
            icon.addPixmap(glyph(letter, color, size));
        }
        return icon;
    }

  private:
    static constexpr int sizes[]{16, 24, 32, 48, 64};
    // A rounded tile with the type's letter, scaled from the 16 px original.
    static QPixmap glyph(const QString& letter, const QColor& color, int size) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal scale = size / 16.;
        painter.setBrush(color);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(QRectF(0, 0, size, size), 3 * scale, 3 * scale);
        painter.setPen(Qt::white);
        QFont font;
        font.setPixelSize(int((letter.size() > 1 ? 8 : 10) * scale));
        font.setBold(true);
        painter.setFont(font);
        painter.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, letter);
        return pixmap;
    }
    // A folder: a tab behind a front panel, both drawn in the same units.
    static QPixmap folder(int size) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal scale = size / 16.;
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(118, 134, 164));
        QPainterPath tab;
        tab.addRoundedRect(
            QRectF(1.5 * scale, 2.5 * scale, 6.5 * scale, 5 * scale), 1.2 * scale, 1.2 * scale);
        painter.drawPath(tab);
        painter.setBrush(QColor(150, 168, 198));
        painter.drawRoundedRect(
            QRectF(1.5 * scale, 4.5 * scale, 13 * scale, 9 * scale), 1.2 * scale, 1.2 * scale);
        return pixmap;
    }
};
