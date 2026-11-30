#include "Engivix/Renderer/Frustum.h"
#include <glm/gtc/matrix_access.hpp>

namespace Engivix {

    // Gribb/Hartmann method: extract frustum planes from VP matrix
    void Frustum::ExtractPlanes(const glm::mat4& vp) {
        // Left plane: row4 + row1
        m_Planes[0] = glm::row(vp, 3) + glm::row(vp, 0);
        // Right plane: row4 - row1
        m_Planes[1] = glm::row(vp, 3) - glm::row(vp, 0);
        // Bottom plane: row4 + row2
        m_Planes[2] = glm::row(vp, 3) + glm::row(vp, 1);
        // Top plane: row4 - row2
        m_Planes[3] = glm::row(vp, 3) - glm::row(vp, 1);
        // Near plane: row4 + row3
        m_Planes[4] = glm::row(vp, 3) + glm::row(vp, 2);
        // Far plane: row4 - row3
        m_Planes[5] = glm::row(vp, 3) - glm::row(vp, 2);

        // Normalize all planes
        for (int i = 0; i < 6; i++) {
            float len = glm::length(glm::vec3(m_Planes[i]));
            if (len > 1e-6f) {
                m_Planes[i] /= len;
            } else {
                m_Planes[i] = glm::vec4(0.0f);
            }
        }
    }

    bool Frustum::Intersects(const BoundingSphere& sphere, const glm::mat4& worldTransform) const {
        // Transform sphere center to world space
        glm::vec3 worldCenter = glm::vec3(worldTransform * glm::vec4(sphere.Center, 1.0f));

        // Compute world-space radius (max scale component * local radius)
        glm::vec3 scale(
            glm::length(glm::vec3(worldTransform[0])),
            glm::length(glm::vec3(worldTransform[1])),
            glm::length(glm::vec3(worldTransform[2]))
        );
        float worldRadius = sphere.Radius * glm::max(glm::max(scale.x, scale.y), scale.z);

        // Test against each plane
        for (int i = 0; i < 6; i++) {
            float dist = glm::dot(glm::vec3(m_Planes[i]), worldCenter) + m_Planes[i].w;
            if (dist < -worldRadius) {
                return false; // Completely outside this plane
            }
        }
        return true; // Inside or intersecting all planes
    }

    bool Frustum::Contains(const glm::vec3& point) const {
        for (int i = 0; i < 6; i++) {
            float dist = glm::dot(glm::vec3(m_Planes[i]), point) + m_Planes[i].w;
            if (dist < 0.0f) return false;
        }
        return true;
    }

}
