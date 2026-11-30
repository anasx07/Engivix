#pragma once

#include "VulkanUITypes.h"
#include <memory>

namespace Engivix::UI {

class VulkanUIPipeline {
public:
    bool init(
        cwrhi::RhiDevice* device, 
        cwrhi::RhiRenderPass* renderPass, 
        cwrhi::RhiDescriptorSetLayout* descLayout,
        cwrhi::RhiDescriptorSetLayout* emptyLayout,
        cwrhi::SampleCount sampleCount,
        std::string* outError
    );
    
    void shutdown();
    void resetState();

    // Bind appropriate pipeline based on draw command flags
    // Returns true if pipeline changed
    bool bindPipeline(cwrhi::RhiCommandBuffer* cmd, bool useSDF, bool useAdvanced);

    // Push global constants (Projection, Alpha)
    void pushGlobalConstants(cwrhi::RhiCommandBuffer* cmd, const glm::mat4& projection, float globalAlpha);

    // Push per-command constants (Effect Index)
    void pushEffects(cwrhi::RhiCommandBuffer* cmd, uint32_t effectIndex);

    cwrhi::RhiPipelineLayout* getLayout() const { return m_pipelineLayout.get(); }

private:
    cwrhi::RhiDevice* m_device = nullptr;

    cwrhi::Handle<cwrhi::RhiShaderModule> m_vertShader;
    cwrhi::Handle<cwrhi::RhiShaderModule> m_fragShader;
    cwrhi::Handle<cwrhi::RhiShaderModule> m_sdfFragShader;
    cwrhi::Handle<cwrhi::RhiShaderModule> m_advancedFragShader;
    
    cwrhi::Handle<cwrhi::RhiPipelineLayout> m_pipelineLayout;
    
    cwrhi::Handle<cwrhi::RhiGraphicsPipeline> m_pipeline;          // Standard
    cwrhi::Handle<cwrhi::RhiGraphicsPipeline> m_sdfPipeline;       // SDF Text
    cwrhi::Handle<cwrhi::RhiGraphicsPipeline> m_advancedPipeline;  // Advanced Shapes

    // State tracking
    cwrhi::RhiGraphicsPipeline* m_currentPipeline = nullptr;
};

} // namespace Engivix::UI
