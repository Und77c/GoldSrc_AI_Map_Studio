#pragma once

#include <QVector3D>
#include <QPointF>
#include <optional>

class QPainter;

namespace gams {
class MapDraft;
struct ScenePoint;
struct EditorCamera;

struct SoundRange {
    enum Kind { Ambient, Everywhere, Room, InvalidRoom } kind;
    float radius{};

    bool contains(float distance) const {
        return kind == Everywhere || (radius > 0 && distance <= radius);
    }
};

SoundRange ambientRange(int flags);
SoundRange roomRange(const QString& value);
std::optional<SoundRange> soundRange(const MapDraft& draft, const ScenePoint& point);
void drawSoundCircle(QPainter& painter, SoundRange range, QPointF center, double scale);
void drawSoundSphere(QPainter& painter, SoundRange range, QVector3D origin, const EditorCamera& camera);
} // namespace gams
