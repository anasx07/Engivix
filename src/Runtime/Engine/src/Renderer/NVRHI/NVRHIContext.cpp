#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include <nvrhi/utils.h>

namespace Engivix {

    NVRHIContext& NVRHIContext::Get() {
        static NVRHIContext instance;
        return instance;
    }

    const char* NVRHIContext::GetBackendString() {
        switch (GetBackend()) {
            case NVRHIBackend::D3D11: return "D3D11";
            case NVRHIBackend::D3D12: return "D3D12";
            case NVRHIBackend::Vulkan: return "Vulkan";
            default: return "None";
        }
    }

    nvrhi::TextureHandle NVRHIContext::CreateTexture2D(
        uint32_t width,
        uint32_t height,
        nvrhi::Format format,
        bool isRenderTarget,
        bool isUAV,
        const char* debugName
    ) {
        auto dev = GetDevice();
        if (!dev || width == 0 || height == 0) return nullptr;

        nvrhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = format;
        desc.isRenderTarget = isRenderTarget;
        desc.isUAV = isUAV;
        desc.debugName = debugName ? debugName : "Texture2D";

        return dev->createTexture(desc);
    }

    nvrhi::BufferHandle NVRHIContext::CreateConstantBuffer(
        uint32_t byteSize,
        const char* debugName,
        bool isVolatile,
        uint32_t maxVersions
    ) {
        auto dev = GetDevice();
        if (!dev || byteSize == 0) return nullptr;

        return dev->createBuffer(
            nvrhi::BufferDesc()
                .setByteSize(byteSize)
                .setIsConstantBuffer(true)
                .setIsVolatile(isVolatile)
                .setMaxVersions(maxVersions)
                .setInitialState(nvrhi::ResourceStates::ConstantBuffer)
                .setKeepInitialState(true)
                .setDebugName(debugName ? debugName : "ConstantBuffer")
        );
    }

    nvrhi::BufferHandle NVRHIContext::CreateVertexBuffer(
        uint32_t byteSize,
        const void* initialData,
        const char* debugName
    ) {
        auto dev = GetDevice();
        if (!dev || byteSize == 0) return nullptr;

        auto desc = nvrhi::BufferDesc()
            .setByteSize(byteSize)
            .setIsVertexBuffer(true)
            .setDebugName(debugName ? debugName : "VertexBuffer");

        auto buf = dev->createBuffer(desc);
        if (buf && initialData) {
            auto cmd = NVRHIDeviceManager::Get().CreateCommandList();
            if (cmd) {
                cmd->open();
                cmd->writeBuffer(buf, initialData, byteSize);
                cmd->close();
                dev->executeCommandList(cmd);
            }
        }
        return buf;
    }

    nvrhi::BufferHandle NVRHIContext::CreateIndexBuffer(
        uint32_t byteSize,
        const void* initialData,
        const char* debugName
    ) {
        auto dev = GetDevice();
        if (!dev || byteSize == 0) return nullptr;

        auto desc = nvrhi::BufferDesc()
            .setByteSize(byteSize)
            .setIsIndexBuffer(true)
            .setDebugName(debugName ? debugName : "IndexBuffer");

        auto buf = dev->createBuffer(desc);
        if (buf && initialData) {
            auto cmd = NVRHIDeviceManager::Get().CreateCommandList();
            if (cmd) {
                cmd->open();
                cmd->writeBuffer(buf, initialData, byteSize);
                cmd->close();
                dev->executeCommandList(cmd);
            }
        }
        return buf;
    }

    void NVRHIContext::ClearCurrentFramebuffer(const nvrhi::Color& color) {
        auto cmd = GetCommandList();
        auto fb = NVRHIDeviceManager::Get().GetCurrentFramebuffer();
        auto dev = GetDevice();
        if (cmd && fb && dev) {
            cmd->open();
            nvrhi::utils::ClearColorAttachment(cmd, fb, 0, color);
            cmd->close();
            dev->executeCommandList(cmd);
        }
    }

    bool NVRHIContext::SupportsRayTracing() const {
        auto dev = GetDevice();
        return dev && dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct);
    }

    bool NVRHIContext::SupportsMeshlets() const {
        auto dev = GetDevice();
        return dev && dev->queryFeatureSupport(nvrhi::Feature::Meshlets);
    }

}
