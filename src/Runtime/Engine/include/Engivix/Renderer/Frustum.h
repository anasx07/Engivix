#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/Mesh.h"
#include <glm/glm.hpp>

namespace Engivix {

    class ENGIVIX_API Frustum {
    public:
        Frustum() = default;

        // Extract 6 planes from a view-projection matrix
        void ExtractPlanes(const glm::mat4& viewProjection);

        // Test a bounding sphere against the frustum
        // Returns true if the sphere is inside (or intersects) the frustum
        bool Intersects(const BoundingSphere& sphere, const glm::mat4& worldTransform) const;

        // Test a point against the frustum
        bool Contains(const glm::vec3& point) const;

    private:
        // 6 planes: left, right, bottom, top, near, far
        // Each plane: normal.xyz * distance + normal.w <= 0 means inside
        glm::vec4 m_Planes[6];
    };

}
