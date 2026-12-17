#include "view_profiler.h"
#include "ui_language.h"
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPainter>
#include <QSaveFile>
#include <QVBoxLayout>
#include <algorithm>
#include <numeric>
#include <cmath>

namespace gams {
ViewProfiler::ViewProfiler(QWidget* parent) : QDialog(parent, Qt::Tool) {
    setWindowTitle(uiText("3D 性能统计 · F3"));
    setObjectName("viewProfiler");
    setAttribute(Qt::WA_ShowWithoutActivating);
    auto* column = new QVBoxLayout(this);
    column->addWidget(readout = new QLabel(uiText("移动相机后显示数据")));
    column->addWidget(plot = new QLabel);
    auto* row = new QHBoxLayout;
    column->addLayout(row);
    record = new QPushButton(uiText("开始记录"));
    row->addWidget(record);
    record->setCheckable(true);
    connect(record,&QPushButton::toggled,this,[this](bool enabled) {
        if (enabled) {
            samples.clear();
            last.invalidate();
        }
        record->setText(enabled ? uiText("停止记录") : uiText("开始记录"));
    });
    for (bool json : {false,true}) {
        auto* button = new QPushButton(json ? "JSON" : "CSV");
        row->addWidget(button);
        connect(button,&QPushButton::clicked,this,[this,json] { save(json); });
        connect(record,&QPushButton::toggled,button,&QWidget::setDisabled);
    }
    connect(this,&QDialog::finished,this,[this] { record->setChecked(false); last.invalidate(); });
}
void ViewProfiler::sample(const ViewFrameStats& s, int brushes, int points) {
    const double dt = last.isValid() ? last.nsecsElapsed()/1.e6 : 0;
    last.start();
    if (record->isChecked()) samples.push_back({dt,s,brushes,points});
    if (dt > 0) history.push_back(dt);
    if (history.size() > 600) history.pop_front();
    if (history.empty() || !isVisible() || (refresh.isValid() && refresh.elapsed()<250)) return;
    refresh.start();
    std::vector<double> t(history.begin(),history.end());
    std::sort(t.begin(),t.end());
    auto low = [&](double ratio) {
        const auto n = int(std::ceil(t.size()*ratio));
        return 1000*n/std::accumulate(t.end()-n,t.end(),0.);
    };
    auto ms = [](double v) { return v < 0 ? QString("N/A") : QString::number(v,'f',2); };
    auto pct = [&](double p) { return ms(t[size_t(std::ceil(p*t.size()))-1]); };
#ifdef NDEBUG
    const QString build = "Release";
#else
    const QString build = "Debug";
#endif
    readout->setText(QString("%1\n%2 · %3 × %4 · Qt offscreen · Present / VSync N/A\n"
        "FPS %5   avg %6   low 1% %7   0.1% %8   n=%9\n"
        "ms %10   P50 %11   P95 %12   P99 %13   max %14\n"
        "CPU render %15   visibility %16   record %17   finish %18 ms\n"
        "GPU (history) %19   brush pick %20 ms\n"
        "Brush %21   points %22   chunks culled %23 / %24\n"
        "Draw %25   model %26   overlay %27   triangles %28\n"
        "VB %29 B   upload world %30   model %31   texture %32 B (%33)\n"
        "Readback %34 B   samples %35\n"
        "Device-local MiB %36 / %37   texture cache %38 MiB (%39)\n"
        "Pipelines %40   bindings %41   rebuilds %42   cached triangles %43\n"
        "Model instances %44 / %45   PVS rejected %46\n"
        "Distance %47   model distance %48   GPU per pass N/A\n"
        "Frames in flight / pure GPU wait / Present wait N/A\n"
        "Indexed / indirect draws 0   scene update / UI / mesh time N/A\n"
        "Visible faces / per-cause culling / staging / allocations N/A")
        .arg(s.device,build).arg(s.size.width()).arg(s.size.height()).arg(qRound(1000/history.back()))
        .arg(qRound(low(1))).arg(qRound(low(.01))).arg(qRound(low(.001))).arg(t.size())
        .arg(ms(history.back()),pct(.5),pct(.95),pct(.99),ms(t.back()),ms(s.renderMs),ms(s.chunks ? s.visibilityMs : -1),
             ms(s.recordMs),ms(s.finishMs)).arg(ms(s.gpuMs),ms(s.pickMs)).arg(brushes).arg(points)
        .arg(s.culled).arg(s.chunks).arg(s.draws).arg(s.modelDraws).arg(s.overlayDraws).arg(s.triangles)
        .arg(s.bufferBytes).arg(s.geometryBytes).arg(s.modelBytes).arg(s.textureBytes).arg(s.textureUploads)
        .arg(s.readbackBytes).arg(samples.size())
        .arg(ms(s.heapUsage < 0 ? -1 : s.heapUsage/1048576.),ms(s.heapBudget < 0 ? -1 : s.heapBudget/1048576.))
        .arg(ms(s.textureCache/1048576.)).arg(s.textures).arg(s.pipelines).arg(s.draws).arg(s.rebuilds)
        .arg(s.worldTriangles).arg(s.visibleModels).arg(s.models)
        .arg(s.pvsRejected < 0 ? QString("N/A") : QString::number(s.pvsRejected))
        .arg(s.distance).arg(s.modelDistance));
    QPixmap graph(420,60);
    graph.fill(QColor("#142434"));
    QPainter p(&graph);
    for (int x=0; x<std::min(420,int(history.size())); ++x) {
        const auto v = history[history.size()-1-x];
        p.setPen(v>16.67 ? QColor("#ffac65") : QColor("#5de1cd"));
        p.drawLine(419-x,59,419-x,59-std::min(59,qRound(v*1.5)));
    }
    p.end();
    plot->setPixmap(graph);
}
void ViewProfiler::save(bool json) {
    if (samples.empty()) {
        QMessageBox::information(this,windowTitle(),uiText("请先开始记录，移动相机，再停止记录。"));
        return;
    }
    const auto path = QFileDialog::getSaveFileName(this,windowTitle(),json ? "frames.json" : "frames.csv");
    if (path.isEmpty()) return;
    QSaveFile file(path);
    bool ok = file.open(QIODevice::WriteOnly);
    auto write = [&](const QByteArray& bytes) { if (ok) ok = file.write(bytes)==bytes.size(); };
    if (json) write("[");
    bool first = true;
    for (const auto& sample : samples) {
        const auto& s = sample.stats;
        QJsonObject row{{"interval_ms",sample.interval},{"render_ms",s.renderMs},{"gpu_history_ms",s.gpuMs},
            {"pick_ms",s.pickMs},{"record_ms",s.recordMs},{"finish_ms",s.finishMs},{"visibility_ms",s.chunks ? s.visibilityMs : -1.},
            {"draws",s.draws},{"triangles",s.triangles},{"brushes",sample.brushes},{"points",sample.points},
            {"chunks",s.chunks},{"culled",s.culled},{"width",s.size.width()},{"height",s.size.height()},
            {"world_upload",s.geometryBytes},{"model_upload",s.modelBytes},{"texture_upload",s.textureBytes},
            {"textures",s.textureUploads},{"readback",s.readbackBytes},{"buffer",s.bufferBytes},
            {"model_draws",s.modelDraws},{"overlay_draws",s.overlayDraws},{"models",s.models},
            {"visible_models",s.visibleModels},{"pipelines",s.pipelines},{"static_builds",s.rebuilds},
            {"world_triangles",s.worldTriangles},{"heap_bytes",s.heapUsage},{"heap_budget",s.heapBudget},
            {"texture_cache",s.textureCache},{"distance",s.distance},{"model_distance",s.modelDistance},
            {"pvs_rejected",s.pvsRejected}};
        for (auto key : {"gpu_history_ms","visibility_ms","pick_ms","heap_bytes","heap_budget","pvs_rejected"}) if (row.value(key).toDouble()<0) row[key] = QJsonValue::Null;
        if (!sample.interval) row["interval_ms"] = QJsonValue::Null;
        if (json) {
            if (!first) write(",");
            row["device"] = s.device;
            write(QJsonDocument(row).toJson(QJsonDocument::Compact));
        } else {
            if (first) write(row.keys().join(',').toUtf8()+"\n");
            QStringList fields;
            for (auto value : std::as_const(row)) fields << (value.isNull() ? "N/A" : value.toVariant().toString());
            write(fields.join(',').toUtf8()+"\n");
        }
        first = false;
    }
    if (json) write("]");
    if (!ok || !file.commit()) QMessageBox::warning(this,windowTitle(),file.errorString());
}
} // namespace gams
