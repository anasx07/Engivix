#pragma once

#include "VulkanUITypes.h"
#include <vector>

namespace Engivix::UI {

//-----------------------------------------------------------------------------
// VulkanUIDrawStream - Manages buckets of draw commands and batching logic
//-----------------------------------------------------------------------------
class VulkanUIDrawStream {
public:
    VulkanUIDrawStream() = default;

    /// Clear all command buckets
    void clear();

    /// Append a new command, attempting to merge with the previous one in the same layer
    void addCommand(cwrhi::RhiTexture* texture,
                    const std::vector<VulkanUIVertex>& verts,
                    const std::vector<uint32_t>& inds,
                    const std::vector<VulkanUIVertex>& globalVerts,
                    const std::vector<uint32_t>& globalInds,
                    RenderLayer currentLayer,
                    bool scissorEnabled,
                    const glm::vec4& currentScissorRect,
                    bool clipShapeEnabled,
                    const glm::vec4& clipRect,
                    const CornerSpec& clipCorners,
                    bool useSDF = false,
                    const VkTextEffects* effects = nullptr,
                    bool useAdvanced = false,
                    const VkAdvancedEffects* advEffects = nullptr);

    /// Get buckets for rendering
    const std::vector<VulkanDrawCommand>* getBuckets() const { return m_layerBuckets; }
    
    size_t getCommandCount() const {
        size_t total = 0;
        for (int i = 0; i < static_cast<int>(RenderLayer::COUNT); ++i) {
            total += m_layerBuckets[i].size();
        }
        return total;
    }
    
    // SSBO Data Access
    const std::vector<uint8_t>& getEffectData() const { return m_effectData; }

private:
    std::vector<VulkanDrawCommand> m_layerBuckets[static_cast<int>(RenderLayer::COUNT)];
    std::vector<uint8_t> m_effectData;
};

} // namespace Engivix::UI
