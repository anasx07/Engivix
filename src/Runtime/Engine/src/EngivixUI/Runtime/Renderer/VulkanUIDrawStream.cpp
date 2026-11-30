#include "VulkanUIDrawStream.h"

namespace Engivix::UI {

void VulkanUIDrawStream::clear() {
    for (int i = 0; i < static_cast<int>(RenderLayer::COUNT); ++i) {
        m_layerBuckets[i].clear();
    }
    m_effectData.clear();
}

void VulkanUIDrawStream::addCommand(cwrhi::RhiTexture* texture,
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
                                  bool useSDF,
                                  const VkTextEffects* effects,
                                  bool useAdvanced,
                                  const VkAdvancedEffects* advEffects) 
{
    auto& bucket = m_layerBuckets[static_cast<size_t>(currentLayer)];
    
    // Calculate current start offsets (global size - new chunk size)
    uint32_t currentVStart = static_cast<uint32_t>(globalVerts.size()) - static_cast<uint32_t>(verts.size());
    uint32_t currentIStart = static_cast<uint32_t>(globalInds.size()) - static_cast<uint32_t>(inds.size());

    // Attempt merging with the last command in this layer
    if (!bucket.empty()) {
        auto& lastCmd = bucket.back();

        // Calculate current clip radii for evaluation
        glm::vec4 currentClipRadii = glm::vec4(clipCorners.topLeft.radius, clipCorners.topRight.radius, clipCorners.bottomRight.radius, clipCorners.bottomLeft.radius);

        bool isIndicesContiguous = (currentIStart == lastCmd.indexStart + lastCmd.indexCount);

        bool effectsMatch = true;
        if (useAdvanced) {
            effectsMatch = (lastCmd.advEffects == *advEffects);
        } else if (useSDF) {
            VkTextEffects currentEffects = effects ? *effects : VkTextEffects{};
            effectsMatch = (lastCmd.effects == currentEffects);
        } else {
            // Standard quads: check if clipping state matches
            effectsMatch = (lastCmd.effects.clipEnabled == (clipShapeEnabled ? 1 : 0));
            if (effectsMatch && clipShapeEnabled) {
                effectsMatch = (lastCmd.effects.clipRect == clipRect && lastCmd.effects.clipRadii == currentClipRadii);
            }
        }

        bool canMerge = isIndicesContiguous && 
                        (lastCmd.texture == texture) &&
                        (lastCmd.useSDF == useSDF) &&
                        (lastCmd.useAdvanced == useAdvanced) &&
                        (lastCmd.scissorEnabled == scissorEnabled) &&
                        (!scissorEnabled || lastCmd.scissorRect == currentScissorRect) &&
                        (lastCmd.clipShapeEnabled == clipShapeEnabled) &&
                        effectsMatch;
        
        if (canMerge) {
            lastCmd.indexCount += static_cast<uint32_t>(inds.size());
            lastCmd.vertexCount += static_cast<uint32_t>(verts.size());
            return;
        }
    }

    // Create a new draw command
    VulkanDrawCommand cmd;
    cmd.texture = texture;
    cmd.layer = currentLayer;
    cmd.vertexStart = 0; // Absolute indices: vertexOffset is always 0
    cmd.vertexCount = static_cast<uint32_t>(verts.size()); // Historical, not strictly needed for draw
    cmd.indexStart = currentIStart;
    cmd.indexCount = static_cast<uint32_t>(inds.size());
    cmd.useSDF = useSDF;
    if (useSDF) {
        cmd.effects = effects ? *effects : VkTextEffects{};
    }
    cmd.useAdvanced = useAdvanced;
    if (useAdvanced && advEffects) cmd.advEffects = *advEffects;
    
    cmd.scissorEnabled = scissorEnabled;
    cmd.scissorRect = currentScissorRect;
    
    cmd.clipShapeEnabled = clipShapeEnabled;
    if (clipShapeEnabled) {
        cmd.clipRect = clipRect;
        cmd.clipRadii = glm::vec4(clipCorners.topLeft.radius, clipCorners.topRight.radius, clipCorners.bottomRight.radius, clipCorners.bottomLeft.radius);
        
        // Propagate clipping to effects (to be shared with push constants)
        if (!useAdvanced) {
            cmd.effects.clipEnabled = 1;
            cmd.effects.clipRect = cmd.clipRect;
            cmd.effects.clipRadii = cmd.clipRadii;
        } else {
            cmd.advEffects.clipEnabled = 1;
            cmd.advEffects.clipRect = cmd.clipRect;
            cmd.advEffects.clipRadii = cmd.clipRadii;
        }
    } else {
        // Ensure disabled
        cmd.effects.clipEnabled = 0;
        cmd.advEffects.clipEnabled = 0;
    }

    // SSBO: Serialize Effects
    // -----------------------
    size_t currentOffset = m_effectData.size();
    
    // Use compile-time constant with static_assert verification in VulkanUITypes.h
    // This ensures CPU/GPU layout parity - any struct change will cause compile error
    m_effectData.resize(currentOffset + EFFECT_STRUCT_SIZE);
    uint8_t* dest = m_effectData.data() + currentOffset;
    
    if (cmd.useAdvanced) {
        memcpy(dest, &cmd.advEffects, sizeof(VkAdvancedEffects));
    } else {
        memcpy(dest, &cmd.effects, sizeof(VkTextEffects));
    }
    
    cmd.effectIndex = static_cast<uint32_t>(currentOffset / EFFECT_STRUCT_SIZE);

    bucket.push_back(std::move(cmd));
}

} // namespace Engivix::UI
