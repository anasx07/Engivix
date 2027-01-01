#include "Engivix/Core/RenderPipeline.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    RenderPipeline::RenderPipeline()
        : m_PostProcess(std::make_unique<PostProcess>())
    {
    }

    RenderPipeline::~RenderPipeline() = default;

    uint32_t RenderPipeline::GetShadowMapTexture(int cascade) const {
        (void)cascade;
        return 0;
    }

    void RenderPipeline::SetShadowMapResolution(uint32_t resolution) {
        m_ShadowMapRes = std::clamp(resolution, 256u, 8192u);
    }

    void RenderPipeline::SetLODBias(float bias) {
        m_LODBias = std::max(0.01f, bias);
        Renderer3D::SetLODBias(m_LODBias);
    }

    void RenderPipeline::Init() {
        ENG_CORE_INFO("RenderPipeline: Legacy OpenGL passes are disabled; scene rendering is owned by NVRHI renderers.");
    }

    void RenderPipeline::Shutdown() {
        m_IsRenderingDeferredFrame = false;
    }

    void RenderPipeline::ReloadShaders() {
        // Shader reload is performed by the active NVRHI scene renderer.
    }

    void RenderPipeline::BeginFrame() {
        // NVRHIDeviceManager owns frame begin and command-list setup.
    }

    void RenderPipeline::EndFrame() {
        // NVRHIDeviceManager owns frame submission and presentation.
    }

    void RenderPipeline::RenderFrame(std::shared_ptr<Scene> scene, Engivix::UI::UIBackend* uiBackend,
                                     float deltaTime, std::shared_ptr<Framebuffer> target,
                                     const glm::mat4* editorView, const glm::mat4* editorProj,
                                     bool isMiniPreview) {
        // Scene rendering is dispatched directly to NVRHISceneRenderer by the application/editor.
        (void)scene;
        (void)uiBackend;
        (void)deltaTime;
        (void)target;
        (void)editorView;
        (void)editorProj;
        (void)isMiniPreview;
    }

    void RenderPipeline::RenderUI(Engivix::UI::UIBackend* uiBackend, float deltaTime,
                                  const glm::vec2& viewportSize) {
        (void)deltaTime;
        if (!uiBackend) return;
        uiBackend->draw(viewportSize);
    }

    void RenderPipeline::ComputeCascadeSplits(float nearPlane, float farPlane) {
        const float safeNear = (std::isfinite(nearPlane) && nearPlane > 1e-4f) ? nearPlane : 0.1f;
        const float safeFar = (std::isfinite(farPlane) && farPlane > safeNear) ? farPlane : (safeNear + 100.0f);
        const int activeCascades = std::clamp(m_CascadeCount, 1, CSM_CASCADE_COUNT);
        for (int i = 0; i < CSM_CASCADE_COUNT; ++i) {
            if (i >= activeCascades) {
                m_CascadeSplits[i] = safeFar * 2.0f;
                continue;
            }
            const float p = static_cast<float>(i + 1) / static_cast<float>(activeCascades);
            const float logSplit = safeNear * std::pow(safeFar / safeNear, p);
            const float uniformSplit = safeNear + (safeFar - safeNear) * p;
            m_CascadeSplits[i] = glm::mix(uniformSplit, logSplit, m_CascadeSplitLambda);
        }
    }

    glm::mat4 RenderPipeline::ComputeLightSpaceMatrix(const glm::mat4& view, const glm::mat4& proj,
                                                       const glm::vec3& lightDir, float cascadeNear, float cascadeFar,
                                                       float* outRadius, float* outZFar,
                                                       CascadeOrthoBounds* outBounds) {
        const glm::mat4 invProj = glm::inverse(proj);
        const glm::mat4 invView = glm::inverse(view);
        std::array<glm::vec3, 8> fullCornersVS;
        int idx = 0;
        for (int x = 0; x < 2; ++x) {
            for (int y = 0; y < 2; ++y) {
                for (int z = 0; z < 2; ++z) {
                    const glm::vec4 ndc(static_cast<float>(x) * 2.0f - 1.0f,
                                        static_cast<float>(y) * 2.0f - 1.0f,
                                        static_cast<float>(z) * 2.0f - 1.0f, 1.0f);
                    const glm::vec4 viewCoords = invProj * ndc;
                    const float safeW = (std::abs(viewCoords.w) > 1e-6f) ? viewCoords.w : 1.0f;
                    fullCornersVS[idx++] = glm::vec3(viewCoords) / safeW;
                }
            }
        }

        std::array<glm::vec3, 8> cornersVS;
        idx = 0;
        for (int x = 0; x < 2; ++x) {
            for (int y = 0; y < 2; ++y) {
                const int idxNear = x * 4 + y * 2;
                const int idxFar = idxNear + 1;
                const glm::vec3 pNear = fullCornersVS[idxNear];
                const glm::vec3 pFar = fullCornersVS[idxFar];
                float denom = pFar.z - pNear.z;
                if (glm::abs(denom) < 1e-6f) denom = 1e-6f;
                const float tNear = (-cascadeNear - pNear.z) / denom;
                const float tFar = (-cascadeFar - pNear.z) / denom;
                cornersVS[idx++] = glm::mix(pNear, pFar, tNear);
                cornersVS[idx++] = glm::mix(pNear, pFar, tFar);
            }
        }

        glm::vec3 centerVS(0.0f);
        for (const auto& corner : cornersVS) centerVS += corner;
        centerVS /= 8.0f;

        float radius = 0.0f;
        for (const auto& corner : cornersVS) radius = glm::max(radius, glm::length(corner - centerVS));
        radius = glm::max(radius * 1.05f, 1.0f);
        radius = std::ceil(radius * 16.0f) / 16.0f;
        const glm::vec3 centerWS = glm::vec3(invView * glm::vec4(centerVS, 1.0f));
        const uint32_t shadowRes = std::max(m_ShadowMapRes, 1u);
        const float worldUnitsPerTexel = (2.0f * radius) / static_cast<float>(shadowRes);

        const float lightDirLenSq = glm::dot(lightDir, lightDir);
        const glm::vec3 normLightDir = (std::isfinite(lightDirLenSq) && lightDirLenSq > 1e-8f)
            ? (lightDir / std::sqrt(lightDirLenSq))
            : glm::vec3(0.0f, -1.0f, 0.0f);
        const glm::vec3 up = glm::abs(normLightDir.y) > 0.99f
            ? glm::vec3(0.0f, 0.0f, 1.0f)
            : glm::vec3(0.0f, 1.0f, 0.0f);
        const glm::mat4 lightView = glm::lookAt(glm::vec3(0.0f), normLightDir, up);
        glm::vec3 centerLS = glm::vec3(lightView * glm::vec4(centerWS, 1.0f));
        centerLS.x = std::floor(centerLS.x / worldUnitsPerTexel) * worldUnitsPerTexel;
        centerLS.y = std::floor(centerLS.y / worldUnitsPerTexel) * worldUnitsPerTexel;

        float zExtent = std::max(radius * 6.0f, 500.0f);
        zExtent = std::ceil(zExtent / worldUnitsPerTexel) * worldUnitsPerTexel;
        const float snappedCenterZ = std::floor((-centerLS.z) / worldUnitsPerTexel) * worldUnitsPerTexel;
        const float zNear = snappedCenterZ - zExtent;
        const float zFar = snappedCenterZ + zExtent;
        const glm::mat4 lightProj = glm::ortho(centerLS.x - radius, centerLS.x + radius,
                                               centerLS.y - radius, centerLS.y + radius,
                                               zNear, zFar);

        if (outRadius) *outRadius = radius;
        if (outZFar) *outZFar = zFar - zNear;
        if (outBounds) {
            outBounds->MinX = centerLS.x - radius;
            outBounds->MaxX = centerLS.x + radius;
            outBounds->MinY = centerLS.y - radius;
            outBounds->MaxY = centerLS.y + radius;
            outBounds->MinZ = -zFar;
            outBounds->MaxZ = -zNear;
        }
        return lightProj * lightView;
    }

    void RenderPipeline::AssignPointLightShadowIndices(std::shared_ptr<Scene> scene) {
        if (!scene) return;
        auto pointLightView = scene->GetRegistry().view<TransformComponent, PointLightComponent, TagComponent>();
        for (auto entity : pointLightView) {
            pointLightView.get<PointLightComponent>(entity).ShadowMapIndex = -1;
        }

        int shadowLightCount = 0;
        for (auto entity : pointLightView) {
            if (!pointLightView.get<TagComponent>(entity).IsVisible) continue;
            auto& light = pointLightView.get<PointLightComponent>(entity);
            if (!light.CastShadows || shadowLightCount >= MAX_SHADOW_POINT_LIGHTS) continue;
            light.ShadowMapIndex = shadowLightCount++;
        }
    }

}
