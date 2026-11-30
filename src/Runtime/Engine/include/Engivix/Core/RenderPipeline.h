#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/RIDOwner.h"
#include "Engivix/Renderer/RenderGraph.h"
#include "Engivix/Renderer/PostProcess.h"
#include "Engivix/Renderer/IGraphicsAPI.h"
#include <memory>
#include <array>
#include <vector>
#include <cstdint>
#include <glm/glm.hpp>

namespace Engivix::UI {
    class UIBackend;
}

namespace Engivix {

    class Scene;
    class OcclusionCuller;

    static constexpr int CSM_CASCADE_COUNT = 4;

    struct CascadeOrthoBounds {
        float MinX = 0.0f;
        float MaxX = 0.0f;
        float MinY = 0.0f;
        float MaxY = 0.0f;
        float MinZ = 0.0f;
        float MaxZ = 0.0f;
    };

    class ENGIVIX_API RenderPipeline {
    public:
        static const int MAX_SHADOW_POINT_LIGHTS = 4;

        RenderPipeline();
        ~RenderPipeline();

        void Init();
        void Shutdown();
        void ReloadShaders();

        void BeginFrame();
        void EndFrame();

        void RenderFrame(std::shared_ptr<Scene> scene, Engivix::UI::UIBackend* uiBackend, float deltaTime,
                         std::shared_ptr<class Framebuffer> target = nullptr,
                         const glm::mat4* editorView = nullptr, const glm::mat4* editorProj = nullptr,
                         bool isMiniPreview = false);
        void RenderUI(Engivix::UI::UIBackend* uiBackend, float deltaTime, const glm::vec2& viewportSize);

        // Get per-cascade light-space matrices for shader upload
        const std::array<glm::mat4, CSM_CASCADE_COUNT>& GetLightSpaceMatrices() const { return m_LightSpaceMatrices; }
        const std::array<float, CSM_CASCADE_COUNT>& GetCascadeSplits() const { return m_CascadeSplits; }
        const std::array<float, CSM_CASCADE_COUNT>& GetCascadeRadii() const { return m_CascadeRadii; }
        const std::array<float, CSM_CASCADE_COUNT>& GetCascadeZFar() const { return m_CascadeZFar; }
        const std::array<CascadeOrthoBounds, CSM_CASCADE_COUNT>& GetCascadeOrthoBounds() const { return m_CascadeOrthoBounds; }
        uint32_t GetShadowMapTexture(int cascade) const;

        void SetShadowMapResolution(uint32_t resolution);
        uint32_t GetShadowMapResolution() const { return m_ShadowMapRes; }

        int GetCascadeCount() const { return m_CascadeCount; }
        void SetCascadeCount(int count) { m_CascadeCount = std::clamp(count, 1, CSM_CASCADE_COUNT); }

        float GetLODBias() const { return m_LODBias; }
        void SetLODBias(float bias);

        class PostProcess* GetPostProcess() const { return m_PostProcess.get(); }
        void SetPostProcess(std::unique_ptr<class PostProcess> pp) { m_PostProcess = std::move(pp); }
        class OcclusionCuller* GetOcclusionCuller() const { return m_OcclusionCuller.get(); }

        bool IsDeferredEnabled() const { return m_DeferredEnabled; }
        void SetDeferredEnabled(bool enabled) { m_DeferredEnabled = enabled; }
        bool IsRenderingDeferredFrame() const { return m_IsRenderingDeferredFrame; }
        void SetRenderingDeferredFrame(bool rendering) { m_IsRenderingDeferredFrame = rendering; }
        std::shared_ptr<class Framebuffer> GetGBufferFBO() const { return m_GBufferFBO; }
        std::shared_ptr<class Framebuffer> GetActiveTarget() const { return m_ActiveTarget; }
        uint32_t GetFrameCount() const { return m_FrameCount; }

        bool HasCachedShadows() const { return m_HasCachedShadows; }
        bool IsCSMSkipped() const { return m_SkipCSM; }
        uint64_t GetPrevTransformRevision() const { return m_PrevTransformRevision; }

    protected:
        void ComputeCascadeSplits(float nearPlane, float farPlane);
        glm::mat4 ComputeLightSpaceMatrix(const glm::mat4& view, const glm::mat4& proj,
                                           const glm::vec3& lightDir, float cascadeNear, float cascadeFar,
                                           float* outRadius = nullptr, float* outZFar = nullptr,
                                           CascadeOrthoBounds* outBounds = nullptr);
        static void AssignPointLightShadowIndices(std::shared_ptr<Scene> scene);

    private:
        void ShadowMapPass(std::shared_ptr<Scene> scene, const glm::mat4& view, const glm::mat4& proj);
        void PointLightShadowPass(std::shared_ptr<Scene> scene);
        void SetupClusteredLighting(std::shared_ptr<Scene> scene, const glm::mat4& viewMatrix, const glm::mat4& projectionMatrix);

        std::array<std::shared_ptr<class Framebuffer>, CSM_CASCADE_COUNT> m_ShadowMaps;
        std::array<Ref<TextureCube>, MAX_SHADOW_POINT_LIGHTS> m_PointShadowMaps;
        Ref<Shader> m_ShadowShader;
        Ref<Shader> m_OmniShadowShader;
        std::unique_ptr<PostProcess> m_PostProcess;
        std::unique_ptr<OcclusionCuller> m_OcclusionCuller;
        std::shared_ptr<class Framebuffer> m_GBufferFBO;
        std::shared_ptr<class Framebuffer> m_ActiveTarget = nullptr;
        uint32_t m_FrameCount = 0;
        bool m_DeferredEnabled = true;
        bool m_IsRenderingDeferredFrame = false;
        IGraphicsAPI* m_GraphicsAPI = nullptr;
        std::array<glm::mat4, CSM_CASCADE_COUNT> m_LightSpaceMatrices;
        std::array<float, CSM_CASCADE_COUNT> m_CascadeSplits; // Far distances per cascade (world/view space)
        std::array<float, CSM_CASCADE_COUNT> m_CascadeRadii;  // Bounding sphere radius per cascade
        std::array<float, CSM_CASCADE_COUNT> m_CascadeZFar;    // Orthographic zFar per cascade
        std::array<CascadeOrthoBounds, CSM_CASCADE_COUNT> m_CascadeOrthoBounds; // Light-space ortho bounds for culling
        uint32_t m_ShadowMapRes = 2048;
        int m_CascadeCount = CSM_CASCADE_COUNT;
        float m_LODBias = 1.0f;
        float m_CascadeSplitLambda = 0.75f; // 0=uniform, 1=logarithmic

        uint32_t m_ViewportWidth = 1280;
        uint32_t m_ViewportHeight = 720;

        uint32_t m_OmniShadowFBO = 0;
        std::shared_ptr<class Framebuffer> m_ShadowAtlasFBO;
        uint32_t m_ClusterSSBO = 0;

        RIDOwner<class Framebuffer> m_FramebufferPool;

        struct MeshState {
            uint64_t MeshHandle = 0;
            glm::mat4 Transform{1.0f};
            uint32_t EntityID = 0;
            bool IsLoaded = false;
            void* MeshPtr = nullptr;
            bool operator==(const MeshState& other) const {
                return MeshHandle == other.MeshHandle &&
                       Transform == other.Transform &&
                       EntityID == other.EntityID &&
                       IsLoaded == other.IsLoaded &&
                       MeshPtr == other.MeshPtr;
            }
        };

        struct PointLightState {
            glm::vec3 Position{0.0f};
            float Radius{0.0f};
            bool Active = false;
            bool operator==(const PointLightState& other) const {
                return Position == other.Position && Radius == other.Radius && Active == other.Active;
            }
        };

        Scene* m_PrevScene = nullptr;
        bool m_HasCachedShadows = false;
        glm::vec3 m_PrevLightDir{0.0f};
        glm::mat4 m_PrevCameraView{0.0f};
        glm::mat4 m_PrevCameraProj{0.0f};
        uint64_t m_PrevTransformRevision = 0;
        uint64_t m_PrevAssetRevision = 0;
        uint64_t m_PrevShadowCasterHash = 0;
        size_t   m_PrevShadowCasterCount = 0;

        std::array<PointLightState, MAX_SHADOW_POINT_LIGHTS> m_PrevPointLightStates;
        std::array<bool, MAX_SHADOW_POINT_LIGHTS> m_PointShadowCacheValid = {false, false, false, false};

        bool m_SkipCSM = false;
        std::array<bool, MAX_SHADOW_POINT_LIGHTS> m_SkipPointLight = {false, false, false, false};

        RenderGraph m_RenderGraph;
    };

}
