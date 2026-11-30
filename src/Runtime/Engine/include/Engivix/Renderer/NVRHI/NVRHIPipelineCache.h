#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include <nvrhi/nvrhi.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <filesystem>
#include <mutex>
#include <atomic>
#include <functional>

namespace Engivix {

    struct ENGIVIX_API PrecompileShadersReport {
        size_t TotalEntries = 0;
        size_t CompiledCount = 0;
        size_t CachedCount = 0;
        size_t FailedCount = 0;
        std::vector<std::string> FailedShaders;
    };

    class ENGIVIX_API NVRHIPipelineCache {
    public:
        static NVRHIPipelineCache& Get();

        NVRHIPipelineCache();
        ~NVRHIPipelineCache();

        bool Init(const std::filesystem::path& diskCacheDir = "");
        void Shutdown();
        bool IsInitialized() const { return m_Initialized; }

        // Shaders
        nvrhi::ShaderHandle GetOrCreateShader(
            nvrhi::IDevice* device,
            const ShaderCompileOptions& options
        );

        nvrhi::ShaderHandle CreateShaderFromBytecode(
            nvrhi::IDevice* device,
            nvrhi::ShaderType stage,
            const void* bytecode,
            size_t bytecodeSize,
            const std::string& entryPoint = "main",
            const std::string& debugName = ""
        );

        // Binding Layouts
        nvrhi::BindingLayoutHandle GetOrCreateBindingLayout(
            nvrhi::IDevice* device,
            const nvrhi::BindingLayoutDesc& desc
        );

        // Graphics and Compute Pipelines
        nvrhi::GraphicsPipelineHandle GetOrCreateGraphicsPipeline(
            nvrhi::IDevice* device,
            const nvrhi::GraphicsPipelineDesc& desc,
            const nvrhi::FramebufferInfo& fbInfo,
            uint64_t pipelineKey = 0
        );

        nvrhi::ComputePipelineHandle GetOrCreateComputePipeline(
            nvrhi::IDevice* device,
            const nvrhi::ComputePipelineDesc& desc,
            uint64_t pipelineKey = 0
        );

        nvrhi::MeshletPipelineHandle GetOrCreateMeshletPipeline(
            nvrhi::IDevice* device,
            const nvrhi::MeshletPipelineDesc& desc,
            const nvrhi::FramebufferInfo& fbInfo,
            uint64_t pipelineKey = 0
        );

        // Disk Cache
        bool SaveBytecodeToDisk(uint64_t hash, NVRHIBackend backend, const std::vector<uint8_t>& bytecode);
        bool LoadBytecodeFromDisk(uint64_t hash, NVRHIBackend backend, std::vector<uint8_t>& outBytecode);
        PrecompileShadersReport PrecompileEngineShaders(
            NVRHIBackend backend = NVRHIBackend::D3D11,
            const std::filesystem::path& outputCacheDir = ""
        );
        void ClearMemoryCache();
        void ClearDiskCache();

        // Async Shader & Pipeline Queries / Enqueue
        bool IsShaderReady(const ShaderCompileOptions& options, nvrhi::IDevice* device = nullptr);
        bool IsGraphicsPipelineReady(uint64_t pipelineKey, nvrhi::IDevice* device, const nvrhi::FramebufferInfo& fbInfo) const;
        nvrhi::GraphicsPipelineHandle GetGraphicsPipeline(uint64_t pipelineKey, nvrhi::IDevice* device, const nvrhi::FramebufferInfo& fbInfo) const;
        void EnqueueShaderCompileAsync(
            const ShaderCompileOptions& options,
            std::function<void(bool success)> onCompleted = nullptr
        );
        bool IsShaderFailed(const ShaderCompileOptions& options) const;
        bool IsShaderFailed(uint64_t hash) const;
        void ClearFailedShaders();

        // Pipeline & Shader Invalidation (Hot-Reloading)
        void InvalidatePipeline(uint64_t pipelineKey = 0);
        void InvalidatePipeline(const std::string& shaderNameOrPath);
        void InvalidateShader(const std::string& shaderNameOrPath);
        void InvalidateAllPipelines();

        using InvalidationCallback = std::function<void(const std::string& shaderNameOrPath)>;
        void RegisterInvalidationCallback(const std::string& listenerId, InvalidationCallback callback);
        void UnregisterInvalidationCallback(const std::string& listenerId);

        size_t GetCachedShaderCount() const;
        size_t GetCachedPipelineCount() const;

        // Shader Compilation Stats & Status
        size_t GetActiveShaderCompilationCount() const;
        bool IsCompilingShaders() const;
        uint32_t GetTotalShadersCompiled() const;
        std::string GetCurrentCompilingShaderName() const;

    private:
        std::filesystem::path GetBackendCacheDir(NVRHIBackend backend) const;

    private:
        struct ShaderEntry {
            uint64_t hash = 0;
            uint64_t cacheKey = 0;
            std::string debugName;
            std::string entryPoint;
            nvrhi::ShaderType stage = nvrhi::ShaderType::None;
            NVRHIBackend backend = NVRHIBackend::None;
            nvrhi::ShaderHandle handle;
        };

        struct GraphicsPipelineEntry {
            uint64_t fullKey = 0;
            uint64_t pipelineKey = 0;
            nvrhi::GraphicsPipelineHandle handle;
            std::vector<nvrhi::ShaderHandle> shaderHandles;
        };

        struct ComputePipelineEntry {
            uint64_t fullKey = 0;
            uint64_t pipelineKey = 0;
            nvrhi::ComputePipelineHandle handle;
            nvrhi::ShaderHandle shaderHandle;
        };

        struct MeshletPipelineEntry {
            uint64_t fullKey = 0;
            uint64_t pipelineKey = 0;
            nvrhi::MeshletPipelineHandle handle;
            std::vector<nvrhi::ShaderHandle> shaderHandles;
        };

        std::filesystem::path m_CacheDir;
        bool m_Initialized = false;
        mutable std::recursive_mutex m_Mutex;

        std::unordered_map<uint64_t, std::vector<uint8_t>> m_BytecodeCache;
        std::unordered_map<uint64_t, nvrhi::ShaderHandle> m_ShaderCache;
        std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> m_GraphicsPipelineCache;
        std::unordered_map<uint64_t, nvrhi::ComputePipelineHandle> m_ComputePipelineCache;
        std::unordered_map<uint64_t, nvrhi::MeshletPipelineHandle> m_MeshletPipelineCache;
        std::unordered_map<uint64_t, nvrhi::BindingLayoutHandle> m_BindingLayoutCache;

        std::unordered_map<uint64_t, ShaderEntry> m_ShaderEntries;
        std::unordered_map<uint64_t, GraphicsPipelineEntry> m_GraphicsPipelineEntries;
        std::unordered_map<uint64_t, ComputePipelineEntry> m_ComputePipelineEntries;
        std::unordered_map<uint64_t, MeshletPipelineEntry> m_MeshletPipelineEntries;
        std::unordered_map<std::string, InvalidationCallback> m_InvalidationCallbacks;
        std::unordered_set<uint64_t> m_InFlightShaders;
        std::unordered_set<uint64_t> m_FailedShaders;
        std::atomic<uint32_t> m_ActiveShaderCompilations{0};
        std::atomic<uint32_t> m_TotalShadersCompiled{0};
        std::string m_CurrentCompilingShaderName;
    };

}
