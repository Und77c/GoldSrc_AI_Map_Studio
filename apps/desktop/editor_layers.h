#pragma once
#include "core/map_core/draft.h"
#include <QImage>
#include <QPointF>

namespace gams {
struct GridUnderlay {
    QByteArray png;
    QImage image;
    QString filename;
    QPointF anchor; // World coordinates of the upper left pixel, in the view's two axes.
    double unitsPerPixel{1};
    int brightness{60};
    static Result<GridUnderlay> load(const QString& path);
};
struct EditorLayers {
    QMap<QString, bool> groups; // true means visible
    QHash<QPair<int,int>, QStringList> memberships; // -1 denotes a point entity
    QMap<int, GridUnderlay> underlays; // Top, Front, Side = 1, 2, 3
    static EditorLayers read(const MapDraft&, const EditorLayers* previous = nullptr);
    bool hidden(int owner, int brush) const;
    Result<bool> save(MapDraft&, quint64 revision, const EditorLayers& previous) const;
  private:
    QByteArray header;
    QMap<QString, bool> savedGroups;
};
} // namespace gams
