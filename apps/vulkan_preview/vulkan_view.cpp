#include "vulkan_view.h"
#include <QFile>
#include <QKeyEvent>
#include <QVulkanFunctions>
#include <QtMath>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <numeric>

namespace gams::vulkan {
namespace {
template <typename T> T info(VkStructureType type) {
    T value{};
    value.sType = type;
    return value;
}
constexpr float initialYaw = -118.f;
} // namespace

class GeometryRenderer final : public QVulkanWindowRenderer {
  public:
    explicit GeometryRenderer(VulkanView& view) : view_(view) {}

    void initResources() override {
        device_ = view_.device();
        vk_ = view_.vulkanInstance()->deviceFunctions(device_);
        auto* instance = view_.vulkanInstance()->functions();
        instance->vkGetPhysicalDeviceMemoryProperties(view_.physicalDevice(), &memory_);
        const auto& gpu = *view_.physicalDeviceProperties();
        view_.gpuName = QString("%1 · 设备支持 Vulkan %2.%3")
                            .arg(QString::fromUtf8(gpu.deviceName))
                            .arg(VK_VERSION_MAJOR(gpu.apiVersion))
                            .arg(VK_VERSION_MINOR(gpu.apiVersion));
        const VkPushConstantRange camera{VK_SHADER_STAGE_VERTEX_BIT, 0, 16 * sizeof(float)};
        auto layout = info<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
        layout.pushConstantRangeCount = 1;
        layout.pPushConstantRanges = &camera;
        check(vk_->vkCreatePipelineLayout(device_, &layout, nullptr, &layout_), "创建相机参数布局");
    }

    void initSwapChainResources() override {
        if (layout_)
            createPipeline();
    }

    void releaseSwapChainResources() override {
        if (pipeline_)
            vk_->vkDestroyPipeline(device_, pipeline_, nullptr);
        pipeline_ = {};
    }

    void releaseResources() override {
        destroy(vertices_);
        uploaded_.reset();
        if (layout_)
            vk_->vkDestroyPipelineLayout(device_, layout_, nullptr);
        layout_ = {};
    }

    void logicalDeviceLost() override { view_.failure = "Vulkan 逻辑设备已丢失。"; }
    void physicalDeviceLost() override { view_.failure = "Vulkan 物理设备已丢失。"; }

    void startNextFrame() override {
        if (pipeline_ && uploaded_ != view_.mesh_) {
            if (uploadFailed_)
                view_.failure.clear();
            if (check(vk_->vkDeviceWaitIdle(device_), "等待旧几何绘制完成")) {
                destroy(vertices_);
                uploaded_ = view_.mesh_;
                if (uploaded_)
                    upload(*uploaded_);
                uploadFailed_ = !view_.failure.isEmpty();
            }
        }

        const auto pixels = view_.swapChainImageSize();
        const auto width = uint32_t(pixels.width()), height = uint32_t(pixels.height());
        const auto cmd = view_.currentCommandBuffer();
        VkClearValue clears[2]{};
        clears[0].color = {{0.075f, 0.10f, 0.13f, 1.0f}};
        clears[1].depthStencil = {1.0f, 0};
        auto pass = info<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
        pass.renderPass = view_.defaultRenderPass();
        pass.framebuffer = view_.currentFramebuffer();
        pass.renderArea.extent = {width, height};
        pass.clearValueCount = 2;
        pass.pClearValues = clears;
        vk_->vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
        const bool draw = pipeline_ && vertices_.buffer && uploaded_ == view_.mesh_ && view_.failure.isEmpty();
        if (draw) {
            const VkViewport viewport{0, 0, float(width), float(height), 0, 1};
            const VkDeviceSize offset = 0;
            const auto matrix = view_.viewProjection(pixels);
            vk_->vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
            vk_->vkCmdSetViewport(cmd, 0, 1, &viewport);
            vk_->vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
            vk_->vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0, 16 * sizeof(float),
                                    matrix.constData());
            vk_->vkCmdBindVertexBuffers(cmd, 0, 1, &vertices_.buffer, &offset);
            vk_->vkCmdDraw(cmd, uint32_t(uploaded_->vertices.size()), 1, 0, 0);
        }
        vk_->vkCmdEndRenderPass(cmd);
        view_.frameReady();
        view_.drewMesh = draw;
        if (draw)
            view_.frameRecorded();
    }

  private:
    struct Buffer { VkBuffer buffer{}; VkDeviceMemory memory{}; };
    VulkanView& view_;
    QVulkanDeviceFunctions* vk_{};
    VkDevice device_{};
    VkPhysicalDeviceMemoryProperties memory_{};
    VkPipelineLayout layout_{};
    VkPipeline pipeline_{};
    Buffer vertices_;
    MeshPtr uploaded_;
    bool uploadFailed_{};

    bool check(VkResult code, const char* step) {
        if (code == VK_SUCCESS)
            return true;
        view_.failure = QString("%1失败（VkResult %2）。").arg(QString::fromUtf8(step)).arg(int(code));
        return false;
    }

    void destroy(Buffer& buffer) {
        if (buffer.buffer)
            vk_->vkDestroyBuffer(device_, buffer.buffer, nullptr);
        if (buffer.memory)
            vk_->vkFreeMemory(device_, buffer.memory, nullptr);
        buffer = {};
    }

    bool createBuffer(Buffer& out, VkDeviceSize bytes, VkBufferUsageFlags usage, VkMemoryPropertyFlags flags) {
        auto buffer = info<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        buffer.size = bytes;
        buffer.usage = usage;
        buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (!check(vk_->vkCreateBuffer(device_, &buffer, nullptr, &out.buffer), "创建顶点缓冲区"))
            return false;
        VkMemoryRequirements required;
        vk_->vkGetBufferMemoryRequirements(device_, out.buffer, &required);
        for (uint32_t i = 0; i < memory_.memoryTypeCount; ++i) {
            if (!(required.memoryTypeBits & (1u << i)) || (memory_.memoryTypes[i].propertyFlags & flags) != flags)
                continue;
            auto allocation = info<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
            allocation.allocationSize = required.size;
            allocation.memoryTypeIndex = i;
            return check(vk_->vkAllocateMemory(device_, &allocation, nullptr, &out.memory), "分配顶点缓冲内存") &&
                   check(vk_->vkBindBufferMemory(device_, out.buffer, out.memory, 0), "绑定顶点缓冲内存");
        }
        view_.failure = "找不到顶点缓冲区要求的 Vulkan 内存类型。";
        return false;
    }

    void upload(const Mesh& mesh) {
        const auto bytes = mesh.vertices.size() * sizeof(Vertex);
        Buffer staging;
        void* mapped = nullptr;
        if (createBuffer(staging, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                         VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) &&
            check(vk_->vkMapMemory(device_, staging.memory, 0, bytes, 0, &mapped), "映射上传缓冲区")) {
            std::memcpy(mapped, mesh.vertices.data(), bytes);
            vk_->vkUnmapMemory(device_, staging.memory);
            if (createBuffer(vertices_, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
                copyVertices(staging.buffer, bytes);
        }
        destroy(staging);
        if (!view_.failure.isEmpty())
            destroy(vertices_);
    }

    void copyVertices(VkBuffer staging, VkDeviceSize bytes) {
        VkCommandBuffer cmd{};
        auto allocation = info<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        allocation.commandPool = view_.graphicsCommandPool();
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = 1;
        if (!check(vk_->vkAllocateCommandBuffers(device_, &allocation, &cmd), "分配上传命令缓冲区"))
            return;
        auto begin = info<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        if (check(vk_->vkBeginCommandBuffer(cmd, &begin), "录制上传命令")) {
            const VkBufferCopy region{0, 0, bytes};
            vk_->vkCmdCopyBuffer(cmd, staging, vertices_.buffer, 1, &region);
            auto barrier = info<VkBufferMemoryBarrier>(VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.buffer = vertices_.buffer;
            barrier.size = bytes;
            vk_->vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                                      0, 0, nullptr, 1, &barrier, 0, nullptr);
            if (check(vk_->vkEndCommandBuffer(cmd), "结束上传命令")) {
                auto submit = info<VkSubmitInfo>(VK_STRUCTURE_TYPE_SUBMIT_INFO);
                submit.commandBufferCount = 1;
                submit.pCommandBuffers = &cmd;
                if (check(vk_->vkQueueSubmit(view_.graphicsQueue(), 1, &submit, {}), "提交几何上传"))
                    check(vk_->vkQueueWaitIdle(view_.graphicsQueue()), "完成几何上传");
            }
        }
        vk_->vkFreeCommandBuffers(device_, allocation.commandPool, 1, &cmd);
    }

    VkShaderModule shader(const QString& path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            view_.failure = "无法读取内置 Vulkan 着色器。";
            return {};
        }
        const auto bytes = file.readAll();
        if (bytes.isEmpty() || bytes.size() % sizeof(uint32_t)) {
            view_.failure = "内置 Vulkan 着色器格式无效。";
            return {};
        }
        std::vector<uint32_t> words(size_t(bytes.size()) / sizeof(uint32_t));
        std::memcpy(words.data(), bytes.constData(), size_t(bytes.size()));
        auto module = info<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        module.codeSize = size_t(bytes.size());
        module.pCode = words.data();
        VkShaderModule result{};
        check(vk_->vkCreateShaderModule(device_, &module, nullptr, &result), "创建着色器");
        return result;
    }

    void createPipeline() {
        const auto vert = shader(":/shaders/geometry.vert.spv");
        const auto frag = shader(":/shaders/geometry.frag.spv");
        if (vert && frag) {
            VkPipelineShaderStageCreateInfo stages[] = {
                {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vert, "main", nullptr},
                {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, frag, "main", nullptr}};
            const VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
            const VkVertexInputAttributeDescription attributes[] = {
                {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
                {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, color)}};
            auto input = info<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
            input.vertexBindingDescriptionCount = 1;
            input.pVertexBindingDescriptions = &binding;
            input.vertexAttributeDescriptionCount = 2;
            input.pVertexAttributeDescriptions = attributes;
            auto assembly = info<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
            assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            auto viewport = info<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
            viewport.viewportCount = viewport.scissorCount = 1;
            auto raster = info<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
            raster.polygonMode = VK_POLYGON_MODE_FILL;
            raster.cullMode = VK_CULL_MODE_NONE;
            raster.lineWidth = 1;
            auto samples = info<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
            samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            auto depth = info<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);
            depth.depthTestEnable = depth.depthWriteEnable = VK_TRUE;
            depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
            VkPipelineColorBlendAttachmentState rgba{};
            rgba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                  VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            auto blend = info<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
            blend.attachmentCount = 1;
            blend.pAttachments = &rgba;
            const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            auto dynamic = info<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
            dynamic.dynamicStateCount = 2;
            dynamic.pDynamicStates = states;
            auto pipeline = info<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
            pipeline.stageCount = 2;
            pipeline.pStages = stages;
            pipeline.pVertexInputState = &input;
            pipeline.pInputAssemblyState = &assembly;
            pipeline.pViewportState = &viewport;
            pipeline.pRasterizationState = &raster;
            pipeline.pMultisampleState = &samples;
            pipeline.pDepthStencilState = &depth;
            pipeline.pColorBlendState = &blend;
            pipeline.pDynamicState = &dynamic;
            pipeline.layout = layout_;
            pipeline.renderPass = view_.defaultRenderPass();
            check(vk_->vkCreateGraphicsPipelines(device_, {}, 1, &pipeline, nullptr, &pipeline_), "创建 Vulkan 绘制管线");
        }
        if (vert)
            vk_->vkDestroyShaderModule(device_, vert, nullptr);
        if (frag)
            vk_->vkDestroyShaderModule(device_, frag, nullptr);
    }
};

QVulkanWindowRenderer* VulkanView::createRenderer() { return new GeometryRenderer(*this); }

void VulkanView::setMesh(MeshPtr mesh) {
    cancelBenchmark();
    mesh_ = std::move(mesh);
    drewMesh = false;
    resetCamera();
}

void VulkanView::resetCamera() {
    if (mesh_) {
        target_ = mesh_->low + (mesh_->high - mesh_->low) * 0.5f;
        radius_ = std::max(1.f, (mesh_->high - mesh_->low).length() * 0.5f);
    }
    distance_ = radius_ * 2.8f;
    yaw_ = initialYaw;
    pitch_ = 32.f;
    requestUpdate();
}

QVector3D VulkanView::eyeOffset() const {
    const float a = qDegreesToRadians(yaw_), b = qDegreesToRadians(pitch_);
    return {std::cos(b) * std::cos(a), std::cos(b) * std::sin(a), std::sin(b)};
}

QMatrix4x4 VulkanView::viewProjection(QSize extent) {
    QMatrix4x4 project, view;
    project.perspective(52.f, float(extent.width()) / extent.height(), std::max(0.1f, radius_ * 0.0001f),
                        std::max(radius_ * 80.f, distance_ * 3.f));
    view.lookAt(target_ + eyeOffset() * distance_, target_, {0, 0, 1});
    return clipCorrectionMatrix() * project * view;
}

void VulkanView::benchmark() {
    if (!drewMesh || timer_.isValid())
        return;
    resetCamera();
    intervals_.clear();
    lastFrameNs_ = 0;
    benchmarkPixels_ = swapChainImageSize();
    timer_.start();
    requestUpdate();
}

void VulkanView::cancelBenchmark() {
    if (!timer_.isValid())
        return;
    timer_.invalidate();
    if (benchmarkFinished)
        benchmarkFinished({});
}

void VulkanView::frameRecorded() {
    if (!timer_.isValid())
        return;
    if (benchmarkPixels_ != swapChainImageSize()) {
        cancelBenchmark();
        return;
    }
    const qint64 now = timer_.nsecsElapsed();
    if (lastFrameNs_ >= 500'000'000)
        intervals_.append(double(now - lastFrameNs_) / 1e6);
    lastFrameNs_ = now;
    yaw_ = initialYaw + float(now / 5.5e9 * 360.0);
    if (now < 5'500'000'000) {
        requestUpdate();
        return;
    }
    timer_.invalidate();
    if (intervals_.isEmpty()) {
        if (benchmarkFinished)
            benchmarkFinished({});
        return;
    }
    std::sort(intervals_.begin(), intervals_.end());
    const double avg = std::accumulate(intervals_.cbegin(), intervals_.cend(), 0.0) / intervals_.size();
    const auto p95 = qsizetype(std::ceil(0.95 * intervals_.size())) - 1;
    if (benchmarkFinished)
        benchmarkFinished({int(intervals_.size()), 1000.0 / avg, intervals_[p95], benchmarkPixels_});
}

void VulkanView::mousePressEvent(QMouseEvent* event) {
    previousMouse_ = event->position();
}

void VulkanView::mouseMoveEvent(QMouseEvent* event) {
    const auto delta = event->position() - previousMouse_;
    previousMouse_ = event->position();
    if (event->buttons().testFlag(Qt::RightButton)) {
        cancelBenchmark();
        yaw_ += float(delta.x()) * 0.35f;
        pitch_ = qBound(-89.f, pitch_ + float(delta.y()) * 0.35f, 89.f);
    } else if (event->buttons().testFlag(Qt::MiddleButton)) {
        cancelBenchmark();
        const auto right = QVector3D::crossProduct(-eyeOffset(), {0, 0, 1}).normalized();
        const auto up = QVector3D::crossProduct(right, -eyeOffset());
        target_ += (-right * float(delta.x()) + up * float(delta.y())) * distance_ / std::max(1, height());
    } else {
        return;
    }
    requestUpdate();
}

void VulkanView::wheelEvent(QWheelEvent* event) {
    cancelBenchmark();
    const float zoom = std::exp(float(-event->angleDelta().y()) / 750.f);
    distance_ = qBound(radius_ * 0.01f, distance_ * zoom, radius_ * 15.f);
    requestUpdate();
}

void VulkanView::keyPressEvent(QKeyEvent* event) {
    QVector3D delta;
    const auto forward = -eyeOffset();
    const auto right = QVector3D::crossProduct(forward, {0, 0, 1}).normalized();
    switch (event->key()) {
    case Qt::Key_W: delta = forward; break;
    case Qt::Key_S: delta = -forward; break;
    case Qt::Key_A: delta = -right; break;
    case Qt::Key_D: delta = right; break;
    case Qt::Key_Q: delta.setZ(-1); break;
    case Qt::Key_E: delta.setZ(1); break;
    default: QVulkanWindow::keyPressEvent(event); return;
    }
    cancelBenchmark();
    target_ += delta * std::clamp(radius_ * 0.025f, 1.f, 48.f) *
               (event->modifiers().testFlag(Qt::ShiftModifier) ? 4.f : 1.f);
    requestUpdate();
}
} // namespace gams::vulkan
