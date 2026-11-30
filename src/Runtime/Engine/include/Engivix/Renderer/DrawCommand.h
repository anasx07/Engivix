#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/Material.h"
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>

namespace Engivix {

    using Material = MaterialData;

    struct DrawCommand {
        AssetHandle MeshHandle = 0;
        AssetHandle ShaderHandle = 0;
        AssetHandle MaterialHandle = 0;
        glm::mat4 Transform = glm::mat4(1.0f);
        glm::mat4 PrevTransform = glm::mat4(1.0f);
        int EntityID = -1;
        const MaterialData* MaterialPtr = nullptr;
        EBlendMode BlendMode = EBlendMode::Opaque;
        float SortDistance = 0.0f; // Camera distance for transparent sorting
        bool IsAnimated = false;
        const std::vector<glm::mat4>* BoneMatrices = nullptr;
        uint32_t SubmeshIndex = 0;
        bool HasSubmesh = false;

        const MaterialData& GetMaterial() const {
            static const MaterialData s_Default;
            return MaterialPtr ? *MaterialPtr : s_Default;
        }
    };

    inline uint64_t ComputeMaterialBatchKey(const MaterialData& material) {
        uint64_t hash = 14695981039346656037ULL;
        auto hashCombine = [&hash](uint64_t val) {
            hash ^= val;
            hash *= 1099511628211ULL;
        };

        hashCombine(static_cast<uint64_t>(material.BlendMode));
        hashCombine(static_cast<uint64_t>(material.ShadingModel));
        hashCombine(material.TwoSided ? 1ULL : 0ULL);

        hashCombine(static_cast<uint64_t>(material.GetTexture("AlbedoMap")));
        hashCombine(static_cast<uint64_t>(material.GetTexture("NormalMap")));
        hashCombine(static_cast<uint64_t>(material.GetTexture("MetallicMap")));
        hashCombine(static_cast<uint64_t>(material.GetTexture("RoughnessMap")));
        hashCombine(static_cast<uint64_t>(material.GetTexture("AOMap")));
        hashCombine(static_cast<uint64_t>(material.GetTexture("EmissiveMap")));
        hashCombine(static_cast<uint64_t>(material.GetTexture("ORMMap")));
        
        AssetHandle maskH = material.GetTexture("OpacityMaskMap");
        if (!maskH) maskH = material.GetTexture("MaskMap");
        hashCombine(static_cast<uint64_t>(maskH));

        return hash;
    }

    // Sort opaque by (shader, mesh, material batch key) to maximize instanced batching.
    // Sort transparent back-to-front by camera distance.
    struct DrawCommandSorter {
        glm::vec3 CameraPos;

        bool operator()(const DrawCommand& a, const DrawCommand& b) const {
            bool aTrans = (a.BlendMode != EBlendMode::Opaque && a.BlendMode != EBlendMode::Masked);
            bool bTrans = (b.BlendMode != EBlendMode::Opaque && b.BlendMode != EBlendMode::Masked);

            // Opaque before transparent
            if (!aTrans && bTrans) return true;
            if (aTrans && !bTrans) return false;

            if (aTrans && bTrans) {
                // Transparent: back-to-front with entity ID tie-breaker
                if (std::abs(a.SortDistance - b.SortDistance) > 1e-4f)
                    return a.SortDistance > b.SortDistance;
                return a.EntityID < b.EntityID;
            }

            // Opaque: sort by shader, then mesh, then material batch key, with entity ID tie-breaker for deterministic stability
            if (a.ShaderHandle != b.ShaderHandle)
                return a.ShaderHandle < b.ShaderHandle;
            if (a.MeshHandle != b.MeshHandle)
                return a.MeshHandle < b.MeshHandle;

            uint64_t keyA = ComputeMaterialBatchKey(a.GetMaterial());
            uint64_t keyB = ComputeMaterialBatchKey(b.GetMaterial());
            if (keyA != keyB)
                return keyA < keyB;

            if (a.MaterialHandle != b.MaterialHandle)
                return a.MaterialHandle < b.MaterialHandle;

            if (a.HasSubmesh != b.HasSubmesh)
                return a.HasSubmesh < b.HasSubmesh;
            if (a.SubmeshIndex != b.SubmeshIndex)
                return a.SubmeshIndex < b.SubmeshIndex;

            return a.EntityID < b.EntityID;
        }
    };

}
