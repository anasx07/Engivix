#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <array>
#include <memory>
#include <mutex>
#include <cstdint>

namespace Engivix {

    enum class CullPhase : uint32_t {
        Pass1_Early = 0, // Tests against Previous Frame Hi-Z using PrevViewProj
        Pass2_Late  = 1  // Tests against Current Frame Hi-Z using ViewProj
    };

    struct alignas(16) TwoPassCullConstants {
        glm::vec4 FrustumPlanes[6]; // Normalized frustum planes (ax + by + cz + d = 0)
        glm::mat4 ViewProj = glm::mat4(1.0f);
        glm::mat4 PrevViewProj = glm::mat4(1.0f);
        glm::vec4 CameraPosition = glm::vec4(0.0f);   // xyz = pos, w = LODDistanceBias
        glm::vec4 ViewportSize = glm::vec4(1024.0f, 1024.0f, 1.0f / 1024.0f, 1.0f / 1024.0f);
        uint32_t TotalItems = 0;
        uint32_t CullPhase = 0;
        uint32_t HiZMipLevels = 8;
        uint32_t IsReversedZ = 1;
        uint32_t FrustumCullingEnabled = 1;
        uint32_t HiZCullingEnabled = 1;
        uint32_t Pad0 = 0;
        uint32_t Pad1 = 0;
    };

    struct alignas(16) HiZGenerateConstants {
        glm::vec4 SourceSize;
        glm::vec4 DestSize;
        uint32_t IsFirstMip;
        uint32_t MipLevel;
        uint32_t IsReversedZ;
        uint32_t Pad;
    };

    struct GPUOcclusionStats {
        uint32_t TotalInstances = 0;
        uint32_t Pass1Visible = 0;
        uint32_t Pass2Visible = 0;
        uint32_t FrustumCulled = 0;
        uint32_t HiZCulled = 0;
        float OverdrawReductionPercentage = 0.0f;
    };

    // -------------------------------------------------------------------------
    // GPUOcclusionCulling: Nanite-Style Two-Pass GPU Occlusion Culling
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API GPUOcclusionCulling {
    public:
        static constexpr uint32_t HIZ_MIP_COUNT = 8;
        static constexpr uint32_t DEFAULT_MAX_INSTANCES = 65536;
        static constexpr uint32_t DEFAULT_HIZ_WIDTH = 1024;
        static constexpr uint32_t DEFAULT_HIZ_HEIGHT = 1024;

        GPUOcclusionCulling();
        ~GPUOcclusionCulling();

        GPUOcclusionCulling(const GPUOcclusionCulling&) = delete;
        GPUOcclusionCulling& operator=(const GPUOcclusionCulling&) = delete;

        bool Initialize(
            nvrhi::IDevice* device,
            uint32_t maxInstances = DEFAULT_MAX_INSTANCES,
            uint32_t baseWidth = DEFAULT_HIZ_WIDTH,
            uint32_t baseHeight = DEFAULT_HIZ_HEIGHT
        );
        void Shutdown();

        [[nodiscard]] bool IsInitialized() const noexcept { return m_Initialized; }

        // Frame Lifecycle
        void BeginFrame(
            const glm::mat4& viewProj,
            const glm::mat4& prevViewProj,
            const glm::vec3& camPos,
            uint32_t viewportWidth,
            uint32_t viewportHeight,
            bool reversedZ = true
        );

        // Pass 1: Early Occlusion Culling against Previous Frame Hi-Z
        void DispatchCullPass1(
            nvrhi::ICommandList* cl,
            nvrhi::IBuffer* instanceBuffer,
            uint32_t instanceCount
        );

        // Mid-Frame: Build Current Frame Hi-Z Pyramid from Depth Buffer
        void BuildCurrentHiZ(
            nvrhi::ICommandList* cl,
            nvrhi::ITexture* depthTexture
        );

        // Pass 2: Late Occlusion Culling against Current Frame Hi-Z
        void DispatchCullPass2(
            nvrhi::ICommandList* cl,
            nvrhi::IBuffer* instanceBuffer,
            uint32_t instanceCount
        );

        // End Frame: Swap Current & Previous Hi-Z Pyramids for history reprojection
        void EndFrame();

        // GPU Buffers for ExecuteIndirect
        [[nodiscard]] nvrhi::IBuffer* GetIndirectDrawArgsBuffer(CullPhase phase) const noexcept {
            return m_IndirectDrawArgsBuffer[static_cast<size_t>(phase)].Get();
        }

        [[nodiscard]] nvrhi::IBuffer* GetDrawCountBuffer(CullPhase phase) const noexcept {
            return m_DrawCountBuffer[static_cast<size_t>(phase)].Get();
        }

        [[nodiscard]] nvrhi::IBuffer* GetVisibilityMaskBuffer() const noexcept {
            return m_VisibilityMaskBuffer.Get();
        }

        [[nodiscard]] nvrhi::ITexture* GetCurrentHiZTexture(uint32_t mip = 0) const noexcept {
            if (mip >= HIZ_MIP_COUNT) return nullptr;
            return m_HiZMipTextures[m_CurrentHiZIndex][mip].Get();
        }

        [[nodiscard]] nvrhi::ITexture* GetPreviousHiZTexture(uint32_t mip = 0) const noexcept {
            if (mip >= HIZ_MIP_COUNT) return nullptr;
            return m_HiZMipTextures[m_PrevHiZIndex][mip].Get();
        }

        [[nodiscard]] const GPUOcclusionStats& GetStats() const noexcept { return m_Stats; }

        void SetFrustumCullingEnabled(bool enabled) { m_FrustumCullingEnabled = enabled; }
        [[nodiscard]] bool IsFrustumCullingEnabled() const noexcept { return m_FrustumCullingEnabled; }

        void SetHiZCullingEnabled(bool enabled) { m_HiZCullingEnabled = enabled; }
        [[nodiscard]] bool IsHiZCullingEnabled() const noexcept { return m_HiZCullingEnabled; }

        [[nodiscard]] uint32_t GetCurrentHiZIndex() const noexcept { return m_CurrentHiZIndex; }
        [[nodiscard]] uint32_t GetPreviousHiZIndex() const noexcept { return m_PrevHiZIndex; }

    private:
        bool CreateGPUResources();
        bool InitCullingPipeline();
        bool InitHiZPipelines();

        bool m_Initialized = false;
        nvrhi::IDevice* m_Device = nullptr;

        uint32_t m_MaxInstances = DEFAULT_MAX_INSTANCES;
        uint32_t m_BaseWidth = DEFAULT_HIZ_WIDTH;
        uint32_t m_BaseHeight = DEFAULT_HIZ_HEIGHT;
        bool m_FrustumCullingEnabled = true;
        bool m_HiZCullingEnabled = true;
        bool m_ReversedZ = true;

        // Double-buffered Hi-Z Pyramids [HistoryIndex][MipLevel]
        uint32_t m_CurrentHiZIndex = 0;
        uint32_t m_PrevHiZIndex = 1;
        std::array<std::array<nvrhi::TextureHandle, HIZ_MIP_COUNT>, 2> m_HiZMipTextures;
        std::array<std::array<nvrhi::BindingSetHandle, HIZ_MIP_COUNT>, 2> m_HiZMipBindingSets;
        std::array<nvrhi::ITexture*, 2> m_CachedDepthTextures{};

        // Two-Pass Indirect Buffers [0 = Pass 1, 1 = Pass 2]
        std::array<nvrhi::BufferHandle, 2> m_IndirectDrawArgsBuffer;
        std::array<nvrhi::BufferHandle, 2> m_DrawCountBuffer;
        nvrhi::BufferHandle m_VisibilityMaskBuffer;

        // Pipelines & Shaders
        nvrhi::ShaderHandle m_CullCS;
        nvrhi::BindingLayoutHandle m_CullBindingLayout;
        nvrhi::ComputePipelineHandle m_CullPipeline;
        nvrhi::BufferHandle m_CullCB;
        std::array<std::array<nvrhi::BindingSetHandle, 2>, 2> m_CullBindingSets;
        nvrhi::IBuffer* m_CachedCullInstanceBuffer = nullptr;

        nvrhi::ShaderHandle m_HiZDownsampleCS;
        nvrhi::BindingLayoutHandle m_HiZBindingLayout;
        nvrhi::ComputePipelineHandle m_HiZPipeline;
        nvrhi::BufferHandle m_HiZCB;
        nvrhi::SamplerHandle m_HiZPointSampler;

        TwoPassCullConstants m_CurrentConstants{};
        mutable std::mutex m_Mutex;
        GPUOcclusionStats m_Stats{};
    };

} // namespace Engivix
