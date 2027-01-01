#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <memory>
#include <vector>
#include <array>
#include <unordered_map>
#include <functional>

namespace Engivix {

    struct ENG_RENDERER_API ViewportTemporalContext {
        // Camera & Motion Vectors Temporal State
        glm::mat4 PrevViewProj = glm::mat4(1.0f);
        glm::vec2 PrevCameraJitter = glm::vec2(0.0f);
        glm::vec2 CurrentCameraJitter = glm::vec2(0.0f);
        bool HasPrevViewProj = false;
        std::unordered_map<uint64_t, glm::mat4> PrevModelMatrices;
        std::unordered_map<uint64_t, glm::mat4> CurrentModelMatrices;

        // TAA (Temporal Anti-Aliasing) History Resources & Ping-Pong State
        static constexpr uint32_t TAA_HISTORY_COUNT = 2;
        std::array<nvrhi::TextureHandle, TAA_HISTORY_COUNT> TAAHistoryTextures;
        std::array<nvrhi::FramebufferHandle, TAA_HISTORY_COUNT> TAAHistoryFramebuffers;
        std::array<nvrhi::BindingSetHandle, TAA_HISTORY_COUNT> TAABindingSets;
        nvrhi::ITexture* TAACachedColorInput = nullptr;
        nvrhi::ITexture* TAACachedDepthInput = nullptr;
        nvrhi::ITexture* TAACachedVelocityInput = nullptr;
        uint32_t TAACurrentHistoryIndex = 0;
        uint32_t TAAFrameIndex = 0;
        bool TAAResetHistory = true;

        // Hi-Z Occlusion Culling Depth Pyramid
        static constexpr uint32_t HIZ_MIP_COUNT = 8;
        std::array<nvrhi::TextureHandle, HIZ_MIP_COUNT> HiZMipTextures;
        std::array<nvrhi::BindingSetHandle, HIZ_MIP_COUNT> HiZMipBindingSets;
        nvrhi::ITexture* HiZCachedDepthTexture = nullptr;
        bool HiZInitialized = false;

        // Culling Binding Sets (which bind this viewport's Hi-Z textures)
        nvrhi::BindingSetHandle InstanceCullingBindingSet;
        nvrhi::IBuffer* CachedInstanceBuffer = nullptr;
        nvrhi::BindingSetHandle MeshletCullBindingSet;
        nvrhi::IBuffer* CachedMeshletBuffer = nullptr;

        void ResetTemporalHistory() {
            HasPrevViewProj = false;
            PrevViewProj = glm::mat4(1.0f);
            PrevCameraJitter = glm::vec2(0.0f);
            CurrentCameraJitter = glm::vec2(0.0f);
            PrevModelMatrices.clear();
            CurrentModelMatrices.clear();
            TAAResetHistory = true;
            TAAFrameIndex = 0;
        }

        void DestroyResources() {
            ResetTemporalHistory();
            for (auto& tex : TAAHistoryTextures) tex = nullptr;
            for (auto& fb : TAAHistoryFramebuffers) fb = nullptr;
            for (auto& set : TAABindingSets) set = nullptr;
            TAACachedColorInput = nullptr;
            TAACachedDepthInput = nullptr;
            TAACachedVelocityInput = nullptr;
            TAACurrentHistoryIndex = 0;

            for (auto& tex : HiZMipTextures) tex = nullptr;
            for (auto& set : HiZMipBindingSets) set = nullptr;
            HiZCachedDepthTexture = nullptr;
            HiZInitialized = false;

            InstanceCullingBindingSet = nullptr;
            CachedInstanceBuffer = nullptr;
            MeshletCullBindingSet = nullptr;
            CachedMeshletBuffer = nullptr;
        }
    };

    class ENG_RENDERER_API NVRHIViewport {
    public:
        NVRHIViewport(uint32_t width = 1280, uint32_t height = 720);
        ~NVRHIViewport();

        bool Init(uint32_t width, uint32_t height);
        void Resize(uint32_t width, uint32_t height);

        void Begin(const nvrhi::Color& clearColor = nvrhi::Color(0.10f, 0.12f, 0.15f, 1.0f));
        void End();

        void SetClearDepth(float depth) { m_ClearDepth = depth; }
        float GetClearDepth() const { return m_ClearDepth; }

        nvrhi::IFramebuffer* GetFramebuffer() const { return m_Framebuffer.Get(); }
        nvrhi::ITexture* GetColorTexture() const { return m_ColorTexture.Get(); }
        nvrhi::ITexture* GetDepthTexture() const { return m_DepthTexture.Get(); }

        uint32_t GetWidth() const { return m_Width; }
        uint32_t GetHeight() const { return m_Height; }

        bool IsValid() const { return m_Framebuffer != nullptr; }

        // Temporal context encapsulation
        ViewportTemporalContext& GetTemporalContext() { return m_TemporalContext; }
        const ViewportTemporalContext& GetTemporalContext() const { return m_TemporalContext; }
        void ResetTemporalHistory() { m_TemporalContext.ResetTemporalHistory(); }

        nvrhi::ITexture* GetTAAHistoryTexture(uint32_t idx = 0) const {
            return idx < ViewportTemporalContext::TAA_HISTORY_COUNT ? m_TemporalContext.TAAHistoryTextures[idx].Get() : nullptr;
        }
        nvrhi::ITexture* GetHiZTexture(uint32_t mipLevel = 0) const {
            if (mipLevel < ViewportTemporalContext::HIZ_MIP_COUNT)
                return m_TemporalContext.HiZMipTextures[mipLevel].Get();
            return nullptr;
        }

        // Destruction & resize notification callbacks for external observers (e.g. NVRHISceneRenderer)
        void AddDestroyCallback(void* ownerKey, std::function<void()> cb);
        void RemoveDestroyCallback(void* ownerKey);
        void AddResizeCallback(void* ownerKey, std::function<void(uint32_t, uint32_t)> cb);
        void RemoveResizeCallback(void* ownerKey);

    private:
        void CreateRenderTargets();
        void DestroyRenderTargets();

    private:
        uint32_t m_Width = 1280;
        uint32_t m_Height = 720;

        nvrhi::TextureHandle m_ColorTexture;
        nvrhi::TextureHandle m_DepthTexture;
        nvrhi::FramebufferHandle m_Framebuffer;

        float m_ClearDepth = 0.0f;

        ViewportTemporalContext m_TemporalContext;
        std::vector<std::pair<void*, std::function<void()>>> m_DestroyCallbacks;
        std::vector<std::pair<void*, std::function<void(uint32_t, uint32_t)>>> m_ResizeCallbacks;
    };

}
