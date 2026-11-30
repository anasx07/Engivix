#pragma once
#include <vector>
#include <glm/glm.hpp>
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Mesh.h"

namespace Engivix {

    struct OcclusionQueryInput {
        uint32_t EntityID;
        BoundingSphere Bounds;
        glm::mat4 Transform;
    };

    struct DrawList {
        std::vector<DrawCommand> Commands;
        std::vector<OcclusionQueryInput> Queries;

        void AddCommand(const DrawCommand& cmd) {
            Commands.push_back(cmd);
        }

        void AddQuery(const OcclusionQueryInput& q) {
            Queries.push_back(q);
        }

        void Clear() {
            Commands.clear();
            Queries.clear();
        }
    };

} // namespace Engivix
