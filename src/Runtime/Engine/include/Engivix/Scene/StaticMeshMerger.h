#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include <vector>
#include <string>
#include <memory>

namespace Engivix {

    class Scene;

    class ENGIVIX_API StaticMeshMerger {
    public:
        /// Merges a list of static mesh entities into a single new entity.
        /// @param scene The active scene.
        /// @param entities The entities to merge. Must have TransformComponent and MeshRendererComponent.
        /// @param outputFilename The output name of the merged mesh file (e.g. assets/meshes/MergedMesh.obj).
        /// @returns The newly created merged entity, or an invalid Entity on failure.
        static Entity MergeStaticMeshes(std::shared_ptr<Scene> scene, const std::vector<Entity>& entities, const std::string& outputFilename);
    };

}
