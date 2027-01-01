#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "NVRHIShaderSources.h"
#include "EmbeddedShaders.h"
#include <fstream>
#include <sstream>
#include <thread>

namespace Engivix {

    NVRHIPipelineCache& NVRHIPipelineCache::Get() {
        static NVRHIPipelineCache instance;
        return instance;
    }

    NVRHIPipelineCache::NVRHIPipelineCache() = default;

    NVRHIPipelineCache::~NVRHIPipelineCache() {
        Shutdown();
    }

    bool NVRHIPipelineCache::Init(const std::filesystem::path& diskCacheDir) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);

        if (diskCacheDir.empty()) {
            m_CacheDir = "Saved/ShaderCache/NVRHI";
        } else {
            m_CacheDir = diskCacheDir;
        }

        std::error_code ec;
        std::filesystem::create_directories(m_CacheDir / "D3D11", ec);
        std::filesystem::create_directories(m_CacheDir / "D3D12", ec);
        std::filesystem::create_directories(m_CacheDir / "Vulkan", ec);

        NVRHIShaderCompiler::Init();

        m_Initialized = true;
        ENG_CORE_INFO("[NVRHIPipelineCache] Initialized cache at '{}'", m_CacheDir.string());
        return true;
    }

    void NVRHIPipelineCache::Shutdown() {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        ClearMemoryCache();
        m_Initialized = false;
    }

    namespace {
        const char* BackendDirName(NVRHIBackend backend) {
            switch (backend) {
                case NVRHIBackend::D3D11:  return "D3D11";
                case NVRHIBackend::D3D12:  return "D3D12";
                case NVRHIBackend::Vulkan: return "Vulkan";
                default:                   return "D3D11";
            }
        }

        bool WriteBytecodeFile(const std::filesystem::path& dir, uint64_t hash, const std::vector<uint8_t>& bytecode) {
            if (dir.empty() || bytecode.empty()) return false;
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            std::filesystem::path filePath = dir / (std::to_string(hash) + ".bin");
            std::ofstream out(filePath, std::ios::binary);
            if (!out.is_open()) return false;
            out.write(reinterpret_cast<const char*>(bytecode.data()), static_cast<std::streamsize>(bytecode.size()));
            return out.good();
        }

        bool ReadBytecodeFile(const std::filesystem::path& filePath, std::vector<uint8_t>& outBytecode) {
            std::error_code ec;
            if (!std::filesystem::exists(filePath, ec)) return false;
            std::ifstream in(filePath, std::ios::binary | std::ios::ate);
            if (!in.is_open()) return false;
            std::streamsize size = in.tellg();
            if (size <= 0) return false;
            in.seekg(0, std::ios::beg);
            outBytecode.resize(static_cast<size_t>(size));
            in.read(reinterpret_cast<char*>(outBytecode.data()), size);
            return in.good();
        }
    }

    std::filesystem::path NVRHIPipelineCache::GetBackendCacheDir(NVRHIBackend backend) const {
        return m_CacheDir / BackendDirName(backend);
    }

    bool NVRHIPipelineCache::SaveBytecodeToDisk(uint64_t hash, NVRHIBackend backend, const std::vector<uint8_t>& bytecode) {
        if (!m_Initialized || bytecode.empty()) return false;

        if (!WriteBytecodeFile(GetBackendCacheDir(backend), hash, bytecode)) {
            ENG_CORE_WARN("[NVRHIPipelineCache] Failed to open disk cache file for hash {}", hash);
            return false;
        }
        return true;
    }

    bool NVRHIPipelineCache::LoadBytecodeFromDisk(uint64_t hash, NVRHIBackend backend, std::vector<uint8_t>& outBytecode) {
        if (!m_Initialized) Init();

        const std::string fileName = std::to_string(hash) + ".bin";
        if (ReadBytecodeFile(GetBackendCacheDir(backend) / fileName, outBytecode)) {
            return true;
        }

        // Check pre-compiled engine shader bytecode bundled in VFS (e.g., EngineContent.pak) or EngineContent/
        const std::string vfsRel = std::string("EngineContent/Shaders/Cache/NVRHI/") + BackendDirName(backend) + "/" + fileName;
        if (VFS::Exists(vfsRel)) {
            auto bytes = VFS::ReadFile(vfsRel);
            if (!bytes.empty()) {
                outBytecode = std::move(bytes);
                return true;
            }
        }

        const std::filesystem::path searchPaths[] = {
            std::filesystem::path(vfsRel),
            std::filesystem::path("..") / vfsRel,
            std::filesystem::path("../..") / vfsRel,
            std::filesystem::path(VFS::Resolve(vfsRel))
        };
        for (const auto& candidate : searchPaths) {
            if (!candidate.empty() && ReadBytecodeFile(candidate, outBytecode)) {
                return true;
            }
        }
        return false;
    }

    bool NVRHIPipelineCache::IsShaderReady(const ShaderCompileOptions& options, nvrhi::IDevice* device) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        if (!m_Initialized) Init();

        uint64_t hash = NVRHIShaderCompiler::ComputeHash(options);
        if (device) {
            uint64_t cacheKey = hash ^ reinterpret_cast<uint64_t>(device);
            auto it = m_ShaderCache.find(cacheKey);
            if (it != m_ShaderCache.end() && it->second != nullptr) {
                return true;
            }
        }

        if (m_BytecodeCache.find(hash) != m_BytecodeCache.end()) {
            return true;
        }

        std::vector<uint8_t> bytecode;
        if (LoadBytecodeFromDisk(hash, options.targetBackend, bytecode)) {
            m_BytecodeCache[hash] = std::move(bytecode);
            return true;
        }

        return false;
    }

    bool NVRHIPipelineCache::IsGraphicsPipelineReady(uint64_t pipelineKey, nvrhi::IDevice* device, const nvrhi::FramebufferInfo& fbInfo) const {
        if (!device || pipelineKey == 0) return false;

        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        uint64_t fullKey = pipelineKey ^ reinterpret_cast<uint64_t>(device);
        for (size_t i = 0; i < fbInfo.colorFormats.size(); ++i) {
            fullKey = fullKey * 1099511628211ULL ^ (static_cast<uint64_t>(fbInfo.colorFormats[i]) + i * 37ULL);
        }
        fullKey = fullKey * 1099511628211ULL ^ (static_cast<uint64_t>(fbInfo.depthFormat) + 101ULL);
        fullKey = fullKey * 1099511628211ULL ^ static_cast<uint64_t>(fbInfo.sampleCount);
        fullKey = fullKey * 1099511628211ULL ^ static_cast<uint64_t>(fbInfo.sampleQuality);

        auto it = m_GraphicsPipelineCache.find(fullKey);
        return (it != m_GraphicsPipelineCache.end() && it->second != nullptr);
    }

    nvrhi::GraphicsPipelineHandle NVRHIPipelineCache::GetGraphicsPipeline(uint64_t pipelineKey, nvrhi::IDevice* device, const nvrhi::FramebufferInfo& fbInfo) const {
        if (!device || pipelineKey == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        uint64_t fullKey = pipelineKey ^ reinterpret_cast<uint64_t>(device);
        for (size_t i = 0; i < fbInfo.colorFormats.size(); ++i) {
            fullKey = fullKey * 1099511628211ULL ^ (static_cast<uint64_t>(fbInfo.colorFormats[i]) + i * 37ULL);
        }
        fullKey = fullKey * 1099511628211ULL ^ (static_cast<uint64_t>(fbInfo.depthFormat) + 101ULL);
        fullKey = fullKey * 1099511628211ULL ^ static_cast<uint64_t>(fbInfo.sampleCount);
        fullKey = fullKey * 1099511628211ULL ^ static_cast<uint64_t>(fbInfo.sampleQuality);

        auto it = m_GraphicsPipelineCache.find(fullKey);
        if (it != m_GraphicsPipelineCache.end()) {
            return it->second;
        }
        return nullptr;
    }

    void NVRHIPipelineCache::EnqueueShaderCompileAsync(
        const ShaderCompileOptions& options,
        std::function<void(bool success)> onCompleted
    ) {
        if (!m_Initialized) Init();

        uint64_t hash = NVRHIShaderCompiler::ComputeHash(options);

        {
            std::unique_lock<std::recursive_mutex> lock(m_Mutex);
            if (m_FailedShaders.count(hash)) {
                if (onCompleted) onCompleted(false);
                return;
            }

            if (m_BytecodeCache.find(hash) != m_BytecodeCache.end()) {
                if (onCompleted) onCompleted(true);
                return;
            }

            std::vector<uint8_t> diskBytecode;
            if (LoadBytecodeFromDisk(hash, options.targetBackend, diskBytecode)) {
                m_BytecodeCache[hash] = std::move(diskBytecode);
                if (onCompleted) onCompleted(true);
                return;
            }

            if (m_InFlightShaders.count(hash)) {
                return;
            }
            m_InFlightShaders.insert(hash);
            m_ActiveShaderCompilations.fetch_add(1, std::memory_order_relaxed);
            m_CurrentCompilingShaderName = options.debugName.empty() ? "Shader" : options.debugName;
        }

        auto worker = [this, options, hash, onCompleted]() {
            auto result = NVRHIShaderCompiler::Compile(options);
            bool success = result.success && !result.bytecode.empty();

            {
                std::unique_lock<std::recursive_mutex> lock(m_Mutex);
                if (success) {
                    SaveBytecodeToDisk(hash, options.targetBackend, result.bytecode);
                    m_BytecodeCache[hash] = std::move(result.bytecode);
                    m_FailedShaders.erase(hash);
                } else {
                    m_FailedShaders.insert(hash);
                }
                m_InFlightShaders.erase(hash);
            }

            m_ActiveShaderCompilations.fetch_sub(1, std::memory_order_relaxed);
            m_TotalShadersCompiled.fetch_add(1, std::memory_order_relaxed);

            if (onCompleted) {
                onCompleted(success);
            }
        };

        try {
            TaskScheduler::Get().Enqueue(worker, TaskPriority::Normal);
        } catch (...) {
            std::thread(worker).detach();
        }
    }

    bool NVRHIPipelineCache::IsShaderFailed(uint64_t hash) const {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        return m_FailedShaders.count(hash) > 0;
    }

    bool NVRHIPipelineCache::IsShaderFailed(const ShaderCompileOptions& options) const {
        uint64_t hash = NVRHIShaderCompiler::ComputeHash(options);
        return IsShaderFailed(hash);
    }

    void NVRHIPipelineCache::ClearFailedShaders() {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        m_FailedShaders.clear();
    }

    nvrhi::ShaderHandle NVRHIPipelineCache::CreateShaderFromBytecode(
        nvrhi::IDevice* device,
        nvrhi::ShaderType stage,
        const void* bytecode,
        size_t bytecodeSize,
        const std::string& entryPoint,
        const std::string& debugName
    ) {
        if (!device || !bytecode || bytecodeSize == 0) return nullptr;

        nvrhi::ShaderDesc desc;
        desc.shaderType = stage;
        desc.entryName = entryPoint.empty() ? "main" : entryPoint;
        desc.debugName = debugName;

        return device->createShader(desc, bytecode, bytecodeSize);
    }

    nvrhi::ShaderHandle NVRHIPipelineCache::GetOrCreateShader(
        nvrhi::IDevice* device,
        const ShaderCompileOptions& options
    ) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);

        if (!m_Initialized) {
            Init();
        }

        ShaderCompileOptions resolvedOptions = options;
        if (device) {
            switch (device->getGraphicsAPI()) {
                case nvrhi::GraphicsAPI::D3D12:
                    resolvedOptions.targetBackend = NVRHIBackend::D3D12;
                    break;
                case nvrhi::GraphicsAPI::VULKAN:
                    resolvedOptions.targetBackend = NVRHIBackend::Vulkan;
                    break;
                case nvrhi::GraphicsAPI::D3D11:
                    resolvedOptions.targetBackend = NVRHIBackend::D3D11;
                    break;
                default:
                    break;
            }
        }
        if (resolvedOptions.stage == nvrhi::ShaderType::Amplification ||
            resolvedOptions.stage == nvrhi::ShaderType::Mesh) {
            if (resolvedOptions.targetBackend == NVRHIBackend::D3D11) {
                resolvedOptions.targetBackend = NVRHIBackend::D3D12;
            }
        }

        uint64_t hash = NVRHIShaderCompiler::ComputeHash(resolvedOptions);
        uint64_t cacheKey = hash ^ reinterpret_cast<uint64_t>(device);

        if (m_FailedShaders.count(hash)) {
            return nullptr;
        }

        // 1. In-memory ShaderHandle cache
        auto itShader = m_ShaderCache.find(cacheKey);
        if (itShader != m_ShaderCache.end() && itShader->second != nullptr) {
            return itShader->second;
        }

        // 2. In-memory bytecode cache
        std::vector<uint8_t> bytecode;
        auto itBytecode = m_BytecodeCache.find(hash);
        if (itBytecode != m_BytecodeCache.end()) {
            bytecode = itBytecode->second;
        } else {
            // 3. Disk bytecode cache
            if (LoadBytecodeFromDisk(hash, resolvedOptions.targetBackend, bytecode)) {
                m_BytecodeCache[hash] = bytecode;
            } else {
                // 4. Compile shader from source without holding m_Mutex across DXC/FXC compilation
                m_CurrentCompilingShaderName = resolvedOptions.debugName.empty() ? "Shader" : resolvedOptions.debugName;
                m_ActiveShaderCompilations.fetch_add(1, std::memory_order_relaxed);

                lock.unlock();
                auto result = NVRHIShaderCompiler::Compile(resolvedOptions);
                lock.lock();

                m_ActiveShaderCompilations.fetch_sub(1, std::memory_order_relaxed);
                m_TotalShadersCompiled.fetch_add(1, std::memory_order_relaxed);

                if (!result.success || result.bytecode.empty()) {
                    ENG_CORE_ERROR("[NVRHIPipelineCache] Failed to compile shader '{}': {}", resolvedOptions.debugName, result.errorMessage);
                    m_FailedShaders.insert(hash);
                    return nullptr;
                }

                m_FailedShaders.erase(hash);
                bytecode = std::move(result.bytecode);
                m_BytecodeCache[hash] = bytecode;
                SaveBytecodeToDisk(hash, resolvedOptions.targetBackend, bytecode);
            }
        }

        // 5. Create NVRHI Shader instance on the device
        if (device && !bytecode.empty()) {
            nvrhi::ShaderHandle shader = CreateShaderFromBytecode(
                device,
                resolvedOptions.stage,
                bytecode.data(),
                bytecode.size(),
                resolvedOptions.entryPoint,
                resolvedOptions.debugName
            );

            if (shader) {
                m_ShaderCache[cacheKey] = shader;
                ShaderEntry entry;
                entry.hash = hash;
                entry.cacheKey = cacheKey;
                entry.debugName = resolvedOptions.debugName;
                entry.entryPoint = resolvedOptions.entryPoint;
                entry.stage = resolvedOptions.stage;
                entry.backend = resolvedOptions.targetBackend;
                entry.handle = shader;
                m_ShaderEntries[cacheKey] = entry;
            }
            return shader;
        }

        return nullptr;
    }

    nvrhi::BindingLayoutHandle NVRHIPipelineCache::GetOrCreateBindingLayout(
        nvrhi::IDevice* device,
        const nvrhi::BindingLayoutDesc& desc
    ) {
        if (!device) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(m_Mutex);

        uint64_t hash = 14695981039346656037ULL;
        auto hashCombine = [&hash](uint64_t val) {
            hash ^= val;
            hash *= 1099511628211ULL;
        };

        hashCombine(static_cast<uint64_t>(desc.visibility));
        hashCombine(static_cast<uint64_t>(desc.registerSpace));
        hashCombine(desc.registerSpaceIsDescriptorSet ? 1ULL : 0ULL);
        hashCombine(static_cast<uint64_t>(desc.bindingOffsets.shaderResource));
        hashCombine(static_cast<uint64_t>(desc.bindingOffsets.sampler));
        hashCombine(static_cast<uint64_t>(desc.bindingOffsets.constantBuffer));
        hashCombine(static_cast<uint64_t>(desc.bindingOffsets.unorderedAccess));

        for (const auto& item : desc.bindings) {
            hashCombine(static_cast<uint64_t>(item.slot));
            hashCombine(static_cast<uint64_t>(item.type));
            hashCombine(static_cast<uint64_t>(item.size));
        }

        uint64_t fullKey = hash ^ reinterpret_cast<uint64_t>(device);

        auto it = m_BindingLayoutCache.find(fullKey);
        if (it != m_BindingLayoutCache.end() && it->second != nullptr) {
            return it->second;
        }

        auto layout = device->createBindingLayout(desc);
        if (layout) {
            m_BindingLayoutCache[fullKey] = layout;
        } else {
            ENG_CORE_ERROR("[NVRHIPipelineCache] Failed to create binding layout (key={})", fullKey);
        }

        return layout;
    }

    nvrhi::GraphicsPipelineHandle NVRHIPipelineCache::GetOrCreateGraphicsPipeline(
        nvrhi::IDevice* device,
        const nvrhi::GraphicsPipelineDesc& desc,
        const nvrhi::FramebufferInfo& fbInfo,
        uint64_t pipelineKey
    ) {
        if (!device) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(m_Mutex);

        // Compute a key if none was provided
        if (pipelineKey == 0) {
            pipelineKey = 14695981039346656037ULL;
            if (desc.VS) pipelineKey ^= reinterpret_cast<uint64_t>(desc.VS.Get());
            if (desc.PS) pipelineKey ^= (reinterpret_cast<uint64_t>(desc.PS.Get()) << 1);
            if (desc.GS) pipelineKey ^= (reinterpret_cast<uint64_t>(desc.GS.Get()) << 2);
            if (desc.HS) pipelineKey ^= (reinterpret_cast<uint64_t>(desc.HS.Get()) << 3);
            if (desc.DS) pipelineKey ^= (reinterpret_cast<uint64_t>(desc.DS.Get()) << 4);
            pipelineKey ^= static_cast<uint64_t>(desc.primType) * 31;
            for (const auto& layout : desc.bindingLayouts) {
                if (layout) {
                    pipelineKey = pipelineKey * 1099511628211ULL ^ reinterpret_cast<uint64_t>(layout.Get());
                }
            }
        }

        uint64_t fullKey = pipelineKey ^ reinterpret_cast<uint64_t>(device);
        for (size_t i = 0; i < fbInfo.colorFormats.size(); ++i) {
            fullKey = fullKey * 1099511628211ULL ^ (static_cast<uint64_t>(fbInfo.colorFormats[i]) + i * 37ULL);
        }
        fullKey = fullKey * 1099511628211ULL ^ (static_cast<uint64_t>(fbInfo.depthFormat) + 101ULL);
        fullKey = fullKey * 1099511628211ULL ^ static_cast<uint64_t>(fbInfo.sampleCount);
        fullKey = fullKey * 1099511628211ULL ^ static_cast<uint64_t>(fbInfo.sampleQuality);

        auto it = m_GraphicsPipelineCache.find(fullKey);
        if (it != m_GraphicsPipelineCache.end() && it->second != nullptr) {
            return it->second;
        }

        auto pipeline = device->createGraphicsPipeline(desc, fbInfo);
        if (pipeline) {
            m_GraphicsPipelineCache[fullKey] = pipeline;

            GraphicsPipelineEntry entry;
            entry.fullKey = fullKey;
            entry.pipelineKey = pipelineKey;
            entry.handle = pipeline;
            if (desc.VS) entry.shaderHandles.push_back(desc.VS);
            if (desc.PS) entry.shaderHandles.push_back(desc.PS);
            if (desc.GS) entry.shaderHandles.push_back(desc.GS);
            if (desc.HS) entry.shaderHandles.push_back(desc.HS);
            if (desc.DS) entry.shaderHandles.push_back(desc.DS);
            m_GraphicsPipelineEntries[fullKey] = entry;
        } else {
            const std::string vsName = desc.VS ? desc.VS->getDesc().debugName : "<none>";
            const std::string psName = desc.PS ? desc.PS->getDesc().debugName : "<none>";
            ENG_CORE_ERROR("[NVRHIPipelineCache] Failed to create graphics pipeline (key={}, baseKey=0x{:X}, VS='{}', PS='{}', layouts={}, colorRTs={}, depthFmt={}, samples={})",
                fullKey, pipelineKey, vsName, psName,
                desc.bindingLayouts.size(),
                fbInfo.colorFormats.size(),
                static_cast<int>(fbInfo.depthFormat),
                fbInfo.sampleCount);
        }

        return pipeline;
    }

    nvrhi::ComputePipelineHandle NVRHIPipelineCache::GetOrCreateComputePipeline(
        nvrhi::IDevice* device,
        const nvrhi::ComputePipelineDesc& desc,
        uint64_t pipelineKey
    ) {
        if (!device) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(m_Mutex);

        if (pipelineKey == 0 && desc.CS) {
            pipelineKey = reinterpret_cast<uint64_t>(desc.CS.Get());
            for (const auto& layout : desc.bindingLayouts) {
                if (layout) {
                    pipelineKey = pipelineKey * 1099511628211ULL ^ reinterpret_cast<uint64_t>(layout.Get());
                }
            }
        }

        uint64_t fullKey = pipelineKey ^ reinterpret_cast<uint64_t>(device);
        auto it = m_ComputePipelineCache.find(fullKey);
        if (it != m_ComputePipelineCache.end() && it->second != nullptr) {
            return it->second;
        }

        auto pipeline = device->createComputePipeline(desc);
        if (pipeline) {
            m_ComputePipelineCache[fullKey] = pipeline;

            ComputePipelineEntry entry;
            entry.fullKey = fullKey;
            entry.pipelineKey = pipelineKey;
            entry.handle = pipeline;
            entry.shaderHandle = desc.CS;
            m_ComputePipelineEntries[fullKey] = entry;
        } else {
            ENG_CORE_ERROR("[NVRHIPipelineCache] Failed to create compute pipeline (key={})", fullKey);
        }

        return pipeline;
    }

    nvrhi::MeshletPipelineHandle NVRHIPipelineCache::GetOrCreateMeshletPipeline(
        nvrhi::IDevice* device,
        const nvrhi::MeshletPipelineDesc& desc,
        const nvrhi::FramebufferInfo& fbInfo,
        uint64_t pipelineKey
    ) {
        if (!device) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(m_Mutex);

        if (pipelineKey == 0) {
            pipelineKey = 14695981039346656037ULL;
            auto hashCombine = [&pipelineKey](uint64_t val) {
                pipelineKey ^= val;
                pipelineKey *= 1099511628211ULL;
            };

            if (desc.AS) hashCombine(reinterpret_cast<uint64_t>(desc.AS.Get()));
            if (desc.MS) hashCombine(reinterpret_cast<uint64_t>(desc.MS.Get()));
            if (desc.PS) hashCombine(reinterpret_cast<uint64_t>(desc.PS.Get()));

            for (const auto& layout : desc.bindingLayouts) {
                if (layout) hashCombine(reinterpret_cast<uint64_t>(layout.Get()));
            }

            for (const auto& fmt : fbInfo.colorFormats) {
                hashCombine(static_cast<uint64_t>(fmt));
            }
            hashCombine(static_cast<uint64_t>(fbInfo.depthFormat));
            hashCombine(static_cast<uint64_t>(desc.primType));
        }

        uint64_t fullKey = pipelineKey ^ reinterpret_cast<uint64_t>(device);
        auto it = m_MeshletPipelineCache.find(fullKey);
        if (it != m_MeshletPipelineCache.end() && it->second != nullptr) {
            return it->second;
        }

        auto pipeline = device->createMeshletPipeline(desc, fbInfo);
        if (pipeline) {
            m_MeshletPipelineCache[fullKey] = pipeline;

            MeshletPipelineEntry entry;
            entry.fullKey = fullKey;
            entry.pipelineKey = pipelineKey;
            entry.handle = pipeline;
            if (desc.AS) entry.shaderHandles.push_back(desc.AS);
            if (desc.MS) entry.shaderHandles.push_back(desc.MS);
            if (desc.PS) entry.shaderHandles.push_back(desc.PS);
            m_MeshletPipelineEntries[fullKey] = entry;
        } else {
            ENG_CORE_ERROR("[NVRHIPipelineCache] Failed to create meshlet pipeline (key={})", fullKey);
        }

        return pipeline;
    }

    void NVRHIPipelineCache::ClearMemoryCache() {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        m_ShaderCache.clear();
        m_GraphicsPipelineCache.clear();
        m_ComputePipelineCache.clear();
        m_MeshletPipelineCache.clear();
        m_BindingLayoutCache.clear();
        m_BytecodeCache.clear();
        m_ShaderEntries.clear();
        m_GraphicsPipelineEntries.clear();
        m_ComputePipelineEntries.clear();
        m_MeshletPipelineEntries.clear();
        m_FailedShaders.clear();
    }

    void NVRHIPipelineCache::InvalidatePipeline(uint64_t pipelineKey) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        if (pipelineKey == 0) {
            InvalidateAllPipelines();
            return;
        }

        std::vector<uint64_t> gfxToErase;
        for (const auto& [fullKey, entry] : m_GraphicsPipelineEntries) {
            if (entry.pipelineKey == pipelineKey || entry.fullKey == pipelineKey) {
                gfxToErase.push_back(fullKey);
            }
        }
        for (uint64_t k : gfxToErase) {
            m_GraphicsPipelineCache.erase(k);
            m_GraphicsPipelineEntries.erase(k);
        }

        std::vector<uint64_t> compToErase;
        for (const auto& [fullKey, entry] : m_ComputePipelineEntries) {
            if (entry.pipelineKey == pipelineKey || entry.fullKey == pipelineKey) {
                compToErase.push_back(fullKey);
            }
        }
        for (uint64_t k : compToErase) {
            m_ComputePipelineCache.erase(k);
            m_ComputePipelineEntries.erase(k);
        }

        for (const auto& [id, cb] : m_InvalidationCallbacks) {
            if (cb) cb(std::to_string(pipelineKey));
        }
    }

    void NVRHIPipelineCache::InvalidatePipeline(const std::string& shaderNameOrPath) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        if (shaderNameOrPath.empty() || shaderNameOrPath == "*") {
            InvalidateAllPipelines();
            return;
        }

        auto toLowerAscii = [](unsigned char c) noexcept -> char {
            return static_cast<char>(std::tolower(c));
        };

        std::string lowerPattern = shaderNameOrPath;
        std::transform(lowerPattern.begin(), lowerPattern.end(), lowerPattern.begin(), toLowerAscii);
        std::string stemPattern = std::filesystem::path(lowerPattern).stem().string();

        std::unordered_set<nvrhi::IShader*> invalidatedShaderPtrs;

        std::vector<uint64_t> shadersToErase;
        for (const auto& [cacheKey, entry] : m_ShaderEntries) {
            std::string lowerDebug = entry.debugName;
            std::transform(lowerDebug.begin(), lowerDebug.end(), lowerDebug.begin(), toLowerAscii);

            if (lowerDebug.find(lowerPattern) != std::string::npos ||
                lowerDebug.find(stemPattern) != std::string::npos) {
                shadersToErase.push_back(cacheKey);
                if (entry.handle) {
                    invalidatedShaderPtrs.insert(entry.handle.Get());
                }
                m_BytecodeCache.erase(entry.hash);

                // Invalidate disk cache file
                std::error_code ec;
                std::filesystem::path diskPath = GetBackendCacheDir(entry.backend) / (std::to_string(entry.hash) + ".bin");
                std::filesystem::remove(diskPath, ec);
            }
        }

        for (uint64_t k : shadersToErase) {
            m_ShaderCache.erase(k);
            m_ShaderEntries.erase(k);
        }

        // Invalidate graphics pipelines using these shaders
        std::vector<uint64_t> gfxToErase;
        for (const auto& [fullKey, entry] : m_GraphicsPipelineEntries) {
            bool usesInvalid = false;
            for (const auto& sh : entry.shaderHandles) {
                if (sh && invalidatedShaderPtrs.count(sh.Get())) {
                    usesInvalid = true;
                    break;
                }
            }
            if (usesInvalid) {
                gfxToErase.push_back(fullKey);
            }
        }
        for (uint64_t k : gfxToErase) {
            m_GraphicsPipelineCache.erase(k);
            m_GraphicsPipelineEntries.erase(k);
        }

        // Invalidate compute pipelines using these shaders
        std::vector<uint64_t> compToErase;
        for (const auto& [fullKey, entry] : m_ComputePipelineEntries) {
            if (entry.shaderHandle && invalidatedShaderPtrs.count(entry.shaderHandle.Get())) {
                compToErase.push_back(fullKey);
            }
        }
        for (uint64_t k : compToErase) {
            m_ComputePipelineCache.erase(k);
            m_ComputePipelineEntries.erase(k);
        }

        m_FailedShaders.clear();

        ENG_CORE_INFO("[NVRHIPipelineCache] Invalidated {} shaders and {} PSOs matching '{}'",
            shadersToErase.size(), gfxToErase.size() + compToErase.size(), shaderNameOrPath);

        // Notify callbacks
        for (const auto& [id, cb] : m_InvalidationCallbacks) {
            if (cb) cb(shaderNameOrPath);
        }
    }

    void NVRHIPipelineCache::InvalidateShader(const std::string& shaderNameOrPath) {
        InvalidatePipeline(shaderNameOrPath);
    }

    void NVRHIPipelineCache::InvalidateAllPipelines() {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        m_ShaderCache.clear();
        m_GraphicsPipelineCache.clear();
        m_ComputePipelineCache.clear();
        m_BytecodeCache.clear();
        m_ShaderEntries.clear();
        m_GraphicsPipelineEntries.clear();
        m_ComputePipelineEntries.clear();
        m_FailedShaders.clear();

        ENG_CORE_INFO("[NVRHIPipelineCache] All cached shaders and PSOs invalidated.");

        for (const auto& [id, cb] : m_InvalidationCallbacks) {
            if (cb) cb("*");
        }
    }

    void NVRHIPipelineCache::RegisterInvalidationCallback(const std::string& listenerId, InvalidationCallback callback) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        m_InvalidationCallbacks[listenerId] = std::move(callback);
    }

    void NVRHIPipelineCache::UnregisterInvalidationCallback(const std::string& listenerId) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        m_InvalidationCallbacks.erase(listenerId);
    }

    void NVRHIPipelineCache::ClearDiskCache() {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        if (m_CacheDir.empty()) return;

        std::error_code ec;
        std::filesystem::remove_all(m_CacheDir, ec);
        std::filesystem::create_directories(m_CacheDir / "D3D11", ec);
        std::filesystem::create_directories(m_CacheDir / "D3D12", ec);
        std::filesystem::create_directories(m_CacheDir / "Vulkan", ec);
    }

    PrecompileShadersReport NVRHIPipelineCache::PrecompileEngineShaders(
        NVRHIBackend backend,
        const std::filesystem::path& outputCacheDir
    ) {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        if (!m_Initialized) Init();

        NVRHIShaderCompiler::Init();

        struct ShaderSpec {
            std::string source;
            const char* entryPoint;
            nvrhi::ShaderType stage;
            const char* debugName;
        };

        const std::string deferredSrc = LoadDeferredShadingSource();
        const std::string pbrSrc = LoadStandardPBRSource();
        const std::string postSrc = LoadPostProcessSource();
        const std::string decalSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/DeferredDecal.hlsl", EmbeddedShaders::DeferredDecal);
        const std::string skySrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/ProceduralSky.hlsl", EmbeddedShaders::ProceduralSky);
        const std::string fogSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/VolumetricFog.hlsl", EmbeddedShaders::VolumetricFog);
        const std::string cloudsSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/VolumetricClouds.hlsl", EmbeddedShaders::VolumetricClouds);
        const std::string ssrSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/SSR.hlsl", EmbeddedShaders::SSR);
        const std::string ssgiSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/SSGI.hlsl", EmbeddedShaders::SSGI);
        const std::string sssSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/SubsurfaceScattering.hlsl", EmbeddedShaders::SubsurfaceScattering);
        const std::string taaSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/TAA.hlsl", EmbeddedShaders::TAA);
        const std::string tsrSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/TSR.hlsl", EmbeddedShaders::TSR);
        const std::string dofSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/DepthOfField.hlsl", EmbeddedShaders::DepthOfField);
        const std::string mbSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/MotionBlur.hlsl", EmbeddedShaders::MotionBlur);
        const std::string pSimSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/ParticleSimulate.hlsl", EmbeddedShaders::ParticleSimulate);
        const std::string pRenSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/ParticleRender.hlsl", EmbeddedShaders::ParticleRender);
        const std::string hizSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/HiZGenerate.hlsl", EmbeddedShaders::HiZGenerate);
        const std::string instCullSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/InstanceCulling.hlsl", EmbeddedShaders::InstanceCulling);
        const std::string twoPassSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/TwoPassCulling.hlsl", EmbeddedShaders::TwoPassCulling);
        const std::string overlaySrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/EditorOverlay.hlsl", EmbeddedShaders::EditorOverlay);
        const std::string uiSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/Renderer2D_UI.hlsl", EmbeddedShaders::Renderer2D_UI);

        std::vector<ShaderSpec> specs = {
            { deferredSrc, "gbufferVS", nvrhi::ShaderType::Vertex, "Deferred_GBufferVS" },
            { deferredSrc, "gbufferPS", nvrhi::ShaderType::Pixel, "Deferred_GBufferPS" },
            { deferredSrc, "gbufferFallbackPS", nvrhi::ShaderType::Pixel, "Deferred_GBufferFallbackPS" },
            { deferredSrc, "fullscreenVS", nvrhi::ShaderType::Vertex, "Deferred_FullscreenVS" },
            { deferredSrc, "ssaoPS", nvrhi::ShaderType::Pixel, "Deferred_SSAO_PS" },
            { deferredSrc, "ssaoBlurPS", nvrhi::ShaderType::Pixel, "Deferred_SSAOBlur_PS" },
            { deferredSrc, "deferredLightingPS", nvrhi::ShaderType::Pixel, "Deferred_Lighting_PS" },
            { deferredSrc, "clusterCullingCS", nvrhi::ShaderType::Compute, "Deferred_ClusterCulling_CS" },
            { deferredSrc, "emissivePS", nvrhi::ShaderType::Pixel, "Deferred_EmissiveForward_PS" },
            { deferredSrc, "translucentPS", nvrhi::ShaderType::Pixel, "Deferred_TranslucentForward_PS" },
            { pbrSrc, "mainVS", nvrhi::ShaderType::Vertex, "StandardPBR_VS" },
            { pbrSrc, "mainPS", nvrhi::ShaderType::Pixel, "StandardPBR_PS" },
            { pbrSrc, "shadowVS", nvrhi::ShaderType::Vertex, "StandardPBR_ShadowVS" },
            { decalSrc, "decalVS", nvrhi::ShaderType::Vertex, "DeferredDecal_VS" },
            { decalSrc, "decalPS", nvrhi::ShaderType::Pixel, "DeferredDecal_PS" },
            { postSrc, "postProcessVS", nvrhi::ShaderType::Vertex, "PostProcess_VS" },
            { postSrc, "bloomDownsamplePS", nvrhi::ShaderType::Pixel, "PostProcess_BloomDownsamplePS" },
            { postSrc, "bloomUpsamplePS", nvrhi::ShaderType::Pixel, "PostProcess_BloomUpsamplePS" },
            { postSrc, "compositePS", nvrhi::ShaderType::Pixel, "PostProcess_CompositePS" },
            { postSrc, "bloomDownsampleCS", nvrhi::ShaderType::Compute, "PostProcess_BloomDownsampleCS" },
            { postSrc, "bloomUpsampleCS", nvrhi::ShaderType::Compute, "PostProcess_BloomUpsampleCS" },
            { skySrc, "skyVS", nvrhi::ShaderType::Vertex, "ProceduralSky_VS" },
            { skySrc, "skyPS", nvrhi::ShaderType::Pixel, "ProceduralSky_PS" },
            { fogSrc, "volumetricFogVS", nvrhi::ShaderType::Vertex, "VolumetricFog_VS" },
            { fogSrc, "volumetricFogPS", nvrhi::ShaderType::Pixel, "VolumetricFog_PS" },
            { fogSrc, "volumetricFogBlurPS", nvrhi::ShaderType::Pixel, "VolumetricFogBlur_PS" },
            { fogSrc, "volumetricFogCombinePS", nvrhi::ShaderType::Pixel, "VolumetricFogCombine_PS" },
            { cloudsSrc, "cloudsVS", nvrhi::ShaderType::Vertex, "VolumetricClouds_VS" },
            { cloudsSrc, "cloudsPS", nvrhi::ShaderType::Pixel, "VolumetricClouds_PS" },
            { cloudsSrc, "cloudsCombinePS", nvrhi::ShaderType::Pixel, "VolumetricCloudsCombine_PS" },
            { ssrSrc, "ssrVS", nvrhi::ShaderType::Vertex, "SSR_VS" },
            { ssrSrc, "ssrPS", nvrhi::ShaderType::Pixel, "SSR_PS" },
            { ssrSrc, "ssrBlurPS", nvrhi::ShaderType::Pixel, "SSRBlur_PS" },
            { ssrSrc, "ssrSSGICombinePS", nvrhi::ShaderType::Pixel, "SSRSSGICombine_PS" },
            { ssgiSrc, "ssgiVS", nvrhi::ShaderType::Vertex, "SSGI_VS" },
            { ssgiSrc, "ssgiPS", nvrhi::ShaderType::Pixel, "SSGI_PS" },
            { ssgiSrc, "ssgiBlurPS", nvrhi::ShaderType::Pixel, "SSGIBlur_PS" },
            { sssSrc, "subsurfacePS", nvrhi::ShaderType::Pixel, "Subsurface_PS" },
            { taaSrc, "taaVS", nvrhi::ShaderType::Vertex, "TAA_VS" },
            { taaSrc, "taaPS", nvrhi::ShaderType::Pixel, "TAA_PS" },
            { tsrSrc, "main", nvrhi::ShaderType::Compute, "TSR_CS" },
            { dofSrc, "dofVS", nvrhi::ShaderType::Vertex, "DepthOfField_VS" },
            { dofSrc, "dofPS", nvrhi::ShaderType::Pixel, "DepthOfField_PS" },
            { mbSrc, "motionBlurVS", nvrhi::ShaderType::Vertex, "MotionBlur_VS" },
            { mbSrc, "motionBlurPS", nvrhi::ShaderType::Pixel, "MotionBlur_PS" },
            { pSimSrc, "ParticleSimulateCS", nvrhi::ShaderType::Compute, "ParticleSimulateCS" },
            { pRenSrc, "particleVS", nvrhi::ShaderType::Vertex, "ParticleRenderVS" },
            { pRenSrc, "particlePS", nvrhi::ShaderType::Pixel, "ParticleRenderPS" },
            { hizSrc, "HiZDownsampleCS", nvrhi::ShaderType::Compute, "HiZDownsampleCS" },
            { instCullSrc, "InstanceCullingCS", nvrhi::ShaderType::Compute, "InstanceCullingCS" },
            { twoPassSrc, "TwoPassCullCS", nvrhi::ShaderType::Compute, "TwoPassCullCS" },
            { overlaySrc, "selectionSilhouetteVS", nvrhi::ShaderType::Vertex, "EditorOverlay_SilhouetteVS" },
            { overlaySrc, "selectionSilhouettePS", nvrhi::ShaderType::Pixel, "EditorOverlay_SilhouettePS" },
            { overlaySrc, "selectionOutlineVS", nvrhi::ShaderType::Vertex, "EditorOverlay_OutlineVS" },
            { overlaySrc, "selectionOutlinePS", nvrhi::ShaderType::Pixel, "EditorOverlay_OutlinePS" },
            { overlaySrc, "gizmoVS", nvrhi::ShaderType::Vertex, "EditorOverlay_GizmoVS" },
            { overlaySrc, "gizmoPS", nvrhi::ShaderType::Pixel, "EditorOverlay_GizmoPS" },
            { overlaySrc, "editorGridPS", nvrhi::ShaderType::Pixel, "EditorOverlay_GridPS" },
            { uiSrc, "mainVS", nvrhi::ShaderType::Vertex, "Renderer2D_UI_VS" },
            { uiSrc, "mainPS", nvrhi::ShaderType::Pixel, "Renderer2D_UI_PS" }
        };

        const std::filesystem::path targetBackendDir = outputCacheDir.empty()
            ? std::filesystem::path{}
            : (outputCacheDir / BackendDirName(backend));

        PrecompileShadersReport report;
        report.TotalEntries = specs.size();

        for (const auto& spec : specs) {
            if (spec.source.empty()) {
                report.FailedCount++;
                report.FailedShaders.push_back(spec.debugName);
                continue;
            }

            ShaderCompileOptions opt;
            opt.source = spec.source;
            opt.entryPoint = spec.entryPoint;
            opt.stage = spec.stage;
            opt.targetBackend = backend;
            opt.debugName = spec.debugName;

            uint64_t hash = NVRHIShaderCompiler::ComputeHash(opt);
            std::vector<uint8_t> bytecode;
            bool loadedFromCache = false;

            auto itMem = m_BytecodeCache.find(hash);
            if (itMem != m_BytecodeCache.end() && !itMem->second.empty()) {
                bytecode = itMem->second;
                loadedFromCache = true;
            } else if (!targetBackendDir.empty() && ReadBytecodeFile(targetBackendDir / (std::to_string(hash) + ".bin"), bytecode)) {
                m_BytecodeCache[hash] = bytecode;
                loadedFromCache = true;
            } else if (LoadBytecodeFromDisk(hash, backend, bytecode)) {
                m_BytecodeCache[hash] = bytecode;
                loadedFromCache = true;
            }

            if (loadedFromCache) {
                if (!targetBackendDir.empty()) {
                    std::filesystem::path outFile = targetBackendDir / (std::to_string(hash) + ".bin");
                    std::error_code ec;
                    if (!std::filesystem::exists(outFile, ec)) {
                        WriteBytecodeFile(targetBackendDir, hash, bytecode);
                    }
                }
                report.CachedCount++;
                continue;
            }

            auto result = NVRHIShaderCompiler::Compile(opt);
            if (result.success && !result.bytecode.empty()) {
                m_BytecodeCache[hash] = result.bytecode;
                SaveBytecodeToDisk(hash, backend, result.bytecode);
                if (!targetBackendDir.empty()) {
                    WriteBytecodeFile(targetBackendDir, hash, result.bytecode);
                }
                report.CompiledCount++;
            } else {
                report.FailedCount++;
                report.FailedShaders.push_back(std::string(spec.debugName) + ": " + result.errorMessage);
            }
        }

        return report;
    }

    size_t NVRHIPipelineCache::GetCachedShaderCount() const {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        return m_ShaderCache.size();
    }

    size_t NVRHIPipelineCache::GetCachedPipelineCount() const {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        return m_GraphicsPipelineCache.size() + m_ComputePipelineCache.size();
    }

    size_t NVRHIPipelineCache::GetActiveShaderCompilationCount() const {
        size_t inFlight = 0;
        {
            std::unique_lock<std::recursive_mutex> lock(m_Mutex);
            inFlight = m_InFlightShaders.size();
        }
        return inFlight + m_ActiveShaderCompilations.load(std::memory_order_relaxed);
    }

    bool NVRHIPipelineCache::IsCompilingShaders() const {
        return GetActiveShaderCompilationCount() > 0;
    }

    uint32_t NVRHIPipelineCache::GetTotalShadersCompiled() const {
        return m_TotalShadersCompiled.load(std::memory_order_relaxed);
    }

    std::string NVRHIPipelineCache::GetCurrentCompilingShaderName() const {
        std::unique_lock<std::recursive_mutex> lock(m_Mutex);
        return m_CurrentCompilingShaderName;
    }

}
