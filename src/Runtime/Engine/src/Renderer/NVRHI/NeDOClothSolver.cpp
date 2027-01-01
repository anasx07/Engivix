#include "Engivix/Renderer/NVRHI/NeDOClothSolver.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Core/Log.h"
#include "EmbeddedShaders.h"

#include <algorithm>
#include <fstream>
#include <unordered_set>

#ifndef ENG_CORE_ASSERT
#define ENG_CORE_ASSERT(condition, message) ENG_CHECK(condition, message)
#endif

namespace Engivix {

    NeDOClothSolver::~NeDOClothSolver() {
        Shutdown();
    }

    std::expected<void, ClothError> NeDOClothSolver::Initialize(nvrhi::IDevice* device) {
        if (m_Initialized) {
            Shutdown();
        }
        if (!device) {
            ENG_CORE_ERROR("[NeDOClothSolver] Cannot initialize with null NVRHI device.");
            return std::unexpected(ClothError::NullDevice);
        }

        m_Device = device;

        // Constant buffer for simulation parameters
        nvrhi::BufferDesc cbDesc;
        cbDesc.byteSize = sizeof(NeDOClothSimCB);
        cbDesc.isConstantBuffer = true;
        cbDesc.isVolatile = true;
        cbDesc.maxVersions = 64;
        cbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
        cbDesc.keepInitialState = true;
        cbDesc.debugName = "NeDOCloth_SimCB";
        m_SimCB = m_Device->createBuffer(cbDesc);
        if (!m_SimCB) {
            Shutdown();
            return std::unexpected(ClothError::BufferAllocationFailed);
        }

        // Default dummy weights buffer so binding set is always valid even before LoadWeights
        nvrhi::BufferDesc wDesc;
        wDesc.byteSize = sizeof(float) * 16;
        wDesc.structStride = sizeof(float);
        wDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        wDesc.keepInitialState = true;
        wDesc.debugName = "NeDOCloth_DefaultWeights";
        m_WeightsBuffer = m_Device->createBuffer(wDesc);
        if (!m_WeightsBuffer) {
            Shutdown();
            return std::unexpected(ClothError::BufferAllocationFailed);
        }

        if (!CreatePipelines()) {
            ENG_CORE_ERROR("[NeDOClothSolver] Failed to create compute pipelines.");
            Shutdown();
            return std::unexpected(ClothError::ShaderCompilationFailed);
        }

        m_Initialized = true;
        ENG_CORE_INFO("[NeDOClothSolver] Initialized cross-GPU NVRHI compute solver (NeDO + XPBD fallback).");
        return {};
    }

    void NeDOClothSolver::Shutdown() noexcept {
        m_BindingSet = nullptr;
        m_PredictPipeline = nullptr;
        m_SolveXPBDPipeline = nullptr;
        m_NeDOStepPipeline = nullptr;
        m_FinalizePipeline = nullptr;
        m_BindingLayout = nullptr;

        m_PredictShader = nullptr;
        m_SolveXPBDShader = nullptr;
        m_NeDOStepShader = nullptr;
        m_FinalizeShader = nullptr;

        m_SimCB = nullptr;
        m_PositionsBuffer = nullptr;
        m_PrevPositionsBuffer = nullptr;
        m_VelocitiesBuffer = nullptr;
        m_EdgesBuffer = nullptr;
        m_WeightsBuffer = nullptr;

        m_VertexCount = 0;
        m_EdgeCount = 0;
        m_WeightsCount = 0;
        m_HasNeuralWeights = false;
        m_Initialized = false;
        m_Device = nullptr;
    }

    bool NeDOClothSolver::CreatePipelines() {
        ENG_CORE_ASSERT(m_Device != nullptr, "NeDOClothSolver::CreatePipelines requires a valid device");
        if (!m_Device) return false;

        NVRHIBackend backend = NVRHIBackend::D3D12;
        if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D11) backend = NVRHIBackend::D3D11;
        else if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) backend = NVRHIBackend::Vulkan;

        auto compileCS = [&](const char* entryPoint, const char* debugName) -> nvrhi::ShaderHandle {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::NeDOClothSimulate);
            opt.entryPoint = entryPoint;
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = debugName;
            return NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        };

        m_PredictShader = compileCS("CS_PredictPositions", "NeDO_PredictPositions");
        m_SolveXPBDShader = compileCS("CS_SolveXPBD", "NeDO_SolveXPBD");
        m_NeDOStepShader = compileCS("CS_NeDOStep", "NeDO_NeuralStep");
        m_FinalizeShader = compileCS("CS_FinalizeVelocities", "NeDO_FinalizeVelocities");

        if (!m_PredictShader || !m_SolveXPBDShader || !m_NeDOStepShader || !m_FinalizeShader) {
            return false;
        }

        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));   // t0: Edges
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1));   // t1: NeDO Weights
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));   // u0: Positions
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));   // u1: PrevPositions
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2));   // u2: Velocities
        m_BindingLayout = m_Device->createBindingLayout(layoutDesc);
        if (!m_BindingLayout) return false;

        auto makePipeline = [&](nvrhi::IShader* shader) -> nvrhi::ComputePipelineHandle {
            nvrhi::ComputePipelineDesc desc;
            desc.setComputeShader(shader);
            desc.addBindingLayout(m_BindingLayout.Get());
            return m_Device->createComputePipeline(desc);
        };

        m_PredictPipeline = makePipeline(m_PredictShader.Get());
        m_SolveXPBDPipeline = makePipeline(m_SolveXPBDShader.Get());
        m_NeDOStepPipeline = makePipeline(m_NeDOStepShader.Get());
        m_FinalizePipeline = makePipeline(m_FinalizeShader.Get());

        return m_PredictPipeline && m_SolveXPBDPipeline && m_NeDOStepPipeline && m_FinalizePipeline;
    }

    std::vector<NeDOClothEdge> NeDOClothSolver::BuildEdgesFromTriangles(
        std::span<const glm::vec3> restPositions,
        std::span<const uint32_t> triangleIndices
    ) {
        std::vector<NeDOClothEdge> edges;
        edges.reserve(triangleIndices.size());

        std::unordered_set<uint64_t> seen;
        seen.reserve(triangleIndices.size());

        auto addEdge = [&](uint32_t a, uint32_t b) {
            if (a == b || a >= restPositions.size() || b >= restPositions.size()) return;
            const uint32_t lo = std::min(a, b);
            const uint32_t hi = std::max(a, b);
            const uint64_t key = (static_cast<uint64_t>(lo) << 32) | static_cast<uint64_t>(hi);
            if (seen.insert(key).second) {
                ENG_CORE_ASSERT(lo < restPositions.size() && hi < restPositions.size(), "Edge vertex index out of bounds");
                NeDOClothEdge edge;
                edge.VertexA = lo;
                edge.VertexB = hi;
                edge.RestLength = glm::length(restPositions[hi] - restPositions[lo]);
                edge.Compliance = 0.0f;
                edges.push_back(edge);
            }
        };

        for (size_t i = 0; i + 2 < triangleIndices.size(); i += 3) {
            ENG_CORE_ASSERT(i + 2 < triangleIndices.size(), "Triangle index out of bounds");
            const uint32_t i0 = triangleIndices[i];
            const uint32_t i1 = triangleIndices[i + 1];
            const uint32_t i2 = triangleIndices[i + 2];
            addEdge(i0, i1);
            addEdge(i1, i2);
            addEdge(i2, i0);
        }

        return edges;
    }

    std::expected<void, ClothError> NeDOClothSolver::CreateClothMesh(
        nvrhi::ICommandList* cl,
        std::span<const glm::vec3> restPositions,
        std::span<const uint32_t> triangleIndices,
        std::span<const uint32_t> pinnedVertices
    ) {
        if (!m_Initialized || !m_Device) return std::unexpected(ClothError::NotInitialized);
        if (!cl) return std::unexpected(ClothError::NullCommandList);
        if (restPositions.empty()) return std::unexpected(ClothError::EmptyInput);
        if (restPositions.size() > kMaxClothVertices) return std::unexpected(ClothError::VertexLimitExceeded);

        m_VertexCount = static_cast<uint32_t>(restPositions.size());
        std::vector<NeDOClothEdge> edges = BuildEdgesFromTriangles(restPositions, triangleIndices);
        m_EdgeCount = static_cast<uint32_t>(edges.size());

        std::vector<uint8_t> pinnedMask(m_VertexCount, 0);
        for (uint32_t idx : pinnedVertices) {
            if (idx < m_VertexCount) {
                pinnedMask[idx] = 1;
            }
        }

        std::vector<glm::vec4> posData(m_VertexCount);
        std::vector<glm::vec4> zeroVel(m_VertexCount, glm::vec4(0.0f));
        for (uint32_t i = 0; i < m_VertexCount; ++i) {
            ENG_CORE_ASSERT(i < restPositions.size(), "Vertex index out of bounds");
            const float invMass = pinnedMask[i] ? 0.0f : 1.0f;
            posData[i] = glm::vec4(restPositions[i], invMass);
        }

        auto createRWBuffer = [&](const char* name, size_t byteSize) -> nvrhi::BufferHandle {
            nvrhi::BufferDesc desc;
            desc.byteSize = byteSize;
            desc.structStride = sizeof(glm::vec4);
            desc.canHaveUAVs = true;
            desc.initialState = nvrhi::ResourceStates::UnorderedAccess;
            desc.keepInitialState = true;
            desc.debugName = name;
            return m_Device->createBuffer(desc);
        };

        const size_t vertBytes = static_cast<size_t>(m_VertexCount) * sizeof(glm::vec4);
        m_PositionsBuffer = createRWBuffer("NeDOCloth_Positions", vertBytes);
        m_PrevPositionsBuffer = createRWBuffer("NeDOCloth_PrevPositions", vertBytes);
        m_VelocitiesBuffer = createRWBuffer("NeDOCloth_Velocities", vertBytes);

        if (!m_PositionsBuffer || !m_PrevPositionsBuffer || !m_VelocitiesBuffer) {
            return std::unexpected(ClothError::BufferAllocationFailed);
        }

        cl->writeBuffer(m_PositionsBuffer.Get(), posData.data(), vertBytes);
        cl->writeBuffer(m_PrevPositionsBuffer.Get(), posData.data(), vertBytes);
        cl->writeBuffer(m_VelocitiesBuffer.Get(), zeroVel.data(), vertBytes);

        // Edge buffer (at least 1 dummy edge if mesh has no triangles)
        if (edges.empty()) {
            edges.push_back(NeDOClothEdge{});
        }
        nvrhi::BufferDesc edgeDesc;
        edgeDesc.byteSize = edges.size() * sizeof(NeDOClothEdge);
        edgeDesc.structStride = sizeof(NeDOClothEdge);
        edgeDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        edgeDesc.keepInitialState = true;
        edgeDesc.debugName = "NeDOCloth_Edges";
        m_EdgesBuffer = m_Device->createBuffer(edgeDesc);
        if (!m_EdgesBuffer) return std::unexpected(ClothError::BufferAllocationFailed);
        cl->writeBuffer(m_EdgesBuffer.Get(), edges.data(), edgeDesc.byteSize);

        // Rebuild binding set on next Step
        m_BindingSet = nullptr;
        return {};
    }

    std::expected<void, ClothError> NeDOClothSolver::SaveWeightsToFile(
        std::string_view filePath,
        const NeDOWeightsHeader& header,
        std::span<const float> weights
    ) {
        if (weights.size() > kMaxNeDOWeights) {
            return std::unexpected(ClothError::WeightsLimitExceeded);
        }

        std::ofstream out(std::string(filePath), std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return std::unexpected(ClothError::FileWriteFailed);

        NeDOWeightsHeader h = header;
        h.Magic = NeDOWeightsHeader::kMagic;
        h.TotalFloatCount = static_cast<uint32_t>(weights.size());
        out.write(reinterpret_cast<const char*>(&h), static_cast<std::streamsize>(sizeof(NeDOWeightsHeader)));
        if (!weights.empty()) {
            out.write(reinterpret_cast<const char*>(weights.data()), static_cast<std::streamsize>(weights.size_bytes()));
        }
        if (!out.good()) return std::unexpected(ClothError::FileWriteFailed);
        return {};
    }

    std::expected<void, ClothError> NeDOClothSolver::LoadWeightsFromFile(
        nvrhi::ICommandList* cl,
        std::string_view filePath
    ) {
        if (!cl) return std::unexpected(ClothError::NullCommandList);

        std::ifstream in(std::string(filePath), std::ios::binary);
        if (!in.is_open()) {
            ENG_CORE_WARN("[NeDOClothSolver] Weights file not found '{}', using XPBD fallback.", filePath);
            return std::unexpected(ClothError::FileNotFound);
        }

        NeDOWeightsHeader header{};
        in.read(reinterpret_cast<char*>(&header), static_cast<std::streamsize>(sizeof(NeDOWeightsHeader)));
        if (!in || !header.IsValid()) {
            ENG_CORE_ERROR("[NeDOClothSolver] Invalid .nedo weights header in '{}'.", filePath);
            return std::unexpected(ClothError::InvalidHeader);
        }

        if (header.TotalFloatCount > kMaxNeDOWeights) {
            ENG_CORE_ERROR("[NeDOClothSolver] Weights count {} exceeds safety limit.", header.TotalFloatCount);
            return std::unexpected(ClothError::WeightsLimitExceeded);
        }

        std::vector<float> weights(header.TotalFloatCount);
        in.read(reinterpret_cast<char*>(weights.data()), static_cast<std::streamsize>(std::span<const float>(weights).size_bytes()));
        if (!in) {
            ENG_CORE_ERROR("[NeDOClothSolver] Truncated .nedo weights payload in '{}'.", filePath);
            return std::unexpected(ClothError::TruncatedPayload);
        }

        return LoadWeightsFromMemory(cl, header, weights);
    }

    std::expected<void, ClothError> NeDOClothSolver::LoadWeightsFromMemory(
        nvrhi::ICommandList* cl,
        const NeDOWeightsHeader& header,
        std::span<const float> weights
    ) {
        if (!m_Initialized || !m_Device) return std::unexpected(ClothError::NotInitialized);
        if (!cl) return std::unexpected(ClothError::NullCommandList);
        if (weights.empty()) return std::unexpected(ClothError::EmptyInput);
        if (weights.size() > kMaxNeDOWeights) return std::unexpected(ClothError::WeightsLimitExceeded);

        nvrhi::BufferDesc wDesc;
        wDesc.byteSize = weights.size_bytes();
        wDesc.structStride = sizeof(float);
        wDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        wDesc.keepInitialState = true;
        wDesc.debugName = "NeDOCloth_NeuralWeights";
        nvrhi::BufferHandle newBuf = m_Device->createBuffer(wDesc);
        if (!newBuf) return std::unexpected(ClothError::BufferAllocationFailed);

        cl->writeBuffer(newBuf.Get(), weights.data(), wDesc.byteSize);
        m_WeightsBuffer = newBuf;
        m_HiddenDim = header.HiddenDim > 0 ? header.HiddenDim : 32;
        m_WeightsCount = static_cast<uint32_t>(weights.size());
        m_HasNeuralWeights = true;
        m_BindingSet = nullptr; // Force binding set rebuild with new weights buffer

        ENG_CORE_INFO("[NeDOClothSolver] Loaded NeDO neural weights ({} floats, HiddenDim={}).",
            m_WeightsCount, m_HiddenDim);
        return {};
    }

    void NeDOClothSolver::Step(nvrhi::ICommandList* cl, const NeDOClothStepParams& params) {
        ENG_CORE_ASSERT(cl != nullptr, "NeDOClothSolver::Step requires a valid command list");
        if (!m_Initialized || !cl || m_VertexCount == 0 || !m_PositionsBuffer || !m_EdgesBuffer) {
            return;
        }

        if (!m_BindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SimCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_EdgesBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_WeightsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_PositionsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_PrevPositionsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_VelocitiesBuffer.Get()));
            m_BindingSet = m_Device->createBindingSet(setDesc, m_BindingLayout.Get());
            if (!m_BindingSet) return;
        }

        const uint32_t substeps = std::max(1u, params.Substeps);
        const uint32_t iterations = std::max(1u, params.SolverIterations);
        const float substepDt = std::max(params.DeltaTime, 1e-5f) / static_cast<float>(substeps);
        const uint32_t groupsX = (m_VertexCount + 63u) / 64u;

        NeDOClothSimCB cb{};
        cb.GravityAndDt = glm::vec4(params.Gravity, substepDt);
        cb.WindAndDamping = glm::vec4(params.Wind, params.Damping);
        cb.SphereCollider = params.SphereCollider;
        cb.Params = glm::vec4(
            params.Stiffness,
            params.FloorHeight,
            params.FloorCollisionEnabled ? 1.0f : 0.0f,
            m_HasNeuralWeights ? 1.0f : 0.0f
        );
        cb.VertexCount = m_VertexCount;
        cb.EdgeCount = m_EdgeCount;
        cb.HiddenDim = m_HiddenDim;
        cb.WeightsCount = m_WeightsCount;
        cl->writeBuffer(m_SimCB.Get(), &cb, sizeof(cb));

        nvrhi::IComputePipeline* solverPipe = m_HasNeuralWeights
            ? m_NeDOStepPipeline.Get()
            : m_SolveXPBDPipeline.Get();

        for (uint32_t s = 0; s < substeps; ++s) {
            {
                nvrhi::ComputeState state;
                state.setPipeline(m_PredictPipeline.Get());
                state.addBindingSet(m_BindingSet.Get());
                cl->setComputeState(state);
                cl->dispatch(groupsX, 1, 1);
            }

            for (uint32_t it = 0; it < iterations; ++it) {
                nvrhi::ComputeState state;
                state.setPipeline(solverPipe);
                state.addBindingSet(m_BindingSet.Get());
                cl->setComputeState(state);
                cl->dispatch(groupsX, 1, 1);
            }

            {
                nvrhi::ComputeState state;
                state.setPipeline(m_FinalizePipeline.Get());
                state.addBindingSet(m_BindingSet.Get());
                cl->setComputeState(state);
                cl->dispatch(groupsX, 1, 1);
            }
        }
    }

} // namespace Engivix
