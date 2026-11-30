#include "Engivix/Renderer/OcclusionCuller.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace Engivix {

    OcclusionCuller::OcclusionCuller() {}
    OcclusionCuller::~OcclusionCuller() { Shutdown(); }

    void OcclusionCuller::Init(size_t maxQueries) {
        m_Queries.resize(maxQueries);

        // Create query objects
        for (auto& q : m_Queries) {
            GraphicsAPI::GenQueries(1, &q.QueryID);
        }

        // Create unit box for bounding volume rendering
        float vertices[] = {
            -1,-1,-1,  1,-1,-1,  1, 1,-1, -1, 1,-1,
            -1,-1, 1,  1,-1, 1,  1, 1, 1, -1, 1, 1,
        };
        uint32_t indices[] = {
            0,1,2, 2,3,0, 4,5,6, 6,7,4, 0,4,7, 7,3,0,
            1,5,6, 6,2,1, 3,7,6, 6,2,3, 0,4,5, 5,1,0,
        };
        m_SphereIndexCount = 36;

        GraphicsAPI::GenVertexArrays(1, &m_SphereVAO);
        GraphicsAPI::GenBuffers(1, &m_SphereVBO);
        GraphicsAPI::GenBuffers(1, &m_SphereIBO);
        GraphicsAPI::BindVertexArray(m_SphereVAO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, m_SphereVBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_SphereIBO);
        GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
        GraphicsAPI::BindVertexArray(0);

        // Create depth-only shader for occlusion queries
        const std::string occlusionVertSrc = R"(
            #version 330 core
            layout(location = 0) in vec3 a_Position;
            uniform mat4 u_MVP;
            void main() {
                gl_Position = u_MVP * vec4(a_Position, 1.0);
            }
        )";
        const std::string occlusionFragSrc = R"(
            #version 330 core
            void main() {}
        )";
        m_OcclusionShader = CreateRef<Shader>(occlusionVertSrc, occlusionFragSrc);

        m_Enabled = true;
        ENG_CORE_INFO("OcclusionCuller: initialized with {} queries", maxQueries);
    }

    void OcclusionCuller::Shutdown() {
        for (auto& q : m_Queries) {
            if (q.QueryID) {
                GraphicsAPI::DeleteQueries(1, &q.QueryID);
                q.QueryID = 0;
            }
        }
        if (m_SphereVAO) {
            GraphicsAPI::DeleteVertexArrays(1, &m_SphereVAO);
            m_SphereVAO = 0;
        }
        if (m_SphereVBO) {
            GraphicsAPI::DeleteBuffers(1, &m_SphereVBO);
            m_SphereVBO = 0;
        }
        if (m_SphereIBO) {
            GraphicsAPI::DeleteBuffers(1, &m_SphereIBO);
            m_SphereIBO = 0;
        }
        m_Queries.clear();
        m_Enabled = false;
        m_InQueryPass = false;
    }

    void OcclusionCuller::BeginFrame() {
        // Read previous frame query results asynchronously without GPU pipeline stall
        for (auto& q : m_Queries) {
            if (q.FramesSinceQuery >= 1 && q.FramesSinceQuery <= 2) {
                GLuint available = 0;
                GraphicsAPI::GetQueryObjectuiv(q.QueryID, GL_QUERY_RESULT_AVAILABLE, &available);
                if (available) {
                    GLuint passed = 0;
                    GraphicsAPI::GetQueryObjectuiv(q.QueryID, GL_QUERY_RESULT, &passed);
                    q.WasVisible = (passed > 0);
                }
            }
            q.FramesSinceQuery++;
        }
        m_NextQuery = 0;
    }

    bool OcclusionCuller::IsVisible(uint32_t entityID) {
        if (!m_Enabled) return true;
        // Find existing query for this entity
        for (auto& q : m_Queries) {
            if (q.EntityID == entityID && q.FramesSinceQuery < 30) {
                return q.WasVisible || q.FramesSinceQuery >= 10;
            }
        }
        return true; // No query data → assume visible
    }

    void OcclusionCuller::BeginQueryPass() {
        if (!m_Enabled || !m_OcclusionShader || m_SphereVAO == 0 || m_SphereIBO == 0) return;
        m_InQueryPass = true;

        // Disable color writes and depth writes — occlusion queries only need depth testing
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        RenderCommand::SetDepthMask(false);
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthFunc(ECompareFunction::LessEqual);

        m_OcclusionShader->Bind();
        GraphicsAPI::BindVertexArray(m_SphereVAO);
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_SphereIBO);
    }

    void OcclusionCuller::EndQueryPass() {
        if (!m_InQueryPass) return;
        m_InQueryPass = false;

        GraphicsAPI::BindVertexArray(0);

        // Restore color write and depth write masks
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        RenderCommand::SetDepthMask(true);
    }

    void OcclusionCuller::QueryEntity(uint32_t entityID, const BoundingSphere& bounds,
                                       const glm::mat4& transform, const glm::mat4& viewProjection) {
        if (!m_Enabled || m_NextQuery >= m_Queries.size() || !m_OcclusionShader || m_SphereVAO == 0 || m_SphereIBO == 0) return;

        auto& q = m_Queries[m_NextQuery++];
        q.EntityID = entityID;
        q.FramesSinceQuery = 0;

        // Build transform: scale to bounding radius (conservative: 1.05f to avoid clipping / popping), position at center
        glm::mat4 model = glm::translate(glm::mat4(1.0f), bounds.Center) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(bounds.Radius * 1.05f));

        // Apply entity world transform
        model = transform * model;

        bool localPass = !m_InQueryPass;
        if (localPass) {
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            RenderCommand::SetDepthMask(false);
            RenderCommand::SetDepthTest(true);
            RenderCommand::SetDepthFunc(ECompareFunction::LessEqual);

            m_OcclusionShader->Bind();
            GraphicsAPI::BindVertexArray(m_SphereVAO);
            GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_SphereIBO);
        }

        // Issue occlusion query: draw bounding box with depth test
        GraphicsAPI::BeginQuery(GL_ANY_SAMPLES_PASSED, q.QueryID);

        m_OcclusionShader->SetMat4("u_MVP", viewProjection * model);
        GraphicsAPI::DrawElements(GL_TRIANGLES, m_SphereIndexCount, GL_UNSIGNED_INT, nullptr);

        GraphicsAPI::EndQuery(GL_ANY_SAMPLES_PASSED);

        if (localPass) {
            GraphicsAPI::BindVertexArray(0);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            RenderCommand::SetDepthMask(true);
        }
    }

    void OcclusionCuller::EndFrame() {
        GraphicsAPI::Flush();
    }

}
