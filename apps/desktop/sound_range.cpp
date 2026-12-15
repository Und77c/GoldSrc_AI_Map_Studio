#include "sound_range.h"
#include "editor_render.h"
#include "ui_language.h"
#include <QPainter>
#include <cmath>
#include <numbers>

namespace gams {
SoundRange ambientRange(int flags) {
    // CAmbientGeneric::Spawn checks these flags in order. Distances are approximate at full volume.
    if (flags & 1) return {SoundRange::Everywhere};
    if (flags & 2) return {SoundRange::Ambient, 800};
    if (flags & 4) return {SoundRange::Ambient, 1250};
    if (flags & 8) return {SoundRange::Ambient, 2000};
    return {SoundRange::Ambient, 1250};
}

SoundRange roomRange(const QString& value) {
    bool ok = false;
    const float radius = value.toFloat(&ok);
    if (!ok || !std::isfinite(radius) || radius <= 0 || radius > 65535)
        return {SoundRange::InvalidRoom};
    return {SoundRange::Room, radius};
}

std::optional<SoundRange> soundRange(const MapDraft& draft, const ScenePoint& point) {
    if (point.classname.compare("ambient_generic", Qt::CaseInsensitive) == 0)
        return ambientRange(draft.firstValue(point.entity, "spawnflags").toInt());
    if (point.classname.compare("env_sound", Qt::CaseInsensitive) == 0)
        return roomRange(draft.firstValue(point.entity, "radius"));
    return {};
}

namespace {
const QColor mint(54, 235, 202);

void caption(QPainter& p, SoundRange range, std::optional<float> distance = {}) {
    QString text;
    switch (range.kind) {
    case SoundRange::Everywhere: text = uiText("音域 · 全图播放"); break;
    case SoundRange::Ambient: text = uiText("音域 · 半径约 %1").arg(range.radius); break;
    case SoundRange::Room: text = uiText("房间音效 · 半径 %1").arg(range.radius); break;
    case SoundRange::InvalidRoom: text = uiText("房间音效 · 请检查 radius"); break;
    }
    if (distance && range.radius > 0)
        text += (range.contains(*distance) ? uiText(" · 相机距离 %1（范围内）") : uiText(" · 相机距离 %1（范围外）"))
                    .arg(qRound(*distance));
    const auto metrics = p.fontMetrics();
    const auto area = p.viewport().adjusted(8, 8, -8, -8);
    if (area.width() < 40) return;
    text = metrics.elidedText(text, Qt::ElideRight, area.width() - 16);
    QRect box(0, 0, metrics.horizontalAdvance(text) + 16, metrics.height() + 8);
    box.moveBottomLeft(area.bottomLeft());
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(14, 34, 39, 235));
    p.drawRoundedRect(box, 4, 4);
    p.setPen(mint);
    p.drawText(box, Qt::AlignCenter, text);
}
} // namespace

void drawSoundCircle(QPainter& p, SoundRange range, QPointF center, double scale) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (range.radius > 0) {
        const double pixels = range.radius * scale;
        p.setPen(QPen(mint, 2));
        p.setBrush(QColor(54, 235, 202, 20));
        p.drawEllipse(center, pixels, pixels);
    }
    caption(p, range);
    p.restore();
}

void drawSoundSphere(QPainter& p, SoundRange range, QVector3D origin, const EditorCamera& camera) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (range.radius > 0) {
        p.setPen(QPen(mint, 2, Qt::SolidLine, Qt::RoundCap));
        // Project each arc separately so a near-plane crossing never joins across the screen.
        constexpr int steps = 96;
        for (int axis = 0; axis < 3; ++axis) {
            auto previous = origin;
            previous[axis] += range.radius;
            for (int i = 1; i <= steps; ++i) {
                const auto angle = 2 * std::numbers::pi_v<float> * i / steps;
                auto next = origin;
                next[axis] += range.radius * std::cos(angle);
                next[(axis + 1) % 3] += range.radius * std::sin(angle);
                if (auto line = projectSegment(previous, next, camera, p.viewport().size()))
                    p.drawLine(*line);
                previous = next;
            }
        }
    }
    caption(p, range, camera.eye.distanceToPoint(origin));
    p.restore();
}
} // namespace gams
