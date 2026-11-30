#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <string>
#include <cstdint>
#include <functional>

namespace Engivix {

    enum class NVRHIBackend : uint8_t {
        None = 0,
        Auto,
        D3D11,
        D3D12,
        Vulkan
    };

    struct NVRHIDeviceConfig {
        NVRHIBackend backend = NVRHIBackend::Auto;
        void* windowHandle = nullptr; // HWND or GLFWwindow*
        uint32_t width = 1280;
        uint32_t height = 720;
        uint32_t backBufferCount = 2;
        bool vsync = true;
        bool enableValidation = false;
        bool enableDebugRuntime = false;
        std::string appName = "Engivix Engine";
    };

    class INVRHIMessageReceiver {
    public:
        virtual ~INVRHIMessageReceiver() = default;
        virtual void OnNVRHIMessage(nvrhi::MessageSeverity severity, const char* message) = 0;
    };

}
