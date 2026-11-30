#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <string>

namespace Engivix {

    class ENGIVIX_API NVRHIContext {
    public:
        static NVRHIContext& Get();

        static nvrhi::IDevice* GetDevice() {
            return NVRHIDeviceManager::Get().GetDevice();
        }

        static nvrhi::ICommandList* GetCommandList() {
            return NVRHIDeviceManager::Get().GetCurrentCommandList();
        }

        static NVRHIBackend GetBackend() {
            return NVRHIDeviceManager::Get().GetCurrentBackend();
        }

        static const char* GetBackendString();

        // Convenience helpers
        nvrhi::TextureHandle CreateTexture2D(
            uint32_t width,
            uint32_t height,
            nvrhi::Format format,
            bool isRenderTarget = false,
            bool isUAV = false,
            const char* debugName = nullptr
        );

        nvrhi::BufferHandle CreateConstantBuffer(
            uint32_t byteSize,
            const char* debugName = nullptr,
            bool isVolatile = true,
            uint32_t maxVersions = 16
        );

        nvrhi::BufferHandle CreateVertexBuffer(
            uint32_t byteSize,
            const void* initialData = nullptr,
            const char* debugName = nullptr
        );

        nvrhi::BufferHandle CreateIndexBuffer(
            uint32_t byteSize,
            const void* initialData = nullptr,
            const char* debugName = nullptr
        );

        void ClearCurrentFramebuffer(const nvrhi::Color& color = nvrhi::Color(0.05f, 0.05f, 0.05f, 1.0f));

        bool SupportsRayTracing() const;
        bool SupportsMeshlets() const;
    };

}
