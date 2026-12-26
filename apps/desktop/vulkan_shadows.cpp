#include "vulkan_shadows.h"
#include <vulkan/vulkan_raii.hpp>
#include "brush_backend.h"
#include <rhi/qrhi_platform.h>
#include <QFile>
#include <QDebug>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>
#include <vector>
#include <cstring>

namespace gams {
namespace {
namespace vr = vk::raii;
using Usage = vk::BufferUsageFlagBits;
using Memory = vk::MemoryPropertyFlagBits;
static_assert(sizeof(ShadowRay) == 32 && offsetof(ShadowRay, hit) == 28);

struct Buffer {
    vr::DeviceMemory memory{nullptr};
    vr::Buffer buffer{nullptr};
};
struct Acceleration {
    Buffer storage;
    vr::AccelerationStructureKHR structure{nullptr};
};
// Vulkan-Hpp needs an instance dispatcher for the lifetime of the native device.
struct RayInstance {
    std::shared_ptr<QVulkanInstance> viewport;
    vr::Instance handle{nullptr};
    ~RayInstance() { if (viewport) handle.release(); }
};
}

struct VulkanRayDevice {
    vr::Context context;
    RayInstance instance;
    vr::PhysicalDevice adapter{nullptr};
    vr::Device device{nullptr};
    vr::Queue queue{nullptr};
    uint32_t family{}, scratchAlignment{};

    ~VulkanRayDevice() {
        if (instance.viewport && *device) instance.viewport->resetDeviceFunctions(*device);
    }
    bool open();
};

namespace {
class ShadowScene final : public VulkanShadows {
    std::shared_ptr<VulkanRayDevice> runtime;
    const vr::Device& device;
    vr::CommandPool pool{nullptr};
    Acceleration bottom, top;
    vr::DescriptorSetLayout setLayout{nullptr};
    vr::PipelineLayout layout{nullptr};
    vr::Pipeline pipeline{nullptr};
    vr::DescriptorPool descriptorPool{nullptr};
    struct Slot {
        Buffer storage;
        void* mapped{};
        vr::DescriptorSet descriptors{nullptr};
        vr::CommandBuffer command{nullptr};
        vr::Fence done{nullptr};
        uint32_t recorded{};
        bool pending{};
        ~Slot() { if (mapped) storage.memory.unmapMemory(); }
    };
    std::array<Slot,2> slots_;
    size_t head{}, pending{};
    std::vector<bool> skyTriangles;

    Buffer allocate(vk::DeviceSize size, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags flags,
                    vk::MemoryPropertyFlags preferred = {}) {
        Buffer result;
        result.buffer = device.createBuffer({{}, size, usage});
        const auto req = result.buffer.getMemoryRequirements();
        const auto properties = runtime->adapter.getMemoryProperties();
        uint32_t i = properties.memoryTypeCount;
        for (uint32_t j = 0; j < properties.memoryTypeCount; ++j) {
            const auto available = properties.memoryTypes[j].propertyFlags;
            if (!(req.memoryTypeBits & (1u << j)) || (available & flags) != flags) continue;
            if (i == properties.memoryTypeCount) i = j;
            if ((available & preferred) == preferred) {
                i = j;
                break;
            }
        }
        if (i == properties.memoryTypeCount) throw std::runtime_error("No compatible Vulkan memory type");
        vk::MemoryAllocateFlagsInfo address(vk::MemoryAllocateFlagBits::eDeviceAddress);
        vk::MemoryAllocateInfo info(req.size, i);
        if (usage & Usage::eShaderDeviceAddress) info.pNext = &address;
        result.memory = device.allocateMemory(info);
        result.buffer.bindMemory(*result.memory, 0);
        return result;
    }
    Buffer upload(const void* data, size_t bytes) {
        auto buffer = allocate(bytes, Usage::eAccelerationStructureBuildInputReadOnlyKHR | Usage::eShaderDeviceAddress,
                               Memory::eHostVisible | Memory::eHostCoherent);
        std::memcpy(buffer.memory.mapMemory(0, bytes), data, bytes);
        buffer.memory.unmapMemory();
        return buffer;
    }
    vk::DeviceAddress address(const Buffer& buffer) const {
        return device.getBufferAddress({*buffer.buffer});
    }
    template<class Record> void submit(Record record) {
        auto commands = device.allocateCommandBuffers({*pool, vk::CommandBufferLevel::ePrimary, 1});
        auto& cmd = commands.front();
        cmd.begin({vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
        record(cmd);
        cmd.end();
        vk::SubmitInfo info;
        info.setCommandBuffers(*cmd);
        auto done = device.createFence({});
        runtime->queue.submit(info,*done);
        if (device.waitForFences(*done,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("Acceleration structure build incomplete");
    }
    Acceleration build(vk::AccelerationStructureTypeKHR type, const vk::AccelerationStructureGeometryKHR& geometry,
                       uint32_t count) {
        vk::AccelerationStructureBuildGeometryInfoKHR info;
        info.setType(type).setMode(vk::BuildAccelerationStructureModeKHR::eBuild).setGeometries(geometry);
        const auto sizes = device.getAccelerationStructureBuildSizesKHR(vk::AccelerationStructureBuildTypeKHR::eDevice,
                                                                        info, count);
        Acceleration result;
        result.storage = allocate(sizes.accelerationStructureSize, Usage::eAccelerationStructureStorageKHR |
                                  Usage::eShaderDeviceAddress, Memory::eDeviceLocal);
        result.structure = device.createAccelerationStructureKHR({{}, *result.storage.buffer, 0,
                                                                  sizes.accelerationStructureSize, type});
        const auto scratchAlignment = runtime->scratchAlignment;
        auto scratch = allocate(sizes.buildScratchSize + scratchAlignment, Usage::eStorageBuffer | Usage::eShaderDeviceAddress,
                                Memory::eDeviceLocal);
        info.dstAccelerationStructure = *result.structure;
        info.scratchData.deviceAddress = (address(scratch) + scratchAlignment - 1) & ~vk::DeviceAddress(scratchAlignment - 1);
        vk::AccelerationStructureBuildRangeInfoKHR range(count);
        const auto* ranges = &range;
        submit([&](const auto& cmd) {
            cmd.buildAccelerationStructuresKHR(info, ranges);
            const vk::MemoryBarrier ready(vk::AccessFlagBits::eAccelerationStructureWriteKHR,
                                          vk::AccessFlagBits::eAccelerationStructureReadKHR);
            cmd.pipelineBarrier(vk::PipelineStageFlagBits::eAccelerationStructureBuildKHR,
                                vk::PipelineStageFlagBits::eAccelerationStructureBuildKHR |
                                vk::PipelineStageFlagBits::eComputeShader, {}, ready, {}, {});
        });
        return result;
    }
  public:
    explicit ShadowScene(std::shared_ptr<VulkanRayDevice> source)
        : runtime(std::move(source)), device(runtime->device) {}
    bool initialize(const QList<SceneBrush>& brushes) {
        pool = device.createCommandPool({vk::CommandPoolCreateFlagBits::eResetCommandBuffer, runtime->family});
        std::vector<QVector3D> vertices;
        size_t trianglesHint = 0;
        for (const auto& brush : brushes) trianglesHint += brush.faces.size()*2;
        vertices.reserve(trianglesHint*3);
        skyTriangles.reserve(trianglesHint);
        for (const auto& brush : brushes)
            for (const auto& face : brush.faces)
                for (qsizetype i = 2; i < face.vertices.size(); ++i) {
                    vertices.insert(vertices.end(), {face.vertices[0], face.vertices[i-1], face.vertices[i]});
                    skyTriangles.push_back(face.texture.compare("SKY", Qt::CaseInsensitive) == 0);
                }
        if (vertices.empty()) return false;
        auto mesh = upload(vertices.data(), vertices.size() * sizeof(QVector3D));
        vk::AccelerationStructureGeometryTrianglesDataKHR triangles;
        triangles.setVertexFormat(vk::Format::eR32G32B32Sfloat).setVertexStride(sizeof(QVector3D))
                 .setVertexData(address(mesh)).setMaxVertex(uint32_t(vertices.size()-1)).setIndexType(vk::IndexType::eNoneKHR);
        vk::AccelerationStructureGeometryKHR geometry;
        geometry.setGeometryType(vk::GeometryTypeKHR::eTriangles).setFlags(vk::GeometryFlagBitsKHR::eOpaque);
        geometry.geometry.triangles = triangles;
        bottom = build(vk::AccelerationStructureTypeKHR::eBottomLevel, geometry, uint32_t(skyTriangles.size()));
        vk::AccelerationStructureInstanceKHR item;
        for (int i = 0; i < 3; ++i) item.transform.matrix[i][i] = 1;
        item.mask = 255;
        item.accelerationStructureReference = device.getAccelerationStructureAddressKHR({*bottom.structure});
        auto instances = upload(&item, sizeof(item));
        geometry.setGeometryType(vk::GeometryTypeKHR::eInstances);
        geometry.geometry.instances = vk::AccelerationStructureGeometryInstancesDataKHR(false, address(instances));
        top = build(vk::AccelerationStructureTypeKHR::eTopLevel, geometry, 1);

        const auto stage = vk::ShaderStageFlagBits::eCompute;
        const std::array bindings{vk::DescriptorSetLayoutBinding(0, vk::DescriptorType::eAccelerationStructureKHR, 1, stage),
                                  vk::DescriptorSetLayoutBinding(1, vk::DescriptorType::eStorageBuffer, 1, stage)};
        setLayout = device.createDescriptorSetLayout({{}, bindings});
        const vk::PushConstantRange range(stage, 0, sizeof(uint32_t));
        layout = device.createPipelineLayout({{}, *setLayout, range});
        QFile shader(":/shaders/shadow_query.spv");
        if (!shader.open(QIODevice::ReadOnly)) return false;
        const auto bytes = shader.readAll();
        if (bytes.isEmpty() || bytes.size() % 4) return false;
        auto module = device.createShaderModule({{}, size_t(bytes.size()), reinterpret_cast<const uint32_t*>(bytes.constData())});
        pipeline = device.createComputePipeline(nullptr, {{}, {{}, stage, *module, "main"}, *layout});
        const auto count = uint32_t(slots_.size());
        const std::array sizes{vk::DescriptorPoolSize(bindings[0].descriptorType, count),
                               vk::DescriptorPoolSize(bindings[1].descriptorType, count)};
        descriptorPool = device.createDescriptorPool({vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet, count, sizes});
        for (auto& slot : slots_) {
            static_assert(batchCapacity==8192 && sizeof(ShadowRay)==32); // shadow_query.comp
            constexpr auto capacity = batchCapacity * (sizeof(ShadowRay)+sizeof(int));
            slot.storage = allocate(capacity, Usage::eStorageBuffer,
                                    Memory::eHostVisible | Memory::eHostCoherent, Memory::eHostCached);
            slot.mapped = slot.storage.memory.mapMemory(0,capacity);
            slot.command = std::move(device.allocateCommandBuffers({*pool, vk::CommandBufferLevel::ePrimary, 1}).front());
            slot.done = device.createFence({});
            slot.descriptors = std::move(device.allocateDescriptorSets({*descriptorPool, *setLayout}).front());
            vk::WriteDescriptorSetAccelerationStructureKHR sceneBinding(*top.structure);
            vk::DescriptorBufferInfo data(*slot.storage.buffer, 0, VK_WHOLE_SIZE);
            std::array writes{vk::WriteDescriptorSet(*slot.descriptors, 0, 0, 1, bindings[0].descriptorType),
                              vk::WriteDescriptorSet(*slot.descriptors, 1, 0, 1, bindings[1].descriptorType, nullptr, &data)};
            writes[0].pNext = &sceneBinding;
            device.updateDescriptorSets(writes, {});
        }
        return true;
    }
    bool sky(int triangle) const override {
        return triangle >= 0 && size_t(triangle) < skyTriangles.size() && skyTriangles[triangle];
    }
    ~ShadowScene() override {
        for (auto& slot : slots_) {
            if (!slot.pending) continue;
            try { (void)device.waitForFences(*slot.done,true,UINT64_MAX); }
            catch (const std::exception& e) { qWarning() << "Vulkan shadow teardown:" << e.what(); }
        }
    }
    bool enqueue(std::span<const ShadowRay> rays) override {
        if (rays.empty() || rays.size()>batchCapacity || pending==slots_.size()) return false;
        auto& slot = slots_[(head+pending)%slots_.size()];
        std::memcpy(slot.mapped,rays.data(),rays.size_bytes());
        return dispatch(uint32_t(rays.size()),uint32_t((rays.size()+63)/64));
    }
    bool dispatch(uint32_t count,uint32_t groups) {
        auto& slot = slots_[(head+pending)%slots_.size()];
        try {
            auto& cmd = slot.command;
            // Full batches reuse the same executable commands. The coherent
            // storage is rewritten only after the slot's fence is signaled.
            if (count!=slot.recorded) {
                slot.recorded = 0;
                cmd.reset();
                cmd.begin({});
                cmd.bindPipeline(vk::PipelineBindPoint::eCompute, *pipeline);
                cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *layout, 0, *slot.descriptors, {});
                cmd.pushConstants<uint32_t>(*layout, vk::ShaderStageFlagBits::eCompute, 0, count);
                cmd.dispatch(groups,1,1);
                const vk::MemoryBarrier read(vk::AccessFlagBits::eShaderWrite, vk::AccessFlagBits::eHostRead);
                cmd.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader, vk::PipelineStageFlagBits::eHost, {}, read, {}, {});
                cmd.end();
                slot.recorded = count;
            }
            vk::SubmitInfo info;
            info.setCommandBuffers(*cmd);
            device.resetFences(*slot.done);
            runtime->queue.submit(info,*slot.done);
            slot.pending = true;
            ++pending;
            return true;
        } catch (const std::exception& e) {
            qWarning() << "Vulkan shadow submit:" << e.what();
            return false;
        }
    }
    bool shade(std::span<const Point> lights,std::span<const Point> samples,
               std::span<QVector3D> colors) override {
        static_assert(sizeof(Point)==sizeof(ShadowRay));
        if (pending || lights.empty() || lights.size()>1024 || samples.size()!=colors.size()) return false;
        while (!samples.empty()) {
            const auto n=std::min<size_t>(samples.size(),batchCapacity/4);
            auto& slot=slots_[head];
            auto* ptr=static_cast<char*>(slot.mapped);
            std::memcpy(ptr,lights.data(),lights.size_bytes());
            std::memcpy(ptr+lights.size_bytes(),samples.data(),n*sizeof(Point));
            const auto key=0x80000000u | (uint32_t(lights.size())<<16) | uint32_t(n);
            if (!dispatch(key,uint32_t(n))) return false;
            try {
                if (device.waitForFences(*slot.done,true,UINT64_MAX)!=vk::Result::eSuccess) return false;
            } catch (const std::exception& e) {
                qWarning()<<"Vulkan point light readback:"<<e.what();
                return false;
            }
            const auto* out=reinterpret_cast<const float*>(ptr+batchCapacity*sizeof(ShadowRay));
            for (size_t i=0;i<n;++i) colors[i]={out[4*i],out[4*i+1],out[4*i+2]};
            slot.pending=false;
            head=(head+1)%slots_.size();
            --pending;
            samples=samples.subspan(n);
            colors=colors.subspan(n);
        }
        return true;
    }
    bool collect(std::span<ShadowRay> rays) override {
        auto& slot = slots_[head];
        if (!pending || rays.size()!=slot.recorded) return false;
        try {
            if (device.waitForFences(*slot.done,true,UINT64_MAX)!=vk::Result::eSuccess) return false;
            const auto* hits=reinterpret_cast<const int*>(
                static_cast<const char*>(slot.mapped)+batchCapacity*sizeof(ShadowRay));
            for (size_t i=0;i<rays.size();++i) rays[i].hit=hits[i];
            slot.pending = false;
            head = (head+1)%slots_.size();
            --pending;
            return true;
        } catch (const std::exception& e) {
            qWarning() << "Vulkan shadow readback:" << e.what();
            return false;
        }
    }
    bool trace(std::span<ShadowRay> rays) override {
        return rays.empty() || (!pending && enqueue(rays) && collect(rays));
    }
};
}
bool VulkanRayDevice::open() {
    const auto& viewport = instance.viewport;
    if (viewport) {
        // Qt may use a custom Vulkan loader. Only borrow its handles through a compatible dispatcher.
        if (!qEnvironmentVariableIsEmpty("QT_VULKAN_LIB") &&
            reinterpret_cast<PFN_vkGetInstanceProcAddr>(viewport->getInstanceProcAddr("vkGetInstanceProcAddr")) !=
                context.getDispatcher()->vkGetInstanceProcAddr)
            return false;
        instance.handle = vr::Instance(context, viewport->vkInstance());
    } else {
        vk::ApplicationInfo app("GAMS lighting preview", 1, nullptr, 0, VK_API_VERSION_1_2);
        instance.handle = context.createInstance({{}, &app});
    }
    auto devices = instance.handle.enumeratePhysicalDevices();
    // QRhi's default is adapter zero. Keep its configured adapter for rasterization.
    const auto viewportIndex = size_t(std::max(0, qEnvironmentVariableIntValue("QT_VK_PHYSICAL_DEVICE_INDEX")));
    for (size_t i = 0; i < devices.size(); ++i) {
        if (viewport && i != viewportIndex) continue;
        auto& gpu = devices[i];
        const auto props = gpu.getProperties();
        if (props.apiVersion < VK_API_VERSION_1_2 || props.deviceType == vk::PhysicalDeviceType::eCpu) continue;
        const auto supported = gpu.enumerateDeviceExtensionProperties();
        auto supports = [&](const QByteArray& name) {
            return std::any_of(supported.begin(), supported.end(), [&](const auto& ext) {
                return name == ext.extensionName.data();
            });
        };
        QByteArrayList enabled{VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
                               VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
        if (!std::all_of(enabled.cbegin(), enabled.cend(), supports)) continue;
        if (viewport) {
            const auto requested = QRhiVulkanInitParams::preferredExtensionsForImportedDevice()
                                 + qgetenv("QT_VULKAN_DEVICE_EXTENSIONS").split(';');
            for (const auto& ext : requested)
                if (!ext.isEmpty() && supports(ext) && !enabled.contains(ext)) enabled.append(ext);
        }
        if (supports("VK_KHR_portability_subset")) enabled.append("VK_KHR_portability_subset");
        std::vector<const char*> names;
        for (const auto& ext : std::as_const(enabled)) names.push_back(ext.constData());

        auto features = gpu.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceVulkan11Features,
            vk::PhysicalDeviceVulkan12Features, vk::PhysicalDeviceAccelerationStructureFeaturesKHR,
            vk::PhysicalDeviceRayQueryFeaturesKHR>();
        auto& core = features.get<vk::PhysicalDeviceFeatures2>();
        auto& v12 = features.get<vk::PhysicalDeviceVulkan12Features>();
        if (!v12.bufferDeviceAddress || !features.get<vk::PhysicalDeviceRayQueryFeaturesKHR>().rayQuery ||
            !features.get<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>().accelerationStructure) continue;
        const auto families = gpu.getQueueFamilyProperties();
        vk::QueueFlags flags = vk::QueueFlagBits::eCompute;
        if (viewport) flags |= vk::QueueFlagBits::eGraphics;
        const auto it = std::find_if(families.begin(), families.end(), [&](const auto& q) {
            return (q.queueFlags & flags) == flags;
        });
        if (it == families.end()) continue;
        family = uint32_t(it - families.begin());
        const float priority = 1;
        vk::DeviceQueueCreateInfo queues({}, family, 1, &priority);
        vk::PhysicalDeviceRayQueryFeaturesKHR ray(true);
        vk::PhysicalDeviceAccelerationStructureFeaturesKHR accel;
        accel.setAccelerationStructure(true).setPNext(&ray);
        vk::PhysicalDeviceBufferDeviceAddressFeatures addresses;
        addresses.setBufferDeviceAddress(true).setPNext(&accel);
        vk::DeviceCreateInfo create;
        create.setQueueCreateInfos(queues).setPEnabledExtensionNames(names).setPNext(&addresses);
        if (viewport) {
            // QRhi queries the supported core features of an imported device. Enable
            // the same Vulkan 1.0-1.2 features as its native path plus ray queries.
            core.features.robustBufferAccess = false;
            v12.pNext = &accel;
            create.pNext = &core;
        }
        adapter = std::move(gpu);
        device = adapter.createDevice(create);
        queue = device.getQueue(family, 0);
        const auto limits = adapter.getProperties2<vk::PhysicalDeviceProperties2,
                                                   vk::PhysicalDeviceAccelerationStructurePropertiesKHR>();
        scratchAlignment = limits.get<vk::PhysicalDeviceAccelerationStructurePropertiesKHR>().minAccelerationStructureScratchOffsetAlignment;
        return true;
    }
    return false;
}

std::shared_ptr<VulkanRayDevice> createViewportRayDevice(const std::shared_ptr<QVulkanInstance>& instance,
                                                         QRhiVulkanNativeHandles& handles) {
    try {
        auto runtime = std::make_shared<VulkanRayDevice>();
        runtime->instance.viewport = instance;
        if (!runtime->open()) return {};
        handles.physDev = *runtime->adapter;
        handles.dev = *runtime->device;
        handles.gfxQueueFamilyIdx = runtime->family;
        return runtime;
    } catch (const std::exception& e) {
        qWarning() << "Vulkan viewport ray device:" << e.what();
        return {};
    }
}

std::unique_ptr<VulkanShadows> VulkanShadows::create(const QList<SceneBrush>& occluders,
                                                     std::shared_ptr<VulkanRayDevice> device) {
    if (occluders.isEmpty()) return {};
    try {
        if (!device) {
            device = std::make_shared<VulkanRayDevice>();
            if (!device->open()) return {};
        }
        auto result = std::make_unique<ShadowScene>(std::move(device));
        if (result->initialize(occluders)) return result;
    } catch (const std::exception& e) {
        qWarning() << "Vulkan shadow scene:" << e.what();
    }
    return {};
}
}
