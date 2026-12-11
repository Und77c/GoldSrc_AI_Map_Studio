#include "vulkan_shadows.h"
#include <vulkan/vulkan_raii.hpp>
#include <QFile>
#include <QDebug>
#include <algorithm>
#include <array>
#include <stdexcept>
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
class ShadowDevice final : public VulkanShadows {
    vr::Context context;
    vr::Instance instance{nullptr};
    vr::PhysicalDevice adapter{nullptr};
    vr::Device device{nullptr};
    vr::Queue queue{nullptr};
    vr::CommandPool pool{nullptr};
    Acceleration bottom, top;
    Buffer queryBuffer;
    vr::DescriptorSetLayout setLayout{nullptr};
    vr::PipelineLayout layout{nullptr};
    vr::Pipeline pipeline{nullptr};
    vr::DescriptorPool descriptorPool{nullptr};
    vr::DescriptorSet descriptors{nullptr};
    std::vector<bool> skyTriangles;
    uint32_t scratchAlignment{};
    static constexpr size_t capacity = 48 * 48;

    Buffer allocate(vk::DeviceSize size, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags flags) {
        Buffer result;
        result.buffer = device.createBuffer({{}, size, usage});
        const auto req = result.buffer.getMemoryRequirements();
        const auto properties = adapter.getMemoryProperties();
        uint32_t i = 0;
        for (; i < properties.memoryTypeCount; ++i)
            if ((req.memoryTypeBits & (1u << i)) && (properties.memoryTypes[i].propertyFlags & flags) == flags) break;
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
        queue.submit(info);
        queue.waitIdle();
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
    bool openDevice() {
        vk::ApplicationInfo app("GAMS lighting preview", 1, nullptr, 0, VK_API_VERSION_1_2);
        instance = context.createInstance({{}, &app});
        const std::array extensions{VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
                                    VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
        for (auto& gpu : instance.enumeratePhysicalDevices()) {
            const auto props = gpu.getProperties();
            if (props.apiVersion < VK_API_VERSION_1_2 || props.deviceType == vk::PhysicalDeviceType::eCpu) continue;
            const auto supported = gpu.enumerateDeviceExtensionProperties();
            if (!std::all_of(extensions.begin(), extensions.end(), [&](const char* name) {
                return std::any_of(supported.begin(), supported.end(), [&](const auto& ext) {
                    return std::strcmp(ext.extensionName, name) == 0;
                });
            })) continue;
            auto features = gpu.getFeatures2<vk::PhysicalDeviceFeatures2, vk::PhysicalDeviceBufferDeviceAddressFeatures,
                vk::PhysicalDeviceAccelerationStructureFeaturesKHR, vk::PhysicalDeviceRayQueryFeaturesKHR>();
            if (!features.get<vk::PhysicalDeviceRayQueryFeaturesKHR>().rayQuery ||
                !features.get<vk::PhysicalDeviceAccelerationStructureFeaturesKHR>().accelerationStructure ||
                !features.get<vk::PhysicalDeviceBufferDeviceAddressFeatures>().bufferDeviceAddress) continue;
            const auto families = gpu.getQueueFamilyProperties();
            const auto it = std::find_if(families.begin(), families.end(), [](const auto& q) {
                return bool(q.queueFlags & vk::QueueFlagBits::eCompute);
            });
            if (it == families.end()) continue;
            const uint32_t family = uint32_t(it - families.begin());
            const float priority = 1;
            vk::DeviceQueueCreateInfo queues({}, family, 1, &priority);
            vk::PhysicalDeviceRayQueryFeaturesKHR ray(true);
            vk::PhysicalDeviceAccelerationStructureFeaturesKHR accel;
            accel.setAccelerationStructure(true).setPNext(&ray);
            vk::PhysicalDeviceBufferDeviceAddressFeatures addresses;
            addresses.setBufferDeviceAddress(true).setPNext(&accel);
            vk::DeviceCreateInfo create;
            create.setQueueCreateInfos(queues).setPEnabledExtensionNames(extensions).setPNext(&addresses);
            adapter = std::move(gpu);
            device = adapter.createDevice(create);
            queue = device.getQueue(family, 0);
            pool = device.createCommandPool({vk::CommandPoolCreateFlagBits::eTransient, family});
            const auto limits = adapter.getProperties2<vk::PhysicalDeviceProperties2,
                                                       vk::PhysicalDeviceAccelerationStructurePropertiesKHR>();
            scratchAlignment = limits.get<vk::PhysicalDeviceAccelerationStructurePropertiesKHR>().minAccelerationStructureScratchOffsetAlignment;
            return true;
        }
        return false;
    }

  public:
    bool initialize(const QList<SceneBrush>& brushes) {
        if (brushes.isEmpty() || !openDevice()) return false;
        std::vector<QVector3D> vertices;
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
        queryBuffer = allocate(capacity * sizeof(ShadowRay), Usage::eStorageBuffer, Memory::eHostVisible | Memory::eHostCoherent);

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
        const std::array sizes{vk::DescriptorPoolSize(bindings[0].descriptorType, 1),
                               vk::DescriptorPoolSize(bindings[1].descriptorType, 1)};
        descriptorPool = device.createDescriptorPool({vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet, 1, sizes});
        descriptors = std::move(device.allocateDescriptorSets({*descriptorPool, *setLayout}).front());
        vk::WriteDescriptorSetAccelerationStructureKHR sceneBinding(*top.structure);
        vk::DescriptorBufferInfo data(*queryBuffer.buffer, 0, VK_WHOLE_SIZE);
        std::array writes{vk::WriteDescriptorSet(*descriptors, 0, 0, 1, bindings[0].descriptorType),
                          vk::WriteDescriptorSet(*descriptors, 1, 0, 1, bindings[1].descriptorType, nullptr, &data)};
        writes[0].pNext = &sceneBinding;
        device.updateDescriptorSets(writes, {});
        return true;
    }
    bool sky(int triangle) const override {
        return triangle >= 0 && size_t(triangle) < skyTriangles.size() && skyTriangles[triangle];
    }
    bool trace(std::span<ShadowRay> rays) override {
        if (rays.empty()) return true;
        if (rays.size() > capacity) return false;
        try {
            const auto count = uint32_t(rays.size());
            std::memcpy(queryBuffer.memory.mapMemory(0, rays.size_bytes()), rays.data(), rays.size_bytes());
            queryBuffer.memory.unmapMemory();
            submit([&](const auto& cmd) {
                cmd.bindPipeline(vk::PipelineBindPoint::eCompute, *pipeline);
                cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, *layout, 0, *descriptors, {});
                cmd.template pushConstants<uint32_t>(*layout, vk::ShaderStageFlagBits::eCompute, 0, count);
                cmd.dispatch((count + 63) / 64, 1, 1);
                const vk::MemoryBarrier read(vk::AccessFlagBits::eShaderWrite, vk::AccessFlagBits::eHostRead);
                cmd.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader, vk::PipelineStageFlagBits::eHost, {}, read, {}, {});
            });
            std::memcpy(rays.data(), queryBuffer.memory.mapMemory(0, rays.size_bytes()), rays.size_bytes());
            queryBuffer.memory.unmapMemory();
            return true;
        } catch (const std::exception& e) {
            qWarning() << "Vulkan shadow queries:" << e.what();
            return false;
        }
    }
};
}
std::unique_ptr<VulkanShadows> VulkanShadows::create(const QList<SceneBrush>& occluders) {
    try {
        auto result = std::make_unique<ShadowDevice>();
        if (result->initialize(occluders)) return result;
    } catch (const std::exception& e) {
        qWarning() << "Vulkan shadow device:" << e.what();
    }
    return {};
}
}
