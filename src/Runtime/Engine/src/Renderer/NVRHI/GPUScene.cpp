#include "Engivix/Renderer/NVRHI/GPUScene.h"
#include "Engivix/Core/Log.h"
#include <algorithm>

namespace Engivix {

    GPUScene& GPUScene::Get() {
        static GPUScene instance;
        return instance;
    }

    GPUScene::GPUScene() = default;

    GPUScene::~GPUScene() {
        Shutdown();
    }

    bool GPUScene::Initialize(
        nvrhi::IDevice* device,
        uint32_t maxInstances,
        uint32_t maxMaterials,
        uint32_t maxMeshlets
    ) {
        if (m_Initialized.load(std::memory_order_acquire)) {
            return true;
        }

        if (!device) {
            ENG_CORE_ERROR("[GPUScene] Cannot initialize with null device!");
            return false;
        }

        m_Device = device;
        m_MaxInstances = std::clamp(maxInstances, 256u, 262144u);
        m_MaxMaterials = std::clamp(maxMaterials, 64u, 32768u);
        m_MaxMeshlets  = std::clamp(maxMeshlets, 1024u, 1048576u);

        // Pre-allocate CPU containers
        {
            std::lock_guard<std::mutex> lock(m_SceneMutex);
            m_Instances.reserve(1024);
            m_InstanceInUse.reserve(1024);
            m_FreeInstanceSlots.reserve(256);
            m_DirtyInstances.reserve(1024);

            m_Materials.reserve(256);
            m_MaterialInUse.reserve(256);
            m_FreeMaterialSlots.reserve(64);
            m_DirtyMaterials.reserve(256);

            // Default material slot 0
            GPUSceneMaterial defaultMat{};
            defaultMat.BaseColor = glm::vec4(1.0f);
            defaultMat.Roughness = 0.5f;
            defaultMat.Metallic = 0.0f;
            defaultMat.Specular = 0.5f;
            m_Materials.push_back(defaultMat);
            m_MaterialInUse.push_back(true);

            m_Meshlets.reserve(4096);
            m_MeshletVertices.reserve(4096 * 64);
            m_MeshletTriangles.reserve(4096 * 128);

            m_AllInstancesDirty = true;
            m_AllMaterialsDirty = true;
            m_MeshletGeometryDirty = false;
        }

        if (!CreateGPUBuffers()) {
            ENG_CORE_ERROR("[GPUScene] Failed to create GPU buffers!");
            Shutdown();
            return false;
        }

        if (!CreateBindingLayoutAndSet()) {
            ENG_CORE_ERROR("[GPUScene] Failed to create Scene Binding Layout / Set!");
            Shutdown();
            return false;
        }

        m_Initialized.store(true, std::memory_order_release);
        ENG_CORE_INFO("[GPUScene] Initialized successfully. Capacity: {} instances, {} materials, {} meshlets",
            m_MaxInstances, m_MaxMaterials, m_MaxMeshlets);
        return true;
    }

    void GPUScene::Shutdown() {
        if (!m_Initialized.load(std::memory_order_acquire)) {
            return;
        }

        std::lock_guard<std::mutex> lock(m_SceneMutex);
        m_SceneBindingSet = nullptr;
        m_SceneBindingLayout = nullptr;

        m_InstancesBuffer = nullptr;
        m_MaterialsBuffer = nullptr;
        m_MeshletsBuffer = nullptr;
        m_MeshletVerticesBuffer = nullptr;
        m_MeshletTrianglesBuffer = nullptr;

        m_Instances.clear();
        m_InstanceInUse.clear();
        m_FreeInstanceSlots.clear();
        m_DirtyInstances.clear();

        m_Materials.clear();
        m_MaterialInUse.clear();
        m_FreeMaterialSlots.clear();
        m_DirtyMaterials.clear();

        m_MeshAllocations.clear();
        m_Meshlets.clear();
        m_MeshletVertices.clear();
        m_MeshletTriangles.clear();

        m_Device = nullptr;
        m_Initialized.store(false, std::memory_order_release);
        ENG_CORE_INFO("[GPUScene] Shutdown complete");
    }

    bool GPUScene::CreateGPUBuffers() {
        if (!m_Device) return false;

        auto createStructuredBuffer = [this](size_t byteSize, size_t structStride, const char* name) -> nvrhi::BufferHandle {
            nvrhi::BufferDesc desc;
            desc.byteSize = std::max(byteSize, size_t(1024));
            desc.structStride = static_cast<uint32_t>(structStride);
            desc.debugName = name;
            desc.canHaveUAVs = true;
            desc.initialState = nvrhi::ResourceStates::Common;
            desc.keepInitialState = true;
            return m_Device->createBuffer(desc);
        };

        m_InstancesBuffer = createStructuredBuffer(
            m_MaxInstances * sizeof(GPUSceneInstance),
            sizeof(GPUSceneInstance),
            "GPUScene_Instances"
        );

        m_MaterialsBuffer = createStructuredBuffer(
            m_MaxMaterials * sizeof(GPUSceneMaterial),
            sizeof(GPUSceneMaterial),
            "GPUScene_Materials"
        );

        m_MeshletsBuffer = createStructuredBuffer(
            m_MaxMeshlets * sizeof(MeshletGPU),
            sizeof(MeshletGPU),
            "GPUScene_Meshlets"
        );

        // Vertices: up to maxMeshlets * 64
        m_MeshletVerticesBuffer = createStructuredBuffer(
            m_MaxMeshlets * 64 * sizeof(GPUSceneMeshletVertex),
            sizeof(GPUSceneMeshletVertex),
            "GPUScene_MeshletVertices"
        );

        // Triangles: up to maxMeshlets * 128 (packed uint32)
        m_MeshletTrianglesBuffer = createStructuredBuffer(
            m_MaxMeshlets * 128 * sizeof(uint32_t),
            sizeof(uint32_t),
            "GPUScene_MeshletTriangles"
        );

        return m_InstancesBuffer && m_MaterialsBuffer && m_MeshletsBuffer &&
               m_MeshletVerticesBuffer && m_MeshletTrianglesBuffer;
    }

    bool GPUScene::CreateBindingLayoutAndSet() {
        if (!m_Device || !m_InstancesBuffer) return false;

        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.setVisibility(nvrhi::ShaderType::All);
        layoutDesc.setRegisterSpaceAndDescriptorSet(1);
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0)); // Instances
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1)); // Materials
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(2)); // Meshlets
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(3)); // MeshletVertices
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4)); // MeshletTriangles

        m_SceneBindingLayout = m_Device->createBindingLayout(layoutDesc);
        if (!m_SceneBindingLayout) {
            ENG_CORE_ERROR("[GPUScene] Failed to create Scene Binding Layout!");
            return false;
        }

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_InstancesBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_MaterialsBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(2, m_MeshletsBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(3, m_MeshletVerticesBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_MeshletTrianglesBuffer.Get()));

        m_SceneBindingSet = m_Device->createBindingSet(setDesc, m_SceneBindingLayout.Get());
        return m_SceneBindingSet != nullptr;
    }

    uint32_t GPUScene::AllocateInstance(uint32_t entityID) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        uint32_t id = 0;

        if (!m_FreeInstanceSlots.empty()) {
            id = m_FreeInstanceSlots.back();
            m_FreeInstanceSlots.pop_back();
            m_InstanceInUse[id] = true;
            m_Instances[id] = GPUSceneInstance{};
            m_Instances[id].EntityID = entityID;
        } else {
            id = static_cast<uint32_t>(m_Instances.size());
            GPUSceneInstance inst{};
            inst.EntityID = entityID;
            m_Instances.push_back(inst);
            m_InstanceInUse.push_back(true);
        }

        m_DirtyInstances.push_back(id);
        return id;
    }

    void GPUScene::FreeInstance(uint32_t instanceID) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        if (instanceID >= m_Instances.size() || !m_InstanceInUse[instanceID]) return;

        m_InstanceInUse[instanceID] = false;
        m_Instances[instanceID].Flags = 0; // invisible
        m_FreeInstanceSlots.push_back(instanceID);
        m_DirtyInstances.push_back(instanceID);
    }

    void GPUScene::SetInstanceData(uint32_t instanceID, const GPUSceneInstance& data) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        if (instanceID >= m_Instances.size()) return;

        m_Instances[instanceID] = data;
        m_DirtyInstances.push_back(instanceID);
    }

    const GPUSceneInstance& GPUScene::GetInstanceData(uint32_t instanceID) const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        static const GPUSceneInstance s_Empty{};
        if (instanceID >= m_Instances.size()) return s_Empty;
        return m_Instances[instanceID];
    }

    void GPUScene::MarkInstanceDirty(uint32_t instanceID) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        if (instanceID < m_Instances.size()) {
            m_DirtyInstances.push_back(instanceID);
        }
    }

    uint32_t GPUScene::GetActiveInstanceCount() const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        return static_cast<uint32_t>(m_Instances.size() - m_FreeInstanceSlots.size());
    }

    uint32_t GPUScene::AllocateMaterial() {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        uint32_t id = 0;

        if (!m_FreeMaterialSlots.empty()) {
            id = m_FreeMaterialSlots.back();
            m_FreeMaterialSlots.pop_back();
            m_MaterialInUse[id] = true;
            m_Materials[id] = GPUSceneMaterial{};
        } else {
            id = static_cast<uint32_t>(m_Materials.size());
            m_Materials.push_back(GPUSceneMaterial{});
            m_MaterialInUse.push_back(true);
        }

        m_DirtyMaterials.push_back(id);
        return id;
    }

    void GPUScene::FreeMaterial(uint32_t materialID) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        if (materialID == 0 || materialID >= m_Materials.size() || !m_MaterialInUse[materialID]) return;

        m_MaterialInUse[materialID] = false;
        m_FreeMaterialSlots.push_back(materialID);
        m_DirtyMaterials.push_back(materialID);
    }

    void GPUScene::SetMaterialData(uint32_t materialID, const GPUSceneMaterial& data) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        if (materialID >= m_Materials.size()) return;

        m_Materials[materialID] = data;
        m_DirtyMaterials.push_back(materialID);
    }

    const GPUSceneMaterial& GPUScene::GetMaterialData(uint32_t materialID) const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        static const GPUSceneMaterial s_DefaultMat{};
        if (materialID >= m_Materials.size()) return s_DefaultMat;
        return m_Materials[materialID];
    }

    uint32_t GPUScene::GetActiveMaterialCount() const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        return static_cast<uint32_t>(m_Materials.size() - m_FreeMaterialSlots.size());
    }

    MeshletAllocation GPUScene::RegisterMeshGeometry(
        uint64_t meshKey,
        const std::vector<Meshlet>& meshlets,
        const std::vector<Vertex>& vertices,
        const std::vector<uint32_t>& meshletVertexIndices,
        const std::vector<uint8_t>& meshletTriangles
    ) {
        std::lock_guard<std::mutex> lock(m_SceneMutex);

        auto it = m_MeshAllocations.find(meshKey);
        if (it != m_MeshAllocations.end()) {
            return it->second;
        }

        MeshletAllocation alloc;
        alloc.MeshletOffset = static_cast<uint32_t>(m_Meshlets.size());
        alloc.MeshletCount = static_cast<uint32_t>(meshlets.size());
        alloc.VertexOffset = static_cast<uint32_t>(m_MeshletVertices.size());
        alloc.VertexCount = static_cast<uint32_t>(meshletVertexIndices.size());
        alloc.TriangleOffset = static_cast<uint32_t>(m_MeshletTriangles.size());
        alloc.TriangleCount = static_cast<uint32_t>(meshletTriangles.size() / 3);

        // 1. Convert and append vertices
        m_MeshletVertices.reserve(m_MeshletVertices.size() + meshletVertexIndices.size());
        for (uint32_t globalVIdx : meshletVertexIndices) {
            GPUSceneMeshletVertex v{};
            if (globalVIdx < vertices.size()) {
                const auto& src = vertices[globalVIdx];
                v.Position = src.Position;
                v.Normal = src.Normal;
                v.Tangent = glm::vec4(src.Tangent, 1.0f);
                v.TexCoord = src.TexCoord;
            }
            m_MeshletVertices.push_back(v);
        }

        // 2. Pack and append micro-triangles (3x uint8 -> uint32)
        m_MeshletTriangles.reserve(m_MeshletTriangles.size() + alloc.TriangleCount);
        for (size_t t = 0; t < alloc.TriangleCount; ++t) {
            uint32_t i0 = meshletTriangles[3 * t + 0];
            uint32_t i1 = meshletTriangles[3 * t + 1];
            uint32_t i2 = meshletTriangles[3 * t + 2];
            uint32_t packed = (i0 & 0xFF) | ((i1 & 0xFF) << 8) | ((i2 & 0xFF) << 16);
            m_MeshletTriangles.push_back(packed);
        }

        // 3. Convert and append meshlet descriptors
        m_Meshlets.reserve(m_Meshlets.size() + meshlets.size());
        for (const auto& m : meshlets) {
            MeshletGPU mgpu{};
            mgpu.BoundingCenterRadius = glm::vec4(m.BoundingCenter, m.BoundingRadius);
            mgpu.BoundingBoxMin = glm::vec4(m.BoundingBoxMin, m.LODError);
            mgpu.BoundingBoxMax = glm::vec4(m.BoundingBoxMax, static_cast<float>(m.LODLevel));
            mgpu.ConeApexAndCutoff = glm::vec4(m.ConeApex, m.ConeCutoff);
            mgpu.ConeAxis = glm::vec4(m.ConeAxis, 0.0f);
            mgpu.VertexOffset = alloc.VertexOffset + m.VertexOffset;
            mgpu.VertexCount = m.VertexCount;
            mgpu.TriangleOffset = alloc.TriangleOffset + m.TriangleOffset / 3;
            mgpu.TriangleCount = m.TriangleCount;
            mgpu.MinDistance = m.MinDistance;
            mgpu.MaxDistance = m.MaxDistance;
            m_Meshlets.push_back(mgpu);
        }

        m_MeshAllocations[meshKey] = alloc;
        m_MeshletGeometryDirty = true;
        return alloc;
    }

    bool GPUScene::HasMeshGeometry(uint64_t meshKey) const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        return m_MeshAllocations.find(meshKey) != m_MeshAllocations.end();
    }

    MeshletAllocation GPUScene::GetMeshGeometryAllocation(uint64_t meshKey) const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        auto it = m_MeshAllocations.find(meshKey);
        if (it != m_MeshAllocations.end()) {
            return it->second;
        }
        return MeshletAllocation{};
    }

    void GPUScene::UpdateGPUBuffers(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized.load(std::memory_order_relaxed)) return;

        std::lock_guard<std::mutex> lock(m_SceneMutex);

        auto writeClamped = [&](nvrhi::IBuffer* buf, const void* data, size_t bytes) {
            if (!buf || !data || bytes == 0) return;
            const size_t clamped = std::min<size_t>(bytes, static_cast<size_t>(buf->getDesc().byteSize));
            if (clamped > 0) cl->writeBuffer(buf, data, clamped);
        };

        // 1. Upload Geometry Buffers if new meshes registered
        if (m_MeshletGeometryDirty) {
            if (!m_Meshlets.empty() && m_MeshletsBuffer) {
                writeClamped(m_MeshletsBuffer.Get(), m_Meshlets.data(), m_Meshlets.size() * sizeof(MeshletGPU));
            }
            if (!m_MeshletVertices.empty() && m_MeshletVerticesBuffer) {
                writeClamped(m_MeshletVerticesBuffer.Get(), m_MeshletVertices.data(), m_MeshletVertices.size() * sizeof(GPUSceneMeshletVertex));
            }
            if (!m_MeshletTriangles.empty() && m_MeshletTrianglesBuffer) {
                writeClamped(m_MeshletTrianglesBuffer.Get(), m_MeshletTriangles.data(), m_MeshletTriangles.size() * sizeof(uint32_t));
            }
            m_MeshletGeometryDirty = false;
        }

        // 2. Upload Instances
        if (m_AllInstancesDirty) {
            if (!m_Instances.empty() && m_InstancesBuffer) {
                writeClamped(m_InstancesBuffer.Get(), m_Instances.data(), m_Instances.size() * sizeof(GPUSceneInstance));
            }
            m_DirtyInstances.clear();
            m_AllInstancesDirty = false;
        } else if (!m_DirtyInstances.empty() && m_InstancesBuffer) {
            if (m_DirtyInstances.size() > 64) {
                // Batch write entire buffer if many instances are dirty
                writeClamped(m_InstancesBuffer.Get(), m_Instances.data(), m_Instances.size() * sizeof(GPUSceneInstance));
            } else {
                const size_t maxBytes = static_cast<size_t>(m_InstancesBuffer->getDesc().byteSize);
                for (uint32_t dirtyID : m_DirtyInstances) {
                    const size_t off = static_cast<size_t>(dirtyID) * sizeof(GPUSceneInstance);
                    if (dirtyID < m_Instances.size() && off + sizeof(GPUSceneInstance) <= maxBytes) {
                        cl->writeBuffer(m_InstancesBuffer.Get(), &m_Instances[dirtyID], sizeof(GPUSceneInstance), off);
                    }
                }
            }
            m_DirtyInstances.clear();
        }

        // 3. Upload Materials
        if (m_AllMaterialsDirty) {
            if (!m_Materials.empty() && m_MaterialsBuffer) {
                writeClamped(m_MaterialsBuffer.Get(), m_Materials.data(), m_Materials.size() * sizeof(GPUSceneMaterial));
            }
            m_DirtyMaterials.clear();
            m_AllMaterialsDirty = false;
        } else if (!m_DirtyMaterials.empty() && m_MaterialsBuffer) {
            if (m_DirtyMaterials.size() > 16) {
                writeClamped(m_MaterialsBuffer.Get(), m_Materials.data(), m_Materials.size() * sizeof(GPUSceneMaterial));
            } else {
                const size_t maxBytes = static_cast<size_t>(m_MaterialsBuffer->getDesc().byteSize);
                for (uint32_t dirtyID : m_DirtyMaterials) {
                    const size_t off = static_cast<size_t>(dirtyID) * sizeof(GPUSceneMaterial);
                    if (dirtyID < m_Materials.size() && off + sizeof(GPUSceneMaterial) <= maxBytes) {
                        cl->writeBuffer(m_MaterialsBuffer.Get(), &m_Materials[dirtyID], sizeof(GPUSceneMaterial), off);
                    }
                }
            }
            m_DirtyMaterials.clear();
        }
    }

    uint32_t GPUScene::GetTotalMeshletsCount() const {
        std::lock_guard<std::mutex> lock(m_SceneMutex);
        return static_cast<uint32_t>(m_Meshlets.size());
    }

} // namespace Engivix
