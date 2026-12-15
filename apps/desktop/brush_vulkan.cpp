#include "brush_backend.h"
#include "diagnostics.h"
#include <QVulkanFunctions>
#include "walk_lighting.h"
#include <QFile>
#include <QGuiApplication>
#include <QWindow>
#include <QVulkanInstance>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <vector>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

namespace gams {
namespace {
template <class T> using Resource = std::unique_ptr<T>;
struct CameraBlock {
    float matrix[16]{};
    float lensX{}, lensY{}, farClip{}, worldSpace{};
    float focalPixels{}, grid{}, uvGrid{}, masked{};
    QVector4D picking, tint, sky;
};
static_assert(sizeof(CameraBlock) == 144);
struct Texture {
    Resource<QRhiTexture> gpu;
    QByteArray upload;
    static constexpr size_t submitted = std::numeric_limits<size_t>::max();
    size_t pendingIndex = submitted;
};
// Bindings refer to a specific uniform buffer. Grow by adding pages so a new
// model in view cannot invalidate the bindings of already visible surfaces.
struct UniformPage {
    Resource<QRhiBuffer> buffer;
    std::map<std::pair<unsigned, unsigned>, Resource<QRhiShaderResourceBindings>> materials;
};
constexpr quint32 blocksPerPage = 64;
constexpr quint32 wallSlot = 0, skySlot = 1, overlaySlot = 2, firstModelSlot = 3;
// Averaging alpha across a cutout can close a hole and change depth and picking.
// A solid swatch gains nothing from a mip chain.
bool needsMipmaps(const QImage& rgba) {
    if (rgba.isNull()) return false;
    const auto first = *reinterpret_cast<const quint32*>(rgba.constBits());
    bool varied = false;
    for (int y = 0; y < rgba.height(); ++y) {
        const auto* row = rgba.constScanLine(y);
        const auto* pixels = reinterpret_cast<const quint32*>(row);
        for (int x = 0; x < rgba.width(); ++x) {
            if (row[4*x+3] != 255) return false;
            varied |= pixels[x] != first;
        }
    }
    return varied;
}

QShader loadShader(const char* path) {
    QFile file(QString::fromLatin1(path));
    return file.open(QIODevice::ReadOnly) ? QShader::fromSerialized(file.readAll()) : QShader{};
}

class BrushVulkan final : public BrushBackend {
    std::shared_ptr<QVulkanInstance> instance = std::make_shared<QVulkanInstance>();
    std::shared_ptr<VulkanRayDevice> sharedDevice;
    Resource<QRhi> rhi;
    Resource<QRhiBuffer> walls, selectionWalls, actors;
    Resource<QRhiSampler> nearest, linear, clamped;
    std::map<unsigned, Texture> textures;
    // std::map keeps texture addresses stable. Unlink pending entries before erasing their owner.
    std::vector<Texture*> pendingTextureUploads;
    size_t textureUploads{};
    qsizetype readbackBytes{};
    std::deque<UniformPage> pages;
    Resource<QRhiShaderResourceBindings> layoutBinding;
    Resource<QRhiTexture> color, depth, ids, reciprocalDepth;
    Resource<QRhiRenderPassDescriptor> pass;
    Resource<QRhiTextureRenderTarget> target;
    Resource<QRhiGraphicsPipeline> twoSided, frontOnly;
    Resource<QRhiTexture> previousColor;
    Resource<QRhiRenderPassDescriptor> overlayPass;
    Resource<QRhiTextureRenderTarget> overlayTarget;
    Resource<QRhiGraphicsPipeline> overlayPipeline;
    QShader vertexShader, fragmentShader;
    CameraBlock camera;
    QVector4D skyParams;
    bool filtered{};
    unsigned nextTexture{1}, white{};
    int stride{};
    bool attemptedInit{}, initialized{};

    unsigned texture(QSize size, QRhiTexture::Format format, QByteArray data, bool mipmaps = false) {
        QRhiTexture::Flags flags;
        if (mipmaps) flags = QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips;
        Texture result{Resource<QRhiTexture>(rhi->newTexture(format, size, 1, flags)), std::move(data)};
        if (!result.gpu->create()) {
            if (!mipmaps) return 0;
            result.gpu.reset(rhi->newTexture(format, size));
            if (!result.gpu->create()) return 0;
        }
        while (!nextTexture || textures.contains(nextTexture)) ++nextTexture;
        const auto id = nextTexture++;
        auto& stored = textures.emplace(id, std::move(result)).first->second;
        stored.pendingIndex = pendingTextureUploads.size();
        pendingTextureUploads.push_back(&stored);
        return id;
    }
    bool ensureUniformPages(quint32 blockCount) {
        while (pages.size() * blocksPerPage < blockCount) {
            Resource<QRhiBuffer> buffer(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                                       blocksPerPage * stride));
            if (!buffer->create()) return false;
            pages.push_back({std::move(buffer), {}});
        }
        return true;
    }
    quint32 uniformOffset(quint32 slot) const { return (slot % blocksPerPage) * stride; }
    bool ensureInitialized() {
        if (!attemptedInit) {
            attemptedInit = true;
            initialized = init();
            VkPhysicalDeviceProperties properties{};
            if (rhi) {
                auto* handles = static_cast<const QRhiVulkanNativeHandles*>(rhi->nativeHandles());
                if (handles && handles->physDev)
                    instance->functions()->vkGetPhysicalDeviceProperties(handles->physDev, &properties);
            }
            diagnostics::recordRenderer(initialized, QString::fromUtf8(properties.deviceName),
                                        properties.apiVersion, properties.driverVersion);
        }
        return initialized;
    }
    bool init() {
        instance->setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
        const bool supports12 = instance->supportedApiVersion() >= QVersionNumber(1, 2);
        instance->setApiVersion(QVersionNumber(1, supports12 ? 2 : 1));
        if (!instance->create()) {
            if (!supports12) return false;
            instance->destroy();
            instance->setApiVersion(QVersionNumber(1, 1));
            if (!instance->create()) return false;
        }
        QRhiVulkanInitParams params;
        params.inst = instance.get();
        QRhiVulkanNativeHandles handles;
        if (instance->apiVersion() >= QVersionNumber(1, 2))
            sharedDevice = createViewportRayDevice(instance, handles);
        if (sharedDevice) rhi.reset(QRhi::create(QRhi::Vulkan, &params, {}, &handles));
        if (!rhi) {
            sharedDevice.reset();
            rhi.reset(QRhi::create(QRhi::Vulkan, &params));
        }
        if (!rhi) return false;
        vertexShader = loadShader(":/shaders/brush_vulkan.vert.qsb");
        fragmentShader = loadShader(":/shaders/brush_vulkan.frag.qsb");
        if (!vertexShader.isValid() || !fragmentShader.isValid())
            return false;
        auto sampler = [&](QRhiSampler::Filter filter, QRhiSampler::AddressMode addressing,
                           QRhiSampler::Filter mip = QRhiSampler::None) {
            return Resource<QRhiSampler>(
                rhi->newSampler(filter, filter, mip, addressing, addressing));
        };
        nearest = sampler(QRhiSampler::Nearest, QRhiSampler::Repeat);
        linear = sampler(QRhiSampler::Linear, QRhiSampler::Repeat, QRhiSampler::Linear);
        clamped = sampler(QRhiSampler::Linear, QRhiSampler::ClampToEdge);
        stride = rhi->ubufAligned(sizeof(CameraBlock));
        white = texture({1, 1}, QRhiTexture::RGBA8, QByteArray(4, '\xff'));
        return white && ensureUniformPages(firstModelSlot) && nearest->create() && linear->create() && clamped->create();
    }
    QRhiShaderResourceBindings* material(UniformPage& page, unsigned diffuseId, unsigned lightId,
                                         bool overlay = false) {
        // Zero is reserved for the underlying frame, never a texture cache ID.
        const auto key = std::make_pair(diffuseId ? diffuseId : white, overlay ? 0u : (lightId ? lightId : white));
        auto& binding = page.materials[key];
        if (binding)
            return binding.get();
        auto diffuse = textures.find(key.first), light = textures.find(key.second);
        if (diffuse == textures.end() || (!overlay && light == textures.end()))
            return nullptr;
        using Binding = QRhiShaderResourceBinding;
        binding.reset(rhi->newShaderResourceBindings());
        binding->setBindings(
            {Binding::uniformBufferWithDynamicOffset(0, Binding::VertexStage | Binding::FragmentStage,
                                                     page.buffer.get(), sizeof(CameraBlock)),
             Binding::sampledTexture(1, Binding::FragmentStage, diffuse->second.gpu.get(),
                                     filtered ? linear.get() : nearest.get()),
             Binding::sampledTexture(2, Binding::FragmentStage,
                                     overlay ? previousColor.get() : light->second.gpu.get(), clamped.get())});
        if (!binding->create())
            binding.reset();
        return binding.get();
    }
    bool pipeline(Resource<QRhiGraphicsPipeline>& result, bool cull, bool overlay = false) {
        if (!layoutBinding) {
            if (!material(pages.front(), white, white))
                return false;
            layoutBinding = std::move(pages.front().materials.at({white, white}));
        }
        result.reset(rhi->newGraphicsPipeline());
        QRhiVertexInputLayout layout;
        using A = QRhiVertexInputAttribute;
        layout.setBindings({{sizeof(BrushGpuVertex)}});
        layout.setAttributes({{0, 0, A::Float3, 0},
                              {0, 1, A::Float2, offsetof(BrushGpuVertex, u)},
                              {0, 2, A::Float2, offsetof(BrushGpuVertex, s)},
                              {0, 3, A::Float4, offsetof(BrushGpuVertex, r)},
                              {0, 4, A::Float4, offsetof(BrushGpuVertex, planeX)}});
        result->setVertexInputLayout(layout);
        result->setShaderStages(
            {{QRhiShaderStage::Vertex, vertexShader}, {QRhiShaderStage::Fragment, fragmentShader}});
        result->setDepthTest(true);
        result->setDepthWrite(true);
        result->setDepthOp(QRhiGraphicsPipeline::Greater);
        result->setCullMode(cull ? QRhiGraphicsPipeline::Back : QRhiGraphicsPipeline::None);
        result->setFrontFace(QRhiGraphicsPipeline::CW);
        result->setTargetBlends({{}, {}, {}});
        result->setShaderResourceBindings(layoutBinding.get());
        result->setRenderPassDescriptor(overlay ? overlayPass.get() : pass.get());
        return result->create();
    }
    bool ensureOverlayTarget() {
        if (overlayPipeline) return true;
        previousColor.reset(rhi->newTexture(QRhiTexture::BGRA8, target->pixelSize()));
        if (!previousColor->create()) return false;
        overlayTarget.reset(rhi->newTextureRenderTarget(target->description(),
            QRhiTextureRenderTarget::PreserveColorContents | QRhiTextureRenderTarget::PreserveDepthStencilContents));
        overlayPass.reset(overlayTarget->newCompatibleRenderPassDescriptor());
        overlayTarget->setRenderPassDescriptor(overlayPass.get());
        if (!overlayTarget->create() || !pipeline(overlayPipeline, false, true)) {
            overlayPipeline.reset();
            return false;
        }
        return true;
    }
    bool resize(QSize size) {
        if (target && twoSided && frontOnly && target->pixelSize() == size)
            return true;
        if (previousColor) {
            std::erase_if(pages.front().materials, [](const auto& entry) { return entry.first.second == 0; });
            overlayPipeline.reset();
            overlayTarget.reset();
            overlayPass.reset();
            previousColor.reset();
        }
        twoSided.reset();
        frontOnly.reset();
        target.reset();
        pass.reset();
        auto attachment = [&](Resource<QRhiTexture>& tex, QRhiTexture::Format format) {
            tex.reset(rhi->newTexture(format, size, 1,
                                      QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
            return tex->create();
        };
        if (!attachment(color, QRhiTexture::BGRA8) || !attachment(ids, QRhiTexture::BGRA8) ||
            !attachment(reciprocalDepth, QRhiTexture::R32F) || !attachment(depth, QRhiTexture::D32F))
            return false;
        QRhiTextureRenderTargetDescription desc;
        desc.setColorAttachments({color.get(), ids.get(), reciprocalDepth.get()});
        desc.setDepthTexture(depth.get());
        target.reset(rhi->newTextureRenderTarget(desc));
        pass.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(pass.get());
        return target->create() && pipeline(twoSided, false) && pipeline(frontOnly, true);
    }
    bool vertexBuffer(Resource<QRhiBuffer>& buf, size_t bytes) {
        if (!bytes || (buf && bytes <= buf->size()))
            return true;
        if (bytes > std::numeric_limits<int>::max())
            return false;
        buf.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, quint32(bytes)));
        return buf->create();
    }

  public:
    std::shared_ptr<VulkanRayDevice> rayDevice() override {
        return ensureInitialized() ? sharedDevice : nullptr;
    }
    QString deviceName() const override {
        return QStringLiteral("Vulkan · ") + QString::fromUtf8(rhi->driverInfo().deviceName);
    }
    qsizetype lastReadbackBytes() const override { return readbackBytes; }
    bool begin(QSize size, float focal, bool filter, bool masked, int grid, bool uvGrid) override {
        readbackBytes = 0;
        if (size.isEmpty() || !ensureInitialized())
            return false;
        if (filtered != filter)
            for (auto& page : pages) page.materials.clear();
        filtered = filter;
        camera = {};
        skyParams = {};
        camera.lensX = 2 * focal;
        camera.lensY = -2 * focal * size.width() / size.height();
        camera.focalPixels = focal * size.width();
        camera.grid = float(grid);
        camera.uvGrid = uvGrid;
        camera.masked = masked;
        return resize(size);
    }
    bool setProceduralSky(QSize pixels, float forwardZ, float phase) override {
        skyParams = {float(pixels.width()), float(pixels.height()), forwardZ, phase};
        return true;
    }
    void setWorld(const QMatrix4x4& view, float farClip) override {
        memcpy(camera.matrix, view.constData(), sizeof(camera.matrix));
        camera.worldSpace = 1;
        camera.farClip = farClip;
    }
    unsigned colorTexture(const QImage& rgba) override {
        return texture(rgba.size(), QRhiTexture::RGBA8,
                       QByteArray(reinterpret_cast<const char*>(rgba.constBits()), rgba.sizeInBytes()),
                       filtered && needsMipmaps(rgba));
    }
    qsizetype mipBytes(unsigned id) const override {
        const auto& tex = textures.at(id).gpu;
        if (!tex->flags().testFlag(QRhiTexture::MipMapped)) return 0;
        const auto base = tex->pixelSize();
        qsizetype bytes = 0;
        for (int i = 1, count = QRhi::mipLevelsForSize(base); i < count; ++i) {
            const auto level = QRhi::sizeForMipLevel(i, base);
            bytes += qsizetype(level.width()) * level.height() * 4;
        }
        return bytes;
    }
    static QByteArray lightPixels(const WalkLightmap& light) {
        QByteArray data(light.colors.size() * sizeof(QVector4D), Qt::Uninitialized);
        auto* dst = data.data();
        for (const auto& sample : light.colors) {
            const QVector4D texel(sample, 1);
            memcpy(dst, &texel, sizeof(texel));
            dst += sizeof(texel);
        }
        return data;
    }
    unsigned lightTexture(const WalkLightmap& light) override {
        return texture({light.width, light.height}, QRhiTexture::RGBA32F, lightPixels(light));
    }
    bool updateLightTexture(unsigned id, const WalkLightmap& light) override {
        const auto it = textures.find(id);
        if (it == textures.end()) return false;
        auto& tex = it->second;
        if (tex.gpu->format() != QRhiTexture::RGBA32F || tex.gpu->pixelSize() != QSize(light.width, light.height) ||
            qint64(light.width) * light.height != light.colors.size()) return false;
        // Keep all existing bindings. A pending upload can simply take the latest pixels.
        tex.upload = lightPixels(light);
        if (tex.pendingIndex == Texture::submitted) {
            tex.pendingIndex = pendingTextureUploads.size();
            pendingTextureUploads.push_back(&tex);
        }
        return true;
    }
    BrushTextureStats textureStats() const override {
        return {textures.size(), pendingTextureUploads.size(), textureUploads};
    }
    void releaseTexture(unsigned id) override {
        const auto it = textures.find(id);
        if (it == textures.end()) return;
        const auto slot = it->second.pendingIndex;
        if (slot != Texture::submitted) {
            auto* last = pendingTextureUploads.back();
            pendingTextureUploads[slot] = last;
            last->pendingIndex = slot;
            pendingTextureUploads.pop_back();
        }
        for (auto& page : pages)
            std::erase_if(page.materials,
                          [id](const auto& entry) { return entry.first.first == id || entry.first.second == id; });
        textures.erase(it);
    }
    bool render(std::span<const BrushGpuVertex> geometry, std::span<const BrushGpuBatch> batches,
                WalkGpu::BrushPass mode, const ModelGpuFrame& models, float farClip, QImage& image,
                QList<float>& invDepth, QImage* pointIds) override {
        const QSize size = target->pixelSize();
        const qsizetype pixels = qsizetype(size.width()) * size.height();
        auto fits = [&](const QImage& output) {
            return output.size() == size && output.depth() == 32 && output.bytesPerLine() == size.width() * 4;
        };
        const bool readDepth = !invDepth.isEmpty();
        const bool readIds = pointIds && !models.draws.empty();
        const bool colorOnly = !readDepth && !readIds;
        if (!fits(image) || (readDepth && invDepth.size() != pixels) || (pointIds && !fits(*pointIds)))
            return false;
        if (!models.overlays.empty() && !ensureOverlayTarget()) return false;
        const size_t modelBytes = models.vertices.size() * sizeof(BrushGpuVertex);
        const size_t retained = actors && modelBytes <= size_t(actors->size()) ? models.uploadedVertices : 0;
        auto& brushBuffer = mode == WalkGpu::BrushPass::StreamSelection ? selectionWalls : walls;
        if (!vertexBuffer(brushBuffer, geometry.size_bytes()) || !vertexBuffer(actors, modelBytes))
            return false;
        if (models.draws.size() > std::numeric_limits<int>::max() / size_t(stride) - firstModelSlot ||
            !ensureUniformPages(firstModelSlot + quint32(models.draws.size())))
            return false;
        QRhiCommandBuffer* cb;
        if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess)
            return false;
        auto* upload = rhi->nextResourceUpdateBatch();
        for (auto* tex : pendingTextureUploads) {
            QRhiTextureSubresourceUploadDescription subresource(tex->upload);
            upload->uploadTexture(tex->gpu.get(), QRhiTextureUploadDescription({0, 0, subresource}));
            if (tex->gpu->flags().testFlag(QRhiTexture::MipMapped))
                upload->generateMips(tex->gpu.get());
            ++textureUploads;
            tex->upload.clear();
            tex->pendingIndex = Texture::submitted;
        }
        pendingTextureUploads.clear();
        if (mode != WalkGpu::BrushPass::Reuse && !geometry.empty())
            upload->updateDynamicBuffer(brushBuffer.get(), 0, quint32(geometry.size_bytes()), geometry.data());
        if (retained < models.vertices.size()) {
            const auto offset = quint32(retained * sizeof(BrushGpuVertex));
            upload->updateDynamicBuffer(actors.get(), offset, quint32(modelBytes) - offset, models.vertices.data() + retained);
        }
        auto uploadBlock = [&](quint32 slot, const CameraBlock& data) {
            upload->updateDynamicBuffer(pages[slot / blocksPerPage].buffer.get(), uniformOffset(slot), sizeof(data), &data);
        };
        uploadBlock(wallSlot, camera);
        if (!models.overlays.empty()) {
            auto overlayCamera = camera;
            overlayCamera.worldSpace = 0;
            overlayCamera.tint.setY(1);
            uploadBlock(overlaySlot, overlayCamera);
        }
        auto block = camera;
        block.worldSpace = 1;
        block.farClip = farClip;
        block.grid = block.uvGrid = 0;
        for (size_t i = 0; i < models.draws.size(); ++i) {
            const auto& draw = models.draws[i];
            memcpy(block.matrix, draw.view.constData(), sizeof(block.matrix));
            block.picking = draw.pickingColor;
            block.tint.setX(draw.selectionTint);
            uploadBlock(firstModelSlot + quint32(i), block);
        }
        if (skyParams.x() > 0) {
            auto skyCamera = camera;
            skyCamera.sky = skyParams;
            uploadBlock(skySlot, skyCamera);
        }
        // QRhi uses the same clear color on all attachments. Auxiliary planes need zero
        // for empty pixels, but a color-only transfer can clear to the final background.
        const QColor background(28, 34, 41);
        cb->beginPass(target.get(), colorOnly ? background : QColor(Qt::transparent), {0, 0}, upload);
        auto bind = [&](QRhiBuffer* buffer, QRhiGraphicsPipeline* pipe) {
            cb->setGraphicsPipeline(pipe);
            cb->setViewport({0, 0, float(size.width()), float(size.height())});
            const QRhiCommandBuffer::VertexInput input(buffer, 0);
            cb->setVertexInput(0, 1, &input);
        };
        bool ok = true;
        auto drawBatch = [&](const BrushGpuBatch& batch, quint32 slot) {
            auto* resources = material(pages[slot / blocksPerPage], batch.diffuse, batch.light, slot == overlaySlot);
            if (!resources) {
                ok = false;
                return;
            }
            const QRhiCommandBuffer::DynamicOffset dynamicOffset(0, uniformOffset(slot));
            cb->setShaderResources(resources, 1, &dynamicOffset);
            cb->draw(batch.count, 1, batch.first);
        };
        if (!batches.empty()) {
            bind(brushBuffer.get(), camera.worldSpace ? frontOnly.get() : twoSided.get());
            for (const auto& batch : batches)
                drawBatch(batch, batch.sky ? skySlot : wallSlot);
        }
        if (!models.draws.empty()) {
            bind(actors.get(), twoSided.get());
            for (size_t i = 0; i < models.draws.size(); ++i) {
                const auto& draw = models.draws[i];
                for (int b = draw.firstBatch; b < draw.endBatch; ++b)
                    drawBatch(models.batches[b], firstModelSlot + quint32(i));
            }
        }
        // Non-overlapping faces can sample the same snapshot. On overlap, preserve
        // the depth/ID attachments and snapshot the new background before drawing.
        for (size_t first = 0; first < models.overlays.size();) {
            cb->endPass();
            auto* copies = rhi->nextResourceUpdateBatch();
            QRect covered;
            size_t end = first;
            while (end < models.overlays.size()) {
                const auto& bounds = models.overlays[end].bounds;
                if (covered.intersects(bounds)) break;
                covered |= bounds;
                QRhiTextureCopyDescription copy;
                copy.setSourceTopLeft(bounds.topLeft());
                copy.setDestinationTopLeft(bounds.topLeft());
                copy.setPixelSize(bounds.size());
                copies->copyTexture(previousColor.get(), color.get(), copy);
                ++end;
            }
            cb->beginPass(overlayTarget.get(), {}, {0, 0}, copies);
            bind(actors.get(), overlayPipeline.get());
            for (; first < end; ++first) drawBatch(models.overlays[first].batch, overlaySlot);
        }
        auto* read = rhi->nextResourceUpdateBatch();
        QRhiReadbackResult rgb, z, id;
        read->readBackTexture(color.get(), &rgb);
        // The editor composites glass and sky against the same reciprocal depth as the GPU.
        if (readDepth)
            read->readBackTexture(reciprocalDepth.get(), &z);
        if (readIds)
            read->readBackTexture(ids.get(), &id);
        cb->endPass(read);
        const qsizetype bytes = qsizetype(size.width()) * size.height() * 4;
        if (rhi->endOffscreenFrame() != QRhi::FrameOpSuccess || !ok || rgb.data.size() != bytes ||
            (readDepth && z.data.size() != bytes) || (readIds && id.data.size() != bytes))
            return false;
        readbackBytes = rgb.data.size() + z.data.size() + id.data.size();
        if (readDepth)
            memcpy(invDepth.data(), z.data.constData(), bytes);
        if (readIds)
            memcpy(pointIds->bits(), id.data.constData(), bytes);
        else if (pointIds)
            pointIds->fill(0); // Brush fragments never carry an entity ID.
        if (!colorOnly) {
            // Only the clear value is zero. Even a black fragment has opaque alpha.
            auto* colors = reinterpret_cast<QRgb*>(rgb.data.data());
            const auto clear = background.rgb();
            for (qsizetype i = 0; i < pixels; ++i)
                colors[i] = colors[i] ? colors[i] : clear;
        }
        // BGRA8 already matches RGB32. Keep the readback alive through the last
        // QImage copy, including frames that receive software overlays.
        auto storage = std::make_unique<QByteArray>(std::move(rgb.data));
        QImage frame(reinterpret_cast<uchar*>(storage->data()), size.width(), size.height(),
                     size.width() * 4, QImage::Format_RGB32,
                     [](void* data) { delete static_cast<QByteArray*>(data); }, storage.get());
        if (frame.isNull()) return false;
        storage.release();
        image = std::move(frame);
        return true;
    }
};
} // namespace
#if defined(Q_OS_WIN) && !defined(GAMS_VIEWPORT_LAB)
void configureVulkanWidgetComposition() {
    if (QGuiApplication::platformName() != "windows" || qEnvironmentVariableIsSet("QT_WIDGETS_RHI") ||
        qEnvironmentVariableIsSet("QT_WIDGETS_RHI_BACKEND")) return;
    QVulkanInstance instance;
    instance.setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
    instance.setApiVersion(QVersionNumber(1, 1));
    if (!instance.create()) return;
    QWindow probe;
    probe.setSurfaceType(QSurface::VulkanSurface);
    probe.setVulkanInstance(&instance);
    probe.resize(64, 64);
    probe.create();
    QRhiVulkanInitParams params;
    params.inst = &instance;
    params.window = &probe;
    if (QVulkanInstance::surfaceForWindow(&probe) && QRhi::probe(QRhi::Vulkan, &params)) {
        qputenv("QT_WIDGETS_RHI_BACKEND", "vulkan");
        qputenv("QT_WIDGETS_RHI", "1");
    }
}
#endif
std::unique_ptr<BrushBackend> makeVulkanBrushBackend() { return std::make_unique<BrushVulkan>(); }
} // namespace gams
