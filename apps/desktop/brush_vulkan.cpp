#include "brush_backend.h"
#include "qa_trace.h"
#include "diagnostics.h"
#include "vulkan_presenter.h"
#include <QVulkanFunctions>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <bcrypt.h>
#endif
#include "walk_lighting.h"
#include <QFile>
#include <QScopeGuard>
#include <QCryptographicHash>
#include <QtConcurrentMap>
#include <QtConcurrentRun>
#include <optional>
#include <QElapsedTimer>
#include <QVulkanInstance>
#include <cstring>
#if defined(_M_X64)
#include <emmintrin.h>
#endif
#include <deque>
#include <limits>
#include <map>
#include <vector>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#if QT_VERSION == QT_VERSION_CHECK(6, 8, 1)
#include <QtGui/private/qrhivulkan_p.h>
#endif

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
struct Instance {
    float matrix[16];
    QVector4D id, tint;
};
static_assert(sizeof(Instance) == 96);
struct Texture {
    Resource<QRhiTexture> gpu;
    QByteArray upload;
    QImage source;
    static constexpr size_t submitted = std::numeric_limits<size_t>::max();
    size_t pendingIndex = submitted;
    std::vector<QByteArray> layers;
    std::map<int,QImage> cells;
};
// Bindings refer to a specific uniform buffer. Grow by adding pages so a new
// model in view cannot invalidate the bindings of already visible surfaces.
struct UniformPage {
    Resource<QRhiBuffer> buffer;
    std::map<std::array<unsigned,9>, Resource<QRhiShaderResourceBindings>> materials;
};
constexpr quint32 blocksPerPage = 64;
constexpr quint32 wallSlot = 0, skySlot = 1, overlaySlot = 2, selectedSlot = 3, selectedSky = 4,
                  terrainSlot = 5, firstModelSlot = 6;
QShader loadShader(const char* path) {
    QFile file(QString::fromLatin1(path));
    return file.open(QIODevice::ReadOnly) ? QShader::fromSerialized(file.readAll()) : QShader{};
}

class BrushVulkan final : public BrushBackend {
    std::shared_ptr<QVulkanInstance> instance = std::make_shared<QVulkanInstance>();
    std::shared_ptr<VulkanRayDevice> sharedDevice;
    Resource<QRhi> rhi;
    ViewFrameStats frame;
    QString description;
    bool profiling{}, roomy{}, supportsBudget{};
    QElapsedTimer budgetClock;
    hardware::Device adapter;
    qint64 cacheCeiling{-1};
    hardware::Device hardwareDevice() const override { return adapter; }
    qint64 cacheCap() const override { return cacheCeiling; }
    VkPhysicalDevice physical{};
    qint64 heapUsed{-1}, heapLimit{-1}, largestLocalFree{-1};
    void sampleMemory() {
        if (budgetClock.isValid() && budgetClock.elapsed()<500) return;
        budgetClock.start();
#ifdef Q_OS_WIN
        MEMORYSTATUSEX host{};
        host.dwLength=sizeof(host);
        adapter.hostAvailable=GlobalMemoryStatusEx(&host)
            ? qint64(std::min(host.ullAvailPhys,host.ullAvailPageFile)) : -1;
#endif
        sampleDeviceBudget();
        adapter.available=largestLocalFree;
#ifdef GAMS_VULKAN_FAULT_TESTS
        // Dedicated QA build only. Never exhaust real device memory for tests.
        const int simulated=qEnvironmentVariableIntValue("GAMS_QA_FREE_HEAP_MIB");
        if (simulated>0) adapter.available=simulated*hardware::MiB;
#endif
        cacheCeiling=hardware::cacheCap(adapter,cacheCeiling);
    }
    void sampleDeviceBudget() {
#ifdef VK_EXT_memory_budget
        if (!supportsBudget) return;
        VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        VkPhysicalDeviceMemoryProperties2 memory{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
        memory.pNext = &budget;
        instance->functions()->vkGetPhysicalDeviceMemoryProperties2(physical,&memory);
        heapUsed = heapLimit = largestLocalFree = 0;
        for (uint32_t i=0; i<memory.memoryProperties.memoryHeapCount; ++i) {
            if (!(memory.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) continue;
            heapLimit += budget.heapBudget[i];
            heapUsed += budget.heapUsage[i];
            // A single buffer cannot span separate heaps.
            largestLocalFree = std::max(largestLocalFree,
                qint64(budget.heapBudget[i])-qint64(budget.heapUsage[i]));
        }
        if (!heapLimit) heapLimit = heapUsed = largestLocalFree = -1;
#endif
    }
    VkDevice device{};
    QVulkanDeviceFunctions* vk{};
    VkQueryPool pool{};
    quint64 mask{};
    float period{};
    int query{};
    bool submitted[3]{};
    void initClock(const QRhiVulkanNativeHandles& h, const VkPhysicalDeviceProperties& p) {
        device = h.dev;
        vk = instance->deviceFunctions(device);
        auto* f = instance->functions();
        VkPhysicalDeviceMemoryProperties memory{};
        f->vkGetPhysicalDeviceMemoryProperties(h.physDev,&memory);
        adapter.gpu=QString::fromUtf8(p.deviceName);
        adapter.discrete=p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        for (uint32_t i=0; i<memory.memoryHeapCount; ++i)
            if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                adapter.local=std::max(adapter.local,qint64(memory.memoryHeaps[i].size));
        roomy=adapter.local>=(2ll<<30);
        physical = h.physDev;
        uint32_t count = 0;
#ifdef VK_EXT_memory_budget
        if (p.apiVersion >= VK_API_VERSION_1_1 &&
            f->vkEnumerateDeviceExtensionProperties(physical,nullptr,&count,nullptr) == VK_SUCCESS) {
            std::vector<VkExtensionProperties> extensions(count);
            if (f->vkEnumerateDeviceExtensionProperties(physical,nullptr,&count,extensions.data()) == VK_SUCCESS)
                supportsBudget = std::any_of(extensions.begin(),extensions.end(),[](const auto& e) {
                    return std::strcmp(e.extensionName,VK_EXT_MEMORY_BUDGET_EXTENSION_NAME) == 0;
                });
        }
#endif
        sampleMemory();
        count = 0;
        f->vkGetPhysicalDeviceQueueFamilyProperties(h.physDev,&count,nullptr);
        std::vector<VkQueueFamilyProperties> queues(count);
        f->vkGetPhysicalDeviceQueueFamilyProperties(h.physDev,&count,queues.data());
        if (h.gfxQueueFamilyIdx >= count) return;
        const auto bits = queues[h.gfxQueueFamilyIdx].timestampValidBits;
        if (!bits || !vk || p.limits.timestampPeriod <= 0) return;
        mask = ~quint64(0) >> (64-bits);
        period = p.limits.timestampPeriod;
    }
    VkCommandBuffer startClock(QRhiCommandBuffer* cb) {
        if (!profiling || !mask) return {};
        if (!pool) {
            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType = VK_QUERY_TYPE_TIMESTAMP;
            info.queryCount = 6;
            if (vk->vkCreateQueryPool(device,&info,nullptr,&pool) != VK_SUCCESS) {
                mask = 0;
                pool = {};
                return {};
            }
        }
        const auto* h = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
        if (!h || !h->commandBuffer) return {};
        query = (query+1)%3;
        if (submitted[query]) {
            quint64 ticks[2]{};
            if (vk->vkGetQueryPoolResults(device,pool,2*query,2,sizeof(ticks),ticks,sizeof(quint64),
                                          VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
                frame.gpuMs = double((ticks[1]-ticks[0]) & mask)*period/1.e6;
        }
        vk->vkCmdResetQueryPool(h->commandBuffer,pool,2*query,2);
        vk->vkCmdWriteTimestamp(h->commandBuffer,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,pool,2*query);
        return h->commandBuffer;
    }
    Resource<QRhiBuffer> walls, selectionWalls, terrain, actors, wallIndices, actorIndices, instanceBuffer, spriteStream;
    QByteArray markerSnapshot;
    bool markersSubmitted{};
    Resource<QRhiBuffer> wireFill;
    // Fingerprints cover final, material-packed bytes, including offsets
    // affected by insertions. Keep no second copy of the resident vertices.
    std::vector<QByteArray> wallPages;
    Resource<QRhiBuffer> otherWalls, otherIndices;
    std::vector<QByteArray> otherPages;
    Resource<QRhiBuffer> olderBspWalls;
    std::vector<QByteArray> olderBspPages;
    std::vector<Instance> instances;
    std::vector<quint32> runLengths;
    std::vector<QRhiShaderResourceBindings*> modelBindings;
    Resource<QRhiSampler> nearest, linear, clamped;
    Resource<QRhiTexture> emptyLayers;
    std::map<unsigned, Texture> textures;
    // std::map keeps texture addresses stable. Unlink pending entries before erasing their owner.
    std::vector<Texture*> pendingTextureUploads;
    size_t textureUploads{};
    qsizetype readbackBytes{};
    std::deque<UniformPage> pages;
    // Animated frames produce new sampler combinations even when no texture
    // is uploaded. Bound cross-frame reuse separately from static materials.
    decltype(UniformPage::materials) spriteMaterials;
    Resource<QRhiShaderResourceBindings> layoutBinding;
    Resource<QRhiTexture> color, depth, ids, reciprocalDepth;
    struct GuidePass {
        Resource<QRhiRenderPassDescriptor> pass;
        Resource<QRhiTextureRenderTarget> target;
        Resource<QRhiShaderResourceBindings> bindings;
        Resource<QRhiGraphicsPipeline> pipeline;
    };
    std::unique_ptr<GuidePass> guidePass;
    Resource<QRhiBuffer> guideBuffer;
    Resource<QRhiRenderPassDescriptor> pass;
    Resource<QRhiTextureRenderTarget> target;
    Resource<QRhiGraphicsPipeline> twoSided, frontOnly, wire, instanced, compactFront, compactTerrain;
    Resource<QRhiTexture> previousColor;
    Resource<QRhiRenderPassDescriptor> overlayPass;
    Resource<QRhiTextureRenderTarget> overlayTarget;
    Resource<QRhiGraphicsPipeline> overlayPipeline, overlaySprites;
    Resource<QRhiGraphicsPipeline> flatBlend, flatSprites;
    bool independentBlend{};
    // A presented frame never consumes the ID and reciprocal-depth planes.
    // Keep the MRT path separate for picking and exact CPU-compatible readback.
    struct DisplayPass {
        Resource<QRhiRenderPassDescriptor> pass;
        Resource<QRhiTextureRenderTarget> target;
        Resource<QRhiGraphicsPipeline> twoSided, frontOnly, blend, sprites, wire, wireMask, instanced, compactFront, compactTerrain;
        Resource<QRhiGraphicsPipeline> wireFill;
    } display;
    QShader vertexShader, compactShader, fragmentShader, displayShader, instanceShader, wireVertex, wireFragment;
    QShader presentVertex, presentFragment, guideFragment;
    VulkanPresenter presenter;
    bool onScreen{};
    CameraBlock camera;
    QVector4D skyParams;
    bool filtered{};
    unsigned nextTexture{1}, white{};
    int stride{};
    bool attemptedInit{}, initialized{};

    // Offscreen color frames complete synchronously. Reuse one host-cached
    // transfer destination instead of allocating and mapping it for every turn.
    // Never give QImage a pointer into memory owned by the Vulkan device.
    struct ColorTransfer {
        VkBuffer buffer{};
        VkDeviceMemory memory{};
        void* mapped{};
        QImage pixels, spare;
        bool attempted{};
    } transfer;
    void releaseTransfer() {
        if (transfer.mapped) vk->vkUnmapMemory(device,transfer.memory);
        if (transfer.buffer) vk->vkDestroyBuffer(device,transfer.buffer,nullptr);
        if (transfer.memory) vk->vkFreeMemory(device,transfer.memory,nullptr);
        transfer = {};
    }
    bool ensureTransfer(qsizetype bytes) {
        if (!vk || !largeHeap() || bytes<(2<<20) || bytes>(32<<20)) return false;
        if (transfer.attempted) return transfer.mapped!=nullptr;
        auto fail = [&] {
            releaseTransfer();
            transfer.attempted = true;
            return false;
        };
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = VkDeviceSize(bytes);
        info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VkBuffer buffer{};
        if (vk->vkCreateBuffer(device,&info,nullptr,&buffer)!=VK_SUCCESS) return fail();
        transfer.buffer = buffer;
        VkMemoryRequirements req;
        vk->vkGetBufferMemoryRequirements(device,transfer.buffer,&req);
        VkPhysicalDeviceMemoryProperties props;
        instance->functions()->vkGetPhysicalDeviceMemoryProperties(physical,&props);
        constexpr VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        uint32_t type = 0;
        while (type<props.memoryTypeCount && (!(req.memoryTypeBits & (1u<<type)) ||
               (props.memoryTypes[type].propertyFlags & flags)!=flags)) ++type;
        if (type==props.memoryTypeCount) return fail();
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = type;
        VkDeviceMemory memory{};
        if (vk->vkAllocateMemory(device,&alloc,nullptr,&memory)!=VK_SUCCESS) return fail();
        transfer.memory = memory;
        void* mapped = nullptr;
        if (vk->vkBindBufferMemory(device,buffer,memory,0)!=VK_SUCCESS ||
            vk->vkMapMemory(device,memory,0,bytes,0,&mapped)!=VK_SUCCESS) return fail();
        transfer.mapped = mapped;
        transfer.attempted = true;
        return true;
    }
    bool copyColor(QRhiCommandBuffer* cb,QSize size) {
        cb->beginExternal();
        const auto* h = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
        const auto src = color->nativeTexture();
        if (!h || !h->commandBuffer || !src.object || src.layout!=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
            cb->endExternal();
            return false;
        }
        auto cmd = h->commandBuffer;
        VkImageMemoryBarrier image{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        image.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        image.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        image.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        image.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        image.srcQueueFamilyIndex = image.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        image.image = (VkImage)src.object;
        image.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        vk->vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,0,nullptr,0,nullptr,1,&image);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        region.imageExtent = {uint32_t(size.width()),uint32_t(size.height()),1};
        vk->vkCmdCopyImageToBuffer(cmd,image.image,image.newLayout,transfer.buffer,1,&region);
        // Restore the layout tracked by QRhi and make the copy visible to
        // the host before endOffscreenFrame returns.
        std::swap(image.srcAccessMask,image.dstAccessMask);
        std::swap(image.oldLayout,image.newLayout);
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vk->vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_HOST_BIT,
                                 0,1,&host,0,nullptr,1,&image);
        cb->endExternal();
        return true;
    }

    // Large groups of fresh images share one host allocation. QRhi still
    // owns the textures and generates their mip chains. Never wait for an
    // earlier upload on the navigation path.
    VkBuffer staging{};
    VkDeviceMemory stagingMemory{};
    void* mappedWorld{};
    size_t compactBytes{};
    bool compactResident{};
    VkFence stagingFence{};
    // Keep a single transfer in flight. The worker owns these handles until
    // completion. On a failed wait the normal poll / shutdown path takes over.
    std::optional<QFuture<bool>> retiringWorld;
    void retireWorld() {
        retiringWorld = QtConcurrent::run([fence=stagingFence,buffer=staging,memory=stagingMemory,
                                           functions=vk,dev=device] {
            if (functions->vkWaitForFences(dev,1,&fence,VK_TRUE,UINT64_MAX)!=VK_SUCCESS) return false;
            functions->vkDestroyFence(dev,fence,nullptr);
            functions->vkDestroyBuffer(dev,buffer,nullptr);
            functions->vkFreeMemory(dev,memory,nullptr);
            return true;
        });
    }
    void collectStaging(bool shutdown=false) {
        if (retiringWorld) {
            if (!shutdown && !retiringWorld->isFinished()) return;
            if (retiringWorld->result()) {
                stagingFence = {};
                staging = {};
                stagingMemory = {};
            }
            retiringWorld.reset();
        }
        if (!shutdown && stagingFence && vk->vkGetFenceStatus(device,stagingFence)==VK_SUCCESS)
            releaseStaging();
    }
    void releaseStaging() {
        if (mappedWorld) {
            vk->vkUnmapMemory(device,stagingMemory);
            mappedWorld=nullptr;
        }
        if (stagingFence) vk->vkDestroyFence(device,stagingFence,nullptr);
        if (staging) vk->vkDestroyBuffer(device,staging,nullptr);
        if (stagingMemory) vk->vkFreeMemory(device,stagingMemory,nullptr);
        stagingFence = {};
        staging = {};
        stagingMemory = {};
    }
    bool allocateStaging(VkDeviceSize total, bool cached=false) {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = total;
        info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        VkBuffer buffer{};
        if (vk->vkCreateBuffer(device,&info,nullptr,&buffer) != VK_SUCCESS) return false;
        staging = buffer;
        const auto fail = [this] { releaseStaging(); return false; };
        VkMemoryRequirements req;
        vk->vkGetBufferMemoryRequirements(device,staging,&req);
        VkPhysicalDeviceMemoryProperties props;
        instance->functions()->vkGetPhysicalDeviceMemoryProperties(physical,&props);
        const auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                           (cached ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT : 0);
        uint32_t type = 0;
        while (type<props.memoryTypeCount && (!(req.memoryTypeBits & (1u<<type)) ||
               (props.memoryTypes[type].propertyFlags & flags)!=flags)) ++type;
        if (type==props.memoryTypeCount) return fail();
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = type;
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VkDeviceMemory memory{};
        VkFence complete{};
        if (vk->vkAllocateMemory(device,&alloc,nullptr,&memory) != VK_SUCCESS) return fail();
        stagingMemory = memory;
        if (vk->vkBindBufferMemory(device,staging,memory,0) != VK_SUCCESS ||
            vk->vkCreateFence(device,&fence,nullptr,&complete) != VK_SUCCESS) return fail();
        stagingFence = complete;
        return true;
    }
    bool compactWorld() const override { return compactResident; }
    void* mapInitialWorld(size_t bytes,bool compact) override {
#if QT_VERSION == QT_VERSION_CHECK(6, 8, 1)
        // The visibility pass also reads these vertices. Avoid reads from
        // write-combined memory on devices without a cached coherent type.
        collectStaging();
        if (!vk || staging || !largeHeap() || !wallPages.empty() || !walls || walls->type()!=QRhiBuffer::Static ||
            bytes>largeWorldLimit || (!compact && bytes<=denseBufferLimit) || bytes>walls->size() ||
            !allocateStaging(bytes,true)) return nullptr;
        void* data{};
        if (vk->vkMapMemory(device,stagingMemory,0,bytes,0,&data)!=VK_SUCCESS) {
            releaseStaging();
            return nullptr;
        }
        mappedWorld=data;
        compactBytes=compact ? bytes : 0;
        return data;
#else
        Q_UNUSED(bytes);
        return nullptr;
#endif
    }
    // QRhi retains staging for editable Static buffers. For a giant initial
    // upload use the same fence-retired transfer as bulk texture uploads.
    bool stageWorld(QRhiCommandBuffer* cb, std::span<const std::byte> geometry) {
#if QT_VERSION == QT_VERSION_CHECK(6, 8, 1)
        const bool packed=mappedWorld && mappedWorld==geometry.data();
        if (!vk || (staging && !packed) || !largeHeap() || !walls || walls->type()!=QRhiBuffer::Static ||
            (!packed && geometry.size_bytes()<=denseBufferLimit) || geometry.size_bytes()>largeWorldLimit) return false;
        auto* buffer = static_cast<QVkBuffer*>(walls.get());
        const auto size = geometry.size_bytes();
        if (!buffer->buffers[0] || size>buffer->size()) return false;
        if (!packed) {
            if (!allocateStaging(size)) return false;
            void* mapped{};
            if (vk->vkMapMemory(device,stagingMemory,0,size,0,&mapped)!=VK_SUCCESS) {
                releaseStaging();
                return false;
            }
            memcpy(mapped,geometry.data(),size);
            vk->vkUnmapMemory(device,stagingMemory);
        }
        cb->beginExternal();
        const auto* h = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
        if (!h || !h->commandBuffer) {
            cb->endExternal();
            // On fallback QRhi still needs the mapped source for this frame.
            if (!packed) releaseStaging();
            return false;
        }
        if (packed) {
            vk->vkUnmapMemory(device,stagingMemory);
            mappedWorld=nullptr;
            if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE")) qInfo("world packed into transfer bytes=%zu",size);
        }
        auto& prior = buffer->usageState[0];
        if (prior.stage) {
            VkBufferMemoryBarrier barrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
            barrier.srcAccessMask = prior.access;
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = buffer->buffers[0];
            barrier.size = VK_WHOLE_SIZE;
            vk->vkCmdPipelineBarrier(h->commandBuffer,prior.stage,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     0,0,nullptr,1,&barrier,0,nullptr);
        }
        const VkBufferCopy copy{0,0,size};
        vk->vkCmdCopyBuffer(h->commandBuffer,staging,buffer->buffers[0],1,&copy);
        // QRhi inserts the matching barrier on first vertex use or patch.
        prior = {VK_ACCESS_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT};
        buffer->lastActiveFrameSlot = rhi->currentFrameSlot();
        cb->endExternal();
        wallPages.clear();
        return true;
#else
        Q_UNUSED(cb);
        Q_UNUSED(geometry);
        return false;
#endif
    }
    bool stageImages(QRhiCommandBuffer* cb, bool offscreen) {
        if (!vk || staging || !largeHeap() || pendingTextureUploads.size() < 16) return false;
        // Offscreen frames complete synchronously. For bulk relighting,
        // overwrite only existing lightmaps and restore their sampled layout
        // before QRhi resumes. New or mixed lightmap uploads stay with QRhi.
        const bool relight = offscreen && pendingTextureUploads.size()>=64 &&
            std::all_of(pendingTextureUploads.begin(),pendingTextureUploads.end(),[](const Texture* t) {
                return t->gpu->format()==QRhiTexture::RGBA32F && !t->upload.isEmpty() &&
                       t->gpu->nativeTexture().layout==VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            });
#if QT_VERSION != QT_VERSION_CHECK(6, 8, 1)
        // Without the matching Vulkan tracker let QRhi own the first copy.
        if (!relight) return false;
#endif
        struct Copy { Texture* tex; VkImage image; VkDeviceSize offset; };
        std::vector<Copy> copies;
        VkDeviceSize total = 0;
        for (auto* tex : pendingTextureUploads) {
            const auto& pixels = tex->source;
            if (!relight && (pixels.format() != QImage::Format_ARGB32 || pixels.bytesPerLine() != 4LL*pixels.width() ||
                !tex->gpu->flags().testFlag(QRhiTexture::MipMapped))) continue;
            const auto native = tex->gpu->nativeTexture();
            if (!native.object || (!relight && native.layout != VK_IMAGE_LAYOUT_UNDEFINED &&
                                   native.layout != VK_IMAGE_LAYOUT_PREINITIALIZED)) continue;
            copies.push_back({tex, (VkImage)native.object, total});
            total += VkDeviceSize(relight ? tex->upload.size() : pixels.sizeInBytes());
            if (total > (64u<<20)) return false;
        }
        if ((!relight && total < (4u<<20)) || copies.size()<16) return false;

        if (!allocateStaging(total)) return false;
        const auto fail = [this] { releaseStaging(); return false; };
        std::vector<VkImageMemoryBarrier> barriers;
        barriers.reserve(copies.size());
        void* dst = nullptr;
        if (vk->vkMapMemory(device,stagingMemory,0,total,0,&dst) != VK_SUCCESS) return fail();
        for (const auto& copy : copies) {
            const auto& pixels = copy.tex->source;
            if (relight)
                memcpy(static_cast<char*>(dst)+copy.offset,copy.tex->upload.constData(),copy.tex->upload.size());
            else
                memcpy(static_cast<char*>(dst)+copy.offset,pixels.constBits(),pixels.sizeInBytes());
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            if (relight) b.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
            b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            b.oldLayout = relight ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
            b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = copy.image;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,VK_REMAINING_MIP_LEVELS,0,1};
            barriers.push_back(b);
        }
        vk->vkUnmapMemory(device,stagingMemory);
        cb->beginExternal();
        const auto* h = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
        if (!h || !h->commandBuffer) {
            cb->endExternal();
            return fail();
        }
        const auto command = h->commandBuffer;
        const auto before = relight ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        vk->vkCmdPipelineBarrier(command,before,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,0,nullptr,0,nullptr,uint32_t(barriers.size()),barriers.data());
        for (const auto& copy : copies) {
            VkBufferImageCopy region{};
            region.bufferOffset = copy.offset;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
            auto* tex = copy.tex;
            const auto size = tex->gpu->pixelSize();
            region.imageExtent = {uint32_t(size.width()),uint32_t(size.height()),1};
            vk->vkCmdCopyBufferToImage(command,staging,copy.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&region);
            if (relight) {
                frame.textureBytes += tex->upload.size();
                tex->upload.clear();
            } else {
#if QT_VERSION == QT_VERSION_CHECK(6, 8, 1)
                // setNativeLayout alone would leave generateMips using TOP_OF_PIPE
                // with no source access for the just-written base level.
                static_cast<QVkTexture*>(tex->gpu.get())->usageState = {
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT};
#endif
                frame.textureBytes += tex->source.sizeInBytes();
                tex->source = {};
            }
        }
        if (relight) {
            for (auto& b : barriers) {
                b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                std::swap(b.oldLayout,b.newLayout);
            }
            vk->vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                     0,0,nullptr,0,nullptr,uint32_t(barriers.size()),barriers.data());
            cb->endExternal();
            return true;
        }
        VkMemoryBarrier done{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        done.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        done.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        vk->vkCmdPipelineBarrier(command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,1,&done,0,nullptr,0,nullptr);
        cb->endExternal();
        return true;
    }

    unsigned registerTexture(Texture result) {
        while (!nextTexture || textures.contains(nextTexture)) ++nextTexture;
        const auto id = nextTexture++;
        auto& stored = textures.emplace(id, std::move(result)).first->second;
        stored.pendingIndex = pendingTextureUploads.size();
        pendingTextureUploads.push_back(&stored);
        return id;
    }
    unsigned texture(QSize size, QRhiTexture::Format format, QByteArray data, bool mipmaps = false) {
        QRhiTexture::Flags flags;
        if (mipmaps) flags = QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips;
        Texture result{Resource<QRhiTexture>(rhi->newTexture(format, size, 1, flags)), std::move(data)};
        if (!createViewResource(result.gpu.get(),"texture")) {
            if (!mipmaps) return 0;
            result.gpu.reset(rhi->newTexture(format, size));
            if (!createViewResource(result.gpu.get(),"texture")) return 0;
        }
        return registerTexture(std::move(result));
    }
    bool ensureUniformPages(quint32 blockCount) {
        while (pages.size() * blocksPerPage < blockCount) {
            Resource<QRhiBuffer> buffer(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                                       blocksPerPage * stride));
            if (!createViewResource(buffer.get(),"uniform",buffer->size())) return false;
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
            if (initialized) {
                const auto& h = *static_cast<const QRhiVulkanNativeHandles*>(rhi->nativeHandles());
                VkPhysicalDeviceFeatures features{};
                instance->functions()->vkGetPhysicalDeviceFeatures(h.physDev,&features);
                independentBlend = features.independentBlend;
                initClock(h,properties);
                description = QString("%1 · vendor %2 · Vulkan %3 · driver %4")
                    .arg(QString::fromUtf8(properties.deviceName)).arg(properties.vendorID,0,16)
                    .arg(instance->apiVersion().toString()).arg(properties.driverVersion);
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
        presentVertex = loadShader(":/shaders/view_present.vert.qsb");
        presentFragment = loadShader(":/shaders/view_present.frag.qsb");
        guideFragment = loadShader(":/shaders/view_guides.frag.qsb");
        instanceShader = loadShader(":/shaders/brush_instances.vert.qsb");
        vertexShader = loadShader(":/shaders/brush_vulkan.vert.qsb");
        fragmentShader = loadShader(":/shaders/brush_vulkan.frag.qsb");
        displayShader = loadShader(":/shaders/brush_display.frag.qsb");
        if (!vertexShader.isValid() || !fragmentShader.isValid() || !displayShader.isValid())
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
        // The pipeline layout always needs a valid array view, even for
        // models, overlays and faces using an ordinary 2D lightmap.
        emptyLayers.reset(rhi->newTextureArray(QRhiTexture::RGBA8,2,{1,1}));
        if (!emptyLayers->create()) return false;
        return white && ensureUniformPages(firstModelSlot) && nearest->create() && linear->create() && clamped->create();
    }
    QRhiShaderResourceBindings* material(UniformPage& page, unsigned diffuseId, unsigned lightId,
                                         bool overlay = false, const std::array<unsigned,7>& extra = {},
                                         bool spriteGroup = false) {
        // Zero is reserved for the underlying frame, never a texture cache ID.
        std::array<unsigned,9> key{diffuseId ? diffuseId : white, overlay ? 0u : (lightId ? lightId : white)};
        std::copy(extra.begin(),extra.end(),key.begin()+2);
        auto& binding = (spriteGroup ? spriteMaterials : page.materials)[key];
        if (binding)
            return binding.get();
        auto diffuse = textures.find(key[0]), light = textures.find(key[1]);
        if (diffuse == textures.end() || (!overlay && light == textures.end()))
            return nullptr;
        using Binding = QRhiShaderResourceBinding;
        Binding::TextureAndSampler samplers[8];
        for (int i=0;i<8;++i) {
            auto tex = i && extra[i-1] ? textures.find(extra[i-1]) : diffuse;
            if (tex == textures.end()) return nullptr;
            samplers[i] = {tex->second.gpu.get(),filtered ? linear.get() : nearest.get()};
        }
        const bool layered = !overlay && !light->second.layers.empty();
        auto* regular = overlay ? previousColor.get() : (layered ? textures.at(white).gpu.get() : light->second.gpu.get());
        auto* array = layered ? light->second.gpu.get() : emptyLayers.get();
        binding.reset(rhi->newShaderResourceBindings());
        binding->setBindings(
            {Binding::uniformBufferWithDynamicOffset(0, Binding::VertexStage | Binding::FragmentStage,
                                                     page.buffer.get(), sizeof(CameraBlock)),
             Binding::sampledTextures(1, Binding::FragmentStage, 8, samplers),
             Binding::sampledTexture(2, Binding::FragmentStage,regular,clamped.get()),
             Binding::sampledTexture(3, Binding::FragmentStage,array,clamped.get())});
        if (!binding->create())
            binding.reset();
        return binding.get();
    }
    enum class Input { Vertices, Models, Sprites, WireMask, WorldFill, Compact };
    bool pipeline(Resource<QRhiGraphicsPipeline>& result, bool cull, QRhiRenderPassDescriptor* descriptor,
                  bool singleColor = false, bool blend = false, bool lines = false, Input input = Input::Vertices) {
        if (!layoutBinding) {
            if (!material(pages.front(), white, white))
                return false;
            layoutBinding = std::move(pages.front().materials.at({white, white}));
        }
        result.reset(rhi->newGraphicsPipeline());
        QRhiVertexInputLayout layout;
        using A = QRhiVertexInputAttribute;
        const bool perInstance = input == Input::Models;
        layout.setBindings({{sizeof(BrushGpuVertex)}});
        if (input == Input::Sprites)
            layout.setBindings({{sizeof(BrushGpuVertex),QRhiVertexInputBinding::PerInstance}});
        std::vector<A> attributes{{0, 0, A::Float3, 0},
                              {0, 1, A::Float2, offsetof(BrushGpuVertex, u)},
                              {0, 2, A::Float2, offsetof(BrushGpuVertex, s)},
                              {0, 3, A::Float4, offsetof(BrushGpuVertex, r)},
                              {0, 4, A::Float4, offsetof(BrushGpuVertex, planeX)}};
        if (input==Input::Compact) {
            layout.setBindings({{sizeof(CompactWorldVertex)}});
            if (!compactShader.isValid()) compactShader=loadShader(":/shaders/brush_compact.vert.qsb");
            if (!compactShader.isValid()) return false;
            attributes[2]=A(0,2,A::Float,offsetof(CompactWorldVertex,t));
            attributes[3]=A(0,3,A::UNormByte4,offsetof(CompactWorldVertex,slot));
            attributes[4]=A(0,4,A::Float2,offsetof(CompactWorldVertex,texelU));
        }
        if (perInstance) {
            layout.setBindings({{sizeof(BrushGpuVertex)},{sizeof(Instance),QRhiVertexInputBinding::PerInstance}});
            for (int i=0; i<6; ++i) attributes.emplace_back(1,5+i,A::Float4,16*i);
        }
        const bool fill = input==Input::WorldFill;
        if (fill) layout.setBindings({{sizeof(QVector3D)}});
        const bool colorLines = (lines || fill) && singleColor;
        if (colorLines) {
            if (!wireVertex.isValid()) wireVertex = loadShader(":/shaders/brush_wire.vert.qsb");
            if (!wireFragment.isValid()) wireFragment = loadShader(":/shaders/brush_wire.frag.qsb");
            if (!wireVertex.isValid() || !wireFragment.isValid()) return false;
            attributes.resize(1);
        }
        layout.setAttributes(attributes.begin(),attributes.end());
        result->setVertexInputLayout(layout);
        const auto& vertex = input==Input::Compact ? compactShader :
                             colorLines ? wireVertex : (perInstance ? instanceShader : vertexShader);
        result->setShaderStages({{QRhiShaderStage::Vertex, vertex},
                                 {QRhiShaderStage::Fragment, colorLines ? wireFragment : (singleColor ? displayShader : fragmentShader)}});
        if (lines) result->setTopology(QRhiGraphicsPipeline::Lines);
        result->setDepthTest(!lines && !fill && input!=Input::WireMask);
        result->setDepthWrite(!lines && !fill && input!=Input::WireMask);
        result->setDepthOp(QRhiGraphicsPipeline::Greater);
        result->setCullMode(cull ? QRhiGraphicsPipeline::Back : QRhiGraphicsPipeline::None);
        result->setFrontFace(QRhiGraphicsPipeline::CW);
        if (singleColor) {
            QRhiGraphicsPipeline::TargetBlend state;
            state.enable = blend;
            state.srcColor = QRhiGraphicsPipeline::One;
            state.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
            result->setTargetBlends({state});
        } else if (blend) {
            QRhiGraphicsPipeline::TargetBlend colorBlend;
            colorBlend.enable = true;
            result->setTargetBlends({colorBlend, {}, {}});
        } else {
            result->setTargetBlends({{}, {}, {}});
        }
        result->setShaderResourceBindings(layoutBinding.get());
        result->setRenderPassDescriptor(descriptor);
        return createViewResource(result.get(),"scene-pipeline");
    }
    bool createDepthTarget(QRhiTextureRenderTarget* rt) {
#if QT_VERSION == QT_VERSION_CHECK(6, 8, 1)
        // Qt 6.8.1 QVkTextureRenderTarget::create requests depth AND stencil
        // for every depth texture. Borrow the texture's depth-only view via
        // the render-buffer path for framebuffer creation only. The pass,
        // barriers and lifetime continue to use the original D32F texture.
        const auto desc = rt->description();
        auto* tex = static_cast<QVkTexture*>(desc.depthTexture());
        if (!tex || !tex->imageView || !rt->renderPassDescriptor()) return false;
        auto alias = Resource<QRhiRenderBuffer>(rhi->newRenderBuffer(
            QRhiRenderBuffer::DepthStencil,tex->pixelSize()));
        auto* rb = static_cast<QVkRenderBuffer*>(alias.get());
        rb->imageView = tex->imageView;
        rb->samples = tex->samples;
        rb->vkformat = tex->vkformat;
        auto borrowed = desc;
        borrowed.setDepthTexture(nullptr);
        borrowed.setDepthStencilBuffer(rb);
        rt->setDescription(borrowed);
        const bool created = rt->create();
        rb->imageView = VK_NULL_HANDLE;
        rt->setDescription(desc);
        if (created)
            QRhiRenderTargetAttachmentTracker::updateResIdList<QVkTexture,QVkRenderBuffer>(
                desc,&static_cast<QVkTextureRenderTarget*>(rt)->d.currentResIdList);
        return created;
#else
        return rt->create();
#endif
    }
    bool ensureDisplayTarget() {
        if (display.target) return true;
        DisplayPass next;
        QRhiTextureRenderTargetDescription desc;
        desc.setColorAttachments({color.get()});
        desc.setDepthTexture(depth.get());
        next.target.reset(rhi->newTextureRenderTarget(desc));
        next.pass.reset(next.target->newCompatibleRenderPassDescriptor());
        if (!next.pass) return false;
        next.target->setRenderPassDescriptor(next.pass.get());
        if (!createDepthTarget(next.target.get()) ||
            !pipeline(next.twoSided,false,next.pass.get(),true) ||
            !pipeline(next.frontOnly,true,next.pass.get(),true) ||
            !pipeline(next.blend,false,next.pass.get(),true,true) ||
            !pipeline(next.sprites,false,next.pass.get(),true,true,false,Input::Sprites))
            return false;
        display = std::move(next);
        return true;
    }
    bool ensureGuidePass() {
        if (guidePass) return true;
        const auto vert = loadShader(":/shaders/paint_guide.vert.qsb");
        const auto frag = loadShader(":/shaders/paint_guide.frag.qsb");
        if (!vert.isValid() || !frag.isValid()) return false;
        auto next = std::make_unique<GuidePass>();
        // End the world pass first. Depth is sampled, never bound as a
        // writable attachment while it is being used for guide visibility.
        QRhiTextureRenderTargetDescription desc;
        desc.setColorAttachments({color.get()});
        next->target.reset(rhi->newTextureRenderTarget(desc,QRhiTextureRenderTarget::PreserveColorContents));
        next->pass.reset(next->target->newCompatibleRenderPassDescriptor());
        if (!next->pass) return false;
        next->target->setRenderPassDescriptor(next->pass.get());
        if (!next->target->create()) return false;
        using B = QRhiShaderResourceBinding;
        next->bindings.reset(rhi->newShaderResourceBindings());
        next->bindings->setBindings({B::sampledTexture(0,B::VertexStage | B::FragmentStage,depth.get(),nearest.get())});
        if (!next->bindings->create()) return false;
        next->pipeline.reset(rhi->newGraphicsPipeline());
        auto& pipe = *next->pipeline;
        pipe.setShaderStages({{QRhiShaderStage::Vertex,vert},{QRhiShaderStage::Fragment,frag}});
        pipe.setTopology(QRhiGraphicsPipeline::Points);
        QRhiVertexInputLayout layout;
        using A = QRhiVertexInputAttribute;
        layout.setBindings({{sizeof(WalkGpu::PaintDot)}});
        layout.setAttributes({{0,0,A::UInt,0},{0,1,A::Float,offsetof(WalkGpu::PaintDot,inverseDepth)}});
        pipe.setVertexInputLayout(layout);
        pipe.setShaderResourceBindings(next->bindings.get());
        pipe.setRenderPassDescriptor(next->pass.get());
        if (!createViewResource(&pipe,"paint-guides")) return false;
        guidePass = std::move(next);
        return true;
    }
    bool ensureOverlayTarget() {
        if (overlayPipeline) return true;
        previousColor.reset(rhi->newTexture(QRhiTexture::BGRA8, target->pixelSize()));
        if (!createViewResource(previousColor.get(),"previous-color")) return false;
        overlayTarget.reset(rhi->newTextureRenderTarget(target->description(),
            QRhiTextureRenderTarget::PreserveColorContents | QRhiTextureRenderTarget::PreserveDepthStencilContents));
        overlayPass.reset(overlayTarget->newCompatibleRenderPassDescriptor());
        overlayTarget->setRenderPassDescriptor(overlayPass.get());
        if (!createDepthTarget(overlayTarget.get()) || !pipeline(overlayPipeline, false, overlayPass.get()) ||
            !pipeline(overlaySprites,false,overlayPass.get(),false,false,false,Input::Sprites)) {
            overlayPipeline.reset();
            overlaySprites.reset();
            return false;
        }
        return true;
    }
    bool resize(QSize size) {
        if (target && twoSided && target->pixelSize() == size)
            return true;
        releaseTransfer();
        presenter.resize();
        guidePass.reset();
        display.blend.reset();
        display.sprites.reset();
        display.instanced.reset();
        display.wire.reset();
        display.wireMask.reset();
        display.wireFill.reset();
        display.frontOnly.reset();
        display.compactFront.reset();
        display.compactTerrain.reset();
        display.twoSided.reset();
        display.target.reset();
        display.pass.reset();
        if (previousColor) {
            spriteMaterials.clear();
            std::erase_if(pages.front().materials, [](const auto& entry) { return entry.first[1] == 0; });
            overlayPipeline.reset();
            overlaySprites.reset();
            overlayTarget.reset();
            overlayPass.reset();
            previousColor.reset();
        }
        // Offscreen attachment formats, samples and subpass layout never
        // depend on size. Retain this device's pass and its pipelines.
        target.reset();
        auto attachment = [&](Resource<QRhiTexture>& tex, QRhiTexture::Format format) {
            tex.reset(rhi->newTexture(format, size, 1,
                                      QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
            return createViewResource(tex.get(),"attachment");
        };
        if (!attachment(color, QRhiTexture::BGRA8) || !attachment(ids, QRhiTexture::BGRA8) ||
            !attachment(reciprocalDepth, QRhiTexture::R32F) || !attachment(depth, QRhiTexture::D32F))
            return false;
        QRhiTextureRenderTargetDescription desc;
        desc.setColorAttachments({color.get(), ids.get(), reciprocalDepth.get()});
        desc.setDepthTexture(depth.get());
        target.reset(rhi->newTextureRenderTarget(desc));
        if (!pass) pass.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(pass.get());
        if (!createDepthTarget(target.get())) {
            target.reset();
            return false;
        }
        return twoSided || pipeline(twoSided,false,pass.get());
    }
    bool vertexBuffer(Resource<QRhiBuffer>& buf, size_t bytes, QRhiBuffer::Type type = QRhiBuffer::Dynamic,
                      size_t extra = 0) {
        if (!bytes || (buf && buf->type() == type && bytes <= buf->size()))
            return true;
        if (bytes > std::numeric_limits<int>::max())
            return false;
        const auto capacity = std::min(bytes+extra, size_t(std::numeric_limits<int>::max()));
        Resource<QRhiBuffer> next(rhi->newBuffer(type, QRhiBuffer::VertexBuffer, quint32(capacity)));
        if (!createViewResource(next.get(),"vertices",next->size())) {
            next.reset();
            return capacity>bytes && vertexBuffer(buf,bytes,type);
        }
        buf = std::move(next);
        return true;
    }

  public:
    ~BrushVulkan() override {
        collectStaging(true);
        if (rhi && (pool || staging || transfer.buffer)) rhi->finish();
        releaseTransfer();
        releaseStaging();
        presenter.reset();
        if (pool) vk->vkDestroyQueryPool(device,pool,nullptr);
    }
    void configurePresentation(QWindow* parent, const QRect& area, const QRegion& clip, const QImage& guides) override {
        presenter.configure(parent, area, clip, guides);
        onScreen = false;
    }
    bool compactPresentation() override {
        onScreen = false;
        return presenter.compact();
    }
    bool presented() const override { return onScreen; }
    bool reserveWorld(size_t bytes) override {
        const bool reuse = walls && walls->type()==QRhiBuffer::Static && bytes<=walls->size();
        if (!reuse && bytes>denseBufferLimit) {
            quint64 host = 0;
#ifdef Q_OS_WIN
            MEMORYSTATUSEX memory{};
            memory.dwLength = sizeof(memory);
            if (GlobalMemoryStatusEx(&memory))
                host = std::min(memory.ullAvailPhys,memory.ullAvailPageFile);
#endif
            budgetClock.invalidate();
            sampleMemory();
            if (!largeHeap() || !fitsLargeWorld(bytes,largestLocalFree,host)) return false;
        }
        // This reservation precedes a full upload, never a partial patch.
        // Don't pin a previous giant allocation for a much smaller world.
        if (reuse && walls->size()>denseBufferLimit && bytes<=denseBufferLimit) walls.reset();
        if (!reuse || !walls) wallPages.clear();
        return vertexBuffer(walls,bytes,QRhiBuffer::Static);
    }
    bool rotateBspWorld() override {
        // Only small non-indexed BSP worlds on a roomy device qualify.
        // Check capacity, not just the live range of an oversized buffer.
        if (!largeHeap() || !otherWalls || otherIndices || otherWalls->size()>(8u<<20)) return false;
        otherWalls.swap(olderBspWalls);
        otherPages.swap(olderBspPages);
        return true;
    }
    bool exchangeWorld(bool outgoingWire) override {
        if (compactResident) return false;
        if (!largeHeap() || !walls || walls->type()!=QRhiBuffer::Static) return false;
        if (outgoingWire && (!wallIndices || wallIndices->type()!=QRhiBuffer::Static)) return false;
        const qint64 bytes = qint64(walls->size()) + (wallIndices ? wallIndices->size() : 0);
        if (bytes > (outgoingWire ? qint64(retainedWireLimit) : qint64(denseBufferLimit))) return false;
        walls.swap(otherWalls);
        wallIndices.swap(otherIndices);
        wallPages.swap(otherPages);
        return true;
    }
    void dropOtherWorld() override {
        olderBspWalls.reset();
        olderBspPages.clear();
        otherWalls.reset();
        otherIndices.reset();
        otherPages.clear();
    }
    void discardGeometry() override {
        compactResident=false;
        if (mappedWorld) releaseStaging();
        guideBuffer.reset();
        wireFill.reset();
        dropOtherWorld();
        // The entire document is leaving. Drop bindings once before releasing
        // individual textures, instead of searching every material for each ID.
        modelBindings.clear();
        spriteMaterials.clear();
        for (auto& page : pages) page.materials.clear();
        wallPages.clear();
        walls.reset();
        terrain.reset();
        actors.reset();
        markersSubmitted=false;
        markerSnapshot.clear();
        spriteStream.reset();
        selectionWalls.reset();
        wallIndices.reset();
        actorIndices.reset();
        instanceBuffer.reset();
    }
    bool largeHeap() const override { return roomy && cacheCeiling>=256*hardware::MiB &&
            (largestLocalFree<0 || largestLocalFree>=(512ll<<20)); }
    qint64 freeTextureHeap() const override { return largestLocalFree; }
    void profile(bool enabled) override { profiling = enabled; }
    ViewFrameStats stats() const override { return frame; }
    std::shared_ptr<VulkanRayDevice> rayDevice() override {
        return ensureInitialized() ? sharedDevice : nullptr;
    }
    QString deviceName() const override {
        return QStringLiteral("Vulkan · ") + QString::fromUtf8(rhi->driverInfo().deviceName);
    }
    qsizetype lastReadbackBytes() const override { return readbackBytes; }
    bool begin(QSize size, float focal, bool filter, bool masked, int grid, bool uvGrid) override {
        if (mappedWorld) releaseStaging();
        onScreen = false;
        readbackBytes = 0;
        if (size.isEmpty() || !ensureInitialized())
            return false;
        if (filtered != filter || spriteMaterials.size() > 256) spriteMaterials.clear();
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
    unsigned colorTexture(const QImage& pixels) override {
        const bool mipmaps = filtered && needsMipmaps(pixels);
        if (pixels.format() == QImage::Format_ARGB32) {
            // Keep the shared image alive until QRhi owns the upload. Never
            // retain a pointer into the replaced document or its WAD.
            if (auto id = texture(pixels.size(), QRhiTexture::BGRA8, {}, mipmaps)) {
                textures.at(id).source = pixels;
                return id;
            }
        }
        const auto rgba = pixels.convertToFormat(QImage::Format_RGBA8888);
        return texture(rgba.size(), QRhiTexture::RGBA8,
                       QByteArray(reinterpret_cast<const char*>(rgba.constBits()), rgba.sizeInBytes()), mipmaps);
    }
    unsigned uploadSpriteCell(unsigned id, int cell, const QImage& rgba) override {
        if (!id) id = texture({spritePage,spritePage},QRhiTexture::RGBA8,{});
        if (!id) return 0;
        auto& tex = textures.at(id);
        tex.cells[cell] = rgba;
        if (tex.pendingIndex==Texture::submitted) {
            tex.pendingIndex = pendingTextureUploads.size();
            pendingTextureUploads.push_back(&tex);
        }
        return id;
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
    unsigned lightArray(std::span<const WalkLightmap* const> maps) override {
        if (maps.size()<2 || maps.size()>64) return 0;
        const QSize size(maps.front()->width,maps.front()->height);
        Texture result;
        result.layers.reserve(maps.size());
        for (auto* map : maps) {
            if (QSize(map->width,map->height)!=size || map->colors.size()!=qint64(map->width)*map->height) return 0;
            result.layers.push_back(lightPixels(*map));
        }
        result.gpu.reset(rhi->newTextureArray(QRhiTexture::RGBA32F,int(maps.size()),size));
        if (!createViewResource(result.gpu.get(),"texture")) return 0;
        return registerTexture(std::move(result));
    }
    bool updateLightLayer(unsigned id, int layer, const WalkLightmap& light) override {
        const auto it = textures.find(id);
        if (it==textures.end() || size_t(layer)>=it->second.layers.size()) return false;
        auto& tex = it->second;
        if (tex.gpu->pixelSize()!=QSize(light.width,light.height) ||
            qint64(light.width)*light.height!=light.colors.size()) return false;
        tex.layers[layer] = lightPixels(light);
        if (tex.pendingIndex==Texture::submitted) {
            tex.pendingIndex = pendingTextureUploads.size();
            pendingTextureUploads.push_back(&tex);
        }
        return true;
    }
    bool updateLightTexture(unsigned id, const WalkLightmap& light) override {
        const auto it = textures.find(id);
        if (it == textures.end()) return false;
        auto& tex = it->second;
        if (!tex.layers.empty() || tex.gpu->format() != QRhiTexture::RGBA32F || tex.gpu->pixelSize() != QSize(light.width, light.height) ||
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
        size_t pending = 0;
        for (const auto* tex : pendingTextureUploads)
            pending += !tex->cells.empty() ? tex->cells.size() : tex->layers.empty() ? 1 : std::count_if(tex->layers.begin(),tex->layers.end(),
                [](const QByteArray& layer) { return !layer.isEmpty(); });
        return {textures.size(), pending, textureUploads};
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
        auto references = [id](const auto& entry) {
            return std::find(entry.first.begin(),entry.first.end(),id) != entry.first.end();
        };
        for (auto& page : pages) std::erase_if(page.materials,references);
        std::erase_if(spriteMaterials,references);
        textures.erase(it);
    }
    bool render(std::span<const BrushGpuVertex> geometry, std::span<const BrushGpuBatch> batches,
                WalkGpu::BrushPass mode, const ModelGpuFrame& models, float farClip, QImage& image,
                QList<float>& invDepth, QImage* pointIds) override {
        const QSize size = target->pixelSize();
        frame = {};
        frame.device = description;
        frame.size = size;
        sampleMemory();
        if (profiling) {
            frame.heapBudget = heapLimit;
            frame.heapUsage = heapUsed;
        }
        frame.textures = int(textures.size());
        frame.rebuilds = mode == WalkGpu::BrushPass::Upload;
        // Composite material keys belong to one static vertex layout. Do not
        // accumulate old texture combinations when users edit the map.
        if (mode == WalkGpu::BrushPass::Upload || !models.terrainUpload.empty())
            std::erase_if(pages.front().materials,[](const auto& pair) { return pair.first[2] != 0; });
        QElapsedTimer clock;
        clock.start();
        const qsizetype pixels = qsizetype(size.width()) * size.height();
        auto fits = [&](const QImage& output) {
            return output.size() == size && output.depth() == 32 && output.bytesPerLine() == size.width() * 4;
        };
        const bool readDepth = !invDepth.isEmpty();
        const bool readIds = pointIds && (models.hasInstances || !models.draws.empty() ||
            std::any_of(models.overlays.begin(),models.overlays.end(),[](const auto& o) { return o.batch.sprite; }));
        const bool colorOnly = !readDepth && !readIds;
        const size_t dotBytes = size_t(models.paintDotCount)*sizeof(WalkGpu::PaintDot);
        if (dotBytes && (!ensureGuidePass() ||
            (models.paintDots.empty() ? (!guideBuffer || guideBuffer->size()<dotBytes)
                                      : !vertexBuffer(guideBuffer,dotBytes,QRhiBuffer::Static,65536)))) return false;
        // Keep Qt compositing when direct presentation is disabled. If no
        // auxiliary plane is consumed, blend transparent surfaces in draw
        // order on the color attachment before reading it back once.
        // Wire selection uses CPU rays. Skip the two unused attachments
        // even when returning the frame to QWidget instead of presenting.
        bool displayReadback = colorOnly && !pointIds &&
            (models.wire || (models.displayBlending && !models.overlays.empty())) && ensureDisplayTarget();
        if ((!image.isNull() && !fits(image)) || (readDepth && invDepth.size() != pixels) || (pointIds && !fits(*pointIds)))
            return false;
        // A dense run of sprite instances can be written directly to the
        // current frame slot. Prove it is the entire transient tail first:
        // mixed tool faces and resident pose updates still need actors.
        const size_t overlays = models.overlays.size();
        size_t spriteBase = models.vertices.size();
        bool streamSprites = overlays>=2048 && overlays<=65536 && overlays<=spriteBase &&
                             models.uploadedVertices<=spriteBase-overlays;
        for (size_t i=0; i<overlays; ++i) {
            const auto& layer = models.overlays[i];
            if (layer.bounds.isEmpty() || !QRect(QPoint(),size).contains(layer.bounds)) return false;
            if (streamSprites && (!layer.batch.sprite || layer.batch.count!=1 ||
                                  size_t(layer.batch.first)!=spriteBase-overlays+i))
                streamSprites = false;
        }
        if (streamSprites && vertexBuffer(spriteStream,overlays*sizeof(BrushGpuVertex),QRhiBuffer::Dynamic,64*1024))
            spriteBase -= overlays;
        const auto spriteBytes = quint32((models.vertices.size()-spriteBase)*sizeof(BrushGpuVertex));
        if (models.wallIndices.size() > std::numeric_limits<int>::max()/sizeof(quint32)) return false;
        const auto wallBytes = quint32(models.wallIndices.size()*sizeof(quint32));
        // A walk streams triangles. The wire view keeps static line indices
        // in the same slot, so capacity alone cannot establish compatibility.
        const bool walkFans = !models.wire && wallBytes;
        const bool reserveWire = models.wire && models.reserveWire && mode==WalkGpu::BrushPass::Upload;
        const auto indexCapacity = wallBytes + (reserveWire ? quint32(ModelGpuFrame::wireSpareIndices*sizeof(quint32)) : 0u);
        if (models.indexPatchFirst>=0 && (mode!=WalkGpu::BrushPass::Reuse || !models.wire ||
            !wallIndices || !walls || models.worldPatchFirst<0 ||
            size_t(models.indexPatchFirst)*sizeof(quint32)+wallBytes>size_t(wallIndices->size()) ||
            size_t(models.worldPatchFirst)*sizeof(BrushGpuVertex)+geometry.size_bytes()>size_t(walls->size()))) return false;
        const auto terrainBytes = quint32(models.terrainUpload.size()*sizeof(CompactWorldVertex));
        if (models.liveTerrain && (!vertexBuffer(terrain,terrainBytes,QRhiBuffer::Static) || !terrain))
            return false;
        if (!models.wire && mode == WalkGpu::BrushPass::Upload) wallIndices.reset();
        const auto actorBytes = quint32(models.actorIndices.size()*sizeof(quint32));
        const auto keptIndexBytes = actorIndices && actorBytes <= quint32(actorIndices->size())
            ? quint32(models.uploadedIndices*sizeof(quint32)) : 0u;
        if (models.wire || walkFans || actorBytes) {
            auto elements = [&](Resource<QRhiBuffer>& buffer, quint32 bytes, QRhiBuffer::Type type) {
                if (!bytes || (buffer && buffer->type() == type && buffer->size() >= bytes)) return true;
                // Moving terrain frequently gains a handful of visible faces.
                if (&buffer==&wallIndices && walkFans) bytes += std::min(bytes/4,128u*1024);
                Resource<QRhiBuffer> next(rhi->newBuffer(type,QRhiBuffer::IndexBuffer,bytes));
                if (!createViewResource(next.get(),"indices",next->size())) return false;
                buffer = std::move(next);
                return true;
            };
            if (!elements(wallIndices,indexCapacity,walkFans ? QRhiBuffer::Dynamic : QRhiBuffer::Static) ||
                !elements(actorIndices,actorBytes,QRhiBuffer::Dynamic)) return false;
        }
        const auto fillBytes = quint32(models.wireFillCount * sizeof(QVector3D));
        if (!fillBytes) wireFill.reset();
        else if (!models.wire || !displayReadback ||
                 (models.wireFillUpload.empty() && (!wireFill || wireFill->size()<fillBytes)) ||
                 !vertexBuffer(wireFill,fillBytes,QRhiBuffer::Static) ||
                 (!display.wireFill && !pipeline(display.wireFill,false,display.pass.get(),true,true,false,Input::WorldFill))) {
            display.wireFill.reset();
            return false;
        }
        if (models.wire) {
            if (overlays && (!displayReadback || (!display.wireMask &&
                !pipeline(display.wireMask,false,display.pass.get(),true,true,false,Input::WireMask)))) {
                display.wireMask.reset();
                return false;
            }
            if (displayReadback && !display.wire && !pipeline(display.wire,false,display.pass.get(),true,false,true)) {
                display.wire.reset();
                displayReadback = false;
                if (overlays || fillBytes) return false;
            }
            if (!displayReadback && !wire && !pipeline(wire,false,pass.get(),false,false,true)) return false;
        }
        // Never regroup across markers, another model or multiple batches.
        // Instances preserve primitive order and carry their own picking ID.
        runLengths.assign(models.draws.size(),1);
        size_t markers = 0;
        const bool canInstance = !models.wire && instanceShader.isValid() && rhi->isFeatureSupported(QRhi::BaseInstance);
        if (canInstance) {
            for (size_t i=0; i<models.draws.size();) {
                const auto& a = models.draws[i];
                size_t end = i+1;
                if (!a.marker && a.endBatch == a.firstBatch+1)
                    while (end<models.draws.size() && !models.draws[end].marker &&
                           models.draws[end].firstBatch == a.firstBatch && models.draws[end].endBatch == a.endBatch) ++end;
                runLengths[i] = quint32(end-i);
                markers += a.marker;
                i = end;
            }
        }
        bool useInstances = false;
        if (canInstance && models.draws.size()-markers > 1) {
            if (!vertexBuffer(instanceBuffer,models.draws.size()*sizeof(Instance)) ||
                (!instanced && !pipeline(instanced,false,pass.get(),false,false,false,Input::Models)) ||
                ((displayReadback || (presenter.available() && ensureDisplayTarget())) && !display.instanced &&
                 !pipeline(display.instanced,false,display.pass.get(),true,false,false,Input::Models))) {
                std::fill(runLengths.begin(),runLengths.end(),1);
            } else {
                useInstances = true;
            }
        }
        const size_t modelBytes = spriteBase * sizeof(BrushGpuVertex);
        size_t retained = actors && modelBytes <= size_t(actors->size()) ? models.uploadedVertices : 0;
        if (models.trimActors && actors && actors->size()>=(8u<<20) && modelBytes<=actors->size()/4) {
            // Install a smaller buffer only if allocation succeeds. The new
            // buffer needs a full upload, even for an unchanged resident pose.
            Resource<QRhiBuffer> smaller;
            if (vertexBuffer(smaller,modelBytes,QRhiBuffer::Dynamic,64*1024)) {
                actors=std::move(smaller);
                markersSubmitted=false;
                retained=0;
            }
        }
        auto& brushBuffer = mode == WalkGpu::BrushPass::StreamSelection ? selectionWalls : walls;
        auto worldData=std::as_bytes(geometry);
        if (mode==WalkGpu::BrushPass::Upload) {
            compactResident=mappedWorld && compactBytes;
            if (compactResident) {
                if (!geometry.empty() || models.wire) return false;
                worldData={static_cast<const std::byte*>(mappedWorld),compactBytes};
            }
        } else if (mode==WalkGpu::BrushPass::Stream) compactResident=false;
        const bool compact=compactResident && mode!=WalkGpu::BrushPass::StreamSelection;
        std::vector<CompactWorldVertex> patch;
        if (compact && mode==WalkGpu::BrushPass::Reuse && models.worldPatchFirst>=0 && !geometry.empty()) {
            if (!walls || (size_t(models.worldPatchFirst)+geometry.size())*sizeof(CompactWorldVertex)>walls->size())
                return false;
            patch.reserve(geometry.size());
            for (const auto& vertex : geometry) patch.push_back(CompactWorldVertex::patch(vertex));
            worldData=std::as_bytes(std::span(patch));
        }
        const bool stationary = mode == WalkGpu::BrushPass::Upload || mode == WalkGpu::BrushPass::Reuse;
        if (mode == WalkGpu::BrushPass::Stream || models.wire) wallPages.clear();
        // Visible markers follow the resident poses in every view, including F5.
        // Leave room for small changes without reallocating and re-uploading the poses.
        const size_t markerSpace = modelBytes >= 64*1024 ? 64*1024 : 0;
        // A turn can expose a few extra faces on every frame. Keep bounded
        // headroom for streamed walls only. Upload just the visible vertices.
        const size_t wallSpace = mode == WalkGpu::BrushPass::Stream
            ? std::min<size_t>(geometry.size_bytes()/4,1024*1024) : 0;
        const auto wallCapacity = worldData.size_bytes()+(reserveWire ? ModelGpuFrame::wireSpareVertices*sizeof(BrushGpuVertex) : 0);
        if (models.trimStream && mode==WalkGpu::BrushPass::Stream && walls &&
            walls->type()==QRhiBuffer::Dynamic && walls->size()>=(8u<<20) && wallCapacity<=walls->size()/4) {
            // A stream rewrites every visible vertex. Keep the old allocation
            // if the driver cannot reserve a smaller replacement.
            Resource<QRhiBuffer> smaller;
            if (vertexBuffer(smaller,wallCapacity,QRhiBuffer::Dynamic,wallSpace))
                walls=std::move(smaller);
        }
        if (!vertexBuffer(brushBuffer, wallCapacity, stationary ? QRhiBuffer::Static : QRhiBuffer::Dynamic, wallSpace) ||
            !vertexBuffer(actors, modelBytes, QRhiBuffer::Dynamic, markerSpace))
            return false;
        const auto modelSlots = useInstances ? markers+1 : models.draws.size();
        if (modelSlots > std::numeric_limits<int>::max() / size_t(stride) - firstModelSlot ||
            !ensureUniformPages(firstModelSlot + quint32(modelSlots)))
            return false;
        static const bool tracePresent = qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
        const bool tryDisplay=colorOnly && !pointIds && presenter.available() &&
            (models.wire ? displayReadback : ensureDisplayTarget());
        if (camera.worldSpace && !models.wire && !compact && !frontOnly &&
            !pipeline(frontOnly,true,pass.get())) return false;
        if (models.liveTerrain) {
            // The eye-facing test is already done in submitTerrain. Preserve
            // double-sided rasterization even for unusual face winding.
            if (!compactTerrain && !pipeline(compactTerrain,false,pass.get(),false,false,false,Input::Compact))
                return false;
            if ((tryDisplay || displayReadback) && !display.compactTerrain &&
                !pipeline(display.compactTerrain,false,display.pass.get(),true,false,false,Input::Compact))
                return false;
        }
        if (compact) {
            if (!compactFront && !pipeline(compactFront,true,pass.get(),false,false,false,Input::Compact)) return false;
            if ((tryDisplay || displayReadback) && !display.compactFront &&
                !pipeline(display.compactFront,true,display.pass.get(),true,false,false,Input::Compact)) return false;
        }
        const auto beforeAcquire = tracePresent ? clock.nsecsElapsed() : 0;
        QRhiCommandBuffer* cb = tryDisplay
            ? presenter.begin(rhi.get(), instance.get(), color.get(), clamped.get(), presentVertex,
                              presenter.hasGuides() ? guideFragment : presentFragment)
            : nullptr;
        const auto acquireNs = tracePresent ? clock.nsecsElapsed()-beforeAcquire : 0;
        const bool present = cb != nullptr;
        // A lighting switch can leave every visible marker unchanged. Keep
        // a bounded copy of the exact actor buffer, including tint and IDs.
        // Poses, partial updates, mixed frames and readbacks invalidate it.
        const bool markerFrame=present && !models.wire && !models.uploadedVertices &&
            models.posePatches.empty() && !overlays && !models.draws.empty() &&
            modelBytes>=(64u<<10) && modelBytes<=(2u<<20) &&
            std::all_of(models.draws.begin(),models.draws.end(),[](const auto& d) {return d.marker;});
        const bool reuseMarkers=markerFrame && markersSubmitted && size_t(markerSnapshot.size())==modelBytes &&
            !std::memcmp(markerSnapshot.constData(),models.vertices.data(),modelBytes);
        // Revalidate only after a successful submit. A failed attempt or
        // an intervening actor upload must never leave a stale match.
        markersSubmitted=false;
        if (reuseMarkers) retained=spriteBase;
        else if (!markerFrame) markerSnapshot.clear();
        const bool single = present || displayReadback;
        // Avoid a framebuffer copy and pass break per overlapping tool face.
        // Only color blends. The nearest surviving fragment owns both auxiliary planes.
        bool blendLayers = single;
        if (!single && models.flatFacePaint && independentBlend && overlays>=256) {
            if ((flatBlend || pipeline(flatBlend,false,pass.get(),false,true)) &&
                (flatSprites || pipeline(flatSprites,false,pass.get(),false,true,false,Input::Sprites))) {
                blendLayers = true;
            } else {
                flatBlend.reset();
                flatSprites.reset();
            }
        }
        if (!present) {
            presenter.hide();
            if (!blendLayers && !models.overlays.empty() && !ensureOverlayTarget()) return false;
            if (rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess) return false;
        }
        bool timing = false;
        if ((profiling && mask) || present) {
            cb->beginExternal();
            timing = startClock(cb) != VK_NULL_HANDLE;
            // Direct frames share the scene depth attachment across swapchain
            // images. Order its previous store before the next implicit clear.
            if (present) {
                const auto* handles = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
                VkMemoryBarrier order{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                order.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                order.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
                const auto tests = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                vk->vkCmdPipelineBarrier(handles->commandBuffer,tests,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&order,0,nullptr,0,nullptr);
            }
            cb->endExternal();
        }
        frame.geometryBytes = mode == WalkGpu::BrushPass::Reuse ? 0 : worldData.size_bytes();
        frame.modelBytes = modelBytes + spriteBytes - retained * sizeof(BrushGpuVertex);
        frame.bufferBytes = (brushBuffer ? brushBuffer->size() : 0) + (actors ? actors->size() : 0);
        if (spriteStream) frame.bufferBytes += spriteStream->size();
        static const bool traceUploads = qEnvironmentVariableIsSet("GAMS_LOAD_TRACE");
        const bool trace = traceUploads && (!pendingTextureUploads.empty() || frame.geometryBytes);
        collectStaging();
        bool measureTransfers = trace;
#ifdef GAMS_QA_TRACE
        measureTransfers |= QaPaint::current!=nullptr;
#endif
        const auto prepared = measureTransfers ? clock.nsecsElapsed() : 0;
        const bool worldStaged = mode==WalkGpu::BrushPass::Upload && !models.wire &&
                                 wallPages.empty() && stageWorld(cb,worldData);
        const bool staged = worldStaged || stageImages(cb,!present);
        auto* upload = rhi->nextResourceUpdateBatch();
        for (auto* tex : pendingTextureUploads) {
            // Count uploaded images, including each dirty array slice. The
            // number of allocated Vulkan textures is tracked separately.
            int images = 1;
            if (!tex->cells.empty()) {
                std::vector<QRhiTextureUploadEntry> entries;
                for (const auto& [cell,pixelsRgba] : tex->cells) {
                    QRhiTextureSubresourceUploadDescription part(pixelsRgba);
                    part.setDestinationTopLeft({cell%spriteColumns*spriteCell,cell/spriteColumns*spriteCell});
                    entries.emplace_back(0,0,part);
                    frame.textureBytes += pixelsRgba.sizeInBytes();
                }
                QRhiTextureUploadDescription desc;
                images = int(entries.size());
                desc.setEntries(entries.begin(),entries.end());
                upload->uploadTexture(tex->gpu.get(),desc);
                tex->cells.clear();
            } else if (!tex->layers.empty()) {
                std::vector<QRhiTextureUploadEntry> entries;
                for (int i=0; i<int(tex->layers.size()); ++i) {
                    auto& layer = tex->layers[i];
                    if (layer.isEmpty()) continue;
                    frame.textureBytes += layer.size();
                    entries.emplace_back(i,0,QRhiTextureSubresourceUploadDescription(layer));
                    layer.clear();
                }
                QRhiTextureUploadDescription desc;
                images = int(entries.size());
                desc.setEntries(entries.begin(),entries.end());
                upload->uploadTexture(tex->gpu.get(),desc);
            }
            frame.textureBytes += tex->upload.size() + tex->source.sizeInBytes();
            if (!tex->source.isNull() || !tex->upload.isEmpty()) {
                const auto subresource = tex->source.isNull() ? QRhiTextureSubresourceUploadDescription(tex->upload)
                                                              : QRhiTextureSubresourceUploadDescription(tex->source);
                upload->uploadTexture(tex->gpu.get(), QRhiTextureUploadDescription({0, 0, subresource}));
            }
            if (tex->gpu->flags().testFlag(QRhiTexture::MipMapped))
                upload->generateMips(tex->gpu.get());
            textureUploads += images;
            frame.textureUploads += images;
            tex->upload.clear();
            tex->source = {};
            tex->pendingIndex = Texture::submitted;
        }
        pendingTextureUploads.clear();
        const auto imagesQueued = measureTransfers ? clock.nsecsElapsed() : 0;
        if (models.liveTerrain) {
            frame.bufferBytes += terrain->size();
            if (terrainBytes) {
                upload->uploadStaticBuffer(terrain.get(),0,terrainBytes,models.terrainUpload.data());
                frame.geometryBytes += terrainBytes;
            }
        }
        // Streamed buffers have no retained prefix. Only their used range
        // is read, and it is replaced completely after acquiring each frame.
        auto stream = [&](QRhiBuffer* buffer,quint32 bytes,const void* data) {
            if (auto* mapped = buffer->beginFullDynamicBufferUpdateForCurrentFrame()) {
                memcpy(mapped,data,bytes);
                buffer->endFullDynamicBufferUpdateForCurrentFrame();
            } else upload->updateDynamicBuffer(buffer,0,bytes,data);
        };
        if (dotBytes) {
            frame.bufferBytes += guideBuffer->size();
            if (!models.paintDots.empty()) {
                upload->uploadStaticBuffer(guideBuffer.get(),0,quint32(dotBytes),models.paintDots.data());
                frame.modelBytes += dotBytes;
            }
        }
        if (walkFans) {
            stream(wallIndices.get(),wallBytes,models.wallIndices.data());
            frame.geometryBytes += wallBytes;
            frame.bufferBytes += wallIndices->size();
        } else if (models.wire) {
            if (models.indexPatchFirst>=0 && wallBytes)
                upload->uploadStaticBuffer(wallIndices.get(),quint32(models.indexPatchFirst*sizeof(quint32)),wallBytes,models.wallIndices.data());
            if (mode != WalkGpu::BrushPass::Reuse && wallBytes) {
                upload->uploadStaticBuffer(wallIndices.get(),0,wallBytes,models.wallIndices.data());
                frame.geometryBytes += wallBytes;
            }
        }
        if (actorBytes) {
            frame.bufferBytes += actorIndices->size();
            if (actorBytes > keptIndexBytes) {
                upload->updateDynamicBuffer(actorIndices.get(),keptIndexBytes,actorBytes-keptIndexBytes,
                                            models.actorIndices.data()+keptIndexBytes/sizeof(quint32));
                frame.modelBytes += actorBytes-keptIndexBytes;
            }
        }
        constexpr quint32 pageBytes = 256*1024;
        if (mode == WalkGpu::BrushPass::Reuse && models.worldPatchFirst >= 0 && !geometry.empty()) {
            const auto start = quint32(models.worldPatchFirst*(compact ? sizeof(CompactWorldVertex) : sizeof(BrushGpuVertex)));
            const auto bytes = quint32(worldData.size_bytes());
            upload->uploadStaticBuffer(brushBuffer.get(),start,bytes,worldData.data());
            frame.geometryBytes = bytes+(models.indexPatchFirst>=0 ? wallBytes : 0);
            // The next full upload must not compare against a pre-edit digest.
            for (auto i=start/pageBytes; i<wallPages.size() && i<=(start+bytes-1)/pageBytes; ++i)
                wallPages[i].clear();
        } else if (worldStaged) {
            if (tracePresent) qInfo("world transient transfer bytes=%zu",worldData.size_bytes());
        } else if (compact && mode==WalkGpu::BrushPass::Upload) {
            // Native command buffer unavailable. The compact source remains
            // mapped until QRhi has copied it into the resource update batch.
            upload->uploadStaticBuffer(brushBuffer.get(),0,quint32(worldData.size_bytes()),worldData.data());
        } else if (mode == WalkGpu::BrushPass::Upload && !geometry.empty()) {
            const auto bytes = quint32(geometry.size_bytes());
            if (models.wire || bytes <= pageBytes) {
                wallPages.clear();
                upload->uploadStaticBuffer(brushBuffer.get(),0,bytes,geometry.data());
            } else {
                const auto* src = reinterpret_cast<const char*>(geometry.data());
                // Hash immutable pages independently. QRhi updates and the
                // resident page table stay on the renderer thread.
                std::vector<QByteArray> digests((bytes+pageBytes-1)/pageBytes);
                auto hashPage = [&](QByteArray& digest) {
                    const auto pos = quint32(&digest-digests.data())*pageBytes;
                    const auto count = std::min(pageBytes,bytes-pos);
#ifdef Q_OS_WIN
                    // Same SHA-256 as Qt, with the Windows accelerated provider.
                    // CNG only reads the input page despite the mutable pointer.
                    digest.resizeForOverwrite(32);
                    auto* page = reinterpret_cast<PUCHAR>(const_cast<char*>(src+pos));
                    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,page,count,
                                   reinterpret_cast<PUCHAR>(digest.data()),ULONG(digest.size()))>=0)
                        return;
#endif
                    digest = QCryptographicHash::hash(QByteArrayView(src+pos,count),QCryptographicHash::Sha256);
                };
                if (wallPages.empty() && digests.size() >= 16) {
                    // A fresh allocation needs every page. Hash the immutable
                    // source while QRhi takes its copy on the rendering thread.
                    auto hashes = QtConcurrent::map(digests,hashPage);
                    const auto wait = qScopeGuard([&] { hashes.waitForFinished(); });
                    upload->uploadStaticBuffer(brushBuffer.get(),0,bytes,src);
                } else {
                    if (digests.size() >= 16)
                        QtConcurrent::blockingMap(digests,hashPage);
                    else
                        for (auto& digest : digests) hashPage(digest);
                    wallPages.resize(digests.size());
                    frame.geometryBytes = 0;
                    quint32 start = 0;
                    auto flush = [&](quint32 end) {
                        if (start == end) return;
                        upload->uploadStaticBuffer(brushBuffer.get(),start,end-start,src+start);
                        frame.geometryBytes += end-start;
                    };
                    for (quint32 pos=0; pos<bytes; pos+=pageBytes) {
                        const auto count = std::min(pageBytes,bytes-pos);
                        if (wallPages[pos/pageBytes] == digests[pos/pageBytes]) {
                            flush(pos);
                            start = pos+count;
                        }
                    }
                    flush(bytes);
                }
                wallPages.swap(digests);
            }
        } else if (mode != WalkGpu::BrushPass::Reuse && !geometry.empty())
            stream(brushBuffer.get(),quint32(geometry.size_bytes()),geometry.data());
        for (const auto& patch : models.posePatches) {
            if (patch.first >= retained) continue; // A grown buffer gets a full upload.
            const auto offset = quint32(patch.first * sizeof(BrushGpuVertex));
            const auto bytes = quint32((std::min(retained,patch.end)-patch.first) * sizeof(BrushGpuVertex));
            upload->updateDynamicBuffer(actors.get(),offset,bytes,models.vertices.data()+patch.first);
            frame.modelBytes += bytes;
        }
        if (spriteBytes) stream(spriteStream.get(),spriteBytes,models.vertices.data()+spriteBase);
        if (retained < spriteBase) {
            const auto offset = quint32(retained * sizeof(BrushGpuVertex));
            upload->updateDynamicBuffer(actors.get(), offset, quint32(modelBytes) - offset, models.vertices.data() + retained);
        }
        auto uploadBlock = [&](quint32 slot, const CameraBlock& data) {
            upload->updateDynamicBuffer(pages[slot / blocksPerPage].buffer.get(), uniformOffset(slot), sizeof(data), &data);
        };
        if (fillBytes) {
            frame.bufferBytes += wireFill->size();
            if (!models.wireFillUpload.empty()) {
                upload->uploadStaticBuffer(wireFill.get(),0,fillBytes,models.wireFillUpload.data());
                frame.geometryBytes += fillBytes;
            }
            auto fillCamera = camera;
            fillCamera.tint.setY(1.f/3.f);
            uploadBlock(overlaySlot,fillCamera);
        }
        auto wall = camera;
        if (camera.worldSpace) wall.tint.setZ(1);
        if (models.shadeWorld) wall.tint.setW(1);
        if (models.paintMask) wall.tint.setX(2);
        if (models.paintUv.x()>0) {
            // Dense material previews have no picking attachment.
            wall.tint.setY(-1);
            wall.picking = models.paintUv;
        }
        uploadBlock(wallSlot, wall);
        if (models.liveTerrain) {
            auto fixed = camera;
            fixed.worldSpace = 2;
            fixed.tint.setZ(1);
            memcpy(fixed.matrix,models.terrainView.constData(),sizeof(fixed.matrix));
            uploadBlock(terrainSlot,fixed);
        }
        if (camera.worldSpace) {
            wall.tint.setX(models.wire ? 1.f : 2.f/3.f);
            uploadBlock(selectedSlot,wall);
        }
        if (!models.overlays.empty()) {
            auto overlayCamera = camera;
            overlayCamera.worldSpace = 0;
            overlayCamera.tint.setY(blendLayers ? 2 : 1);
            uploadBlock(overlaySlot, overlayCamera);
        }
        if (useInstances) {
            // This dynamic buffer is rewritten in full and used only for instances.
            // Map after frame acquisition so QRhi selects the current in-flight slot.
            const auto bytes = quint32(models.draws.size()*sizeof(Instance));
            char* dst = instanceBuffer->beginFullDynamicBufferUpdateForCurrentFrame();
            const bool mapped = dst!=nullptr;
            if (!mapped) {
                instances.resize(models.draws.size());
                dst = reinterpret_cast<char*>(instances.data());
            }
            for (const auto& draw : models.draws) {
                Instance item;
                memcpy(item.matrix,draw.view.constData(),sizeof(item.matrix));
                item.id = draw.pickingColor;
                item.tint = {draw.selectionTint,0,0,0};
                memcpy(dst,&item,sizeof(item));
                dst += sizeof(item);
            }
            if (mapped) instanceBuffer->endFullDynamicBufferUpdateForCurrentFrame();
            else upload->updateDynamicBuffer(instanceBuffer.get(),0,bytes,instances.data());
            frame.modelBytes += bytes;
        }
        auto block = camera;
        block.worldSpace = 1;
        block.farClip = farClip;
        block.grid = block.uvGrid = 0;
        block.tint.setZ(1);
        // Matrices, tint and IDs already live in the instance stream. Only
        // markers and the non-instanced fallback need individual camera blocks.
        quint32 nextSlot = firstModelSlot;
        if (useInstances) uploadBlock(nextSlot++,block);
        for (size_t i = 0; i < models.draws.size(); i+=runLengths[i]) {
            const auto& draw = models.draws[i];
            if (useInstances && !draw.marker) continue;
            memcpy(block.matrix, draw.view.constData(), sizeof(block.matrix));
            block.picking = draw.pickingColor;
            block.tint.setX(draw.selectionTint);
            uploadBlock(nextSlot++, block);
        }
        if (skyParams.x() > 0) {
            auto skyCamera = camera;
            if (models.shadeWorld) skyCamera.tint.setW(1);
            skyCamera.sky = skyParams;
            uploadBlock(skySlot, skyCamera);
            skyCamera.tint.setX(2.f/3.f);
            uploadBlock(selectedSky,skyCamera);
        }
        const auto buffersQueued = measureTransfers ? clock.nsecsElapsed() : 0;
#ifdef GAMS_QA_TRACE
        if (auto* qa = QaPaint::current) {
            qa->imagesMs = (imagesQueued-prepared)/1.e6;
            qa->buffersMs = (buffersQueued-imagesQueued)/1.e6;
        }
#endif
        // QRhi uses the same clear color on all attachments. Auxiliary planes need zero
        // for empty pixels, but a color-only transfer can clear to the final background.
        const QColor background(28, 34, 41);
        cb->beginPass(single ? display.target.get() : target.get(), colorOnly ? background : QColor(Qt::transparent), {0, 0}, upload);
        const auto passStarted = trace ? clock.nsecsElapsed() : 0;
        bool indexed = false;
        auto bind = [&](QRhiBuffer* buffer, QRhiGraphicsPipeline* pipe, QRhiBuffer* index = nullptr) {
            indexed = index != nullptr;
            ++frame.pipelines;
            cb->setGraphicsPipeline(pipe);
            cb->setViewport({0, 0, float(size.width()), float(size.height())});
            const QRhiCommandBuffer::VertexInput input(buffer, 0);
            cb->setVertexInput(0, 1, &input, index, 0, QRhiCommandBuffer::IndexUInt32);
        };
        bool ok = true;
        // Instanced draws share a single camera block. Resolve each model
        // material once even when different meshes alternate in draw order.
        modelBindings.assign(useInstances ? models.batches.size() : 0,nullptr);
        auto drawBatch = [&](const BrushGpuBatch& batch, quint32 slot, quint32 count = 1, quint32 firstInstance = 0,
                             int modelBatch = -1) {
            auto* resources = modelBatch < 0 ? nullptr : modelBindings[modelBatch];
            if (!resources) {
                resources = material(pages[slot / blocksPerPage], batch.diffuse, batch.light,
                                       !blendLayers && slot == overlaySlot, batch.extra, slot == overlaySlot && batch.extra[0]);
                if (modelBatch >= 0) modelBindings[modelBatch] = resources;
            }
            if (!resources) {
                ok = false;
                return;
            }
            const QRhiCommandBuffer::DynamicOffset dynamicOffset(0, uniformOffset(slot));
            cb->setShaderResources(resources, 1, &dynamicOffset);
            ++frame.draws;
            if (indexed && models.wire) frame.lines += batch.count/2;
            else frame.triangles += batch.sprite ? batch.count*2 : batch.count/3*count;
            frame.modelDraws += slot >= firstModelSlot;
            frame.overlayDraws += slot == overlaySlot;
            if (indexed) cb->drawIndexed(batch.count,count,batch.first,0,firstInstance);
            else if (batch.sprite) cb->draw(6,batch.count,0,batch.first-(spriteBytes ? quint32(spriteBase) : 0));
            else cb->draw(batch.count, count, batch.first, firstInstance);
        };
        auto* lines = single ? display.wire.get() : wire.get();
        auto* front = single ? display.frontOnly.get() : frontOnly.get();
        auto* both = single ? display.twoSided.get() : twoSided.get();
        // The wire mask covers both sides of each selected face. Put all
        // masks underneath the resident edges so even dense selections stay legible.
        if (fillBytes) {
            bind(wireFill.get(),display.wireFill.get());
            drawBatch({white,white,0,models.wireFillCount},overlaySlot);
        } else if (models.wire && overlays) {
            bind(actors.get(),display.wireMask.get());
            drawBatch(models.overlays.front().batch,overlaySlot);
        }
        if (!batches.empty()) {
            QRhiBuffer* current = nullptr;
            for (const auto& batch : batches) {
                auto* buffer = batch.terrain ? terrain.get() : batch.streamed ? actors.get() : brushBuffer.get();
                if (current != buffer) {
                    current = buffer;
                    if (models.wire) bind(buffer,lines,wallIndices.get());
                    else if (batch.terrain)
                        bind(buffer,single ? display.compactTerrain.get() : compactTerrain.get(),wallIndices.get());
                    else if (compact && buffer==brushBuffer.get())
                        bind(buffer,single ? display.compactFront.get() : compactFront.get());
                    else bind(buffer, camera.worldSpace ? front : both,
                              walkFans && !batch.streamed && !models.liveTerrain ? wallIndices.get() : nullptr);
                }
                if (batch.streamed) {
                    frame.geometryBytes += batch.count * sizeof(BrushGpuVertex);
                    frame.modelBytes -= batch.count * sizeof(BrushGpuVertex);
                }
                drawBatch(batch, batch.terrain ? terrainSlot : batch.highlighted ? (batch.sky ? selectedSky : selectedSlot)
                                                   : (batch.sky ? skySlot : wallSlot));
            }
        }
        if (!models.draws.empty()) {
            bool wasGroup = false;
            nextSlot = firstModelSlot + useInstances;
            for (size_t i = 0; i < models.draws.size(); i+=runLengths[i]) {
                const auto& draw = models.draws[i];
                const bool edges = models.wire && !draw.marker;
                const bool useIndices = edges || draw.indexedPose;
                const auto count = runLengths[i];
                const bool group = useInstances && !draw.marker;
                if (group && (!wasGroup || indexed!=useIndices)) {
                    indexed = useIndices;
                    ++frame.pipelines;
                    cb->setGraphicsPipeline(single ? display.instanced.get() : instanced.get());
                    cb->setViewport({0,0,float(size.width()),float(size.height())});
                    const QRhiCommandBuffer::VertexInput inputs[] = {
                        {actors.get(),0},{instanceBuffer.get(),0}};
                    cb->setVertexInput(0,2,inputs,indexed ? actorIndices.get() : nullptr,0,QRhiCommandBuffer::IndexUInt32);
                } else if (!group && (!i || indexed!=useIndices || wasGroup))
                    bind(actors.get(),edges ? lines : both,useIndices ? actorIndices.get() : nullptr);
                wasGroup = group;
                const auto slot = group ? firstModelSlot : nextSlot++;
                for (int b = draw.firstBatch; b < draw.endBatch; ++b)
                    drawBatch(models.batches[b], slot, count, group ? quint32(i) : 0, group ? b : -1);
            }
        }
        // Hardware blending preserves primitive order and depth testing. Merge
        // adjacent spans only, never sort transparent faces by material.
        QRhiGraphicsPipeline* overlayBound = nullptr;
        auto drawOverlay = [&](const BrushGpuBatch& group) {
            auto* pipe = single ? (group.sprite ? display.sprites.get() : display.blend.get())
                                : blendLayers ? (group.sprite ? flatSprites.get() : flatBlend.get())
                                : (group.sprite ? overlaySprites.get() : overlayPipeline.get());
            if (pipe != overlayBound) {
                bind(spriteBytes ? spriteStream.get() : actors.get(),pipe);
                overlayBound = pipe;
            }
            drawBatch(group,overlaySlot);
        };
        if (blendLayers && !models.wire && !models.overlays.empty()) {
            auto group = models.overlays.front().batch;
            for (size_t i = 1; i < models.overlays.size(); ++i) {
                const auto& next = models.overlays[i].batch;
                if (group.sprite == next.sprite && group.first + group.count == next.first && group.diffuse == next.diffuse &&
                    group.light == next.light && group.extra == next.extra) {
                    group.count += next.count;
                } else {
                    drawOverlay(group);
                    group = next;
                }
            }
            drawOverlay(group);
        }
        // Each tile carries the first pass that can read its updated color.
        // Disjoint faces may share a snapshot even with intervening faces. Any
        // pixel overlap imposes the original back-to-front dependency.
        if (!blendLayers && !models.overlays.empty()) {
            constexpr int tile = 32;
            const int columns = (size.width() + tile-1)/tile;
            std::vector<int> nextPass(columns * ((size.height()+tile-1)/tile));
            std::vector<int> heads;
            std::vector<int> links(models.overlays.size());
            for (int i = 0; i < int(models.overlays.size()); ++i) {
                const auto& bounds = models.overlays[i].bounds;
                const int left = bounds.left()/tile, right = bounds.right()/tile;
                const int top = bounds.top()/tile, bottom = bounds.bottom()/tile;
                int layer = 0;
                for (int y = top; y <= bottom; ++y) {
                    const auto* row = nextPass.data()+y*columns;
                    layer = std::max(layer,*std::max_element(row+left,row+right+1));
                }
                for (int y = top; y <= bottom; ++y)
                    std::fill_n(nextPass.data()+y*columns+left,right-left+1,layer+1);
                if (layer == int(heads.size())) heads.push_back(-1);
                links[i] = heads[layer];
                heads[layer] = i;
            }
            for (int head : heads) {
                cb->endPass();
                auto* copies = rhi->nextResourceUpdateBatch();
                for (int i = head; i >= 0; i = links[i]) {
                    const auto& bounds = models.overlays[i].bounds;
                    QRhiTextureCopyDescription copy;
                    copy.setSourceTopLeft(bounds.topLeft());
                    copy.setDestinationTopLeft(bounds.topLeft());
                    copy.setPixelSize(bounds.size());
                    copies->copyTexture(previousColor.get(), color.get(), copy);
                }
                cb->resourceUpdate(copies);
                // PreserveColorContents loads this attachment after copying it.
                // Qt 6.8.1 only requests write access on the layout transition.
                // Make the transition visible to both LOAD and subsequent draws.
                cb->beginExternal();
                const auto* handles = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
                const auto source = color->nativeTexture();
                if (vk && handles && handles->commandBuffer && source.object &&
                    source.layout==VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
                    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                    barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                    barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.image = (VkImage)source.object;
                    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
                    vk->vkCmdPipelineBarrier(handles->commandBuffer,VK_PIPELINE_STAGE_TRANSFER_BIT,
                                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,0,0,nullptr,0,nullptr,1,&barrier);
                    color->setNativeLayout(barrier.newLayout);
                }
                cb->endExternal();
                cb->beginPass(overlayTarget.get(), {}, {0, 0});
                overlayBound = nullptr;
                // This pass contains disjoint screen tiles only. Its linked
                // list runs backwards, so extend a contiguous run to the left.
                auto run = models.overlays[head].batch;
                for (int i=links[head]; i>=0; i=links[i]) {
                    const auto& prev = models.overlays[i].batch;
                    if (prev.sprite == run.sprite && prev.first+prev.count == run.first && prev.diffuse == run.diffuse &&
                        prev.light == run.light && prev.extra == run.extra) {
                        run.first = prev.first;
                        run.count += prev.count;
                    } else {
                        drawOverlay(run);
                        run = prev;
                    }
                }
                drawOverlay(run);
            }
        }
        if (dotBytes) {
            cb->endPass();
            cb->beginPass(guidePass->target.get(),{}, {0,0});
            cb->setGraphicsPipeline(guidePass->pipeline.get());
            cb->setViewport({0,0,float(size.width()),float(size.height())});
            cb->setShaderResources(guidePass->bindings.get());
            const QRhiCommandBuffer::VertexInput input(guideBuffer.get(),0);
            cb->setVertexInput(0,1,&input);
            cb->draw(models.paintDotCount);
            ++frame.draws;
        }
        QRhiReadbackResult rgb, z, id;
        const qsizetype bytes = pixels * 4;
        bool copied = false;
        if (present) {
            cb->endPass();
            // Cached HUD frames still draw the composite but transfer no pixels.
            if (const auto bytesUploaded = presenter.composite(rhi.get(),cb)) {
                ++frame.textureUploads;
                frame.textureBytes += bytesUploaded;
            }
            ++frame.draws;
            ++frame.triangles;
        } else if (colorOnly && !pointIds && ensureTransfer(bytes)) {
            cb->endPass();
            copied = copyColor(cb,size);
            if (!copied) {
                auto* read = rhi->nextResourceUpdateBatch();
                read->readBackTexture(color.get(),&rgb);
                cb->resourceUpdate(read);
            }
        } else {
            auto* read = rhi->nextResourceUpdateBatch();
            read->readBackTexture(color.get(), &rgb);
            if (readDepth) read->readBackTexture(reciprocalDepth.get(), &z);
            if (readIds) read->readBackTexture(ids.get(), &id);
            cb->endPass(read);
        }
        if (timing) {
            // QRhi queues draw/copy commands. Flush them before the closing timestamp.
            cb->beginExternal();
            const auto* handles = static_cast<const QRhiVulkanCommandBufferNativeHandles*>(cb->nativeHandles());
            if (handles && handles->commandBuffer) {
                vk->vkCmdWriteTimestamp(handles->commandBuffer,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,pool,2*query+1);
                submitted[query] = true;
            } else submitted[query] = false;
            cb->endExternal();
        }
        const auto recorded = clock.nsecsElapsed();
        frame.recordMs = recorded/1.e6;
        if (trace)
            qInfo("record textures=%d prepare_us=%lld images_us=%lld buffers_us=%lld pass_us=%lld draws_us=%lld staged=%d models=%d overlays=%d sprite_sets=%zu cached_read=%d",
                  frame.textureUploads, prepared/1000, (imagesQueued-prepared)/1000, (buffersQueued-imagesQueued)/1000,
                  (passStarted-buffersQueued)/1000, (recorded-passStarted)/1000, int(staged),frame.modelDraws,frame.overlayDraws,spriteMaterials.size(),int(copied));
        clock.restart();
        if (present) {
            const auto result = presenter.submit(rhi.get());
            onScreen = result==QRhi::FrameOpSuccess && ok;
            if (onScreen && markerFrame) {
                if (!reuseMarkers) {
                    markerSnapshot.resize(qsizetype(modelBytes));
                    std::memcpy(markerSnapshot.data(),models.vertices.data(),modelBytes);
                }
                markersSubmitted=true;
            }
            if (staged) {
                const auto* h = static_cast<const QRhiVulkanNativeHandles*>(rhi->nativeHandles());
                // endFrame has submitted the copy on this queue. Retire the
                // host buffer on a later render, without waiting for vblank.
                if (!onScreen || !h || !h->gfxQueue ||
                    vk->vkQueueSubmit(h->gfxQueue,0,nullptr,stagingFence) != VK_SUCCESS) {
                    rhi->finish();
                    releaseStaging();
                } else if (worldStaged) retireWorld();
            }
            frame.finishMs = clock.nsecsElapsed()/1.e6;
            if (tracePresent) {
                // Use the same clock as the independent desktop observer.
                // This is CPU return from endFrame, not scan-out or GPU completion.
                double stamp = 0;
#ifdef Q_OS_WIN
                LARGE_INTEGER now{}, frequency{};
                if (QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&frequency))
                    stamp = double(now.QuadPart) / double(frequency.QuadPart);
#endif
                qInfo("present acquire_ns=%lld record_us=%.3f submit_us=%.3f qpc=%.9f",acquireNs,
                      frame.recordMs*1000.-double(acquireNs)/1000.,frame.finishMs*1000.,stamp);
                qInfo("r12gpu slot=%d previous_ms=%.6f geometry=%lld actors=%lld textures=%lld heap=%lld rebuilds=%d pipelines=%d",
                      timing ? query : -1,frame.gpuMs,frame.geometryBytes,frame.modelBytes,
                      frame.textureBytes,frame.heapUsage,frame.rebuilds,frame.pipelines);
            }
            image = {};
            if (!ok || result!=QRhi::FrameOpSwapChainOutOfDate) return onScreen;
            // The submitted color still belongs to this device. Return it to
            // QWidget for this frame while the surface catches up on resize.
            if (rhi->beginOffscreenFrame(&cb)!=QRhi::FrameOpSuccess) return false;
            auto* read = rhi->nextResourceUpdateBatch();
            read->readBackTexture(color.get(),&rgb);
            cb->resourceUpdate(read);
        }
        const auto status = rhi->endOffscreenFrame();
        if (staged && !present) {
            if (status != QRhi::FrameOpSuccess) rhi->finish();
            releaseStaging(); // Successful offscreen frames are synchronous.
        }
        if (copied) {
            if (status != QRhi::FrameOpSuccess || !ok) {
                rhi->finish();
                releaseTransfer();
                return false;
            }
            // A caller retaining a previous frame must see immutable pixels.
            auto& result = transfer.pixels;
            // The widget normally retains only the previous frame. Reuse
            // its predecessor when possible, never overwrite a shared image.
            if (!result.isDetached()) result.swap(transfer.spare);
            if (result.isNull() || !result.isDetached()) result = QImage(size,QImage::Format_RGB32);
            if (result.isNull()) return false;
            memcpy(result.bits(),transfer.mapped,bytes);
            image = result;
            frame.finishMs = clock.nsecsElapsed()/1.e6;
            frame.readbackBytes = readbackBytes = bytes;
            return true;
        }
        if (status != QRhi::FrameOpSuccess || !ok || rgb.data.size() != bytes ||
            (readDepth && z.data.size() != bytes) || (readIds && id.data.size() != bytes))
            return false;
        frame.finishMs = clock.nsecsElapsed()/1.e6;
        frame.readbackBytes = readbackBytes = rgb.data.size() + z.data.size() + id.data.size();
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
            qsizetype i = 0;
#if defined(_M_X64)
            // Picking frames normally have no blended layers. Only zero
            // pixels need a background, so process four BGRA words at once.
            if (!blendLayers) {
                const auto bg = _mm_set1_epi32(int(clear));
                const auto zero = _mm_setzero_si128();
                for (; i+4<=pixels; i+=4) {
                    auto* ptr = reinterpret_cast<__m128i*>(colors+i);
                    const auto src = _mm_loadu_si128(ptr);
                    const auto empty = _mm_cmpeq_epi32(src,zero);
                    _mm_storeu_si128(ptr,_mm_or_si128(src,_mm_and_si128(empty,bg)));
                }
            }
#endif
            for (; i < pixels; ++i) {
                const auto c = colors[i];
                if (!c) colors[i] = clear;
                else if (blendLayers && qAlpha(c)!=255) {
                    // MRT clears all three planes to zero. Composite the
                    // premultiplied layers over the editor background once.
                    const int a = 255-qAlpha(c);
                    auto over = [a](int src,int dst) { return std::min(255,src+(dst*a+127)/255); };
                    colors[i] = qRgb(over(qRed(c),qRed(clear)),over(qGreen(c),qGreen(clear)),over(qBlue(c),qBlue(clear)));
                }
            }
        }
        // BGRA8 already matches RGB32. Keep the readback alive through the last
        // QImage copy, including frames that receive software overlays.
        auto storage = std::make_unique<QByteArray>(std::move(rgb.data));
        QImage pixelsImage(reinterpret_cast<uchar*>(storage->data()), size.width(), size.height(),
                     size.width() * 4, QImage::Format_RGB32,
                     [](void* data) { delete static_cast<QByteArray*>(data); }, storage.get());
        if (pixelsImage.isNull()) return false;
        storage.release();
        image = std::move(pixelsImage);
        return true;
    }
};
} // namespace
std::unique_ptr<BrushBackend> makeVulkanBrushBackend() { return std::make_unique<BrushVulkan>(); }
} // namespace gams
