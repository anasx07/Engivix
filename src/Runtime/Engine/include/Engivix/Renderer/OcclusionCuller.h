#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Shader.h"
#include <glm/glm.hpp>
#include <vector>
#include <array>
#include <memory>

namespace Engivix {

    struct OcclusionQuery {
        uint32_t QueryID = 0;
        uint32_t EntityID = 0;
        bool WasVisible = true;         // Result from previous frame
        int FramesSinceQuery = 999;     // Age of query; re-query periodically
    };

    class ENGIVIX_API OcclusionCuller {
    public:
        OcclusionCuller();
        ~OcclusionCuller();

        void Init(size_t maxQueries = 1024);
        void Shutdown();

        // Begin a new frame: read back last frame's query results asynchronously without GPU pipeline stall
        void BeginFrame();

        // Returns true if entity should be rendered this frame based on previous query result
        bool IsVisible(uint32_t entityID);

        // Batch query pass: setup depth testing and mask state once for the entire batch
        void BeginQueryPass();
        void EndQueryPass();

        // Issue an occlusion query for this entity (renders conservative bounding box)
        void QueryEntity(uint32_t entityID, const BoundingSphere& bounds, const glm::mat4& transform,
                         const glm::mat4& viewProjection);

        // End frame: flush GPU commands
        void EndFrame();

        bool IsEnabled() const { return m_Enabled; }
        void SetEnabled(bool e) { m_Enabled = e; }

    private:
        void RenderBoundingSphere(const glm::mat4& vp, const glm::vec3& center, float radius);

        std::vector<OcclusionQuery> m_Queries;
        size_t m_NextQuery = 0;
        bool m_Enabled = false;
        bool m_InQueryPass = false;
        uint32_t m_SphereVAO = 0, m_SphereVBO = 0, m_SphereIBO = 0;
        uint32_t m_SphereIndexCount = 0;
        Ref<Shader> m_OcclusionShader;
    };

}
