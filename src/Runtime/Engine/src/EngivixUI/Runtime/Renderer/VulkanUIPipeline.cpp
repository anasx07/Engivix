#include "VulkanUIPipeline.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "RHI/Pipeline/RhiShaderModule.h"
#include "RHI/Pipeline/RhiPipelineLayout.h"
#include "RHI/Pipeline/RhiGraphicsPipeline.h"

namespace Engivix::UI {

using namespace cwrhi;

void VulkanUIPipeline::shutdown() {
    m_pipeline.reset();
    m_sdfPipeline.reset();
    m_advancedPipeline.reset();
    m_pipelineLayout.reset();
    
    m_vertShader.reset();
    m_fragShader.reset();
    m_sdfFragShader.reset();
    m_advancedFragShader.reset();
}

bool VulkanUIPipeline::init(
    RhiDevice* device, 
    RhiRenderPass* renderPass, 
    RhiDescriptorSetLayout* descLayout,
    RhiDescriptorSetLayout* emptyLayout,
    cwrhi::SampleCount sampleCount,
    std::string* outError
) {
    m_device = device;

    // 1. Create Pipeline Layout
    PipelineLayoutCreateInfo layoutInfo;
    if (descLayout) {
        layoutInfo.setLayouts.push_back(descLayout->getNative());
        
        // Add layouts for Set 1 (SSBO)
        if (emptyLayout) {
            layoutInfo.setLayouts.push_back(emptyLayout->getNative()); // Set 1
            // layoutInfo.setLayouts.push_back(emptyLayout->getNative()); // Set 2 (Unused)
        }
    }
    
    // Push Constants: Projection (0-63) + GlobalAlpha (64-80) + EffectIndex (80-84)
    PushConstantRange pushRange;
    pushRange.stageFlags = ShaderStage::Vertex | ShaderStage::Fragment;
    pushRange.offset = 0;
    pushRange.size = 128; // Reduced from 256. 80 + 4 aligned.
    layoutInfo.pushConstantRanges.push_back(pushRange);

    auto layoutResult = RhiPipelineLayout::create(m_device, layoutInfo);
    if (!layoutResult) {
        if (outError) *outError = "Failed to create pipeline layout";
        return false;
    }
    m_pipelineLayout = std::move(*layoutResult);

    // 2. Load Shaders
    auto vertRes = RhiShaderModule::loadFromFile(m_device, "assets/shaders/ui.vert.spv", ShaderStage::Vertex);
    if (!vertRes) {
        if (outError) *outError = "Failed to load ui.vert.spv";
        return false;
    }
    m_vertShader = std::move(*vertRes);

    auto fragRes = RhiShaderModule::loadFromFile(m_device, "assets/shaders/ui.frag.spv", ShaderStage::Fragment);
    if (!fragRes) {
        if (outError) *outError = "Failed to load ui.frag.spv";
        return false;
    }
    m_fragShader = std::move(*fragRes);

    // 3. Create Standard Pipeline
    GraphicsPipelineCreateInfo pipeInfo;
    pipeInfo.layout = m_pipelineLayout.get();
    pipeInfo.vertexShader = m_vertShader.get();
    pipeInfo.fragmentShader = m_fragShader.get();
    
    // Vertex Input
    pipeInfo.vertexAttributes.resize(3);
    // Pos
    pipeInfo.vertexAttributes[0].location = 0; // Explicit Location
    pipeInfo.vertexAttributes[0].binding = 0;
    pipeInfo.vertexAttributes[0].format = Format::RG32_FLOAT;
    pipeInfo.vertexAttributes[0].offset = offsetof(VulkanUIVertex, pos);
    // UV
    pipeInfo.vertexAttributes[1].location = 1; // Explicit Location
    pipeInfo.vertexAttributes[1].binding = 0;
    pipeInfo.vertexAttributes[1].format = Format::RG32_FLOAT;
    pipeInfo.vertexAttributes[1].offset = offsetof(VulkanUIVertex, uv);
    // Color
    pipeInfo.vertexAttributes[2].location = 2; // Explicit Location
    pipeInfo.vertexAttributes[2].binding = 0;
    pipeInfo.vertexAttributes[2].format = Format::RGBA32_FLOAT;
    pipeInfo.vertexAttributes[2].offset = offsetof(VulkanUIVertex, color);


    // Actually CWRhi uses a custom struct for bindings usually?
    // Checking RHI usage: pipeInfo.vertexBindings IS a vector of VertexBinding struct.
    pipeInfo.vertexBindings.resize(1);
    pipeInfo.vertexBindings[0].binding = 0;
    pipeInfo.vertexBindings[0].stride = sizeof(VulkanUIVertex);
    pipeInfo.vertexBindings[0].inputRate = VertexInputRate::Vertex;
    
    pipeInfo.renderPass = renderPass;
    pipeInfo.topology = PrimitiveTopology::TriangleList;
    pipeInfo.rasterization = RasterizationState::NoCull();
    pipeInfo.multisample.sampleCount = sampleCount;
    pipeInfo.colorBlendAttachments.push_back(ColorBlendAttachment::AlphaBlend());
    pipeInfo.dynamicStates = DynamicState::Viewport | DynamicState::Scissor;
    pipeInfo.depthStencil.depthTestEnable = false;
    pipeInfo.depthStencil.depthWriteEnable = false;

    auto pipeRes = RhiGraphicsPipeline::create(m_device, pipeInfo);
    if (!pipeRes) {
        if (outError) *outError = "Failed to create standard pipeline";
        return false;
    }
    m_pipeline = std::move(*pipeRes);

    // 4. Create SDF Pipeline
    auto sdfFragRes = RhiShaderModule::loadFromFile(m_device, "assets/shaders/ui_sdf.frag.spv", ShaderStage::Fragment);
    if (sdfFragRes) {
        m_sdfFragShader = std::move(*sdfFragRes);
        pipeInfo.fragmentShader = m_sdfFragShader.get();
        auto sdfRes = RhiGraphicsPipeline::create(m_device, pipeInfo);
        if (sdfRes) m_sdfPipeline = std::move(*sdfRes);
    } else {
        UILogger::warn("VulkanUIPipeline: Failed to load SDF shader");
    }

    // 5. Create Advanced Pipeline
    auto advFragRes = RhiShaderModule::loadFromFile(m_device, "assets/shaders/advanced_ui.frag.spv", ShaderStage::Fragment);
    if (advFragRes) {
        m_advancedFragShader = std::move(*advFragRes);
        pipeInfo.fragmentShader = m_advancedFragShader.get();
        auto advRes = RhiGraphicsPipeline::create(m_device, pipeInfo);
        if (advRes) m_advancedPipeline = std::move(*advRes);
    } else {
        UILogger::warn("VulkanUIPipeline: Failed to load Advanced UI shader");
    }

    return true;
}

bool VulkanUIPipeline::bindPipeline(RhiCommandBuffer* cmd, bool useSDF, bool useAdvanced) {
    RhiGraphicsPipeline* target = m_pipeline.get();
    
    if (useAdvanced && m_advancedPipeline) {
        target = m_advancedPipeline.get();
    } else if (useSDF && m_sdfPipeline) {
        target = m_sdfPipeline.get();
    }
    
    if (m_currentPipeline != target) {
        m_currentPipeline = target;
        cmd->bindGraphicsPipeline(target);
        return true;
    }
    return false;
}

void VulkanUIPipeline::pushGlobalConstants(RhiCommandBuffer* cmd, const glm::mat4& projection, float globalAlpha) {
    // Proj: offset 0, size 64
    cmd->pushConstants(m_pipelineLayout.get(), ShaderStage::Vertex | ShaderStage::Fragment, 0, sizeof(glm::mat4), &projection);
    
    // Alpha: offset 64? (Need to check if previous code used 128)
    // Checking previous log: 
    // sizeof(glm::mat4) is used as offset for alpha. so 64.
    // But flush() used "sizeof(glm::mat4), sizeof(float)".
    cmd->pushConstants(m_pipelineLayout.get(), ShaderStage::Vertex | ShaderStage::Fragment, sizeof(glm::mat4), sizeof(float), &globalAlpha);
}

void VulkanUIPipeline::resetState() {
    m_currentPipeline = nullptr;
}

void VulkanUIPipeline::pushEffects(RhiCommandBuffer* cmd, uint32_t effectIndex) {
    // Offset 80 matches the shader layout (mat4(64) + float(4) + padding -> 80)
    cmd->pushConstants(m_pipelineLayout.get(), ShaderStage::Vertex | ShaderStage::Fragment, 80, sizeof(uint32_t), &effectIndex);
}

} // namespace Engivix::UI




