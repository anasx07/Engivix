#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include "Engivix/Renderer/Meshlet.h"
#include "Engivix/Renderer/Mesh.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <vector>
#include <memory>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <cstdint>

namespace Engivix {

    // -------------------------------------------------------------------------
    // GPU Scene Memory Layouts (Matches HLSL SceneMeshShader.hlsl)
    // -------------------------------------------------------------------------
    struct alignas(16) GPUSceneInstance {
        glm::mat4 Model = glm::mat4(1.0f);
        glm::mat4 InvModel = glm::mat4(1.0f);
        glm::mat4 PrevModel = glm::mat4(1.0f);
        glm::vec4 BoundingCenterRadius = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f); // xyz = center, w = radius
        glm::vec4 BoundingBoxMin = glm::vec4(-0.5f, -0.5f, -0.5f, 0.0f);
        glm::vec4 BoundingBoxMax = glm::vec4( 0.5f,  0.5f,  0.5f, 0.0f);
        uint32_t MaterialIndex = 0;
        uint32_t MeshletOffset = 0;
        uint32_t MeshletCount = 0;
        uint32_t Flags = 1;         // 1 = Visible, 2 = CastsShadow, 4 = Dynamic
        uint32_t EntityID = 0;
        uint32_t Pad0 = 0;
        uint32_t Pad1 = 0;
        uint32_t Pad2 = 0;
    };

    struct alignas(16) GPUSceneMaterial {
        uint32_t AlbedoTextureID = 0;           // Slot in NVRHIBindlessHeap (0 = white fallback)
        uint32_t NormalTextureID = 1;           // 1 = flat normal fallback
        uint32_t RoughnessMetalTextureID = 2;   // 2 = default roughness/metal fallback
        uint32_t EmissiveTextureID = 3;         // 3 = black fallback
        uint32_t OcclusionTextureID = 0;
        uint32_t ShadingModel = 0;              // 0 = DefaultLit, 1 = Subsurface, 2 = Unlit
        uint32_t Flags = 0;
        uint32_t Pad0 = 0;
        glm::vec4 BaseColor = glm::vec4(1.0f);
        float Metallic = 0.0f;
        float Roughness = 0.5f;
        float Specular = 0.5f;
        float AlphaCutoff = 0.0f;
        glm::vec3 EmissionColor = glm::vec3(0.0f);
        float Pad1 = 0.0f;
    };

    struct alignas(16) GPUSceneMeshletVertex {
        glm::vec3 Position = glm::vec3(0.0f);
        float Pad0 = 0.0f;
        glm::vec3 Normal = glm::vec3(0.0f, 1.0f, 0.0f);
        float Pad1 = 0.0f;
        glm::vec4 Tangent = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
        glm::vec2 TexCoord = glm::vec2(0.0f);
        glm::vec2 Pad2 = glm::vec2(0.0f);
    };

    struct MeshletAllocation {
        uint32_t MeshletOffset = 0;
        uint32_t MeshletCount = 0;
        uint32_t VertexOffset = 0;
        uint32_t VertexCount = 0;
        uint32_t TriangleOffset = 0;
        uint32_t TriangleCount = 0;
    };

    // -------------------------------------------------------------------------
    // GPU Scene Class
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API GPUScene {
    public:
        static constexpr uint32_t DEFAULT_MAX_INSTANCES = 65536;
        static constexpr uint32_t DEFAULT_MAX_MATERIALS = 4096;
        static constexpr uint32_t DEFAULT_MAX_MESHLETS = 131072;

        static GPUScene& Get();

        GPUScene();
        ~GPUScene();

        GPUScene(const GPUScene&) = delete;
        GPUScene& operator=(const GPUScene&) = delete;

        bool Initialize(
            nvrhi::IDevice* device,
            uint32_t maxInstances = DEFAULT_MAX_INSTANCES,
            uint32_t maxMaterials = DEFAULT_MAX_MATERIALS,
            uint32_t maxMeshlets = DEFAULT_MAX_MESHLETS
        );
        void Shutdown();
        bool IsInitialized() const { return m_Initialized.load(std::memory_order_acquire); }

        // Instance Management
        uint32_t AllocateInstance(uint32_t entityID = 0);
        void FreeInstance(uint32_t instanceID);
        void SetInstanceData(uint32_t instanceID, const GPUSceneInstance& data);
        const GPUSceneInstance& GetInstanceData(uint32_t instanceID) const;
        void MarkInstanceDirty(uint32_t instanceID);
        uint32_t GetActiveInstanceCount() const;

        // Material Management
        uint32_t AllocateMaterial();
        void FreeMaterial(uint32_t materialID);
        void SetMaterialData(uint32_t materialID, const GPUSceneMaterial& data);
        const GPUSceneMaterial& GetMaterialData(uint32_t materialID) const;
        uint32_t GetActiveMaterialCount() const;

        // Geometry Registration (Partitioned Meshlets)
        MeshletAllocation RegisterMeshGeometry(
            uint64_t meshKey,
            const std::vector<Meshlet>& meshlets,
            const std::vector<Vertex>& vertices,
            const std::vector<uint32_t>& meshletVertexIndices,
            const std::vector<uint8_t>& meshletTriangles
        );
        bool HasMeshGeometry(uint64_t meshKey) const;
        MeshletAllocation GetMeshGeometryAllocation(uint64_t meshKey) const;

        // GPU Buffer Updates (Incremental dirty-block streaming)
        void UpdateGPUBuffers(nvrhi::ICommandList* cl);

        // NVRHI Resources & Descriptors
        nvrhi::IBuffer* GetInstancesBuffer() const { return m_InstancesBuffer.Get(); }
        nvrhi::IBuffer* GetMaterialsBuffer() const { return m_MaterialsBuffer.Get(); }
        nvrhi::IBuffer* GetMeshletsBuffer() const { return m_MeshletsBuffer.Get(); }
        nvrhi::IBuffer* GetMeshletVerticesBuffer() const { return m_MeshletVerticesBuffer.Get(); }
        nvrhi::IBuffer* GetMeshletTrianglesBuffer() const { return m_MeshletTrianglesBuffer.Get(); }

        nvrhi::IBindingLayout* GetSceneBindingLayout() const { return m_SceneBindingLayout.Get(); }
        nvrhi::IBindingSet*    GetSceneBindingSet() const { return m_SceneBindingSet.Get(); }

        uint32_t GetTotalMeshletsCount() const;

    private:
        bool CreateGPUBuffers();
        bool CreateBindingLayoutAndSet();

        std::atomic<bool> m_Initialized{ false };
        nvrhi::DeviceHandle m_Device;

        uint32_t m_MaxInstances = 0;
        uint32_t m_MaxMaterials = 0;
        uint32_t m_MaxMeshlets = 0;

        // CPU-side state with dirty tracking
        mutable std::mutex m_SceneMutex;
        std::vector<GPUSceneInstance> m_Instances;
        std::vector<bool> m_InstanceInUse;
        std::vector<uint32_t> m_FreeInstanceSlots;
        std::vector<uint32_t> m_DirtyInstances;
        bool m_AllInstancesDirty = true;

        std::vector<GPUSceneMaterial> m_Materials;
        std::vector<bool> m_MaterialInUse;
        std::vector<uint32_t> m_FreeMaterialSlots;
        std::vector<uint32_t> m_DirtyMaterials;
        bool m_AllMaterialsDirty = true;

        // Meshlet Geometry Storage
        std::unordered_map<uint64_t, MeshletAllocation> m_MeshAllocations;
        std::vector<MeshletGPU> m_Meshlets;
        std::vector<GPUSceneMeshletVertex> m_MeshletVertices;
        std::vector<uint32_t> m_MeshletTriangles; // Packed uint8[3] indices per triangle into uint32
        bool m_MeshletGeometryDirty = false;

        // GPU Structured Buffers (space1; descriptor set 1)
        nvrhi::BufferHandle m_InstancesBuffer;
        nvrhi::BufferHandle m_MaterialsBuffer;
        nvrhi::BufferHandle m_MeshletsBuffer;
        nvrhi::BufferHandle m_MeshletVerticesBuffer;
        nvrhi::BufferHandle m_MeshletTrianglesBuffer;

        // NVRHI Binding Layout & Set
        nvrhi::BindingLayoutHandle m_SceneBindingLayout;
        nvrhi::BindingSetHandle    m_SceneBindingSet;
    };

} // namespace Engivix
