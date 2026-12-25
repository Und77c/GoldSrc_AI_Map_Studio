#pragma once

#include <QPlatformSurfaceEvent>
#include <chrono>
#include <QPointer>
#include <QVulkanInstance>
#include <QWindow>
#include <memory>
#include <rhi/qrhi.h>

namespace gams {
// Record QRhi creation calls separately from the number of pipeline binds.
// On Windows steady_clock and the desktop probe both use QPC. Buffer bytes
// are requested sizes, not the driver's physical allocation granularity.
template<class T>
bool createViewResource(T* resource, const char* kind, qint64 bytes = -1) {
    static const bool trace = qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
    if (!trace) return resource->create();
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    const bool ok = resource->create();
    const auto end = Clock::now();
    qInfo("r12resource %.9f %s us=%.3f bytes=%lld success=%d",
          std::chrono::duration<double>(end.time_since_epoch()).count(),kind,
          std::chrono::duration<double,std::micro>(end-start).count(),bytes,int(ok));
    return ok;
}

// The scene pass still writes the same MRT. A second pass samples only the
// color attachment. A frame either goes to this window or to the CPU compositor.
class VulkanPresenter final : public QObject {
    QPointer<QWindow> parentWindow;
    QPointer<QWindow> surface;
    QRect area;
    QRegion mask;
    std::unique_ptr<QRhiSwapChain> chain;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline;
    QImage guides;
    qint64 uploadedGuideKey{};
    std::unique_ptr<QRhiTexture> ink;
    bool failed{};

    bool resizeChain() {
        const bool ok = chain->createOrResize();
        if (qEnvironmentVariableIsSet("GAMS_INTERACTION_TRACE"))
            qInfo("r12swap %.9f success=%d",
                  std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),int(ok));
        return ok;
    }

    void releaseChain() {
        pipeline.reset();
        bindings.reset();
        ink.reset();
        chain.reset();
        pass.reset();
    }
    bool eventFilter(QObject* object, QEvent* event) override {
        if (object == surface && event->type() == QEvent::PlatformSurface &&
            static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
                QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
            releaseChain();
        return false;
    }
    bool prepare(QRhi* rhi, QVulkanInstance* instance, QRhiTexture* color, QRhiSampler* sampler,
                 const QShader& vertex, const QShader& fragment) {
        if (!surface) {
            surface = new QWindow(parentWindow);
            surface->setFlags(Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
            surface->setSurfaceType(QSurface::VulkanSurface);
            surface->setVulkanInstance(instance);
            surface->setObjectName("mapVulkanPresent");
            surface->installEventFilter(this);
        }
        if (surface->geometry() != area) surface->setGeometry(area);
        if (!surface->handle()) surface->create();
        if (surface->mask() != mask) surface->setMask(mask);
        if (!surface->isVisible()) surface->show();
        if (!surface->handle()) return false;
        if (!chain) {
            chain.reset(rhi->newSwapChain());
            chain->setWindow(surface);
            chain->setFlags(QRhiSwapChain::NoVSync);
            pass.reset(chain->newCompatibleRenderPassDescriptor());
            if (!pass) return false;
            chain->setRenderPassDescriptor(pass.get());
        }
        if (chain->surfacePixelSize() != color->pixelSize()) return false;
        if (chain->currentPixelSize() != color->pixelSize() && !resizeChain())
            return false;
        if (hasGuides() != bool(ink) || (ink && ink->pixelSize()!=guides.size())) {
            pipeline.reset();
            bindings.reset();
            ink.reset();
            uploadedGuideKey = 0;
            if (hasGuides()) {
                ink.reset(rhi->newTexture(QRhiTexture::RGBA8,guides.size()));
                if (!createViewResource(ink.get(),"guides")) return false;
            }
        }
        if (!pipeline) {
            bindings.reset(rhi->newShaderResourceBindings());
            const auto scene = QRhiShaderResourceBinding::sampledTexture(
                0, QRhiShaderResourceBinding::FragmentStage, color, sampler);
            if (ink)
                bindings->setBindings({scene,QRhiShaderResourceBinding::sampledTexture(
                    1,QRhiShaderResourceBinding::FragmentStage,ink.get(),sampler)});
            else bindings->setBindings({scene});
            if (!bindings->create()) return false;
            pipeline.reset(rhi->newGraphicsPipeline());
            pipeline->setShaderStages({{QRhiShaderStage::Vertex,vertex},{QRhiShaderStage::Fragment,fragment}});
            pipeline->setShaderResourceBindings(bindings.get());
            pipeline->setRenderPassDescriptor(pass.get());
            if (!createViewResource(pipeline.get(),"present-pipeline")) return false;
        }
        return true;
    }

  public:
    ~VulkanPresenter() override { reset(); }
    void reset() {
        releaseChain();
        delete surface.data();
        failed = false;
    }
    void resize() {
        pipeline.reset();
        bindings.reset();
        failed = false;
    }
    bool hasGuides() const { return !guides.isNull(); }
    void configure(QWindow* parent, const QRect& rect, const QRegion& clip, const QImage& overlay) {
        if (parentWindow != parent) reset();
        guides = overlay;
        parentWindow = parent;
        area = rect;
        mask = clip;
    }
    void hide() {
        if (surface && surface->isVisible()) surface->hide();
    }
    bool compact() {
        // Keep the swapchain object so QRhi can retire its old images on resize.
        // prepare() restores the current viewport geometry before the next acquire.
        if (!surface || !chain || !parentWindow || parentWindow->windowState()!=Qt::WindowMinimized)
            return false;
        hide();
        if (!surface || !chain) return false;
        guides = {};
        surface->resize(8,8);
        if (!chain || chain->surfacePixelSize().isEmpty() || !resizeChain()) return false;
        if (qEnvironmentVariableIsSet("GAMS_INTERACTION_TRACE"))
            qInfo("r12trim width=%d height=%d",chain->currentPixelSize().width(),chain->currentPixelSize().height());
        return true;
    }
    bool available() const { return !failed && parentWindow && parentWindow->isExposed(); }
    QRhiCommandBuffer* begin(QRhi* rhi, QVulkanInstance* instance, QRhiTexture* color, QRhiSampler* sampler,
                             const QShader& vertex, const QShader& fragment) {
        if (!available() || !vertex.isValid() || !fragment.isValid())
            return nullptr;
        auto status = QRhi::FrameOpError;
        if (prepare(rhi, instance, color, sampler, vertex, fragment)) {
            status = rhi->beginFrame(chain.get());
            if (status == QRhi::FrameOpSwapChainOutOfDate && resizeChain() &&
                chain->currentPixelSize()==color->pixelSize())
                status = rhi->beginFrame(chain.get());
            if (status == QRhi::FrameOpSuccess) return chain->currentFrameCommandBuffer();
        }
        hide();
        releaseChain();
        failed = status!=QRhi::FrameOpSwapChainOutOfDate;
        return nullptr;
    }
    qsizetype composite(QRhi* rhi, QRhiCommandBuffer* cb) {
        const auto size = chain->currentPixelSize();
        QRhiResourceUpdateBatch* upload = nullptr;
        // QImage detaches on write. Reuse only a successfully submitted
        // image on this very texture, never a previous swapchain's upload.
        if (ink && uploadedGuideKey!=guides.cacheKey()) {
            upload = rhi->nextResourceUpdateBatch();
            upload->uploadTexture(ink.get(),guides);
        }
        cb->beginPass(chain->currentFrameRenderTarget(), Qt::black, {1,0},upload);
        cb->setGraphicsPipeline(pipeline.get());
        cb->setViewport({0,0,float(size.width()),float(size.height())});
        cb->setShaderResources(bindings.get());
        cb->draw(3);
        cb->endPass();
        return upload ? guides.sizeInBytes() : 0;
    }
    QRhi::FrameOpResult endFrame(QRhi* rhi) {
        auto status = rhi->endFrame(chain.get());
        uploadedGuideKey = status==QRhi::FrameOpSuccess && ink ? guides.cacheKey() : 0;
#ifdef GAMS_VULKAN_FAULT_TESTS
        // Submit real GPU work, then emulate an outdated surface at present time.
        const int failures = parentWindow ? parentWindow->property("qaOutdatedFrames").toInt() : 0;
        if (status==QRhi::FrameOpSuccess && failures>0) {
            parentWindow->setProperty("qaOutdatedFrames",failures-1);
            status = QRhi::FrameOpSwapChainOutOfDate;
        }
#endif
        return status;
    }
    QRhi::FrameOpResult submit(QRhi* rhi) {
        auto status = endFrame(rhi);
        if (status == QRhi::FrameOpSwapChainOutOfDate) {
            // The scene was submitted. Only replay the composite, and only
            // once. A new surface size must wait for a matching scene frame.
            const auto pixels = chain->currentPixelSize();
            if (!pixels.isEmpty() && chain->surfacePixelSize()==pixels && resizeChain() &&
                chain->currentPixelSize()==pixels) {
                status = rhi->beginFrame(chain.get());
                if (status==QRhi::FrameOpSuccess) {
                    composite(rhi,chain->currentFrameCommandBuffer());
                    status = endFrame(rhi);
                }
            }
        }
        if (status!=QRhi::FrameOpSuccess) {
            hide();
            releaseChain();
        }
        return status;
    }
};
} // namespace gams
