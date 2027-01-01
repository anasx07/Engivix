#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include <nvrhi/nvrhi.h>
#include <memory>
#include <vector>

namespace Engivix {

    class ENGIVIX_API NVRHIDeviceManager {
    public:
        static NVRHIDeviceManager& Get();

        NVRHIDeviceManager();
        ~NVRHIDeviceManager();

        bool Init(const NVRHIDeviceConfig& config);
        void Shutdown();

        bool IsInitialized() const { return m_Initialized; }

        void BeginFrame();
        void Present();
        void Resize(uint32_t width, uint32_t height);

        nvrhi::IDevice* GetDevice() const { return m_Device.Get(); }
        nvrhi::ICommandList* GetCurrentCommandList() const { return m_CurrentCommandList.Get(); }
        bool IsCommandListOpen() const { return m_CommandListIsOpen; }
        void EnsureCommandListOpen();
        nvrhi::ITexture* GetCurrentBackBuffer() const;
        nvrhi::IFramebuffer* GetCurrentFramebuffer() const;

        NVRHIBackend GetCurrentBackend() const { return m_ActiveBackend; }
        nvrhi::GraphicsAPI GetGraphicsAPI() const;
        const std::string& GetAdapterName() const { return m_AdapterName; }
        uint32_t GetWidth() const { return m_Config.width; }
        uint32_t GetHeight() const { return m_Config.height; }
        bool IsVSync() const { return m_Config.vsync; }
        void SetVSync(bool vsync) { m_Config.vsync = vsync; }

        // Create independent command lists
        nvrhi::CommandListHandle CreateCommandList(const nvrhi::CommandListParameters& params = {}) const;
        void ExecuteCommandList(nvrhi::ICommandList* commandList);

        bool ReadTexturePixels(nvrhi::ITexture* texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth, uint32_t& outHeight);

        void WaitForIdle();
        void RunGarbageCollection();

        using SceneRendererShutdownFn = void(*)();
        static void RegisterSceneRendererShutdownCallback(SceneRendererShutdownFn fn);

    private:
        bool InitD3D11();
        bool InitD3D12();
        bool InitVulkan();

        void CreateBackBuffersD3D11();
        void CreateBackBuffersD3D12();
        bool CreateSwapChainVulkan();
        void DestroySwapChainVulkan();
        void DestroyBackBuffers();

        void* ResolveHWND(void* handle);

    private:
        struct Impl;
        std::unique_ptr<Impl> m_Impl;

        NVRHIDeviceConfig m_Config;
        NVRHIBackend m_ActiveBackend = NVRHIBackend::None;
        bool m_Initialized = false;
        std::string m_AdapterName;

        nvrhi::DeviceHandle m_Device;
        std::vector<nvrhi::CommandListHandle> m_CommandLists;
        nvrhi::CommandListHandle m_CurrentCommandList;
        bool m_CommandListIsOpen = false;
        std::vector<nvrhi::TextureHandle> m_BackBuffers;
        std::vector<nvrhi::FramebufferHandle> m_Framebuffers;
        uint32_t m_CurrentBufferIndex = 0;
    };

}
