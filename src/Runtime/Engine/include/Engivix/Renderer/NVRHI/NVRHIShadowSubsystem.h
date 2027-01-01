#pragma once

#include "Engivix/Renderer/NVRHI/ShadowAtlas.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Engivix {

    class VirtualShadowMap;

    // Owns persistent resources, cache data, and configuration for the NVRHI shadow passes.
    struct NVRHIShadowSubsystem {
        nvrhi::TextureHandle ShadowDepthTexture;
        nvrhi::FramebufferHandle ShadowFramebuffer;
        std::array<nvrhi::FramebufferHandle, 4> ShadowCascadeFramebuffers;
        nvrhi::TextureHandle DefaultShadowTextureArray;
        std::array<glm::mat4, 4> CascadeLightSpaceMatrices;
        glm::vec4 CascadeSplits = { 9.86f, 21.67f, 46.21f, 150.0f };
        bool CSMDebugEnabled = false;
        float CSMSplitLambda = 0.75f;
        float CSMBlendRange = 0.15f;
        float CSMMaxDistance = 150.0f;
        nvrhi::SamplerHandle ShadowComparisonSampler;
        // Shared Dynamic 2D Shadow Atlas (Frostbite / Unity HDRP / Doom Eternal standard):
        // Hosts BOTH Point lights (6 tiles each) and Spot lights (1 tile each) in one
        // 4096x4096 D32 texture (64 MB fixed VRAM, zero hardcoded 4- or 8-light cap).
        // Paired with a Static Atlas layer so moving dynamic casters (characters/vehicles)
        // blit the pre-baked static tile via GPU copyTexture and only overlay dynamic draws.
        DynamicShadowAtlas PointShadowAtlas{ DynamicShadowAtlas::DEFAULT_ATLAS_SIZE };
        nvrhi::TextureHandle PointShadowAtlasTexture;
        nvrhi::FramebufferHandle PointShadowAtlasFramebuffer;
        nvrhi::TextureHandle PointShadowAtlasStaticTexture;
        nvrhi::FramebufferHandle PointShadowAtlasStaticFramebuffer;
        nvrhi::BufferHandle PointShadowAtlasRectsBuffer;
        nvrhi::BufferHandle SpotShadowAtlasMatricesBuffer;
        nvrhi::ShaderHandle AtlasDepthClearVS;
        nvrhi::GraphicsPipelineHandle AtlasDepthClearPipeline;
        std::vector<glm::vec4> PointShadowAtlasRects;
        std::vector<glm::mat4> SpotShadowAtlasMatrices;
        struct CasterSnapshot {
            glm::vec4 sphere{ 0.0f }; // xyz: worldCenter, w: worldRadius
            size_t transformHash = 0;
            bool isDynamic = false;
        };
        std::unordered_map<uint64_t, CasterSnapshot> LastCasterSnapshots;
        std::unordered_set<uint64_t> DynamicCasterKeys;
        bool AtlasLayoutDirty = true;
        size_t LastShadowGeometryHash = 0;
        nvrhi::ShaderHandle ShadowVertexShader;
        nvrhi::ShaderHandle ShadowMaskedVertexShader;
        nvrhi::ShaderHandle ShadowMaskedPixelShader;
        nvrhi::BindingLayoutHandle ShadowBindingLayout;
        nvrhi::BindingLayoutHandle ShadowMaskedBindingLayout;
        nvrhi::BindingSetHandle ShadowBindingSet;
        nvrhi::GraphicsPipelineHandle ShadowPipeline;
        nvrhi::GraphicsPipelineHandle ShadowMaskedPipeline;
        nvrhi::BufferHandle ShadowTransformsBuffer;
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> ShadowMaskedBindingSetCache;
        bool VSMEnabled = true;
        std::shared_ptr<VirtualShadowMap> VirtualShadowMapInstance;
        nvrhi::BufferHandle FallbackVSMConstantBuffer;
        nvrhi::BufferHandle FallbackVSMPageTableBuffer;
    };

} // namespace Engivix
