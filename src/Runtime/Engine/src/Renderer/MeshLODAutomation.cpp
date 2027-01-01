#include "Engivix/Renderer/MeshLODAutomation.h"

#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"

namespace Engivix {

    bool MeshLODAutomation::GenerateAndAssign(
        Entity entity,
        const std::string& meshPath,
        const std::vector<float>& ratios,
        const std::vector<float>& distances
    ) {
        if (!entity || !entity.HasComponent<MeshRendererComponent>()) return false;

        std::vector<AssetHandle> lodHandles;
        std::vector<float> lodDistances;
        if (!MeshLODGenerator::GenerateLODFiles(meshPath, lodHandles, lodDistances, ratios, distances)) {
            return false;
        }

        auto& meshRenderer = entity.GetComponent<MeshRendererComponent>();
        meshRenderer.LODMeshes = std::move(lodHandles);
        meshRenderer.LODDistances = std::move(lodDistances);
        if (entity.HasComponent<TagComponent>()) {
            ENG_CORE_INFO("MeshLODAutomation: Generated {} LODs for entity '{}'",
                meshRenderer.LODMeshes.size(), entity.GetComponent<TagComponent>().Tag);
        } else {
            ENG_CORE_INFO("MeshLODAutomation: Generated {} LODs for mesh '{}'",
                meshRenderer.LODMeshes.size(), meshPath);
        }
        return true;
    }

}
