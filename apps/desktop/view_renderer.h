#pragma once
#include <QList>

namespace gams {
#ifdef GAMS_VIEWPORT_LAB
enum class BrushApi { OpenGL, Direct3D11, Vulkan };
enum class ViewRenderer { Automatic, Direct3D11, OpenGL, Software, Vulkan };
#else
enum class BrushApi { Vulkan };
enum class ViewRenderer { Automatic, Software, Vulkan };
#endif

#if defined(Q_OS_WIN) && !defined(GAMS_VIEWPORT_LAB)
void configureVulkanWidgetComposition();
#endif

inline QList<BrushApi> rendererCandidates(ViewRenderer choice) {
#ifdef GAMS_VIEWPORT_LAB
    switch (choice) {
    case ViewRenderer::Automatic:
#ifdef Q_OS_WIN
        return {BrushApi::Vulkan, BrushApi::Direct3D11, BrushApi::OpenGL};
#else
        return {BrushApi::Vulkan, BrushApi::OpenGL};
#endif
    case ViewRenderer::Vulkan: return {BrushApi::Vulkan};
    case ViewRenderer::Direct3D11: return {BrushApi::Direct3D11};
    case ViewRenderer::OpenGL: return {BrushApi::OpenGL};
    case ViewRenderer::Software: return {};
    }
    return {};
#else
    if (choice == ViewRenderer::Software) return {};
    return {BrushApi::Vulkan};
#endif
}
}
