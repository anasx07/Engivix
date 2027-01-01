#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Engivix {

    enum class ClothError : uint8_t {
        NullDevice,
        NullCommandList,
        NotInitialized,
        EmptyInput,
        VertexLimitExceeded,
        BufferAllocationFailed,
        ShaderCompilationFailed,
        FileNotFound,
        FileWriteFailed,
        InvalidHeader,
        WeightsLimitExceeded,
        TruncatedPayload
    };

    // -------------------------------------------------------------------------
    // NeDO Binary Weights Header (.nedo format)
    // Compact GNN weights (~110K params) exported from NVIDIA NeDO
    // -------------------------------------------------------------------------
    struct NeDOWeightsHeader {
        static constexpr std::array<char, 4> kMagic{ 'N', 'E', 'D', 'O' };

        std::array<char, 4> Magic = kMagic;
        uint32_t Version = 1;
        uint32_t HiddenDim = 32;
        uint32_t NumMessagePassingLayers = 2;
        uint32_t TotalFloatCount = 0;

        [[nodiscard]] constexpr bool IsValid() const noexcept {
            return Magic == kMagic && Version == 1 && TotalFloatCount > 0;
        }
    };

    static_assert(std::is_trivially_copyable_v<NeDOWeightsHeader>,
        "NeDOWeightsHeader must be trivially copyable for binary serialization");
    static_assert(sizeof(NeDOWeightsHeader) == 20,
        "NeDOWeightsHeader must remain tightly packed (20 bytes)");

    struct NeDOClothEdge {
        uint32_t VertexA = 0;
        uint32_t VertexB = 0;
        float RestLength = 0.0f;
        float Compliance = 0.0f;
    };

    struct NeDOClothStepParams {
        glm::vec3 Gravity = { 0.0f, -9.81f, 0.0f };
        glm::vec3 Wind = { 0.0f, 0.0f, 0.0f };
        float DeltaTime = 1.0f / 60.0f;
        float Stiffness = 0.85f;
        float BendingStiffness = 0.25f;
        float Damping = 0.02f;
        float FloorHeight = 0.0f;
        bool FloorCollisionEnabled = true;
        uint32_t SolverIterations = 8;
        uint32_t Substeps = 2;
        // Optional sphere collider (xyz = center, w = radius; radius <= 0 disables)
        glm::vec4 SphereCollider = { 0.0f, 0.0f, 0.0f, 0.0f };
    };

    struct alignas(16) NeDOClothSimCB {
        glm::vec4 GravityAndDt{ 0.0f, -9.81f, 0.0f, 1.0f / 60.0f };
        glm::vec4 WindAndDamping{ 0.0f, 0.0f, 0.0f, 0.02f };
        glm::vec4 SphereCollider{ 0.0f };
        glm::vec4 Params{ 0.85f, 0.0f, 1.0f, 0.0f };
        uint32_t VertexCount = 0;
        uint32_t EdgeCount = 0;
        uint32_t HiddenDim = 32;
        uint32_t WeightsCount = 0;
    };

    // -------------------------------------------------------------------------
    // NeDOClothSolver
    // Cross-GPU NVRHI Compute Shader cloth solver supporting:
    //   1) NVIDIA NeDO GNN iterative optimization (when .nedo weights loaded)
    //   2) Built-in XPBD/VBD fallback (when no weights are loaded)
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API NeDOClothSolver {
    public:
        static constexpr size_t kMaxClothVertices = 1'000'000;
        static constexpr size_t kMaxNeDOWeights = 16uz * 1024uz * 1024uz;

        NeDOClothSolver() = default;
        ~NeDOClothSolver();

        NeDOClothSolver(const NeDOClothSolver&) = delete;
        NeDOClothSolver& operator=(const NeDOClothSolver&) = delete;
        NeDOClothSolver(NeDOClothSolver&&) noexcept = default;
        NeDOClothSolver& operator=(NeDOClothSolver&&) noexcept = default;

        [[nodiscard]] std::expected<void, ClothError> Initialize(nvrhi::IDevice* device);
        void Shutdown() noexcept;
        [[nodiscard]] bool IsInitialized() const noexcept { return m_Initialized; }

        // Builds cloth topology & GPU buffers from an indexed triangle mesh
        [[nodiscard]] std::expected<void, ClothError> CreateClothMesh(
            nvrhi::ICommandList* cl,
            std::span<const glm::vec3> restPositions,
            std::span<const uint32_t> triangleIndices,
            std::span<const uint32_t> pinnedVertices = {}
        );

        // Loads .nedo binary weights from disk and uploads to GPU
        [[nodiscard]] std::expected<void, ClothError> LoadWeightsFromFile(
            nvrhi::ICommandList* cl,
            std::string_view filePath
        );

        // Loads weights directly from memory (useful for procedural/tests)
        [[nodiscard]] std::expected<void, ClothError> LoadWeightsFromMemory(
            nvrhi::ICommandList* cl,
            const NeDOWeightsHeader& header,
            std::span<const float> weights
        );

        // Writes a .nedo binary weights file (helper for exporters/tests)
        [[nodiscard]] static std::expected<void, ClothError> SaveWeightsToFile(
            std::string_view filePath,
            const NeDOWeightsHeader& header,
            std::span<const float> weights
        );

        // Runs one simulation frame on the GPU command list
        void Step(nvrhi::ICommandList* cl, const NeDOClothStepParams& params);

        [[nodiscard]] bool HasNeuralWeights() const noexcept { return m_HasNeuralWeights; }
        [[nodiscard]] uint32_t GetVertexCount() const noexcept { return m_VertexCount; }
        [[nodiscard]] uint32_t GetEdgeCount() const noexcept { return m_EdgeCount; }

        [[nodiscard]] nvrhi::IBuffer* GetPositionsBuffer() const noexcept { return m_PositionsBuffer.Get(); }
        [[nodiscard]] nvrhi::BufferHandle GetPositionsBufferHandle() const noexcept { return m_PositionsBuffer; }
        [[nodiscard]] nvrhi::IBuffer* GetVelocitiesBuffer() const noexcept { return m_VelocitiesBuffer.Get(); }

        // Utility: extract unique structural edges from triangle indices
        [[nodiscard]] static std::vector<NeDOClothEdge> BuildEdgesFromTriangles(
            std::span<const glm::vec3> restPositions,
            std::span<const uint32_t> triangleIndices
        );

    private:
        [[nodiscard]] bool CreatePipelines();

        nvrhi::DeviceHandle m_Device;
        bool m_Initialized = false;
        bool m_HasNeuralWeights = false;

        uint32_t m_VertexCount = 0;
        uint32_t m_EdgeCount = 0;
        uint32_t m_HiddenDim = 32;
        uint32_t m_WeightsCount = 0;

        // Compute shaders & pipelines
        nvrhi::ShaderHandle m_PredictShader;
        nvrhi::ShaderHandle m_SolveXPBDShader;
        nvrhi::ShaderHandle m_NeDOStepShader;
        nvrhi::ShaderHandle m_FinalizeShader;

        nvrhi::BindingLayoutHandle m_BindingLayout;
        nvrhi::ComputePipelineHandle m_PredictPipeline;
        nvrhi::ComputePipelineHandle m_SolveXPBDPipeline;
        nvrhi::ComputePipelineHandle m_NeDOStepPipeline;
        nvrhi::ComputePipelineHandle m_FinalizePipeline;
        nvrhi::BindingSetHandle m_BindingSet;

        // GPU buffers
        nvrhi::BufferHandle m_SimCB;
        nvrhi::BufferHandle m_PositionsBuffer;      // RWStructuredBuffer<float4> (xyz = pos, w = invMass)
        nvrhi::BufferHandle m_PrevPositionsBuffer;  // RWStructuredBuffer<float4>
        nvrhi::BufferHandle m_VelocitiesBuffer;     // RWStructuredBuffer<float4>
        nvrhi::BufferHandle m_EdgesBuffer;          // StructuredBuffer<NeDOClothEdge>
        nvrhi::BufferHandle m_WeightsBuffer;        // StructuredBuffer<float>
    };

} // namespace Engivix
