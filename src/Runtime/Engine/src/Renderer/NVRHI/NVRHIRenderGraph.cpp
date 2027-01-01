#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <queue>
#include <sstream>
#include <iomanip>

namespace Engivix {

    // -------------------------------------------------------------------------
    // Render Graph Resource Pool
    // -------------------------------------------------------------------------
    NVRHIRenderGraphPool& NVRHIRenderGraphPool::Get() {
        static NVRHIRenderGraphPool instance;
        return instance;
    }

    nvrhi::TextureHandle NVRHIRenderGraphPool::LeaseTexture(
        nvrhi::IDevice* device,
        const RGTextureDesc& desc,
        uint32_t frameIndex,
        nvrhi::ResourceStates* outCurrentState,
        bool* outReused
    ) {
        if (outReused) *outReused = false;
        if (!device) return nullptr;

        std::lock_guard<std::mutex> lock(m_Mutex);

        for (auto& entry : m_Textures) {
            if (!entry.inUse && entry.desc.IsCompatible(desc)) {
                entry.inUse = true;
                entry.lastFrameUsed = frameIndex;
                if (outCurrentState) *outCurrentState = entry.currentState;
                if (outReused) *outReused = true;
                return entry.texture;
            }
        }

        // Allocate new physical texture
        nvrhi::TextureDesc nvrhiDesc;
        nvrhiDesc.width = desc.width;
        nvrhiDesc.height = desc.height;
        nvrhiDesc.depth = desc.depth;
        nvrhiDesc.arraySize = desc.arraySize;
        nvrhiDesc.mipLevels = desc.mipLevels;
        nvrhiDesc.sampleCount = desc.sampleCount;
        nvrhiDesc.format = desc.format;
        nvrhiDesc.dimension = desc.dimension;
        nvrhiDesc.isRenderTarget = desc.isRenderTarget;
        nvrhiDesc.isUAV = desc.isUAV;
        nvrhiDesc.isTypeless = desc.isTypeless;
        nvrhiDesc.clearValue = desc.clearColor;
        nvrhiDesc.useClearValue = desc.useClearValue;
        nvrhiDesc.initialState = nvrhi::ResourceStates::Common;
        nvrhiDesc.keepInitialState = true;
        nvrhiDesc.debugName = "RG_TransientTexture";

        nvrhi::TextureHandle newTex = device->createTexture(nvrhiDesc);
        if (!newTex) {
            ENG_CORE_ERROR("[RenderGraphPool] Failed to allocate transient texture: '{}' ({}x{}, format={})",
                nvrhiDesc.debugName, desc.width, desc.height, static_cast<int>(desc.format));
            return nullptr;
        }

        PooledTexture entry;
        entry.texture = newTex;
        entry.desc = desc;
        entry.currentState = nvrhi::ResourceStates::Common;
        entry.inUse = true;
        entry.lastFrameUsed = frameIndex;
        if (outCurrentState) *outCurrentState = entry.currentState;
        m_Textures.push_back(entry);

        return newTex;
    }

    void NVRHIRenderGraphPool::ReleaseTexture(
        nvrhi::TextureHandle texture,
        const RGTextureDesc& desc,
        uint32_t frameIndex,
        nvrhi::ResourceStates finalState
    ) {
        if (!texture) return;

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto& entry : m_Textures) {
            if (entry.texture.Get() == texture.Get()) {
                entry.inUse = false;
                entry.lastFrameUsed = frameIndex;
                entry.currentState = finalState;
                return;
            }
        }
    }

    nvrhi::BufferHandle NVRHIRenderGraphPool::LeaseBuffer(
        nvrhi::IDevice* device,
        const RGBufferDesc& desc,
        uint32_t frameIndex,
        nvrhi::ResourceStates* outCurrentState,
        bool* outReused
    ) {
        if (outReused) *outReused = false;
        if (!device) return nullptr;

        std::lock_guard<std::mutex> lock(m_Mutex);

        for (auto& entry : m_Buffers) {
            if (!entry.inUse && entry.desc.IsCompatible(desc)) {
                entry.inUse = true;
                entry.lastFrameUsed = frameIndex;
                if (outCurrentState) *outCurrentState = entry.currentState;
                if (outReused) *outReused = true;
                return entry.buffer;
            }
        }

        nvrhi::BufferDesc nvrhiDesc;
        nvrhiDesc.byteSize = desc.byteSize;
        nvrhiDesc.structStride = desc.structStride;
        nvrhiDesc.format = desc.format;
        nvrhiDesc.canHaveUAVs = desc.canHaveUAV;
        nvrhiDesc.canHaveRawViews = desc.canHaveRawViews;
        nvrhiDesc.isVertexBuffer = desc.isVertexBuffer;
        nvrhiDesc.isIndexBuffer = desc.isIndexBuffer;
        nvrhiDesc.isConstantBuffer = desc.isConstantBuffer;
        nvrhiDesc.isDrawIndirectArgs = desc.isDrawIndirectArgs;
        nvrhiDesc.isVolatile = desc.isVolatile;
        nvrhiDesc.initialState = nvrhi::ResourceStates::Common;
        nvrhiDesc.keepInitialState = true;
        nvrhiDesc.debugName = "RG_TransientBuffer";

        nvrhi::BufferHandle newBuf = device->createBuffer(nvrhiDesc);
        if (!newBuf) {
            ENG_CORE_ERROR("[RenderGraphPool] Failed to allocate transient buffer: '{}' ({} bytes)",
                nvrhiDesc.debugName, desc.byteSize);
            return nullptr;
        }

        PooledBuffer entry;
        entry.buffer = newBuf;
        entry.desc = desc;
        entry.currentState = nvrhi::ResourceStates::Common;
        entry.inUse = true;
        entry.lastFrameUsed = frameIndex;
        if (outCurrentState) *outCurrentState = entry.currentState;
        m_Buffers.push_back(entry);

        return newBuf;
    }

    void NVRHIRenderGraphPool::ReleaseBuffer(
        nvrhi::BufferHandle buffer,
        const RGBufferDesc& desc,
        uint32_t frameIndex,
        nvrhi::ResourceStates finalState
    ) {
        if (!buffer) return;

        std::lock_guard<std::mutex> lock(m_Mutex);
        for (auto& entry : m_Buffers) {
            if (entry.buffer.Get() == buffer.Get()) {
                entry.inUse = false;
                entry.lastFrameUsed = frameIndex;
                entry.currentState = finalState;
                return;
            }
        }
    }

    void NVRHIRenderGraphPool::Tick(uint32_t currentFrameIndex) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        constexpr uint32_t MAX_IDLE_FRAMES = 120;

        m_Textures.erase(
            std::remove_if(m_Textures.begin(), m_Textures.end(), [&](const PooledTexture& e) {
                return !e.inUse && (currentFrameIndex > e.lastFrameUsed + MAX_IDLE_FRAMES);
            }),
            m_Textures.end()
        );

        m_Buffers.erase(
            std::remove_if(m_Buffers.begin(), m_Buffers.end(), [&](const PooledBuffer& e) {
                return !e.inUse && (currentFrameIndex > e.lastFrameUsed + MAX_IDLE_FRAMES);
            }),
            m_Buffers.end()
        );
    }

    void NVRHIRenderGraphPool::Clear() {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Textures.clear();
        m_Buffers.clear();
    }

    size_t NVRHIRenderGraphPool::GetPoolTextureCount() const {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Textures.size();
    }

    size_t NVRHIRenderGraphPool::GetAllocatedVRAMBytes() const {
        std::lock_guard<std::mutex> lock(m_Mutex);
        size_t total = 0;
        for (const auto& t : m_Textures) {
            total += t.desc.GetEstimatedByteSize();
        }
        for (const auto& b : m_Buffers) {
            total += b.desc.byteSize;
        }
        return total;
    }

    // -------------------------------------------------------------------------
    // Pass Context
    // -------------------------------------------------------------------------
    nvrhi::ITexture* RGPassContext::GetTexture(RGTextureHandle handle) const {
        return graph ? graph->GetTexture(handle) : nullptr;
    }

    nvrhi::IBuffer* RGPassContext::GetBuffer(RGBufferHandle handle) const {
        return graph ? graph->GetBuffer(handle) : nullptr;
    }

    // -------------------------------------------------------------------------
    // Pass Builder
    // -------------------------------------------------------------------------
    struct NVRHIRenderGraph::Impl {
        struct RGTextureNode {
            std::string name;
            RGTextureDesc desc;
            bool isImported = false;
            nvrhi::TextureHandle importedTexture;
            nvrhi::TextureHandle physicalTexture;
            nvrhi::ResourceStates currentState = nvrhi::ResourceStates::Unknown;
            nvrhi::ResourceStates initialState = nvrhi::ResourceStates::Unknown;

            uint32_t firstUsePass = ~0u;
            uint32_t lastUsePass = 0;
            uint32_t readCount = 0;
            uint32_t writeCount = 0;
        };

        struct RGBufferNode {
            std::string name;
            RGBufferDesc desc;
            bool isImported = false;
            nvrhi::BufferHandle importedBuffer;
            nvrhi::BufferHandle physicalBuffer;
            nvrhi::ResourceStates currentState = nvrhi::ResourceStates::Unknown;
            nvrhi::ResourceStates initialState = nvrhi::ResourceStates::Unknown;

            uint32_t firstUsePass = ~0u;
            uint32_t lastUsePass = 0;
            uint32_t readCount = 0;
            uint32_t writeCount = 0;
        };

        std::unordered_map<RGTextureHandle, RGTextureNode> textures;
        std::unordered_map<RGBufferHandle, RGBufferNode> buffers;
        std::vector<NRGPass> passes;
        std::vector<uint32_t> executionOrder;

        uint32_t nextTextureId = 1;
        uint32_t nextBufferId = 1;
        bool compiled = false;
        RGStats stats;
    };

    RGPassBuilder::RGPassBuilder(NVRHIRenderGraph& graph, uint32_t passIndex)
        : m_Graph(graph), m_PassIndex(passIndex) {}

    RGPassBuilder& RGPassBuilder::Read(RGTextureHandle handle, nvrhi::ResourceStates state) {
        if (handle == RG_INVALID_TEXTURE) return *this;
        auto& pass = m_Graph.m_Impl->passes[m_PassIndex];
        pass.textureAccesses.push_back({ handle, state, false });
        m_Graph.m_Impl->textures[handle].readCount++;
        return *this;
    }

    RGPassBuilder& RGPassBuilder::Write(RGTextureHandle handle, nvrhi::ResourceStates state) {
        if (handle == RG_INVALID_TEXTURE) return *this;
        auto& pass = m_Graph.m_Impl->passes[m_PassIndex];
        pass.textureAccesses.push_back({ handle, state, true });
        m_Graph.m_Impl->textures[handle].writeCount++;
        return *this;
    }

    RGPassBuilder& RGPassBuilder::ReadWrite(RGTextureHandle handle, nvrhi::ResourceStates state) {
        if (handle == RG_INVALID_TEXTURE) return *this;
        auto& pass = m_Graph.m_Impl->passes[m_PassIndex];
        pass.textureAccesses.push_back({ handle, state, true });
        m_Graph.m_Impl->textures[handle].readCount++;
        m_Graph.m_Impl->textures[handle].writeCount++;
        return *this;
    }

    RGPassBuilder& RGPassBuilder::Read(RGBufferHandle handle, nvrhi::ResourceStates state) {
        if (handle == RG_INVALID_BUFFER) return *this;
        auto& pass = m_Graph.m_Impl->passes[m_PassIndex];
        pass.bufferAccesses.push_back({ handle, state, false });
        m_Graph.m_Impl->buffers[handle].readCount++;
        return *this;
    }

    RGPassBuilder& RGPassBuilder::Write(RGBufferHandle handle, nvrhi::ResourceStates state) {
        if (handle == RG_INVALID_BUFFER) return *this;
        auto& pass = m_Graph.m_Impl->passes[m_PassIndex];
        pass.bufferAccesses.push_back({ handle, state, true });
        m_Graph.m_Impl->buffers[handle].writeCount++;
        return *this;
    }

    RGPassBuilder& RGPassBuilder::SetQueue(nvrhi::CommandQueue queue) {
        m_Graph.m_Impl->passes[m_PassIndex].queue = queue;
        return *this;
    }

    RGPassBuilder& RGPassBuilder::SetHasSideEffects(bool sideEffects) {
        m_Graph.m_Impl->passes[m_PassIndex].hasSideEffects = sideEffects;
        return *this;
    }

    // -------------------------------------------------------------------------
    // Render Graph
    // -------------------------------------------------------------------------
    NVRHIRenderGraph::NVRHIRenderGraph()
        : m_Impl(std::make_unique<Impl>()) {}

    NVRHIRenderGraph::~NVRHIRenderGraph() = default;

    NVRHIRenderGraph::NVRHIRenderGraph(NVRHIRenderGraph&&) noexcept = default;
    NVRHIRenderGraph& NVRHIRenderGraph::operator=(NVRHIRenderGraph&&) noexcept = default;

    void NVRHIRenderGraph::Reset() {
        if (m_Impl) {
            m_Impl->textures.clear();
            m_Impl->buffers.clear();
            m_Impl->passes.clear();
            m_Impl->executionOrder.clear();
            m_Impl->nextTextureId = 1;
            m_Impl->nextBufferId = 1;
            m_Impl->compiled = false;
            m_Impl->stats = RGStats{};
        }
    }

    RGTextureHandle NVRHIRenderGraph::CreateTransientTexture(const std::string& name, const RGTextureDesc& desc) {
        RGTextureHandle handle{ m_Impl->nextTextureId++ };
        Impl::RGTextureNode node;
        node.name = name.empty() ? ("TransientTex_" + std::to_string(handle.id)) : name;
        node.desc = desc;
        node.isImported = false;
        node.currentState = nvrhi::ResourceStates::Common;
        node.initialState = nvrhi::ResourceStates::Common;
        m_Impl->textures[handle] = std::move(node);
        return handle;
    }

    RGBufferHandle NVRHIRenderGraph::CreateTransientBuffer(const std::string& name, const RGBufferDesc& desc) {
        RGBufferHandle handle{ m_Impl->nextBufferId++ };
        Impl::RGBufferNode node;
        node.name = name.empty() ? ("TransientBuf_" + std::to_string(handle.id)) : name;
        node.desc = desc;
        node.isImported = false;
        node.currentState = nvrhi::ResourceStates::Common;
        node.initialState = nvrhi::ResourceStates::Common;
        m_Impl->buffers[handle] = std::move(node);
        return handle;
    }

    RGTextureHandle NVRHIRenderGraph::ImportTexture(
        const std::string& name,
        nvrhi::ITexture* externalTexture,
        nvrhi::ResourceStates initialState
    ) {
        RGTextureHandle handle{ m_Impl->nextTextureId++ };
        Impl::RGTextureNode node;
        node.name = name.empty() ? ("ImportedTex_" + std::to_string(handle.id)) : name;
        node.isImported = true;
        node.importedTexture = externalTexture;
        node.physicalTexture = externalTexture;
        node.currentState = initialState;
        node.initialState = initialState;

        if (externalTexture) {
            const auto& d = externalTexture->getDesc();
            node.desc.width = d.width;
            node.desc.height = d.height;
            node.desc.depth = d.depth;
            node.desc.arraySize = d.arraySize;
            node.desc.mipLevels = d.mipLevels;
            node.desc.sampleCount = d.sampleCount;
            node.desc.format = d.format;
            node.desc.isRenderTarget = d.isRenderTarget;
            node.desc.isUAV = d.isUAV;
            node.desc.isTypeless = d.isTypeless;
        }

        m_Impl->textures[handle] = std::move(node);
        return handle;
    }

    RGBufferHandle NVRHIRenderGraph::ImportBuffer(
        const std::string& name,
        nvrhi::IBuffer* externalBuffer,
        nvrhi::ResourceStates initialState
    ) {
        RGBufferHandle handle{ m_Impl->nextBufferId++ };
        Impl::RGBufferNode node;
        node.name = name.empty() ? ("ImportedBuf_" + std::to_string(handle.id)) : name;
        node.isImported = true;
        node.importedBuffer = externalBuffer;
        node.physicalBuffer = externalBuffer;
        node.currentState = initialState;
        node.initialState = initialState;

        if (externalBuffer) {
            const auto& d = externalBuffer->getDesc();
            node.desc.byteSize = d.byteSize;
            node.desc.format = d.format;
        }

        m_Impl->buffers[handle] = std::move(node);
        return handle;
    }

    void NVRHIRenderGraph::AddPass(
        const std::string& name,
        const std::function<void(RGPassBuilder&)>& setup,
        const std::function<void(RGPassContext&)>& execute
    ) {
        uint32_t passIndex = static_cast<uint32_t>(m_Impl->passes.size());
        NRGPass pass;
        pass.name = name;
        pass.passIndex = passIndex;
        pass.execute = execute;
        m_Impl->passes.push_back(std::move(pass));

        RGPassBuilder builder(*this, passIndex);
        if (setup) {
            setup(builder);
        }
    }

    bool NVRHIRenderGraph::Compile() {
        if (m_Impl->passes.empty()) {
            m_Impl->compiled = true;
            return true;
        }

        uint32_t numPasses = static_cast<uint32_t>(m_Impl->passes.size());

        // 1. Dead Pass Culling
        // A pass is dead if it has no side effects, writes to resources that are never read downstream,
        // and does not write to imported (external/display) resources.
        bool changed = true;
        while (changed) {
            changed = false;
            for (auto& pass : m_Impl->passes) {
                if (pass.isCulled || pass.hasSideEffects) continue;

                bool hasUsefulOutput = false;
                for (const auto& w : pass.textureAccesses) {
                    if (!w.isWrite) continue;
                    auto it = m_Impl->textures.find(w.handle);
                    if (it != m_Impl->textures.end()) {
                        if (it->second.isImported || it->second.readCount > 0) {
                            hasUsefulOutput = true;
                            break;
                        }
                    }
                }

                if (!hasUsefulOutput) {
                    for (const auto& w : pass.bufferAccesses) {
                        if (!w.isWrite) continue;
                        auto it = m_Impl->buffers.find(w.handle);
                        if (it != m_Impl->buffers.end()) {
                            if (it->second.isImported || it->second.readCount > 0) {
                                hasUsefulOutput = true;
                                break;
                            }
                        }
                    }
                }

                if (!hasUsefulOutput) {
                    pass.isCulled = true;
                    changed = true;
                    // Decrement reads of this now-culled pass
                    for (const auto& r : pass.textureAccesses) {
                        if (!r.isWrite && m_Impl->textures[r.handle].readCount > 0) {
                            m_Impl->textures[r.handle].readCount--;
                        }
                    }
                    for (const auto& r : pass.bufferAccesses) {
                        if (!r.isWrite && m_Impl->buffers[r.handle].readCount > 0) {
                            m_Impl->buffers[r.handle].readCount--;
                        }
                    }
                }
            }
        }

        // 2. Dependency Graph & Topological Sort
        // Build hazard dependencies (RAW, WAR, WAW) across passes
        std::vector<std::vector<uint32_t>> adj(numPasses);
        std::vector<uint32_t> inDegree(numPasses, 0);

        auto addEdge = [&](uint32_t from, uint32_t to) {
            if (from == to || from >= numPasses || to >= numPasses) return;
            if (m_Impl->passes[from].isCulled || m_Impl->passes[to].isCulled) return;
            auto& edges = adj[from];
            if (std::find(edges.begin(), edges.end(), to) == edges.end()) {
                edges.push_back(to);
                inDegree[to]++;
            }
        };

        // Collect writers and readers per resource
        struct ResourcePassAccess {
            std::vector<uint32_t> writers;
            std::vector<uint32_t> readers;
        };
        std::unordered_map<uint32_t, ResourcePassAccess> texAccess;
        std::unordered_map<uint32_t, ResourcePassAccess> bufAccess;

        for (uint32_t i = 0; i < numPasses; ++i) {
            if (m_Impl->passes[i].isCulled) continue;

            for (const auto& acc : m_Impl->passes[i].textureAccesses) {
                if (acc.isWrite) {
                    texAccess[acc.handle.id].writers.push_back(i);
                } else {
                    texAccess[acc.handle.id].readers.push_back(i);
                }
            }

            for (const auto& acc : m_Impl->passes[i].bufferAccesses) {
                if (acc.isWrite) {
                    bufAccess[acc.handle.id].writers.push_back(i);
                } else {
                    bufAccess[acc.handle.id].readers.push_back(i);
                }
            }
        }

        auto resolveResourceHazards = [&](const std::unordered_map<uint32_t, ResourcePassAccess>& resourceMap) {
            for (const auto& [resId, access] : resourceMap) {
                const auto& writers = access.writers;
                const auto& readers = access.readers;

                if (writers.empty()) continue;

                if (writers.size() == 1) {
                    uint32_t W = writers[0];
                    for (uint32_t R : readers) {
                        if (R != W) {
                            addEdge(W, R); // RAW
                        }
                    }
                } else {
                    // Multiple writers: chain in declaration order
                    for (size_t w = 0; w + 1 < writers.size(); ++w) {
                        addEdge(writers[w], writers[w + 1]); // WAW
                    }

                    for (uint32_t R : readers) {
                        if (R <= writers[0]) {
                            if (R != writers[0]) {
                                addEdge(writers[0], R);
                                if (writers.size() > 1) {
                                    addEdge(R, writers[1]); // WAR
                                }
                            }
                        } else if (R >= writers.back()) {
                            if (R != writers.back()) {
                                addEdge(writers.back(), R);
                            }
                        } else {
                            for (size_t w = 0; w + 1 < writers.size(); ++w) {
                                if (writers[w] <= R && R <= writers[w + 1]) {
                                    if (R != writers[w]) addEdge(writers[w], R);
                                    if (R != writers[w + 1]) addEdge(R, writers[w + 1]);
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        };

        resolveResourceHazards(texAccess);
        resolveResourceHazards(bufAccess);

        uint32_t activePassCount = 0;
        for (uint32_t i = 0; i < numPasses; ++i) {
            if (!m_Impl->passes[i].isCulled) activePassCount++;
        }

        // Kahn's algorithm for topological sort
        std::queue<uint32_t> q;
        for (uint32_t i = 0; i < numPasses; ++i) {
            if (!m_Impl->passes[i].isCulled && inDegree[i] == 0) {
                q.push(i);
            }
        }

        m_Impl->executionOrder.clear();
        while (!q.empty()) {
            uint32_t u = q.front();
            q.pop();
            m_Impl->executionOrder.push_back(u);

            for (uint32_t v : adj[u]) {
                if (--inDegree[v] == 0) {
                    q.push(v);
                }
            }
        }

        // Cycle guard: if graph had cycles, salvage unculled passes
        if (m_Impl->executionOrder.size() < activePassCount) {
            ENG_CORE_ERROR("[RenderGraph] Cycle detected in render graph dependency DAG! Culled: {}, Active: {}, Resolved: {}",
                m_Impl->stats.culledPasses, activePassCount, m_Impl->executionOrder.size());
            for (uint32_t i = 0; i < numPasses; ++i) {
                if (!m_Impl->passes[i].isCulled &&
                    std::find(m_Impl->executionOrder.begin(), m_Impl->executionOrder.end(), i) == m_Impl->executionOrder.end()) {
                    m_Impl->executionOrder.push_back(i);
                }
            }
        }

        // 3. Resource Lifetime Analysis
        for (auto& [handle, node] : m_Impl->textures) {
            node.firstUsePass = ~0u;
            node.lastUsePass = 0;
        }
        for (auto& [handle, node] : m_Impl->buffers) {
            node.firstUsePass = ~0u;
            node.lastUsePass = 0;
        }

        // For each active pass in execution order, update firstUsePass and lastUsePass
        for (uint32_t execIdx = 0; execIdx < static_cast<uint32_t>(m_Impl->executionOrder.size()); ++execIdx) {
            uint32_t passIdx = m_Impl->executionOrder[execIdx];
            const auto& pass = m_Impl->passes[passIdx];

            for (const auto& acc : pass.textureAccesses) {
                auto& node = m_Impl->textures[acc.handle];
                node.firstUsePass = std::min(node.firstUsePass, execIdx);
                node.lastUsePass = std::max(node.lastUsePass, execIdx);
            }

            for (const auto& acc : pass.bufferAccesses) {
                auto& node = m_Impl->buffers[acc.handle];
                node.firstUsePass = std::min(node.firstUsePass, execIdx);
                node.lastUsePass = std::max(node.lastUsePass, execIdx);
            }
        }

        // 4. Compute Graph Statistics
        m_Impl->stats.totalPasses = numPasses;
        m_Impl->stats.executedPasses = static_cast<uint32_t>(m_Impl->executionOrder.size());
        m_Impl->stats.culledPasses = numPasses - m_Impl->stats.executedPasses;

        m_Impl->stats.theoreticalVRAMBytes = 0;
        m_Impl->stats.totalTransientTextures = 0;
        m_Impl->stats.totalTransientBuffers = 0;

        for (const auto& [handle, node] : m_Impl->textures) {
            if (!node.isImported && node.firstUsePass <= node.lastUsePass) {
                m_Impl->stats.totalTransientTextures++;
                m_Impl->stats.theoreticalVRAMBytes += node.desc.GetEstimatedByteSize();
            }
        }
        for (const auto& [handle, node] : m_Impl->buffers) {
            if (!node.isImported && node.firstUsePass <= node.lastUsePass) {
                m_Impl->stats.totalTransientBuffers++;
                m_Impl->stats.theoreticalVRAMBytes += node.desc.byteSize;
            }
        }

        m_Impl->compiled = true;
        return true;
    }

    void NVRHIRenderGraph::Execute(nvrhi::ICommandList* cl, nvrhi::IDevice* device, uint32_t frameIndex) {
        if (!m_Impl->compiled) {
            Compile();
        }
        if (m_Impl->executionOrder.empty()) return;

        auto& pool = NVRHIRenderGraphPool::Get();
        pool.Tick(frameIndex);

        m_Impl->stats.physicalTexturesLeased = 0;
        m_Impl->stats.physicalTexturesReused = 0;

        std::unordered_map<RGTextureHandle, nvrhi::TextureHandle> leasedTextures;
        std::unordered_map<RGBufferHandle, nvrhi::BufferHandle> leasedBuffers;

        RGPassContext ctx;
        ctx.commandList = cl;
        ctx.device = device;
        ctx.graph = this;

        size_t currentActiveVRAMBytes = 0;
        size_t peakActiveVRAMBytes = 0;

        for (uint32_t execIdx = 0; execIdx < static_cast<uint32_t>(m_Impl->executionOrder.size()); ++execIdx) {
            uint32_t passIdx = m_Impl->executionOrder[execIdx];
            auto& pass = m_Impl->passes[passIdx];

            // 1. Lease resources whose lifetime begins at this pass
            for (auto& [handle, node] : m_Impl->textures) {
                if (!node.isImported && node.firstUsePass == execIdx) {
                    bool reused = false;
                    node.physicalTexture = pool.LeaseTexture(device, node.desc, frameIndex, &node.currentState, &reused);
                    leasedTextures[handle] = node.physicalTexture;
                    m_Impl->stats.physicalTexturesLeased++;
                    if (reused) {
                        m_Impl->stats.physicalTexturesReused++;
                    }
                    currentActiveVRAMBytes += node.desc.GetEstimatedByteSize();
                }
            }

            for (auto& [handle, node] : m_Impl->buffers) {
                if (!node.isImported && node.firstUsePass == execIdx) {
                    bool reused = false;
                    node.physicalBuffer = pool.LeaseBuffer(device, node.desc, frameIndex, &node.currentState, &reused);
                    leasedBuffers[handle] = node.physicalBuffer;
                    currentActiveVRAMBytes += node.desc.byteSize;
                }
            }

            if (currentActiveVRAMBytes > peakActiveVRAMBytes) {
                peakActiveVRAMBytes = currentActiveVRAMBytes;
            }

            // 2. Automatic State Transitions & Barriers
            if (cl) {
                bool anyBarrier = false;
                for (const auto& acc : pass.textureAccesses) {
                    auto it = m_Impl->textures.find(acc.handle);
                    if (it == m_Impl->textures.end()) continue;
                    auto& node = it->second;
                    nvrhi::ITexture* tex = node.physicalTexture.Get();
                    if (tex && node.currentState != acc.state) {
                        cl->setTextureState(tex, nvrhi::AllSubresources, acc.state);
                        node.currentState = acc.state;
                        anyBarrier = true;
                    }
                }

                for (const auto& acc : pass.bufferAccesses) {
                    auto it = m_Impl->buffers.find(acc.handle);
                    if (it == m_Impl->buffers.end()) continue;
                    auto& node = it->second;
                    nvrhi::IBuffer* buf = node.physicalBuffer.Get();
                    if (buf && node.currentState != acc.state) {
                        cl->setBufferState(buf, acc.state);
                        node.currentState = acc.state;
                        anyBarrier = true;
                    }
                }

                if (anyBarrier) {
                    cl->commitBarriers();
                }
            }

            // 3. Execute Pass Lambda
            if (pass.execute) {
                pass.execute(ctx);
            }

            // 4. Release resources whose lifetime ends at this pass back to the pool
            // This immediately allows subsequent passes with matching specs to alias/reuse the memory!
            for (auto& [handle, node] : m_Impl->textures) {
                if (!node.isImported && node.lastUsePass == execIdx) {
                    if (node.physicalTexture) {
                        pool.ReleaseTexture(node.physicalTexture, node.desc, frameIndex, node.currentState);
                        node.physicalTexture = nullptr;
                    }
                    currentActiveVRAMBytes -= node.desc.GetEstimatedByteSize();
                }
            }

            for (auto& [handle, node] : m_Impl->buffers) {
                if (!node.isImported && node.lastUsePass == execIdx) {
                    if (node.physicalBuffer) {
                        pool.ReleaseBuffer(node.physicalBuffer, node.desc, frameIndex, node.currentState);
                        node.physicalBuffer = nullptr;
                    }
                    currentActiveVRAMBytes -= node.desc.byteSize;
                }
            }
        }

        // Finalize VRAM stats from pool
        m_Impl->stats.actualVRAMBytes = peakActiveVRAMBytes > 0 ? peakActiveVRAMBytes : pool.GetAllocatedVRAMBytes();
        if (m_Impl->stats.theoreticalVRAMBytes > m_Impl->stats.actualVRAMBytes) {
            m_Impl->stats.savedVRAMBytes = m_Impl->stats.theoreticalVRAMBytes - m_Impl->stats.actualVRAMBytes;
            m_Impl->stats.vramSavingsPercent = (static_cast<float>(m_Impl->stats.savedVRAMBytes) /
                                          static_cast<float>(m_Impl->stats.theoreticalVRAMBytes)) * 100.0f;
        } else {
            m_Impl->stats.savedVRAMBytes = 0;
            m_Impl->stats.vramSavingsPercent = 0.0f;
        }
    }

    nvrhi::ITexture* NVRHIRenderGraph::GetTexture(RGTextureHandle handle) const {
        if (!m_Impl) return nullptr;
        auto it = m_Impl->textures.find(handle);
        if (it != m_Impl->textures.end()) {
            return it->second.physicalTexture.Get();
        }
        return nullptr;
    }

    nvrhi::IBuffer* NVRHIRenderGraph::GetBuffer(RGBufferHandle handle) const {
        if (!m_Impl) return nullptr;
        auto it = m_Impl->buffers.find(handle);
        if (it != m_Impl->buffers.end()) {
            return it->second.physicalBuffer.Get();
        }
        return nullptr;
    }

    const RGStats& NVRHIRenderGraph::GetStats() const {
        return m_Impl->stats;
    }

    const std::vector<uint32_t>& NVRHIRenderGraph::GetExecutionOrder() const {
        return m_Impl->executionOrder;
    }

    std::string NVRHIRenderGraph::DumpGraphText() const {
        if (!m_Impl) return "";
        std::stringstream ss;
        ss << "================ NVRHI Render Graph Execution Plan ================\n";
        ss << "Total Passes: " << m_Impl->stats.totalPasses
           << ", Executed: " << m_Impl->stats.executedPasses
           << ", Culled: " << m_Impl->stats.culledPasses << "\n";
        ss << "Transient Textures: " << m_Impl->stats.totalTransientTextures
           << ", Theoretical VRAM: " << (m_Impl->stats.theoreticalVRAMBytes / (1024 * 1024)) << " MB"
           << ", Physical VRAM: " << (m_Impl->stats.actualVRAMBytes / (1024 * 1024)) << " MB"
           << " (Saved: " << std::fixed << std::setprecision(1) << m_Impl->stats.vramSavingsPercent << "%)\n\n";

        ss << "--- Passes in Topological Execution Order ---\n";
        for (uint32_t i = 0; i < static_cast<uint32_t>(m_Impl->executionOrder.size()); ++i) {
            uint32_t pIdx = m_Impl->executionOrder[i];
            const auto& pass = m_Impl->passes[pIdx];
            ss << "[" << i << "] Pass: " << pass.name
               << " (Queue: " << (pass.queue == nvrhi::CommandQueue::Compute ? "Compute" : "Graphics") << ")\n";

            for (const auto& acc : pass.textureAccesses) {
                auto it = m_Impl->textures.find(acc.handle);
                std::string tName = (it != m_Impl->textures.end()) ? it->second.name : "Unknown";
                ss << "     " << (acc.isWrite ? "WRITE -> " : "READ  <- ") << tName
                   << " (State: " << static_cast<int>(acc.state) << ")\n";
            }
        }

        ss << "\n--- Transient Resource Lifetimes ---\n";
        for (const auto& [handle, node] : m_Impl->textures) {
            if (!node.isImported) {
                ss << "Tex #" << handle << " '" << node.name << "' ("
                   << node.desc.width << "x" << node.desc.height << "): "
                   << "Active [Pass " << node.firstUsePass << " -> Pass " << node.lastUsePass << "]\n";
            }
        }
        ss << "===================================================================\n";
        return ss.str();
    }

    std::string NVRHIRenderGraph::DumpGraphViz() const {
        if (!m_Impl) return "";
        std::stringstream ss;
        ss << "digraph NVRHIRenderGraph {\n";
        ss << "  rankdir=LR;\n";
        ss << "  node [shape=box, style=rounded];\n";

        for (uint32_t pIdx : m_Impl->executionOrder) {
            const auto& pass = m_Impl->passes[pIdx];
            ss << "  pass_" << pIdx << " [label=\"" << pass.name << "\", fillcolor=\"#E3F2FD\", style=\"filled,rounded\"];\n";
        }

        for (const auto& [handle, node] : m_Impl->textures) {
            std::string color = node.isImported ? "#FFF3E0" : "#E8F5E9";
            ss << "  tex_" << handle << " [label=\"" << node.name << "\", shape=ellipse, fillcolor=\"" << color << "\", style=filled];\n";
        }

        for (uint32_t pIdx : m_Impl->executionOrder) {
            const auto& pass = m_Impl->passes[pIdx];
            for (const auto& acc : pass.textureAccesses) {
                if (acc.isWrite) {
                    ss << "  pass_" << pIdx << " -> tex_" << acc.handle << ";\n";
                } else {
                    ss << "  tex_" << acc.handle << " -> pass_" << pIdx << ";\n";
                }
            }
        }

        ss << "}\n";
        return ss.str();
    }

}
