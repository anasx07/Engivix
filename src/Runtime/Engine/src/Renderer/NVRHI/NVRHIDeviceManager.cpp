#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Application.h"

#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <nvrhi/validation.h>
#include <algorithm>
#include <cstring>

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
#include <windows.h>
#include <wrl/client.h>
#include <dxgi1_5.h>
#include <d3d11.h>
#include <nvrhi/d3d11.h>
#include <directx/d3d12.h>
#include <nvrhi/d3d12.h>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#endif

#if defined(_WIN32) && !defined(VK_USE_PLATFORM_WIN32_KHR)
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>
#include <nvrhi/vulkan.h>
VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace Engivix {

    struct NVRHIDeviceManager::Impl {
        struct MessageCallback : public nvrhi::IMessageCallback {
            void message(nvrhi::MessageSeverity severity, const char* messageText) override {
                switch (severity) {
                    case nvrhi::MessageSeverity::Info:
                        ENG_CORE_INFO("[NVRHI] {}", messageText);
                        break;
                    case nvrhi::MessageSeverity::Warning:
                        ENG_CORE_WARN("[NVRHI] {}", messageText);
                        break;
                    case nvrhi::MessageSeverity::Error:
                        ENG_CORE_ERROR("[NVRHI] {}", messageText);
                        break;
                    case nvrhi::MessageSeverity::Fatal:
                        ENG_CORE_FATAL("[NVRHI] {}", messageText);
                        break;
                }
            }
        } messageCallback;

        HWND hwnd = nullptr;

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        // DXGI & D3D11
        Microsoft::WRL::ComPtr<IDXGIFactory2> dxgiFactory2;
        Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
        Microsoft::WRL::ComPtr<ID3D11Device> d3d11Device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> d3d11Context;

        // D3D12
        Microsoft::WRL::ComPtr<IDXGIFactory4> dxgiFactory4;
        Microsoft::WRL::ComPtr<IDXGISwapChain3> swapChain3;
        Microsoft::WRL::ComPtr<ID3D12Device> d3d12Device;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> d3d12CommandQueue;
        Microsoft::WRL::ComPtr<ID3D12Fence> d3d12Fence;
        HANDLE d3d12FenceEvent = nullptr;
        UINT64 d3d12FenceValue = 0;
        std::vector<UINT64> d3d12FrameFenceValues;
        bool d3d12TearingSupported = false;
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> d3d12BackBuffers;
#endif

        // Vulkan
        HMODULE vulkanLoader = nullptr;
        VkInstance vkInstance = VK_NULL_HANDLE;
        VkPhysicalDevice vkPhysicalDevice = VK_NULL_HANDLE;
        VkDevice vkDevice = VK_NULL_HANDLE;
        VkQueue vkGraphicsQueue = VK_NULL_HANDLE;
        int vkGraphicsQueueFamily = -1;
        VkSurfaceKHR vkSurface = VK_NULL_HANDLE;
        VkSwapchainKHR vkSwapchain = VK_NULL_HANDLE;
        nvrhi::Format vkSwapchainFormat = nvrhi::Format::RGBA8_UNORM;
        std::vector<VkImage> vkSwapchainImages;
        std::vector<VkSemaphore> vkImageAvailableSemaphores;
        std::vector<VkSemaphore> vkRenderFinishedSemaphores;
        std::vector<uint64_t> vkFrameSubmissionIDs;
        uint32_t vkFrameSyncIndex = 0;
        bool vkImageAcquired = false;
        nvrhi::vulkan::IDevice* vkNvrhiDevice = nullptr;
    };

    NVRHIDeviceManager& NVRHIDeviceManager::Get() {
        static NVRHIDeviceManager instance;
        return instance;
    }

    NVRHIDeviceManager::NVRHIDeviceManager() = default;

    NVRHIDeviceManager::~NVRHIDeviceManager() {
        Shutdown();
    }

    void* NVRHIDeviceManager::ResolveHWND(void* handle) {
        ENG_CORE_INFO("[NVRHI] ResolveHWND input handle = {}", handle);
        if (!handle) {
            ENG_CORE_ERROR("[NVRHI] ResolveHWND input handle is null!");
            return nullptr;
        }
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        HWND hwnd = reinterpret_cast<HWND>(handle);
        if (IsWindow(hwnd)) {
            ENG_CORE_INFO("[NVRHI] ResolveHWND: handle {} passed IsWindow check directly", handle);
            return handle;
        }
        glfwInit();
        HWND glfwHwnd = glfwGetWin32Window(static_cast<GLFWwindow*>(handle));
        ENG_CORE_INFO("[NVRHI] ResolveHWND: glfwGetWin32Window({}) returned {}", handle, (void*)glfwHwnd);
        if (IsWindow(glfwHwnd)) {
            ENG_CORE_INFO("[NVRHI] ResolveHWND: glfwHwnd {} is valid HWND", (void*)glfwHwnd);
            return glfwHwnd;
        } else {
            ENG_CORE_ERROR("[NVRHI] ResolveHWND: glfwHwnd {} is NOT a valid HWND!", (void*)glfwHwnd);
        }
#endif
        return nullptr;
    }

    bool NVRHIDeviceManager::Init(const NVRHIDeviceConfig& config) {
        if (m_Initialized) return true;

        m_Config = config;
        m_Impl = std::make_unique<Impl>();

        void* nativeWin = config.windowHandle;
        if (!nativeWin && Application::HasInstance()) {
            nativeWin = Application::Get().GetWindowManager().GetNativeHandle();
            if (!nativeWin) {
                nativeWin = Application::Get().GetWindowManager().GetNativeWindow();
            }
        }
        m_Impl->hwnd = static_cast<HWND>(ResolveHWND(nativeWin));
        ENG_CORE_INFO("[NVRHI] Init: config.windowHandle={}, nativeWin={}, resolved HWND={}", config.windowHandle, nativeWin, (void*)m_Impl->hwnd);

        bool success = false;
        if (config.backend == NVRHIBackend::D3D12) {
            success = InitD3D12();
        } else if (config.backend == NVRHIBackend::D3D11) {
            success = InitD3D11();
        } else if (config.backend == NVRHIBackend::Vulkan) {
            success = InitVulkan();
        } else {
            // Auto backend selection: D3D12 -> D3D11 -> Vulkan
            success = InitD3D12();
            if (!success) {
                ENG_CORE_WARN("[NVRHI] Auto: D3D12 failed, attempting D3D11 fallback...");
                success = InitD3D11();
            }
            if (!success) {
                ENG_CORE_WARN("[NVRHI] Auto: D3D11 failed, attempting Vulkan fallback...");
                success = InitVulkan();
            }
        }

        if (!success) {
            ENG_CORE_ERROR("[NVRHI] Failed to initialize any NVRHI graphics backend!");
            Shutdown();
            return false;
        }

        m_Initialized = true;
        return true;
    }

    static NVRHIDeviceManager::SceneRendererShutdownFn s_SceneRendererShutdownFn = nullptr;

    void NVRHIDeviceManager::RegisterSceneRendererShutdownCallback(SceneRendererShutdownFn fn) {
        s_SceneRendererShutdownFn = fn;
    }

    void NVRHIDeviceManager::Shutdown() {
        if (m_Device) {
            m_Device->waitForIdle();
        }
        if (m_CurrentCommandList && m_CommandListIsOpen) {
            m_CurrentCommandList->close();
            m_CommandListIsOpen = false;
        }
        NVRHIPipelineCache::Get().ClearMemoryCache();
        if (s_SceneRendererShutdownFn) {
            s_SceneRendererShutdownFn();
        }

        if (m_Impl && m_Impl->vkDevice && m_Impl->vulkanLoader) {
            DestroySwapChainVulkan();
        }
        if (m_Impl) {
            m_Impl->vkNvrhiDevice = nullptr;
        }

        m_CurrentCommandList.Reset();
        m_CommandLists.clear();
        DestroyBackBuffers();
        m_Device.Reset();

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_Impl) {
            if (m_Impl->d3d12FenceEvent) {
                CloseHandle(m_Impl->d3d12FenceEvent);
                m_Impl->d3d12FenceEvent = nullptr;
            }
            m_Impl->d3d12Fence.Reset();
            m_Impl->d3d12BackBuffers.clear();
            m_Impl->swapChain3.Reset();
            m_Impl->d3d12CommandQueue.Reset();
            m_Impl->d3d12Device.Reset();
            m_Impl->dxgiFactory4.Reset();

            m_Impl->swapChain1.Reset();
            m_Impl->d3d11Context.Reset();
            m_Impl->d3d11Device.Reset();
            m_Impl->dxgiFactory2.Reset();

            if (m_Impl->vkDevice && m_Impl->vulkanLoader) {
                auto pfn_vkDestroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(GetProcAddress(m_Impl->vulkanLoader, "vkDestroyDevice"));
                if (pfn_vkDestroyDevice) pfn_vkDestroyDevice(m_Impl->vkDevice, nullptr);
                m_Impl->vkDevice = VK_NULL_HANDLE;
            }
            if (m_Impl->vkSurface && m_Impl->vkInstance && m_Impl->vulkanLoader) {
                auto pfn_vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetInstanceProcAddr"));
                auto pfn_vkDestroySurfaceKHR = pfn_vkGetInstanceProcAddr
                    ? reinterpret_cast<PFN_vkDestroySurfaceKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkDestroySurfaceKHR"))
                    : nullptr;
                if (pfn_vkDestroySurfaceKHR) pfn_vkDestroySurfaceKHR(m_Impl->vkInstance, m_Impl->vkSurface, nullptr);
                m_Impl->vkSurface = VK_NULL_HANDLE;
            }
            if (m_Impl->vkInstance && m_Impl->vulkanLoader) {
                auto pfn_vkDestroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(GetProcAddress(m_Impl->vulkanLoader, "vkDestroyInstance"));
                if (pfn_vkDestroyInstance) pfn_vkDestroyInstance(m_Impl->vkInstance, nullptr);
                m_Impl->vkInstance = VK_NULL_HANDLE;
            }
            if (m_Impl->vulkanLoader) {
                // Keep vulkan-1.dll module loaded across resets to avoid layer corruption on Windows
                m_Impl->vulkanLoader = nullptr;
            }
        }
#endif

        m_Impl.reset();
        m_ActiveBackend = NVRHIBackend::None;
        m_AdapterName.clear();
        m_Initialized = false;
    }

    void NVRHIDeviceManager::DestroyBackBuffers() {
        m_BackBuffers.clear();
        m_Framebuffers.clear();
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_Impl) {
            m_Impl->d3d12BackBuffers.clear();
        }
#endif
    }

    void NVRHIDeviceManager::CreateBackBuffersD3D11() {
        DestroyBackBuffers();
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (!m_Impl || !m_Impl->swapChain1) return;

        Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
        HRESULT hr = m_Impl->swapChain1->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
        if (FAILED(hr) || !backBuffer) {
            ENG_CORE_ERROR("[NVRHI] Failed to get D3D11 swapchain buffer (0x{:08X})", (uint32_t)hr);
            return;
        }

        nvrhi::TextureDesc desc;
        desc.width = m_Config.width;
        desc.height = m_Config.height;
        desc.format = nvrhi::Format::RGBA8_UNORM;
        desc.debugName = "D3D11_BackBuffer";
        desc.isRenderTarget = true;
        desc.initialState = nvrhi::ResourceStates::Present;
        desc.keepInitialState = true;

        auto tex = m_Device->createHandleForNativeTexture(
            nvrhi::ObjectTypes::D3D11_Resource,
            backBuffer.Get(),
            desc
        );

        if (tex) {
            m_BackBuffers.push_back(tex);
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(tex);
            m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
        }
#endif
    }

    void NVRHIDeviceManager::CreateBackBuffersD3D12() {
        DestroyBackBuffers();
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (!m_Impl || !m_Impl->swapChain3) return;

        m_Impl->d3d12BackBuffers.resize(m_Config.backBufferCount);
        for (uint32_t i = 0; i < m_Config.backBufferCount; ++i) {
            HRESULT hr = m_Impl->swapChain3->GetBuffer(i, IID_PPV_ARGS(&m_Impl->d3d12BackBuffers[i]));
            if (FAILED(hr) || !m_Impl->d3d12BackBuffers[i]) {
                ENG_CORE_ERROR("[NVRHI] Failed to get D3D12 backbuffer index {} (0x{:08X})", i, (uint32_t)hr);
                continue;
            }

            nvrhi::TextureDesc desc;
            desc.width = m_Config.width;
            desc.height = m_Config.height;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.debugName = "D3D12_BackBuffer";
            desc.isRenderTarget = true;
            desc.initialState = nvrhi::ResourceStates::Present;
            desc.keepInitialState = true;

            auto tex = m_Device->createHandleForNativeTexture(
                nvrhi::ObjectTypes::D3D12_Resource,
                m_Impl->d3d12BackBuffers[i].Get(),
                desc
            );

            if (tex) {
                m_BackBuffers.push_back(tex);
                nvrhi::FramebufferDesc fbDesc;
                fbDesc.addColorAttachment(tex);
                m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
            }
        }
#endif
    }

    bool NVRHIDeviceManager::InitD3D11() {
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        UINT createDeviceFlags = 0;
        if (m_Config.enableDebugRuntime) {
            createDeviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
        }

        D3D_FEATURE_LEVEL featureLevels[] = {
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0
        };
        D3D_FEATURE_LEVEL featureLevel;

        HRESULT hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            createDeviceFlags,
            featureLevels,
            static_cast<UINT>(sizeof(featureLevels) / sizeof(featureLevels[0])),
            D3D11_SDK_VERSION,
            &m_Impl->d3d11Device,
            &featureLevel,
            &m_Impl->d3d11Context
        );

        if (FAILED(hr)) {
            hr = D3D11CreateDevice(
                nullptr,
                D3D_DRIVER_TYPE_WARP,
                nullptr,
                createDeviceFlags,
                featureLevels,
                static_cast<UINT>(sizeof(featureLevels) / sizeof(featureLevels[0])),
                D3D11_SDK_VERSION,
                &m_Impl->d3d11Device,
                &featureLevel,
                &m_Impl->d3d11Context
            );
            if (FAILED(hr)) {
                ENG_CORE_ERROR("[NVRHI] D3D11CreateDevice failed with HRESULT 0x{:08X}", (uint32_t)hr);
                return false;
            }
        }

        HWND hwnd = static_cast<HWND>(m_Impl->hwnd);
        if (hwnd) {
            Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
            if (SUCCEEDED(m_Impl->d3d11Device.As(&dxgiDevice))) {
                Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
                if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter))) {
                    adapter->GetParent(IID_PPV_ARGS(&m_Impl->dxgiFactory2));
                }
            }

            if (m_Impl->dxgiFactory2) {
                DXGI_SWAP_CHAIN_DESC1 scDesc{};
                scDesc.Width = m_Config.width;
                scDesc.Height = m_Config.height;
                scDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                scDesc.SampleDesc.Count = 1;
                scDesc.SampleDesc.Quality = 0;
                scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                scDesc.BufferCount = m_Config.backBufferCount;
                scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                scDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

                hr = m_Impl->dxgiFactory2->CreateSwapChainForHwnd(
                    m_Impl->d3d11Device.Get(),
                    hwnd,
                    &scDesc,
                    nullptr,
                    nullptr,
                    &m_Impl->swapChain1
                );

                if (FAILED(hr)) {
                    scDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
                    m_Impl->dxgiFactory2->CreateSwapChainForHwnd(
                        m_Impl->d3d11Device.Get(),
                        hwnd,
                        &scDesc,
                        nullptr,
                        nullptr,
                        &m_Impl->swapChain1
                    );
                }
            }
        }

        nvrhi::d3d11::DeviceDesc nvrhiDesc;
        nvrhiDesc.context = m_Impl->d3d11Context.Get();
        nvrhiDesc.messageCallback = &m_Impl->messageCallback;

        m_Device = nvrhi::d3d11::createDevice(nvrhiDesc);
        if (!m_Device) {
            ENG_CORE_ERROR("[NVRHI] Failed to create NVRHI D3D11 device wrapper");
            return false;
        }

        if (m_Config.enableValidation) {
            m_Device = nvrhi::validation::createValidationLayer(m_Device);
        }

        if (m_Impl->swapChain1) {
            CreateBackBuffersD3D11();
        } else {
            nvrhi::TextureDesc rtDesc;
            rtDesc.width = m_Config.width;
            rtDesc.height = m_Config.height;
            rtDesc.format = nvrhi::Format::RGBA8_UNORM;
            rtDesc.isRenderTarget = true;
            rtDesc.debugName = "HeadlessBackBuffer";
            rtDesc.initialState = nvrhi::ResourceStates::RenderTarget;
            rtDesc.keepInitialState = true;
            auto rt = m_Device->createTexture(rtDesc);
            m_BackBuffers.push_back(rt);

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(rt);
            m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
        }

        nvrhi::CommandListParameters cmdParams;
        cmdParams.enableImmediateExecution = true; // D3D11 requires immediate execution
        m_CurrentCommandList = m_Device->createCommandList(cmdParams);

        m_ActiveBackend = NVRHIBackend::D3D11;
        m_AdapterName.clear();
        if (m_Impl && m_Impl->d3d11Device) {
            Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
            if (SUCCEEDED(m_Impl->d3d11Device.As(&dxgiDevice))) {
                Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
                if (SUCCEEDED(dxgiDevice->GetAdapter(&adapter))) {
                    DXGI_ADAPTER_DESC desc;
                    if (SUCCEEDED(adapter->GetDesc(&desc))) {
                        char narrowBuf[256] = {};
                        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, narrowBuf, sizeof(narrowBuf) - 1, nullptr, nullptr);
                        m_AdapterName = narrowBuf;
                    }
                }
            }
        }
        if (m_AdapterName.empty()) {
            m_AdapterName = "Direct3D 11 Graphics Adapter";
        }
        ENG_CORE_INFO("[NVRHI] Successfully initialized D3D11 backend on '{}' (Validation={})", m_AdapterName, m_Config.enableValidation);
        return true;
#else
        return false;
#endif
    }

    bool NVRHIDeviceManager::InitD3D12() {
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_Config.enableDebugRuntime) {
            Microsoft::WRL::ComPtr<ID3D12Debug> debug;
            if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
                debug->EnableDebugLayer();
                ENG_CORE_INFO("[NVRHI] D3D12 Debug Layer enabled");
            }
        }

        HRESULT hr = D3D12CreateDevice(
            nullptr,
            D3D_FEATURE_LEVEL_11_0,
            IID_PPV_ARGS(&m_Impl->d3d12Device)
        );

        if (FAILED(hr)) {
            ENG_CORE_WARN("[NVRHI] D3D12 hardware creation failed (0x{:08X}), testing WARP...", (uint32_t)hr);
            Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
                Microsoft::WRL::ComPtr<IDXGIAdapter> warpAdapter;
                factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter));
                if (warpAdapter) {
                    hr = D3D12CreateDevice(warpAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&m_Impl->d3d12Device));
                }
            }
            if (FAILED(hr) || !m_Impl->d3d12Device) {
                ENG_CORE_ERROR("[NVRHI] Failed to create D3D12 native device");
                return false;
            }
        }

        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        hr = m_Impl->d3d12Device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_Impl->d3d12CommandQueue));
        if (FAILED(hr)) {
            ENG_CORE_ERROR("[NVRHI] Failed to create D3D12 CommandQueue");
            return false;
        }

        hr = m_Impl->d3d12Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Impl->d3d12Fence));
        if (SUCCEEDED(hr)) {
            m_Impl->d3d12FenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        }

        HWND hwnd = static_cast<HWND>(m_Impl->hwnd);
        ENG_CORE_INFO("[NVRHI] InitD3D12: HWND = {}", (void*)hwnd);
        if (hwnd) {
            UINT dxgiFactoryFlags = 0;
            if (m_Config.enableDebugRuntime) {
                dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
            }
            HRESULT hrFactory = CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&m_Impl->dxgiFactory4));
            if (FAILED(hrFactory) || !m_Impl->dxgiFactory4) {
                Microsoft::WRL::ComPtr<IDXGIFactory1> factory1;
                if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory1))) && factory1) {
                    factory1.As(&m_Impl->dxgiFactory4);
                }
            }

            if (m_Impl->dxgiFactory4) {
                Microsoft::WRL::ComPtr<IDXGIFactory5> factory5;
                if (SUCCEEDED(m_Impl->dxgiFactory4.As(&factory5)) && factory5) {
                    BOOL allowTearing = FALSE;
                    if (SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing)))) {
                        m_Impl->d3d12TearingSupported = (allowTearing == TRUE);
                    }
                }

                DXGI_SWAP_CHAIN_DESC1 scDesc{};
                scDesc.Width = m_Config.width;
                scDesc.Height = m_Config.height;
                scDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                scDesc.SampleDesc.Count = 1;
                scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
                scDesc.BufferCount = m_Config.backBufferCount;
                scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
                if (m_Impl->d3d12TearingSupported) {
                    scDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
                }

                Microsoft::WRL::ComPtr<IDXGISwapChain1> sc1;
                hr = m_Impl->dxgiFactory4->CreateSwapChainForHwnd(
                    m_Impl->d3d12CommandQueue.Get(),
                    hwnd,
                    &scDesc,
                    nullptr,
                    nullptr,
                    &sc1
                );
                if (SUCCEEDED(hr) && sc1) {
                    sc1.As(&m_Impl->swapChain3);
                    m_Impl->d3d12FrameFenceValues.assign(m_Config.backBufferCount, 0);
                    ENG_CORE_INFO("[NVRHI] D3D12 SwapChain created successfully: {}x{}, swapChain3={}, tearing={}",
                        m_Config.width, m_Config.height, (void*)m_Impl->swapChain3.Get(), m_Impl->d3d12TearingSupported);
                } else {
                    ENG_CORE_ERROR("[NVRHI] CreateSwapChainForHwnd failed with HRESULT 0x{:08X}", (uint32_t)hr);
                }
            } else {
                ENG_CORE_ERROR("[NVRHI] Failed to create IDXGIFactory4!");
            }
        } else {
            ENG_CORE_ERROR("[NVRHI] hwnd is null! Cannot create D3D12 swap chain.");
        }

        nvrhi::d3d12::DeviceDesc nvrhiDesc{};
        nvrhiDesc.pDevice = m_Impl->d3d12Device.Get();
        nvrhiDesc.pGraphicsCommandQueue = m_Impl->d3d12CommandQueue.Get();
        nvrhiDesc.errorCB = &m_Impl->messageCallback;
        nvrhiDesc.enableEnhancedBarriers = true;

        m_Device = nvrhi::d3d12::createDevice(nvrhiDesc);
        if (!m_Device) {
            ENG_CORE_ERROR("[NVRHI] Failed to create NVRHI D3D12 device wrapper");
            return false;
        }

        if (m_Config.enableValidation) {
            m_Device = nvrhi::validation::createValidationLayer(m_Device);
        }

        if (m_Impl->swapChain3) {
            CreateBackBuffersD3D12();
            m_CurrentBufferIndex = m_Impl->swapChain3->GetCurrentBackBufferIndex();
        } else {
            nvrhi::TextureDesc rtDesc;
            rtDesc.width = m_Config.width;
            rtDesc.height = m_Config.height;
            rtDesc.format = nvrhi::Format::RGBA8_UNORM;
            rtDesc.isRenderTarget = true;
            rtDesc.debugName = "HeadlessBackBuffer";
            rtDesc.initialState = nvrhi::ResourceStates::RenderTarget;
            rtDesc.keepInitialState = true;
            auto rt = m_Device->createTexture(rtDesc);
            m_BackBuffers.push_back(rt);

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(rt);
            m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
            m_CurrentBufferIndex = 0;
        }

        nvrhi::CommandListParameters cmdParams;
        cmdParams.enableImmediateExecution = false;
        m_CurrentCommandList = m_Device->createCommandList(cmdParams);

        m_ActiveBackend = NVRHIBackend::D3D12;
        m_AdapterName.clear();
        if (m_Impl && m_Impl->d3d12Device) {
            LUID luid = m_Impl->d3d12Device->GetAdapterLuid();
            Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
                Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
                for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
                    DXGI_ADAPTER_DESC1 desc;
                    if (SUCCEEDED(adapter->GetDesc1(&desc))) {
                        if (desc.AdapterLuid.LowPart == luid.LowPart && desc.AdapterLuid.HighPart == luid.HighPart) {
                            char narrowBuf[256] = {};
                            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, narrowBuf, sizeof(narrowBuf) - 1, nullptr, nullptr);
                            m_AdapterName = narrowBuf;
                            break;
                        }
                    }
                }
            }
        }
        if (m_AdapterName.empty()) {
            m_AdapterName = "Direct3D 12 Graphics Adapter";
        }
        ENG_CORE_INFO("[NVRHI] Successfully initialized D3D12 backend on '{}' (Validation={})", m_AdapterName, m_Config.enableValidation);
        return true;
#else
        return false;
#endif
    }

    void NVRHIDeviceManager::DestroySwapChainVulkan() {
#if defined(_WIN32)
        if (!m_Impl || !m_Impl->vulkanLoader || !m_Impl->vkDevice) return;

        auto pfn_vkGetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetDeviceProcAddr"));
        auto pfn_vkDestroySwapchainKHR = pfn_vkGetDeviceProcAddr
            ? reinterpret_cast<PFN_vkDestroySwapchainKHR>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkDestroySwapchainKHR"))
            : nullptr;
        auto pfn_vkDestroySemaphore = reinterpret_cast<PFN_vkDestroySemaphore>(GetProcAddress(m_Impl->vulkanLoader, "vkDestroySemaphore"));
        if (!pfn_vkDestroySemaphore && pfn_vkGetDeviceProcAddr) {
            pfn_vkDestroySemaphore = reinterpret_cast<PFN_vkDestroySemaphore>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkDestroySemaphore"));
        }

        DestroyBackBuffers();
        RunGarbageCollection();

        if (pfn_vkDestroySemaphore) {
            for (VkSemaphore sem : m_Impl->vkImageAvailableSemaphores) {
                if (sem != VK_NULL_HANDLE) pfn_vkDestroySemaphore(m_Impl->vkDevice, sem, nullptr);
            }
            for (VkSemaphore sem : m_Impl->vkRenderFinishedSemaphores) {
                if (sem != VK_NULL_HANDLE) pfn_vkDestroySemaphore(m_Impl->vkDevice, sem, nullptr);
            }
        }
        m_Impl->vkImageAvailableSemaphores.clear();
        m_Impl->vkRenderFinishedSemaphores.clear();
        m_Impl->vkFrameSubmissionIDs.clear();
        m_Impl->vkSwapchainImages.clear();
        m_Impl->vkFrameSyncIndex = 0;
        m_Impl->vkImageAcquired = false;

        if (m_Impl->vkSwapchain != VK_NULL_HANDLE && pfn_vkDestroySwapchainKHR) {
            pfn_vkDestroySwapchainKHR(m_Impl->vkDevice, m_Impl->vkSwapchain, nullptr);
            m_Impl->vkSwapchain = VK_NULL_HANDLE;
        }
#endif
    }

    bool NVRHIDeviceManager::CreateSwapChainVulkan() {
#if defined(_WIN32)
        if (!m_Impl || !m_Impl->vulkanLoader || !m_Impl->vkInstance || !m_Impl->vkPhysicalDevice || !m_Impl->vkDevice || !m_Impl->vkSurface || !m_Device) {
            return false;
        }

        auto pfn_vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetInstanceProcAddr"));
        auto pfn_vkGetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetDeviceProcAddr"));
        if (!pfn_vkGetInstanceProcAddr || !pfn_vkGetDeviceProcAddr) return false;

        auto pfn_GetCaps = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
        auto pfn_GetFormats = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkGetPhysicalDeviceSurfaceFormatsKHR"));
        auto pfn_GetModes = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkGetPhysicalDeviceSurfacePresentModesKHR"));
        auto pfn_CreateSwapchain = reinterpret_cast<PFN_vkCreateSwapchainKHR>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkCreateSwapchainKHR"));
        auto pfn_GetImages = reinterpret_cast<PFN_vkGetSwapchainImagesKHR>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkGetSwapchainImagesKHR"));
        auto pfn_CreateSemaphore = reinterpret_cast<PFN_vkCreateSemaphore>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkCreateSemaphore"));
        if (!pfn_CreateSemaphore) {
            pfn_CreateSemaphore = reinterpret_cast<PFN_vkCreateSemaphore>(GetProcAddress(m_Impl->vulkanLoader, "vkCreateSemaphore"));
        }

        if (!pfn_GetCaps || !pfn_GetFormats || !pfn_GetModes || !pfn_CreateSwapchain || !pfn_GetImages || !pfn_CreateSemaphore) {
            ENG_CORE_ERROR("[NVRHI] Missing Vulkan swapchain entry points.");
            return false;
        }

        DestroySwapChainVulkan();

        VkSurfaceCapabilitiesKHR caps{};
        if (pfn_GetCaps(m_Impl->vkPhysicalDevice, m_Impl->vkSurface, &caps) != VK_SUCCESS) {
            ENG_CORE_ERROR("[NVRHI] vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed.");
            return false;
        }

        VkExtent2D extent = caps.currentExtent;
        if (extent.width == 0xFFFFFFFFu || extent.height == 0xFFFFFFFFu) {
            extent.width = std::clamp(m_Config.width, caps.minImageExtent.width, caps.maxImageExtent.width);
            extent.height = std::clamp(m_Config.height, caps.minImageExtent.height, caps.maxImageExtent.height);
        }
        if (extent.width == 0 || extent.height == 0) {
            return false;
        }
        m_Config.width = extent.width;
        m_Config.height = extent.height;

        uint32_t formatCount = 0;
        pfn_GetFormats(m_Impl->vkPhysicalDevice, m_Impl->vkSurface, &formatCount, nullptr);
        if (formatCount == 0) return false;
        std::vector<VkSurfaceFormatKHR> formats(formatCount);
        pfn_GetFormats(m_Impl->vkPhysicalDevice, m_Impl->vkSurface, &formatCount, formats.data());

        VkSurfaceFormatKHR chosenFormat = formats[0];
        for (const auto& f : formats) {
            if ((f.format == VK_FORMAT_R8G8B8A8_UNORM || f.format == VK_FORMAT_B8G8R8A8_UNORM) &&
                f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                chosenFormat = f;
                if (f.format == VK_FORMAT_B8G8R8A8_UNORM) break;
            }
        }
        m_Impl->vkSwapchainFormat = (chosenFormat.format == VK_FORMAT_B8G8R8A8_UNORM || chosenFormat.format == VK_FORMAT_B8G8R8A8_SRGB)
            ? nvrhi::Format::BGRA8_UNORM
            : nvrhi::Format::RGBA8_UNORM;

        uint32_t modeCount = 0;
        pfn_GetModes(m_Impl->vkPhysicalDevice, m_Impl->vkSurface, &modeCount, nullptr);
        std::vector<VkPresentModeKHR> modes(modeCount);
        if (modeCount > 0) {
            pfn_GetModes(m_Impl->vkPhysicalDevice, m_Impl->vkSurface, &modeCount, modes.data());
        }
        VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
        if (!m_Config.vsync) {
            for (auto m : modes) {
                if (m == VK_PRESENT_MODE_MAILBOX_KHR) { presentMode = m; break; }
                if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) presentMode = m;
            }
        }

        uint32_t imageCount = std::max(caps.minImageCount, std::max(2u, m_Config.backBufferCount));
        if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) {
            imageCount = caps.maxImageCount;
        }

        VkImageUsageFlags imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) imageUsage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;

        VkSwapchainCreateInfoKHR scInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        scInfo.surface = m_Impl->vkSurface;
        scInfo.minImageCount = imageCount;
        scInfo.imageFormat = chosenFormat.format;
        scInfo.imageColorSpace = chosenFormat.colorSpace;
        scInfo.imageExtent = extent;
        scInfo.imageArrayLayers = 1;
        scInfo.imageUsage = imageUsage;
        scInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        scInfo.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
            : caps.currentTransform;
        scInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) {
            if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)
                scInfo.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        }
        scInfo.presentMode = presentMode;
        scInfo.clipped = VK_TRUE;

        if (pfn_CreateSwapchain(m_Impl->vkDevice, &scInfo, nullptr, &m_Impl->vkSwapchain) != VK_SUCCESS || !m_Impl->vkSwapchain) {
            ENG_CORE_ERROR("[NVRHI] vkCreateSwapchainKHR failed.");
            return false;
        }

        uint32_t actualCount = 0;
        pfn_GetImages(m_Impl->vkDevice, m_Impl->vkSwapchain, &actualCount, nullptr);
        m_Impl->vkSwapchainImages.resize(actualCount);
        pfn_GetImages(m_Impl->vkDevice, m_Impl->vkSwapchain, &actualCount, m_Impl->vkSwapchainImages.data());

        for (uint32_t i = 0; i < actualCount; ++i) {
            nvrhi::TextureDesc desc;
            desc.width = extent.width;
            desc.height = extent.height;
            desc.format = m_Impl->vkSwapchainFormat;
            desc.debugName = "Vulkan_SwapChainImage_" + std::to_string(i);
            desc.isRenderTarget = true;
            desc.initialState = nvrhi::ResourceStates::Present;
            desc.keepInitialState = true;

            auto tex = m_Device->createHandleForNativeTexture(
                nvrhi::ObjectTypes::VK_Image,
                nvrhi::Object(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(m_Impl->vkSwapchainImages[i]))),
                desc
            );
            if (tex) {
                m_BackBuffers.push_back(tex);
                nvrhi::FramebufferDesc fbDesc;
                fbDesc.addColorAttachment(tex);
                m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
            }
        }

        const uint32_t framesInFlight = std::max(2u, actualCount);
        m_Impl->vkImageAvailableSemaphores.resize(framesInFlight, VK_NULL_HANDLE);
        m_Impl->vkFrameSubmissionIDs.assign(framesInFlight, 0);
        m_Impl->vkRenderFinishedSemaphores.resize(actualCount, VK_NULL_HANDLE);

        VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for (uint32_t i = 0; i < framesInFlight; ++i) {
            pfn_CreateSemaphore(m_Impl->vkDevice, &semInfo, nullptr, &m_Impl->vkImageAvailableSemaphores[i]);
        }
        for (uint32_t i = 0; i < actualCount; ++i) {
            pfn_CreateSemaphore(m_Impl->vkDevice, &semInfo, nullptr, &m_Impl->vkRenderFinishedSemaphores[i]);
        }

        m_CurrentBufferIndex = 0;
        m_Impl->vkFrameSyncIndex = 0;
        m_Impl->vkImageAcquired = false;
        ENG_CORE_INFO("[NVRHI] Vulkan SwapChain created successfully: {}x{}, images={}", extent.width, extent.height, actualCount);
        return !m_BackBuffers.empty();
#else
        return false;
#endif
    }

    bool NVRHIDeviceManager::InitVulkan() {
#if defined(_WIN32)
        m_Impl->vulkanLoader = LoadLibraryA("vulkan-1.dll");
        if (!m_Impl->vulkanLoader) {
            ENG_CORE_WARN("[NVRHI] vulkan-1.dll not found on system");
            return false;
        }

        auto pfn_vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetInstanceProcAddr"));
        auto pfn_vkCreateInstance = reinterpret_cast<PFN_vkCreateInstance>(GetProcAddress(m_Impl->vulkanLoader, "vkCreateInstance"));
        auto pfn_vkEnumerateInstanceExtensionProperties = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(GetProcAddress(m_Impl->vulkanLoader, "vkEnumerateInstanceExtensionProperties"));
        auto pfn_vkEnumeratePhysicalDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(GetProcAddress(m_Impl->vulkanLoader, "vkEnumeratePhysicalDevices"));
        auto pfn_vkGetPhysicalDeviceProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(GetProcAddress(m_Impl->vulkanLoader, "vkGetPhysicalDeviceProperties"));
        auto pfn_vkGetPhysicalDeviceQueueFamilyProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(GetProcAddress(m_Impl->vulkanLoader, "vkGetPhysicalDeviceQueueFamilyProperties"));
        auto pfn_vkEnumerateDeviceExtensionProperties = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(GetProcAddress(m_Impl->vulkanLoader, "vkEnumerateDeviceExtensionProperties"));
        auto pfn_vkCreateDevice = reinterpret_cast<PFN_vkCreateDevice>(GetProcAddress(m_Impl->vulkanLoader, "vkCreateDevice"));
        auto pfn_vkGetDeviceQueue = reinterpret_cast<PFN_vkGetDeviceQueue>(GetProcAddress(m_Impl->vulkanLoader, "vkGetDeviceQueue"));
        auto pfn_vkDestroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(GetProcAddress(m_Impl->vulkanLoader, "vkDestroyDevice"));
        auto pfn_vkDestroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(GetProcAddress(m_Impl->vulkanLoader, "vkDestroyInstance"));

        if (!pfn_vkCreateInstance || !pfn_vkEnumeratePhysicalDevices || !pfn_vkCreateDevice) {
            FreeLibrary(m_Impl->vulkanLoader);
            m_Impl->vulkanLoader = nullptr;
            return false;
        }

        std::vector<const char*> instanceExtensions;
        bool hasSurfaceExtensions = false;
        if (m_Impl->hwnd && pfn_vkEnumerateInstanceExtensionProperties) {
            uint32_t extCount = 0;
            pfn_vkEnumerateInstanceExtensionProperties(nullptr, &extCount, nullptr);
            std::vector<VkExtensionProperties> availExts(extCount);
            if (extCount > 0) {
                pfn_vkEnumerateInstanceExtensionProperties(nullptr, &extCount, availExts.data());
            }
            auto hasExt = [&](const char* name) {
                return std::any_of(availExts.begin(), availExts.end(), [&](const VkExtensionProperties& p) {
                    return std::strcmp(p.extensionName, name) == 0;
                });
            };
            if (hasExt(VK_KHR_SURFACE_EXTENSION_NAME) && hasExt(VK_KHR_WIN32_SURFACE_EXTENSION_NAME)) {
                instanceExtensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
                instanceExtensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
                hasSurfaceExtensions = true;
            }
        }

        VkApplicationInfo appInfo{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        appInfo.pApplicationName = m_Config.appName.c_str();
        appInfo.apiVersion = VK_API_VERSION_1_2;

        VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        instanceInfo.pApplicationInfo = &appInfo;
        instanceInfo.enabledExtensionCount = static_cast<uint32_t>(instanceExtensions.size());
        instanceInfo.ppEnabledExtensionNames = instanceExtensions.empty() ? nullptr : instanceExtensions.data();

        VkResult res = pfn_vkCreateInstance(&instanceInfo, nullptr, &m_Impl->vkInstance);
        if (res != VK_SUCCESS || !m_Impl->vkInstance) {
            m_Impl->vulkanLoader = nullptr;
            return false;
        }

        if (hasSurfaceExtensions && m_Impl->hwnd && pfn_vkGetInstanceProcAddr) {
            auto pfn_CreateWin32Surface = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkCreateWin32SurfaceKHR"));
            if (pfn_CreateWin32Surface) {
                VkWin32SurfaceCreateInfoKHR surfInfo{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
                surfInfo.hinstance = GetModuleHandleA(nullptr);
                surfInfo.hwnd = m_Impl->hwnd;
                if (pfn_CreateWin32Surface(m_Impl->vkInstance, &surfInfo, nullptr, &m_Impl->vkSurface) != VK_SUCCESS) {
                    ENG_CORE_WARN("[NVRHI] vkCreateWin32SurfaceKHR failed, continuing with offscreen Vulkan backbuffer.");
                    m_Impl->vkSurface = VK_NULL_HANDLE;
                }
            }
        }

        uint32_t physCount = 0;
        pfn_vkEnumeratePhysicalDevices(m_Impl->vkInstance, &physCount, nullptr);
        if (physCount == 0) {
            Shutdown();
            return false;
        }

        std::vector<VkPhysicalDevice> devices(physCount);
        pfn_vkEnumeratePhysicalDevices(m_Impl->vkInstance, &physCount, devices.data());

        auto pfn_GetSurfaceSupport = (m_Impl->vkSurface && pfn_vkGetInstanceProcAddr)
            ? reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkGetPhysicalDeviceSurfaceSupportKHR"))
            : nullptr;

        VkPhysicalDevice chosenPhys = VK_NULL_HANDLE;
        int chosenQueueFamily = -1;
        bool chosenIsDiscrete = false;

        for (VkPhysicalDevice pd : devices) {
            uint32_t qfCount = 0;
            pfn_vkGetPhysicalDeviceQueueFamilyProperties(pd, &qfCount, nullptr);
            std::vector<VkQueueFamilyProperties> qfs(qfCount);
            pfn_vkGetPhysicalDeviceQueueFamilyProperties(pd, &qfCount, qfs.data());

            int candidateFamily = -1;
            for (uint32_t i = 0; i < qfCount; ++i) {
                if (!(qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
                if (m_Impl->vkSurface && pfn_GetSurfaceSupport) {
                    VkBool32 supported = VK_FALSE;
                    if (pfn_GetSurfaceSupport(pd, i, m_Impl->vkSurface, &supported) != VK_SUCCESS || !supported) {
                        continue;
                    }
                }
                candidateFamily = static_cast<int>(i);
                break;
            }
            if (candidateFamily < 0) continue;

            bool isDiscrete = false;
            if (pfn_vkGetPhysicalDeviceProperties) {
                VkPhysicalDeviceProperties props{};
                pfn_vkGetPhysicalDeviceProperties(pd, &props);
                isDiscrete = (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU);
            }

            if (chosenPhys == VK_NULL_HANDLE || (!chosenIsDiscrete && isDiscrete)) {
                chosenPhys = pd;
                chosenQueueFamily = candidateFamily;
                chosenIsDiscrete = isDiscrete;
            }
        }

        if (chosenPhys == VK_NULL_HANDLE || chosenQueueFamily < 0) {
            Shutdown();
            return false;
        }

        m_Impl->vkPhysicalDevice = chosenPhys;
        m_Impl->vkGraphicsQueueFamily = chosenQueueFamily;

        std::vector<const char*> deviceExtensions;
        bool hasSwapchainExt = false;
        if (m_Impl->vkSurface && pfn_vkEnumerateDeviceExtensionProperties) {
            uint32_t devExtCount = 0;
            pfn_vkEnumerateDeviceExtensionProperties(m_Impl->vkPhysicalDevice, nullptr, &devExtCount, nullptr);
            std::vector<VkExtensionProperties> devExts(devExtCount);
            if (devExtCount > 0) {
                pfn_vkEnumerateDeviceExtensionProperties(m_Impl->vkPhysicalDevice, nullptr, &devExtCount, devExts.data());
            }
            for (const auto& ext : devExts) {
                if (std::strcmp(ext.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                    deviceExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
                    hasSwapchainExt = true;
                    break;
                }
            }
        }
        if (m_Impl->vkSurface && !hasSwapchainExt) {
            auto pfn_DestroySurfaceKHR = pfn_vkGetInstanceProcAddr
                ? reinterpret_cast<PFN_vkDestroySurfaceKHR>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkDestroySurfaceKHR"))
                : nullptr;
            if (pfn_DestroySurfaceKHR) pfn_DestroySurfaceKHR(m_Impl->vkInstance, m_Impl->vkSurface, nullptr);
            m_Impl->vkSurface = VK_NULL_HANDLE;
        }

        VkPhysicalDeviceVulkan12Features supportedVk12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        VkPhysicalDeviceFeatures2 supportedFeats2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        supportedFeats2.pNext = &supportedVk12;
        auto pfn_GetFeatures2 = pfn_vkGetInstanceProcAddr
            ? reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(pfn_vkGetInstanceProcAddr(m_Impl->vkInstance, "vkGetPhysicalDeviceFeatures2"))
            : nullptr;
        if (pfn_GetFeatures2) {
            pfn_GetFeatures2(m_Impl->vkPhysicalDevice, &supportedFeats2);
        }

        VkPhysicalDeviceVulkan12Features enabledVk12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        enabledVk12.timelineSemaphore = VK_TRUE;
        enabledVk12.descriptorIndexing = supportedVk12.descriptorIndexing;
        enabledVk12.shaderSampledImageArrayNonUniformIndexing = supportedVk12.shaderSampledImageArrayNonUniformIndexing;
        enabledVk12.descriptorBindingSampledImageUpdateAfterBind = supportedVk12.descriptorBindingSampledImageUpdateAfterBind;
        enabledVk12.descriptorBindingUniformBufferUpdateAfterBind = supportedVk12.descriptorBindingUniformBufferUpdateAfterBind;
        enabledVk12.descriptorBindingPartiallyBound = supportedVk12.descriptorBindingPartiallyBound;
        enabledVk12.runtimeDescriptorArray = supportedVk12.runtimeDescriptorArray;
        enabledVk12.bufferDeviceAddress = supportedVk12.bufferDeviceAddress;

        VkPhysicalDeviceFeatures enabledCoreFeatures{};
        enabledCoreFeatures.samplerAnisotropy = supportedFeats2.features.samplerAnisotropy;

        float queuePriority = 1.0f;
        VkDeviceQueueCreateInfo queueCreateInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueCreateInfo.queueFamilyIndex = static_cast<uint32_t>(chosenQueueFamily);
        queueCreateInfo.queueCount = 1;
        queueCreateInfo.pQueuePriorities = &queuePriority;

        VkDeviceCreateInfo deviceCreateInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        deviceCreateInfo.pNext = pfn_GetFeatures2 ? &enabledVk12 : nullptr;
        deviceCreateInfo.queueCreateInfoCount = 1;
        deviceCreateInfo.pQueueCreateInfos = &queueCreateInfo;
        deviceCreateInfo.enabledExtensionCount = static_cast<uint32_t>(deviceExtensions.size());
        deviceCreateInfo.ppEnabledExtensionNames = deviceExtensions.empty() ? nullptr : deviceExtensions.data();
        deviceCreateInfo.pEnabledFeatures = &enabledCoreFeatures;

        res = pfn_vkCreateDevice(m_Impl->vkPhysicalDevice, &deviceCreateInfo, nullptr, &m_Impl->vkDevice);
        if (res != VK_SUCCESS || !m_Impl->vkDevice) {
            Shutdown();
            return false;
        }

        pfn_vkGetDeviceQueue(m_Impl->vkDevice, static_cast<uint32_t>(chosenQueueFamily), 0, &m_Impl->vkGraphicsQueue);

        nvrhi::vulkan::DeviceDesc vkDesc{};
        vkDesc.instance = m_Impl->vkInstance;
        vkDesc.physicalDevice = m_Impl->vkPhysicalDevice;
        vkDesc.device = m_Impl->vkDevice;
        vkDesc.graphicsQueue = m_Impl->vkGraphicsQueue;
        vkDesc.graphicsQueueIndex = chosenQueueFamily;
        vkDesc.errorCB = &m_Impl->messageCallback;
        vkDesc.instanceExtensions = instanceExtensions.empty() ? nullptr : instanceExtensions.data();
        vkDesc.numInstanceExtensions = instanceExtensions.size();
        vkDesc.deviceExtensions = deviceExtensions.empty() ? nullptr : deviceExtensions.data();
        vkDesc.numDeviceExtensions = deviceExtensions.size();
        vkDesc.bufferDeviceAddressSupported = (enabledVk12.bufferDeviceAddress == VK_TRUE);
        vkDesc.descriptorBindingUniformBufferUpdateAfterBind = (enabledVk12.descriptorBindingUniformBufferUpdateAfterBind == VK_TRUE);

        if (pfn_vkGetInstanceProcAddr) {
            VULKAN_HPP_DEFAULT_DISPATCHER.init(pfn_vkGetInstanceProcAddr);
            VULKAN_HPP_DEFAULT_DISPATCHER.init(
                vk::Instance(m_Impl->vkInstance),
                vk::Device(m_Impl->vkDevice)
            );
        }

        auto vkDevHandle = nvrhi::vulkan::createDevice(vkDesc);
        if (!vkDevHandle) {
            Shutdown();
            return false;
        }
        m_Impl->vkNvrhiDevice = vkDevHandle.Get();
        m_Device = vkDevHandle;

        if (m_Config.enableValidation) {
            m_Device = nvrhi::validation::createValidationLayer(m_Device);
        }

        bool swapchainOk = false;
        if (m_Impl->vkSurface != VK_NULL_HANDLE) {
            swapchainOk = CreateSwapChainVulkan();
        }
        if (!swapchainOk) {
            nvrhi::TextureDesc rtDesc;
            rtDesc.width = m_Config.width;
            rtDesc.height = m_Config.height;
            rtDesc.format = nvrhi::Format::RGBA8_UNORM;
            rtDesc.isRenderTarget = true;
            rtDesc.debugName = "VulkanOffscreenBackBuffer";
            rtDesc.initialState = nvrhi::ResourceStates::RenderTarget;
            rtDesc.keepInitialState = true;
            auto rt = m_Device->createTexture(rtDesc);
            m_BackBuffers.push_back(rt);

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(rt);
            m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
            m_CurrentBufferIndex = 0;
        }

        nvrhi::CommandListParameters cmdParams;
        cmdParams.enableImmediateExecution = false;
        m_CurrentCommandList = m_Device->createCommandList(cmdParams);

        m_ActiveBackend = NVRHIBackend::Vulkan;
        m_AdapterName.clear();
        if (m_Impl && pfn_vkGetPhysicalDeviceProperties && m_Impl->vkPhysicalDevice) {
            VkPhysicalDeviceProperties props{};
            pfn_vkGetPhysicalDeviceProperties(m_Impl->vkPhysicalDevice, &props);
            m_AdapterName = props.deviceName;
        }
        if (m_AdapterName.empty()) {
            m_AdapterName = "Vulkan Physical Device";
        }
        ENG_CORE_INFO("[NVRHI] Successfully initialized Vulkan backend on '{}' (Validation={}, SwapChain={})",
            m_AdapterName, m_Config.enableValidation, (m_Impl->vkSwapchain != VK_NULL_HANDLE));
        return true;
#else
        return false;
#endif
    }

    void NVRHIDeviceManager::BeginFrame() {
        if (!m_Initialized) return;

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_ActiveBackend == NVRHIBackend::D3D12 && m_Impl && m_Impl->swapChain3) {
            m_CurrentBufferIndex = m_Impl->swapChain3->GetCurrentBackBufferIndex();
            // Frame-in-flight fence pacing: wait only for this backbuffer's prior GPU submission
            if (m_Impl->d3d12Fence && m_Impl->d3d12FenceEvent &&
                m_CurrentBufferIndex < m_Impl->d3d12FrameFenceValues.size()) {
                const UINT64 fenceToWait = m_Impl->d3d12FrameFenceValues[m_CurrentBufferIndex];
                if (fenceToWait != 0 && m_Impl->d3d12Fence->GetCompletedValue() < fenceToWait) {
                    if (SUCCEEDED(m_Impl->d3d12Fence->SetEventOnCompletion(fenceToWait, m_Impl->d3d12FenceEvent))) {
                        WaitForSingleObject(m_Impl->d3d12FenceEvent, 2000);
                    }
                }
            }
        } else if (m_ActiveBackend == NVRHIBackend::Vulkan && m_Impl && m_Impl->vkSwapchain != VK_NULL_HANDLE && !m_Impl->vkImageAcquired) {
            auto pfn_vkGetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetDeviceProcAddr"));
            auto pfn_Acquire = pfn_vkGetDeviceProcAddr
                ? reinterpret_cast<PFN_vkAcquireNextImageKHR>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkAcquireNextImageKHR"))
                : nullptr;
            auto pfn_WaitSemaphores = pfn_vkGetDeviceProcAddr
                ? reinterpret_cast<PFN_vkWaitSemaphores>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkWaitSemaphores"))
                : nullptr;
            if (pfn_Acquire && !m_Impl->vkImageAvailableSemaphores.empty()) {
                uint32_t syncIdx = m_Impl->vkFrameSyncIndex % static_cast<uint32_t>(m_Impl->vkImageAvailableSemaphores.size());
                uint64_t waitSubId = m_Impl->vkFrameSubmissionIDs[syncIdx];
                if (waitSubId > 0 && m_Impl->vkNvrhiDevice && pfn_WaitSemaphores) {
                    VkSemaphore queueSem = m_Impl->vkNvrhiDevice->getQueueSemaphore(nvrhi::CommandQueue::Graphics);
                    if (queueSem != VK_NULL_HANDLE) {
                        VkSemaphoreWaitInfo waitInfo{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
                        waitInfo.semaphoreCount = 1;
                        waitInfo.pSemaphores = &queueSem;
                        waitInfo.pValues = &waitSubId;
                        pfn_WaitSemaphores(m_Impl->vkDevice, &waitInfo, UINT64_MAX);
                    }
                }

                VkSemaphore acquireSem = m_Impl->vkImageAvailableSemaphores[syncIdx];
                uint32_t acquiredIndex = 0;
                VkResult acqRes = pfn_Acquire(m_Impl->vkDevice, m_Impl->vkSwapchain, UINT64_MAX, acquireSem, VK_NULL_HANDLE, &acquiredIndex);
                if (acqRes == VK_ERROR_OUT_OF_DATE_KHR) {
                    WaitForIdle();
                    if (CreateSwapChainVulkan()) {
                        syncIdx = m_Impl->vkFrameSyncIndex % static_cast<uint32_t>(m_Impl->vkImageAvailableSemaphores.size());
                        acquireSem = m_Impl->vkImageAvailableSemaphores[syncIdx];
                        acqRes = pfn_Acquire(m_Impl->vkDevice, m_Impl->vkSwapchain, UINT64_MAX, acquireSem, VK_NULL_HANDLE, &acquiredIndex);
                    }
                }
                if (acqRes == VK_SUCCESS || acqRes == VK_SUBOPTIMAL_KHR) {
                    m_CurrentBufferIndex = acquiredIndex;
                    m_Impl->vkImageAcquired = true;
                    if (m_Impl->vkNvrhiDevice) {
                        m_Impl->vkNvrhiDevice->queueWaitForSemaphore(nvrhi::CommandQueue::Graphics, acquireSem, 0);
                    }
                }
            }
        }
#endif
        // Per-backbuffer command list ring so CPU can record frame N+1 without stalling on frame N's allocator.
        const size_t desiredRingSize = std::max<size_t>(m_Framebuffers.size(), 2u);
        if (m_Device && m_CommandLists.size() != desiredRingSize) {
            m_CommandLists.clear();
            m_CommandLists.reserve(desiredRingSize);
            nvrhi::CommandListParameters cmdParams;
            cmdParams.enableImmediateExecution = false;
            for (size_t i = 0; i < desiredRingSize; ++i) {
                auto cl = m_Device->createCommandList(cmdParams);
                if (cl) m_CommandLists.push_back(cl);
            }
        }
        if (!m_CommandLists.empty()) {
            m_CurrentCommandList = m_CommandLists[m_CurrentBufferIndex % m_CommandLists.size()];
        }

        if (m_CurrentCommandList && !m_CommandListIsOpen) {
            m_CurrentCommandList->open();
            m_CommandListIsOpen = true;
        }
    }

    void NVRHIDeviceManager::Present() {
        if (!m_Initialized) return;

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_ActiveBackend == NVRHIBackend::Vulkan && m_Impl && m_Impl->vkSwapchain != VK_NULL_HANDLE && m_Impl->vkImageAcquired) {
            EnsureCommandListOpen();

            VkSemaphore presentSem = (m_CurrentBufferIndex < m_Impl->vkRenderFinishedSemaphores.size())
                ? m_Impl->vkRenderFinishedSemaphores[m_CurrentBufferIndex]
                : VK_NULL_HANDLE;
            if (presentSem != VK_NULL_HANDLE && m_Impl->vkNvrhiDevice) {
                m_Impl->vkNvrhiDevice->queueSignalSemaphore(nvrhi::CommandQueue::Graphics, presentSem, 0);
            }

            uint64_t subId = 0;
            if (m_CurrentCommandList && m_CommandListIsOpen) {
                m_CurrentCommandList->close();
                nvrhi::ICommandList* cl = m_CurrentCommandList.Get();
                subId = m_Device->executeCommandLists(&cl, 1);
                m_CommandListIsOpen = false;
            }
            if (!m_Impl->vkFrameSubmissionIDs.empty()) {
                uint32_t syncIdx = m_Impl->vkFrameSyncIndex % static_cast<uint32_t>(m_Impl->vkFrameSubmissionIDs.size());
                m_Impl->vkFrameSubmissionIDs[syncIdx] = subId;
                m_Impl->vkFrameSyncIndex = (syncIdx + 1) % static_cast<uint32_t>(m_Impl->vkFrameSubmissionIDs.size());
            }

            auto pfn_vkGetDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(GetProcAddress(m_Impl->vulkanLoader, "vkGetDeviceProcAddr"));
            auto pfn_QueuePresent = pfn_vkGetDeviceProcAddr
                ? reinterpret_cast<PFN_vkQueuePresentKHR>(pfn_vkGetDeviceProcAddr(m_Impl->vkDevice, "vkQueuePresentKHR"))
                : nullptr;
            if (pfn_QueuePresent && m_Impl->vkGraphicsQueue != VK_NULL_HANDLE) {
                VkPresentInfoKHR presentInfo{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
                presentInfo.waitSemaphoreCount = (presentSem != VK_NULL_HANDLE) ? 1u : 0u;
                presentInfo.pWaitSemaphores = (presentSem != VK_NULL_HANDLE) ? &presentSem : nullptr;
                presentInfo.swapchainCount = 1;
                presentInfo.pSwapchains = &m_Impl->vkSwapchain;
                presentInfo.pImageIndices = &m_CurrentBufferIndex;

                VkResult presRes = pfn_QueuePresent(m_Impl->vkGraphicsQueue, &presentInfo);
                m_Impl->vkImageAcquired = false;
                if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR) {
                    WaitForIdle();
                    CreateSwapChainVulkan();
                }
            } else {
                m_Impl->vkImageAcquired = false;
            }

            RunGarbageCollection();
            return;
        }
#endif

        if (m_CurrentCommandList && m_CommandListIsOpen) {
            m_CurrentCommandList->close();
            m_Device->executeCommandList(m_CurrentCommandList);
            m_CommandListIsOpen = false;
        }

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_ActiveBackend == NVRHIBackend::D3D11 && m_Impl && m_Impl->swapChain1) {
            HRESULT hr = m_Impl->swapChain1->Present(m_Config.vsync ? 1 : 0, 0);
            if (FAILED(hr)) {
                static bool loggedD3D11 = false;
                if (!loggedD3D11) {
                    ENG_CORE_ERROR("[NVRHI] D3D11 Present failed with HRESULT 0x{:08X}", (uint32_t)hr);
                    loggedD3D11 = true;
                }
            }
        } else if (m_ActiveBackend == NVRHIBackend::D3D12 && m_Impl && m_Impl->swapChain3) {
            const UINT syncInterval = m_Config.vsync ? 1u : 0u;
            const UINT presentFlags = (!m_Config.vsync && m_Impl->d3d12TearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
            HRESULT hr = m_Impl->swapChain3->Present(syncInterval, presentFlags);
            if (FAILED(hr)) {
                static bool loggedD3D12 = false;
                if (!loggedD3D12) {
                    ENG_CORE_ERROR("[NVRHI] D3D12 Present failed with HRESULT 0x{:08X}", (uint32_t)hr);
                    loggedD3D12 = true;
                }
            }
            if (m_Impl->d3d12Fence && m_Impl->d3d12CommandQueue) {
                m_Impl->d3d12FenceValue++;
                if (SUCCEEDED(m_Impl->d3d12CommandQueue->Signal(m_Impl->d3d12Fence.Get(), m_Impl->d3d12FenceValue))) {
                    if (m_CurrentBufferIndex < m_Impl->d3d12FrameFenceValues.size()) {
                        m_Impl->d3d12FrameFenceValues[m_CurrentBufferIndex] = m_Impl->d3d12FenceValue;
                    }
                }
            }
        }
#endif

        RunGarbageCollection();
    }

    void NVRHIDeviceManager::Resize(uint32_t width, uint32_t height) {
        if (!m_Initialized || width == 0 || height == 0) return;
        if (width == m_Config.width && height == m_Config.height) return;

        // 1. If command list is currently recording, finish and execute it cleanly
        if (m_CurrentCommandList && m_CommandListIsOpen) {
            m_CurrentCommandList->close();
            m_Device->executeCommandList(m_CurrentCommandList);
            m_CommandListIsOpen = false;
        }

        // 2. Wait for all in-flight GPU execution & swapchain presents to finish
        WaitForIdle();

        // 3. Clear all references to existing backbuffers and framebuffers
        if (m_ActiveBackend == NVRHIBackend::Vulkan) {
            DestroySwapChainVulkan();
        } else {
            DestroyBackBuffers();
            RunGarbageCollection();
        }

        m_Config.width = width;
        m_Config.height = height;

#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_ActiveBackend == NVRHIBackend::D3D11 && m_Impl && m_Impl->swapChain1) {
            HRESULT hr = m_Impl->swapChain1->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
            if (FAILED(hr)) {
                ENG_CORE_ERROR("[NVRHI] D3D11 ResizeBuffers ({}x{}) failed with HRESULT 0x{:08X}", width, height, (uint32_t)hr);
            } else {
                ENG_CORE_INFO("[NVRHI] D3D11 ResizeBuffers succeeded: {}x{}", width, height);
            }
            CreateBackBuffersD3D11();
        } else if (m_ActiveBackend == NVRHIBackend::D3D12 && m_Impl && m_Impl->swapChain3) {
            const UINT resizeFlags = m_Impl->d3d12TearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
            HRESULT hr = m_Impl->swapChain3->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, resizeFlags);
            if (FAILED(hr)) {
                ENG_CORE_ERROR("[NVRHI] D3D12 ResizeBuffers ({}x{}) failed with HRESULT 0x{:08X}", width, height, (uint32_t)hr);
                if (m_Config.enableValidation && m_Impl->d3d12Device) {
                    Microsoft::WRL::ComPtr<ID3D12DebugDevice> debugDevice;
                    if (SUCCEEDED(m_Impl->d3d12Device.As(&debugDevice)) && debugDevice) {
                        debugDevice->ReportLiveDeviceObjects(D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL);
                    }
                }
            } else {
                ENG_CORE_INFO("[NVRHI] D3D12 ResizeBuffers succeeded: {}x{}", width, height);
            }
            CreateBackBuffersD3D12();
            m_Impl->d3d12FrameFenceValues.assign(m_Config.backBufferCount, 0);
            m_CurrentBufferIndex = m_Impl->swapChain3->GetCurrentBackBufferIndex();
        } else if (m_ActiveBackend == NVRHIBackend::Vulkan && m_Impl && m_Impl->vkSurface != VK_NULL_HANDLE) {
            CreateSwapChainVulkan();
        } else if (m_ActiveBackend == NVRHIBackend::Vulkan && m_Device) {
            nvrhi::TextureDesc rtDesc;
            rtDesc.width = width;
            rtDesc.height = height;
            rtDesc.format = nvrhi::Format::RGBA8_UNORM;
            rtDesc.isRenderTarget = true;
            rtDesc.debugName = "VulkanOffscreenBackBuffer";
            rtDesc.initialState = nvrhi::ResourceStates::RenderTarget;
            rtDesc.keepInitialState = true;
            auto rt = m_Device->createTexture(rtDesc);
            m_BackBuffers.push_back(rt);

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(rt);
            m_Framebuffers.push_back(m_Device->createFramebuffer(fbDesc));
            m_CurrentBufferIndex = 0;
        }
#endif

        // 5. Recreate a clean command list ready for subsequent frames
        if (m_Device) {
            nvrhi::CommandListParameters cmdParams;
            cmdParams.enableImmediateExecution = (m_ActiveBackend == NVRHIBackend::D3D11);
            m_CurrentCommandList = m_Device->createCommandList(cmdParams);
            m_CommandListIsOpen = false;
        }
    }

    nvrhi::ITexture* NVRHIDeviceManager::GetCurrentBackBuffer() const {
        if (m_BackBuffers.empty()) return nullptr;
        uint32_t idx = m_CurrentBufferIndex < m_BackBuffers.size() ? m_CurrentBufferIndex : 0;
        return m_BackBuffers[idx].Get();
    }

    nvrhi::IFramebuffer* NVRHIDeviceManager::GetCurrentFramebuffer() const {
        if (m_Framebuffers.empty()) return nullptr;
        uint32_t idx = m_CurrentBufferIndex < m_Framebuffers.size() ? m_CurrentBufferIndex : 0;
        return m_Framebuffers[idx].Get();
    }

    nvrhi::GraphicsAPI NVRHIDeviceManager::GetGraphicsAPI() const {
        if (m_Device) return m_Device->getGraphicsAPI();
        return nvrhi::GraphicsAPI::D3D11;
    }

    nvrhi::CommandListHandle NVRHIDeviceManager::CreateCommandList(const nvrhi::CommandListParameters& params) const {
        if (!m_Device) return nullptr;
        nvrhi::CommandListParameters p = params;
        if (m_ActiveBackend == NVRHIBackend::D3D11) {
            p.enableImmediateExecution = true;
        }
        return m_Device->createCommandList(p);
    }

    void NVRHIDeviceManager::EnsureCommandListOpen() {
        // Per-backbuffer command list ring so CPU can record frame N+1 without stalling on frame N's allocator.
        const size_t desiredRingSize = std::max<size_t>(m_Framebuffers.size(), 2u);
        if (m_Device && m_CommandLists.size() != desiredRingSize) {
            m_CommandLists.clear();
            m_CommandLists.reserve(desiredRingSize);
            nvrhi::CommandListParameters cmdParams;
            cmdParams.enableImmediateExecution = false;
            for (size_t i = 0; i < desiredRingSize; ++i) {
                auto cl = m_Device->createCommandList(cmdParams);
                if (cl) m_CommandLists.push_back(cl);
            }
        }
        if (!m_CommandLists.empty()) {
            m_CurrentCommandList = m_CommandLists[m_CurrentBufferIndex % m_CommandLists.size()];
        }

        if (m_CurrentCommandList && !m_CommandListIsOpen) {
            m_CurrentCommandList->open();
            m_CommandListIsOpen = true;
        }
    }

    void NVRHIDeviceManager::ExecuteCommandList(nvrhi::ICommandList* commandList) {
        if (m_Device && commandList) {
            m_Device->executeCommandList(commandList);
            if (commandList == m_CurrentCommandList.Get()) {
                m_CommandListIsOpen = false;
            }
        }
    }

    bool NVRHIDeviceManager::ReadTexturePixels(nvrhi::ITexture* texture, std::vector<uint8_t>& outPixels, uint32_t& outWidth, uint32_t& outHeight) {
        if (!m_Device || !texture) return false;

        const auto& desc = texture->getDesc();
        outWidth = desc.width;
        outHeight = desc.height;
        if (outWidth == 0 || outHeight == 0) return false;

        nvrhi::TextureDesc stagingDesc;
        stagingDesc.width = outWidth;
        stagingDesc.height = outHeight;
        stagingDesc.format = desc.format;
        stagingDesc.dimension = desc.dimension;
        stagingDesc.isRenderTarget = false;
        stagingDesc.isShaderResource = true;
        stagingDesc.isUAV = false;
        stagingDesc.debugName = "ReadTexturePixels_Staging";

        nvrhi::StagingTextureHandle staging = m_Device->createStagingTexture(stagingDesc, nvrhi::CpuAccessMode::Read);
        if (!staging) return false;

        // If the main command list was actively recording, submit it first
        if (m_CurrentCommandList && m_CommandListIsOpen) {
            m_CurrentCommandList->close();
            m_Device->executeCommandList(m_CurrentCommandList);
            m_CommandListIsOpen = false;
        }

        auto copyCmd = CreateCommandList();
        if (!copyCmd) return false;

        copyCmd->open();
        copyCmd->copyTexture(staging.Get(), nvrhi::TextureSlice(), texture, nvrhi::TextureSlice());
        copyCmd->close();
        m_Device->executeCommandList(copyCmd);
        WaitForIdle();

        size_t rowPitch = 0;
        void* mapped = m_Device->mapStagingTexture(staging.Get(), nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch);
        if (!mapped) return false;

        outPixels.resize(outWidth * outHeight * 4);
        const uint8_t* src = static_cast<const uint8_t*>(mapped);
        for (uint32_t y = 0; y < outHeight; ++y) {
            std::memcpy(&outPixels[y * outWidth * 4], src + y * rowPitch, outWidth * 4);
        }

        if (desc.format == nvrhi::Format::BGRA8_UNORM || desc.format == nvrhi::Format::SBGRA8_UNORM) {
            for (size_t i = 0; i < outPixels.size(); i += 4) {
                std::swap(outPixels[i], outPixels[i + 2]);
            }
        }

        for (size_t i = 3; i < outPixels.size(); i += 4) {
            outPixels[i] = 255;
        }

        m_Device->unmapStagingTexture(staging.Get());
        EnsureCommandListOpen();
        return true;
    }

    void NVRHIDeviceManager::WaitForIdle() {
        if (m_Device) {
            m_Device->waitForIdle();
        }
#if defined(ENG_PLATFORM_WINDOWS) || defined(_WIN32)
        if (m_ActiveBackend == NVRHIBackend::D3D12 && m_Impl) {
            if (m_Impl->d3d12Fence && m_Impl->d3d12FenceEvent) {
                if (m_Impl->d3d12Fence->GetCompletedValue() < m_Impl->d3d12FenceValue) {
                    m_Impl->d3d12Fence->SetEventOnCompletion(m_Impl->d3d12FenceValue, m_Impl->d3d12FenceEvent);
                    WaitForSingleObject(m_Impl->d3d12FenceEvent, INFINITE);
                }
            }
        }
#endif
    }

    void NVRHIDeviceManager::RunGarbageCollection() {
        if (m_Device) {
            m_Device->runGarbageCollection();
        }
    }

}
