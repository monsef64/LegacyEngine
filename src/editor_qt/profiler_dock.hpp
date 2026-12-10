#pragma once
#include "core/diagnostic_log.hpp"
#include "core/profiler.hpp"
#include "core/resource_budget.hpp"
#include "platform/resident_memory.hpp"
#include <QAbstractItemView>
#include <QCheckBox>
#include <QDockWidget>
#include <QFontDatabase>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QStringList>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>

// Draws the profiler's frame history as a filled area chart.
class QtFramePlot final : public QWidget {
  public:
    explicit QtFramePlot(const FrameProfiler& profiler, QWidget* parent = nullptr)
        : QWidget(parent), profiler_(profiler) {
        setMinimumHeight(110);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        const QRectF area = QRectF(rect()).adjusted(1, 1, -1, -15);
        painter.fillRect(QRectF(rect()), QColor(18, 24, 32));
        const auto frame = profiler_.stats();
        const double scale = std::max(20.0, frame.peak);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(70, 84, 100), 1, Qt::DotLine));
        // 20 ms (50 FPS) guide line whenever it fits the scale.
        if (scale > 20.0) {
            const double y = area.bottom() - area.height() * (20.0 / scale);
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }
        QPolygonF fill, line;
        fill.append(QPointF(area.left(), area.bottom()));
        for (std::size_t i = 0; i < profiler_.count; ++i) {
            const auto& sample =
                profiler_.history[(profiler_.next + FrameProfiler::capacity - profiler_.count + i) %
                                  FrameProfiler::capacity];
            const double x =
                area.left() + area.width() * double(i) / double(FrameProfiler::capacity - 1);
            const double y = area.bottom() - area.height() * std::min(1.0, sample.total / scale);
            fill.append(QPointF(x, y));
            line.append(QPointF(x, y));
        }
        fill.append(QPointF(fill.last().x(), area.bottom()));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(70, 150, 230, 110));
        painter.drawPolygon(fill);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(120, 195, 255), 1.5));
        if (line.size() > 1) {
            painter.drawPolyline(line);
        }
        painter.setPen(QColor(190, 205, 220));
        painter.drawText(QRectF(rect()).adjusted(6, 2, -6, 0),
                         Qt::AlignTop | Qt::AlignLeft,
                         QString("%1 ms").arg(scale, 0, 'f', 0));
    }

  private:
    const FrameProfiler& profiler_;
};

// Native port of the legacy Profiler window: per-frame CPU wall time per
// subsystem, process/GPU memory and the engine's memory accounting.
class QtProfilerDock final : public QDockWidget {
  public:
    // Process and memory figures are collected by the host (it owns the World,
    // renderer, audio and history); frame timings come from the profiler.
    struct Snapshot {
        bool cpuAvailable = false, memoryAvailable = false;
        double cpuPercent = 0;
        std::uint64_t residentBytes = 0;
        long long vramTotalKiB = 0, vramFreeKiB = 0;
        QStringList memory, terrain; // Plain-text lines.
    };
    std::function<void(Snapshot&)> sample;
    // The host binds these to the engine's terrain flags.
    QCheckBox* cdlodEnabled = nullptr;
    QCheckBox* cdlodTimers = nullptr;

    explicit QtProfilerDock(FrameProfiler& profiler, QWidget* parent = nullptr)
        : QDockWidget("Profiler", parent), profiler_(profiler) {
        setObjectName("qtProfiler");
        auto* scroll = new QScrollArea(this);
        scroll->setAccessibleName("Profiler");
        scroll->setWidgetResizable(true);
        auto* body = new QWidget(scroll);
        auto* layout = new QVBoxLayout(body);
        layout->setContentsMargins(8, 8, 8, 8);

        auto* tools = new QHBoxLayout;
        auto* pause = new QCheckBox("Pause sampling", body);
        pause->setChecked(profiler_.paused);
        connect(
            pause, &QCheckBox::toggled, this, [this](bool checked) { profiler_.paused = checked; });
        tools->addWidget(pause);
        tools->addWidget(
            new QLabel("CPU wall time per rendered frame (not GPU execution time)", body), 1);
        layout->addLayout(tools);

        process_ = new QLabel(body);
        layout->addWidget(process_);
        gpu_ = new QLabel(body);
        layout->addWidget(gpu_);
        frames_ = new QLabel(body);
        layout->addWidget(frames_);
        plot_ = new QtFramePlot(profiler_, body);
        layout->addWidget(plot_);

        costs_ = new QTableWidget(int(FrameProfiler::parts), 5, body);
        costs_->setAccessibleName("Frame cost by subsystem");
        costs_->setHorizontalHeaderLabels(
            {"Subsystem", "Last ms", "Avg ms", "Peak ms", "Avg frame %"});
        costs_->verticalHeader()->setVisible(false);
        costs_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        costs_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        costs_->setSelectionMode(QAbstractItemView::NoSelection);
        costs_->setFocusPolicy(Qt::NoFocus);
        costs_->verticalHeader()->setDefaultSectionSize(22);
        costs_->setFixedHeight(int(FrameProfiler::parts) * 22 + 34);
        for (std::size_t i = 0; i < FrameProfiler::parts; ++i) {
            const QString name = QString::fromUtf8(profileNames[i]);
            auto* title = new QTableWidgetItem(name);
            title->setToolTip(
                i >= std::size_t(ProfilePart::Lights)
                    ? "Nested within Scene render + gizmos; not part of the frame total."
                    : QString());
            costs_->setItem(int(i), 0, title);
            for (int column = 1; column < 5; ++column) {
                auto* cell = new QTableWidgetItem;
                cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                costs_->setItem(int(i), column, cell);
            }
        }
        layout->addWidget(costs_);

        auto* memoryBox = new QGroupBox("Memory breakdown", body);
        memoryBox->setCheckable(true);
        memoryBox->setChecked(true);
        auto* memoryLayout = new QVBoxLayout(memoryBox);
        memory_ = new QLabel(memoryBox);
        memory_->setAccessibleName("Memory breakdown");
        memory_->setTextFormat(Qt::PlainText);
        memory_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        memory_->setWordWrap(true);
        memory_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        memoryLayout->addWidget(memory_);
        auto* memoryNote = new QLabel(
            "Partial accounting, not a sum of process RAM. Pool estimates exclude component-owned "
            "strings/vectors, shared terrain, animation data, scripts, audio device buffers and "
            "physics bodies. GPU resources may also use driver/system RAM. Render targets, "
            "previews, fonts, allocator overhead and driver caches are not attributed here.",
            memoryBox);
        memoryNote->setWordWrap(true);
        memoryLayout->addWidget(memoryNote);
        layout->addWidget(memoryBox);

        auto* terrainBox = new QGroupBox("CDLOD terrain", body);
        auto* terrainLayout = new QVBoxLayout(terrainBox);
        auto* terrainOptions = new QHBoxLayout;
        cdlodEnabled = new QCheckBox("CDLOD enabled", terrainBox);
        cdlodTimers = new QCheckBox("CDLOD GPU timer queries", terrainBox);
        terrainOptions->addWidget(cdlodEnabled);
        terrainOptions->addWidget(cdlodTimers);
        terrainOptions->addStretch(1);
        terrainLayout->addLayout(terrainOptions);
        terrain_ = new QLabel(terrainBox);
        terrain_->setTextFormat(Qt::PlainText);
        terrainLayout->addWidget(terrain_);
        layout->addWidget(terrainBox);

        auto* residentBox = new QGroupBox("Resident RAM details (OS pages)", body);
        residentBox->setCheckable(true);
        residentBox->setChecked(false);
        auto* residentLayout = new QVBoxLayout(residentBox);
        auto* residentTools = new QHBoxLayout;
        auto* capture = new QPushButton("Capture resident pages", residentBox);
        periodic_ = new QCheckBox("Capture every 5s while open", residentBox);
        auto* save = new QPushButton("Save resident report + log snapshot", residentBox);
        residentTools->addWidget(capture);
        residentTools->addWidget(periodic_);
        residentTools->addWidget(save);
        residentTools->addStretch(1);
        residentLayout->addLayout(residentTools);
        connect(capture, &QPushButton::clicked, this, &QtProfilerDock::captureResident);
        connect(save, &QPushButton::clicked, this, &QtProfilerDock::saveResident);
        auto* residentNote = new QLabel(
            "OS resident pages, not engine allocation ownership. Engine estimates above overlap "
            "these pages: do not add them to RSS.",
            residentBox);
        residentNote->setWordWrap(true);
        residentLayout->addWidget(residentNote);
        residentSummary_ = new QLabel(residentBox);
        residentSummary_->setTextFormat(Qt::PlainText);
        residentSummary_->setText("Capture to read the process page mappings.");
        residentLayout->addWidget(residentSummary_);
        reportStatus_ = new QLabel(residentBox);
        reportStatus_->setTextFormat(Qt::PlainText);
        residentLayout->addWidget(reportStatus_);
        filter_ = new QLineEdit(residentBox);
        filter_->setAccessibleName("Filter resident RAM details");
        filter_->setPlaceholderText("Filter mapped name");
        residentLayout->addWidget(filter_);
        residentTable_ = new QTableWidget(0, 6, residentBox);
        residentTable_->setAccessibleName("Resident RAM details");
        residentTable_->setHorizontalHeaderLabels(
            {"Mapping / group", "RSS MiB", "Private", "Shared", "PSS", "Swap"});
        residentTable_->verticalHeader()->setVisible(false);
        residentTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        residentTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        residentTable_->setSelectionMode(QAbstractItemView::NoSelection);
        residentTable_->setAlternatingRowColors(true);
        residentTable_->setFixedHeight(220);
        residentLayout->addWidget(residentTable_);
        connect(filter_, &QLineEdit::textChanged, this, &QtProfilerDock::fillResident);
        layout->addWidget(residentBox);

        auto* loggingBox = new QGroupBox("Detailed diagnostic logging", body);
        auto* loggingLayout = new QVBoxLayout(loggingBox);
        auto* detailed = new QCheckBox("Detailed resource lifecycle events", loggingBox);
        detailed->setChecked(Diagnostics::detailed.load());
        connect(detailed, &QCheckBox::toggled, this, [](bool enabled) {
            Diagnostics::detailed.store(enabled);
        });
        loggingLayout->addWidget(detailed);
        auto* directory =
            new QLabel(QString("Log directory: %1")
                           .arg(QString::fromStdString(Diagnostics::directory().u8string())),
                       loggingBox);
        directory->setTextFormat(Qt::PlainText);
        loggingLayout->addWidget(directory);
        auto* loggingNote = new QLabel(
            "engine.log + 3 rotated files, 8 MiB each. Includes platform messages, model load "
            "queue/results, audio decoding/streaming, budget reclamation/rejection and requested "
            "memory snapshots. No per-frame draw/property tracing. Logs may contain local asset "
            "paths and script messages; review before sharing.",
            loggingBox);
        loggingNote->setWordWrap(true);
        loggingLayout->addWidget(loggingNote);
        loggingError_ = new QLabel(loggingBox);
        loggingError_->setTextFormat(Qt::PlainText);
        loggingLayout->addWidget(loggingError_);
        layout->addWidget(loggingBox);
        layout->addStretch(1);

        scroll->setWidget(body);
        setWidget(scroll);
        timer_ = new QTimer(this);
        timer_->setInterval(500);
        connect(timer_, &QTimer::timeout, this, &QtProfilerDock::refresh);
    }

  protected:
    void showEvent(QShowEvent* event) override {
        QDockWidget::showEvent(event);
        refresh();
        timer_->start();
    }
    void hideEvent(QHideEvent* event) override {
        QDockWidget::hideEvent(event);
        timer_->stop();
    }

  private:
    static QString mib(double bytes, int digits = 2) {
        return QString::number(bytes / (1024.0 * 1024.0), 'f', digits);
    }
    void refresh() {
        Snapshot snapshot;
        if (sample && !profiler_.paused) {
            sample(snapshot);
            if (snapshot.cpuAvailable) {
                process_->setText(QString("Process CPU: %1% (all logical cores)")
                                      .arg(snapshot.cpuPercent, 0, 'f', 1));
            } else {
                process_->setText("Process CPU: awaiting sample");
            }
            if (snapshot.memoryAvailable) {
                process_->setText(process_->text() +
                                  QString("   |   Process RAM (resident): %1 MiB")
                                      .arg(mib(double(snapshot.residentBytes), 1)));
            } else {
                process_->setText(process_->text() +
                                  "   |   Process RAM: unavailable on this platform");
            }
            if (snapshot.vramTotalKiB > 0) {
                gpu_->setText(
                    QString("GPU memory used: %1 / %2 MiB (device-wide)")
                        .arg((snapshot.vramTotalKiB - snapshot.vramFreeKiB) / 1024.0, 0, 'f', 1)
                        .arg(snapshot.vramTotalKiB / 1024.0, 0, 'f', 1));
            } else {
                gpu_->setText("GPU memory usage: driver does not expose GL_NVX_gpu_memory_info");
            }
            memory_->setText(snapshot.memory.join('\n'));
            terrain_->setText(snapshot.terrain.join('\n'));
            const auto now = std::chrono::steady_clock::now();
            if (periodic_->isChecked() && now - capturedAt_ >= std::chrono::seconds(5)) {
                captureResident();
            }
        }
        const auto frame = profiler_.stats();
        frames_->setText(QString("%1 / %2 frames   |   Frame: %3 ms   |   Average: %4 ms (%5 FPS)"
                                 "   |   Peak: %6 ms")
                             .arg(qulonglong(profiler_.count))
                             .arg(qulonglong(FrameProfiler::capacity))
                             .arg(frame.last, 0, 'f', 2)
                             .arg(frame.average, 0, 'f', 2)
                             .arg(frame.average > 0 ? 1000 / frame.average : 0.0, 0, 'f', 0)
                             .arg(frame.peak, 0, 'f', 2));
        for (std::size_t i = 0; i < FrameProfiler::parts; ++i) {
            const auto stats = profiler_.stats(int(i));
            const double share = frame.average > 0 ? 100 * stats.average / frame.average : 0;
            costs_->item(int(i), 1)->setText(QString::number(stats.last, 'f', 3));
            costs_->item(int(i), 2)->setText(QString::number(stats.average, 'f', 3));
            costs_->item(int(i), 3)->setText(QString::number(stats.peak, 'f', 3));
            costs_->item(int(i), 4)->setText(QString("%1%").arg(share, 0, 'f', 1));
        }
        plot_->update();
        const auto error = Diagnostics::error();
        loggingError_->setText(
            error.empty() ? QString()
                          : QString("Logging error: %1").arg(QString::fromStdString(error)));
    }
    void captureResident() {
        resident_.capture();
        capturedAt_ = std::chrono::steady_clock::now();
        const auto age = [this] {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - capturedAt_)
                .count();
        };
        if (!resident_.available) {
            residentSummary_->setText(
                QString("Capture to read the process page mappings.%1")
                    .arg(resident_.error.empty()
                             ? QString()
                             : QString("\n%1").arg(QString::fromStdString(resident_.error))));
            fillResident();
            return;
        }
        QString summary = QString::fromStdString(resident_.method) + '\n' +
                          QString("Snapshot age %1 s | %2 mappings\n")
                              .arg(age(), 0, 'f', 1)
                              .arg(qulonglong(resident_.total.mappings)) +
                          QString("Resident: %1 MiB\nPrivate %2 | Shared %3 | Swap %4 MiB")
                              .arg(mib(double(resident_.total.rss), 3))
                              .arg(mib(double(resident_.total.privateBytes), 3))
                              .arg(mib(double(resident_.total.sharedBytes), 3))
                              .arg(mib(double(resident_.total.swap), 3));
        if (resident_.hasPss) {
            summary += QString("\nProportional resident (PSS): %1 MiB")
                           .arg(mib(double(resident_.total.pss), 3));
        }
        if (!resident_.error.empty()) {
            summary += '\n' + QString::fromStdString(resident_.error);
        }
        residentSummary_->setText(summary);
        Diagnostics::record("memory.capture", [&] {
            return "rss=" + std::to_string(resident_.total.rss) +
                   " pss=" + std::to_string(resident_.total.pss) +
                   " private=" + std::to_string(resident_.total.privateBytes) +
                   " shared=" + std::to_string(resident_.total.sharedBytes) +
                   " mappings=" + std::to_string(resident_.total.mappings) +
                   " error=" + resident_.error;
        });
        fillResident();
    }
    void fillResident() {
        residentTable_->setRowCount(0);
        const auto filter = filter_->text();
        for (const auto& row : resident_.rows) {
            const auto name = QString::fromStdString(row.name);
            if (!filter.isEmpty() && !name.contains(filter, Qt::CaseInsensitive)) {
                continue;
            }
            const int index = residentTable_->rowCount();
            residentTable_->insertRow(index);
            const QString cells[]{name,
                                  mib(double(row.rss), 3),
                                  mib(double(row.privateBytes), 3),
                                  mib(double(row.sharedBytes), 3),
                                  resident_.hasPss ? mib(double(row.pss), 3) : QString("n/a"),
                                  mib(double(row.swap), 3)};
            for (int column = 0; column < 6; ++column) {
                auto* cell = new QTableWidgetItem(cells[column]);
                if (column > 0) {
                    cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                }
                cell->setToolTip(QString("%1 mappings; %2 MiB virtual address space (not RAM)")
                                     .arg(qulonglong(row.mappings))
                                     .arg(mib(double(row.virtualBytes), 3)));
                residentTable_->setItem(index, column, cell);
            }
        }
    }
    void saveResident() {
        try {
            const auto directory = Diagnostics::directory();
            std::filesystem::create_directories(directory);
            const auto file = directory / "resident-memory.txt";
            std::ofstream output(file, std::ios::binary | std::ios::trunc);
            output << resident_.text()
                   << "\nManaged cache allocation estimates (NOT resident attribution):\n";
            for (const auto& row : ResourceBudget::shared().breakdown()) {
                output << row.name << " cpu_bytes=" << row.usage.cpu
                       << " gpu_bytes=" << row.usage.gpu << '\n';
            }
            output.close();
            if (!output) {
                throw std::runtime_error("Cannot write memory report");
            }
            const auto saved = file.u8string();
            reportStatus_->setText(QString("Saved: %1").arg(QString::fromStdString(saved)));
            Diagnostics::record("memory.report", [&] { return saved; }, true);
        } catch (const std::exception& error) {
            reportStatus_->setText(QString::fromUtf8(error.what()));
        }
    }

    FrameProfiler& profiler_;
    QTimer* timer_ = nullptr;
    QLabel *process_ = nullptr, *gpu_ = nullptr, *frames_ = nullptr, *memory_ = nullptr,
           *terrain_ = nullptr, *residentSummary_ = nullptr, *reportStatus_ = nullptr,
           *loggingError_ = nullptr;
    QtFramePlot* plot_ = nullptr;
    QTableWidget *costs_ = nullptr, *residentTable_ = nullptr;
    QCheckBox* periodic_ = nullptr;
    QLineEdit* filter_ = nullptr;
    ResidentMemory resident_;
    std::chrono::steady_clock::time_point capturedAt_{};
};
