#pragma once
#include <QList>

namespace gams {
enum class BrushApi {
    Vulkan,
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
    Direct3D11,
#endif
};
enum class ViewRenderer {
    Automatic, Software, Vulkan,
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
    Direct3D11,
#endif
};

inline QList<BrushApi> rendererCandidates(ViewRenderer choice) {
    if (choice == ViewRenderer::Software) return {};
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
    if (choice == ViewRenderer::Direct3D11) return {BrushApi::Direct3D11};
    if (choice == ViewRenderer::Automatic) return {BrushApi::Vulkan, BrushApi::Direct3D11};
#endif
    return {BrushApi::Vulkan};
}
}
