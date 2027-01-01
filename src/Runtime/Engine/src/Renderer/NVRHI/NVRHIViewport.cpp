#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Core/Log.h"
#include <algorithm>

namespace Engivix {

    NVRHIViewport::NVRHIViewport(uint32_t width, uint32_t height)
        : m_Width(width), m_Height(height)
    {
        Init(width, height);
    }

    NVRHIViewport::~NVRHIViewport() {
        for (const auto& [owner, cb] : m_DestroyCallbacks) {
            if (cb) cb();
        }
        m_DestroyCallbacks.clear();
        m_TemporalContext.DestroyResources();
        DestroyRenderTargets();
    }

    bool NVRHIViewport::Init(uint32_t width, uint32_t height) {
        m_Width = std::max(1u, width);
        m_Height = std::max(1u, height);

        CreateRenderTargets();
        return m_Framebuffer != nullptr && m_ColorTexture != nullptr;
    }

    void NVRHIViewport::Resize(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return;
        if (width == m_Width && height == m_Height && m_Framebuffer != nullptr) return;

        if (auto* dev = NVRHIContext::GetDevice()) {
            dev->waitForIdle();
        }

        m_Width = width;
        m_Height = height;

        for (const auto& [owner, cb] : m_ResizeCallbacks) {
            if (cb) cb(m_Width, m_Height);
        }

        DestroyRenderTargets();
        m_TemporalContext.DestroyResources();
        CreateRenderTargets();
    }

    void NVRHIViewport::AddDestroyCallback(void* ownerKey, std::function<void()> cb) {
        RemoveDestroyCallback(ownerKey);
        m_DestroyCallbacks.emplace_back(ownerKey, std::move(cb));
    }

    void NVRHIViewport::RemoveDestroyCallback(void* ownerKey) {
        std::erase_if(m_DestroyCallbacks, [ownerKey](const auto& pair) noexcept {
            return pair.first == ownerKey;
        });
    }

    void NVRHIViewport::AddResizeCallback(void* ownerKey, std::function<void(uint32_t, uint32_t)> cb) {
        RemoveResizeCallback(ownerKey);
        m_ResizeCallbacks.emplace_back(ownerKey, std::move(cb));
    }

    void NVRHIViewport::RemoveResizeCallback(void* ownerKey) {
        std::erase_if(m_ResizeCallbacks, [ownerKey](const auto& pair) noexcept {
            return pair.first == ownerKey;
        });
    }

    void NVRHIViewport::CreateRenderTargets() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev || m_Width == 0 || m_Height == 0) return;

        nvrhi::TextureDesc colorDesc;
        colorDesc.width = m_Width;
        colorDesc.height = m_Height;
        colorDesc.format = nvrhi::Format::RGBA8_UNORM;
        colorDesc.isRenderTarget = true;
        colorDesc.isShaderResource = true;
        colorDesc.initialState = nvrhi::ResourceStates::RenderTarget;
        colorDesc.keepInitialState = true;
        colorDesc.debugName = "NVRHIViewport_ColorTarget";
        m_ColorTexture = dev->createTexture(colorDesc);

        nvrhi::TextureDesc depthDesc;
        depthDesc.width = m_Width;
        depthDesc.height = m_Height;
        depthDesc.format = nvrhi::Format::D24S8;
        depthDesc.isRenderTarget = true;
        depthDesc.isShaderResource = false;
        depthDesc.initialState = nvrhi::ResourceStates::DepthWrite;
        depthDesc.keepInitialState = true;
        depthDesc.debugName = "NVRHIViewport_DepthTarget";
        m_DepthTexture = dev->createTexture(depthDesc);

        if (m_ColorTexture) {
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_ColorTexture);
            if (m_DepthTexture) {
                fbDesc.setDepthAttachment(m_DepthTexture);
            }
            m_Framebuffer = dev->createFramebuffer(fbDesc);
        }
    }

    void NVRHIViewport::DestroyRenderTargets() {
        m_Framebuffer = nullptr;
        m_ColorTexture = nullptr;
        m_DepthTexture = nullptr;
    }

    void NVRHIViewport::Begin(const nvrhi::Color& clearColor) {
        if (!m_Framebuffer || !m_ColorTexture) {
            CreateRenderTargets();
        }

        NVRHIDeviceManager::Get().EnsureCommandListOpen();
        auto cl = NVRHIContext::GetCommandList();
        if (!cl || !m_ColorTexture) return;

        cl->clearTextureFloat(m_ColorTexture.Get(), nvrhi::AllSubresources, clearColor);
        if (m_DepthTexture) {
            cl->clearDepthStencilTexture(m_DepthTexture.Get(), nvrhi::AllSubresources, true, m_ClearDepth, true, 0);
        }
    }

    void NVRHIViewport::End() {
        // Direct NVRHI UI sampling: Keep command list open so Slate NVRHI UI can draw immediately
        // into the backbuffer sampling m_ColorTexture directly. Present() will close & execute at frame end.
    }

}
