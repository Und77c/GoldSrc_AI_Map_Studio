#pragma once
#include "core/map_core/document.h"
namespace gams {
struct CarveSeamResult {
    QByteArray bytes;
    QString message;
    bool offPlane = false;
    bool alreadyClosed = false;
    int openEdges = 0;
    int alignedVertices = 0;
    int rebuiltNodes = 0;
};
CarveSeamResult repairCarveSeams(const MapDocument& map, const QByteArray& bsp);
} // namespace gams
