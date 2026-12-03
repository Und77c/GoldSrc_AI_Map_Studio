#pragma once
#include <QList>

namespace gams {
enum class BrushApi { OpenGL, Direct3D11 };
enum class ViewRenderer { Automatic, Direct3D11, OpenGL, Software };

inline QList<BrushApi> rendererCandidates(ViewRenderer choice) {
    switch (choice) {
    case ViewRenderer::Automatic:
#ifdef Q_OS_WIN
        return {BrushApi::Direct3D11, BrushApi::OpenGL};
#else
        return {BrushApi::OpenGL};
#endif
    case ViewRenderer::Direct3D11: return {BrushApi::Direct3D11};
    case ViewRenderer::OpenGL: return {BrushApi::OpenGL};
    case ViewRenderer::Software: return {};
    }
    return {};
}
}
