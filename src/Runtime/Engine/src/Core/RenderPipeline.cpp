#include "Engivix/Core/RenderPipeline.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/UI/UIEngine.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/DrawCommand.h"
#include "Engivix/Renderer/Frustum.h"
#include "Engivix/Renderer/OcclusionCuller.h"
#include "Engivix/Renderer/GPUMarker.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/WindowManager.h"
#include "Engivix/Core/ScalabilityManager.h"
#include "Engivix/Application.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>

namespace Engivix {

    RenderPipeline::RenderPipeline() {
        m_PostProcess = std::make_unique<PostProcess>();
    }
    RenderPipeline::~RenderPipeline() { Shutdown(); }

    uint32_t RenderPipeline::GetShadowMapTexture(int cascade) const {
        if (cascade < 0 || cascade >= CSM_CASCADE_COUNT) return 0;
        return m_ShadowMaps[cascade] ? m_ShadowMaps[cascade]->GetDepthAttachmentRendererID() : 0;
    }

    void RenderPipeline::SetShadowMapResolution(uint32_t resolution) {
        if (resolution < 256) resolution = 256;
        if (resolution > 8192) resolution = 8192;
        if (resolution == m_ShadowMapRes && m_ShadowMaps[0]) return;

        m_ShadowMapRes = resolution;
        if (!Renderer3D::IsInitialized()) {
            return;
        }

        for (auto& sm : m_ShadowMaps) sm.reset();

        FramebufferSpecification shadowSpec;
        shadowSpec.Width = resolution;
        shadowSpec.Height = resolution;
        shadowSpec.Attachments = { FramebufferTextureFormat::ShadowDepth };

        for (int i = 0; i < CSM_CASCADE_COUNT; i++) {
            m_ShadowMaps[i] = Framebuffer::Create(shadowSpec);
        }
        m_HasCachedShadows = false;
        m_PointShadowCacheValid.fill(false);
        ENG_CORE_INFO("RenderPipeline: CSM shadow maps at {}x{}", resolution, resolution);
    }

    void RenderPipeline::SetLODBias(float bias) {
        m_LODBias = std::max(0.01f, bias);
        Renderer3D::SetLODBias(m_LODBias);
    }

    void RenderPipeline::Init() {
        ENG_CORE_INFO("RenderPipeline: Initialized in Pure NVRHI mode (Direct3D 12 / Vulkan).");
    }

    void RenderPipeline::Shutdown() {
        RenderGraphResourcePool::Get().Clear();

        if (m_PostProcess) {
            m_PostProcess->Shutdown();
            m_PostProcess.reset();
        }

        Renderer3D::Shutdown();
        Renderer2D::Shutdown();
        Renderer::Shutdown();

        if (m_OmniShadowFBO) {
            if (GraphicsAPI::GetImpl()) GraphicsAPI::DeleteFramebuffers(1, &m_OmniShadowFBO);
            m_OmniShadowFBO = 0;
        }

        if (m_OcclusionCuller) {
            m_OcclusionCuller->Shutdown();
            m_OcclusionCuller.reset();
        }

        for (auto& sm : m_ShadowMaps) {
            sm.reset();
        }
        for (auto& psm : m_PointShadowMaps) {
            psm.reset();
        }
        m_GBufferFBO.reset();
        m_ActiveTarget.reset();
        m_ShadowAtlasFBO.reset();
        m_ShadowShader.reset();
        m_OmniShadowShader.reset();

        delete m_GraphicsAPI;
        m_GraphicsAPI = nullptr;
        GraphicsAPI::SetImpl(nullptr);
    }

    void RenderPipeline::ReloadShaders() {
        Renderer3D::ReloadShaders();
        Renderer2D::ReloadShaders();
        Renderer::ReloadShaders();
        if (m_ShadowShader) m_ShadowShader->Reload();
        if (m_OmniShadowShader) m_OmniShadowShader->Reload();
        m_HasCachedShadows = false;
        m_PointShadowCacheValid.fill(false);
    }

    void RenderPipeline::BeginFrame() {
        if (!m_GraphicsAPI) return;
        Renderer::Clear(0.15f, 0.15f, 0.15f, 1.0f);
    }

    void RenderPipeline::EndFrame() {
        if (!m_GraphicsAPI) return;
        RenderCommand::SetDepthTest(false);
        RenderCommand::SetBlend(false);
        RenderCommand::SetCullFace(false);
        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, 0);
        GraphicsAPI::UseProgram(0);
        GraphicsAPI::Viewport(0, 0, m_ViewportWidth, m_ViewportHeight);
    }

    // PSSM cascade split distances (lambda blend between uniform and logarithmic)
    void RenderPipeline::ComputeCascadeSplits(float nearPlane, float farPlane) {
        int activeCascades = std::clamp(m_CascadeCount, 1, CSM_CASCADE_COUNT);
        for (int i = 0; i < CSM_CASCADE_COUNT; i++) {
            if (i >= activeCascades) {
                m_CascadeSplits[i] = farPlane * 2.0f;
                continue;
            }
            float p = (float)(i + 1) / (float)activeCascades;
            float logSplit = nearPlane * std::pow(farPlane / nearPlane, p);
            float uniSplit = nearPlane + (farPlane - nearPlane) * p;
            m_CascadeSplits[i] = glm::mix(uniSplit, logSplit, m_CascadeSplitLambda);
        }
    }

    glm::mat4 RenderPipeline::ComputeLightSpaceMatrix(const glm::mat4& view, const glm::mat4& proj,
                                                       const glm::vec3& lightDir, float cascadeNear, float cascadeFar,
                                                       float* outRadius, float* outZFar,
                                                       CascadeOrthoBounds* outBounds) {
        // 1. Extract the 8 view-space corners of the full camera frustum
        glm::mat4 invProj = glm::inverse(proj);
        glm::mat4 invView = glm::inverse(view);
        std::array<glm::vec3, 8> fullCornersVS;
        int idx = 0;
        for (int x = 0; x < 2; x++) {
            for (int y = 0; y < 2; y++) {
                for (int z = 0; z < 2; z++) {
                    glm::vec4 ndc(
                        (float)x * 2.0f - 1.0f,
                        (float)y * 2.0f - 1.0f,
                        (float)z * 2.0f - 1.0f,
                        1.0f
                    );
                    glm::vec4 viewCoords = invProj * ndc;
                    fullCornersVS[idx++] = glm::vec3(viewCoords) / viewCoords.w;
                }
            }
        }

        // 2. Interpolate sub-frustum corners in view space and compute world-space center
        std::array<glm::vec3, 8> cornersVS;
        idx = 0;
        for (int x = 0; x < 2; x++) {
            for (int y = 0; y < 2; y++) {
                int idxNear = x * 4 + y * 2;     // NDC z = -1.0
                int idxFar  = x * 4 + y * 2 + 1; // NDC z =  1.0

                glm::vec3 pNear = fullCornersVS[idxNear];
                glm::vec3 pFar  = fullCornersVS[idxFar];

                float denom = pFar.z - pNear.z;
                if (glm::abs(denom) < 1e-6f) denom = 1e-6f;

                float tNear = (-cascadeNear - pNear.z) / denom;
                float tFar  = (-cascadeFar  - pNear.z) / denom;

                cornersVS[idx++] = glm::mix(pNear, pFar, tNear);
                cornersVS[idx++] = glm::mix(pNear, pFar, tFar);
            }
        }

        // 3. Rotation-invariant bounding sphere in View Space (centroid of the 8 sub-frustum corners)
        glm::vec3 centerVS(0.0f);
        for (const auto& c : cornersVS) {
            centerVS += c;
        }
        centerVS /= 8.0f;

        float radius = 0.0f;
        for (const auto& c : cornersVS) {
            radius = glm::max(radius, glm::length(c - centerVS));
        }
        radius = glm::max(radius * 1.05f, 1.0f);
        radius = std::ceil(radius * 16.0f) / 16.0f;

        glm::vec3 centerWS = glm::vec3(invView * glm::vec4(centerVS, 1.0f));

        uint32_t shadowRes = std::max(m_ShadowMapRes, (uint32_t)1);
        float worldUnitsPerTexel = (2.0f * radius) / (float)shadowRes;

        // 4. Camera-independent Light View Matrix anchored strictly at World Origin (0, 0, 0)
        glm::vec3 normLightDir = glm::normalize(lightDir);
        glm::vec3 up = (glm::abs(normLightDir.y) > 0.99f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::mat4 lightView = glm::lookAt(glm::vec3(0.0f), normLightDir, up);

        // 5. Transform sphere center into Light Space and snap XY to texel grid
        glm::vec3 centerLS = glm::vec3(lightView * glm::vec4(centerWS, 1.0f));
        centerLS.x = std::floor(centerLS.x / worldUnitsPerTexel) * worldUnitsPerTexel;
        centerLS.y = std::floor(centerLS.y / worldUnitsPerTexel) * worldUnitsPerTexel;

        // 6. Symmetrical Z range large enough to encompass large terrains (e.g. 500x500) without depth-clamp artifacts
        // Note: in OpenGL right-handed lookAt, -Z is forward along normLightDir, so zNear/zFar in glm::ortho are distances along -Z:
        float zExtent = std::max(radius * 6.0f, 500.0f);
        zExtent = std::ceil(zExtent / worldUnitsPerTexel) * worldUnitsPerTexel;

        // Snap centerLS.z to texel grid as well so depth values never swim when rotating camera in Fly Mode!
        float snappedCenterZ = std::floor((-centerLS.z) / worldUnitsPerTexel) * worldUnitsPerTexel;
        float zNear = snappedCenterZ - zExtent;
        float zFar  = snappedCenterZ + zExtent;

        glm::mat4 lightProj = glm::ortho(
            centerLS.x - radius, centerLS.x + radius,
            centerLS.y - radius, centerLS.y + radius,
            zNear, zFar
        );

        if (outRadius) *outRadius = radius;
        if (outZFar)   *outZFar   = (zFar - zNear);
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
            auto& light = pointLightView.get<PointLightComponent>(entity);
            light.ShadowMapIndex = -1;
        }

        int shadowLightCount = 0;
        for (auto entity : pointLightView) {
            if (!pointLightView.get<TagComponent>(entity).IsVisible) continue;
            auto& light = pointLightView.get<PointLightComponent>(entity);
            if (!light.CastShadows) continue;
            if (shadowLightCount >= MAX_SHADOW_POINT_LIGHTS) break;

            light.ShadowMapIndex = shadowLightCount;
            shadowLightCount++;
        }
    }

    void RenderPipeline::PointLightShadowPass(std::shared_ptr<Scene> scene) {
        if (!scene || !m_OmniShadowShader) return;

        AssignPointLightShadowIndices(scene);

        auto pointLightView = scene->GetRegistry().view<TransformComponent, PointLightComponent, TagComponent>();
        int shadowLightCount = 0;
        
        // Reset current shadow maps in renderer to avoid stale data
        std::vector<Ref<TextureCube>> activeShadowMaps;

        uint32_t resolution = 1024; // Default point shadow resolution

        for (auto entity : pointLightView) {
            if (!pointLightView.get<TagComponent>(entity).IsVisible) continue;
            auto& light = pointLightView.get<PointLightComponent>(entity);
            if (!light.CastShadows || light.ShadowMapIndex < 0) continue;
            if (shadowLightCount >= MAX_SHADOW_POINT_LIGHTS) break;

            auto& transform = pointLightView.get<TransformComponent>(entity);
            glm::vec3 lightPos = glm::vec3(scene->GetWorldTransform(entity)[3]);
            float lightRadius = light.Radius;

            // Ensure we have a cubemap for this slot
            if (!m_PointShadowMaps[shadowLightCount] || m_PointShadowMaps[shadowLightCount]->GetWidth() != resolution) {
                m_PointShadowMaps[shadowLightCount] = CreateRef<TextureCube>(resolution, true);
                m_PointShadowCacheValid[shadowLightCount] = false;
                m_SkipPointLight[shadowLightCount] = false;
            }
            
            auto& depthCube = m_PointShadowMaps[shadowLightCount];
            activeShadowMaps.push_back(depthCube);

            if (m_SkipPointLight[shadowLightCount] && m_PointShadowCacheValid[shadowLightCount]) {
                shadowLightCount++;
                continue;
            }

            if (m_OmniShadowFBO == 0) {
                GraphicsAPI::GenFramebuffers(1, &m_OmniShadowFBO);
                GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, m_OmniShadowFBO);     
                // We just need a depth buffer since the shader will write to gl_FragDepth
                // Actually, OpenGL requires a color attachment or explicitly telling it no color is drawn
                GraphicsAPI::DrawBuffer(GL_NONE);
                GraphicsAPI::ReadBuffer(GL_NONE);
            } else {
                GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, m_OmniShadowFBO);     
            }
            glm::mat4 captureProjection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, lightRadius);
            glm::mat4 captureViews[] =
            {
                glm::lookAt(lightPos, lightPos + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
                glm::lookAt(lightPos, lightPos + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
                glm::lookAt(lightPos, lightPos + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)),
                glm::lookAt(lightPos, lightPos + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)),
                glm::lookAt(lightPos, lightPos + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
                glm::lookAt(lightPos, lightPos + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f))
            };

            m_OmniShadowShader->Bind();
            m_OmniShadowShader->SetFloat3("u_LightPos", lightPos.x, lightPos.y, lightPos.z);
            m_OmniShadowShader->SetFloat("u_LightRadius", lightRadius);

            GraphicsAPI::Viewport(0, 0, resolution, resolution);
            RenderCommand::SetDepthTest(true);
            RenderCommand::SetDepthMask(true);
            RenderCommand::SetDepthFunc(ECompareFunction::Less);
            RenderCommand::SetCullFace(true);
            RenderCommand::SetCullFaceMode(ECullMode::Back);
            RenderCommand::SetPolygonOffset(true, 1.2f, 2.0f);

            struct ShadowBatch {
                Ref<Mesh> MeshPtr;
                Ref<Texture2D> AlbedoMap;
                bool IsMasked = false;
                bool TwoSided = false;
                float OpacityMaskClipValue = 0.3333f;
                glm::vec2 UVScale = glm::vec2(1.0f);
                glm::vec2 UVOffset = glm::vec2(0.0f);
                glm::vec3 WorldPositionOffset = glm::vec3(0.0f);
                float WindStrength = 0.0f;
                float WindSpeed = 0.0f;
                std::vector<InstanceData> Instances;
            };
            struct AnimatedShadowItem {
                Ref<Mesh> MeshPtr;
                Ref<Texture2D> AlbedoMap;
                bool IsMasked = false;
                bool TwoSided = false;
                float OpacityMaskClipValue = 0.3333f;
                glm::vec2 UVScale = glm::vec2(1.0f);
                glm::vec2 UVOffset = glm::vec2(0.0f);
                glm::vec3 WorldPositionOffset = glm::vec3(0.0f);
                float WindStrength = 0.0f;
                float WindSpeed = 0.0f;
                InstanceData Instance;
                const std::vector<glm::mat4>* BoneMatrices = nullptr;
            };
            std::vector<ShadowBatch> batches;
            std::vector<AnimatedShadowItem> animatedItems;

            bool allPointShadowMeshesLoaded = true;
            auto meshView = scene->GetRegistry().view<TransformComponent, MeshRendererComponent>();
            for (auto e : meshView) {
                if (!scene->GetRegistry().all_of<TagComponent>(e)) continue;
                if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                auto& mt = meshView.get<TransformComponent>(e);
                auto& mr = meshView.get<MeshRendererComponent>(e);

                uint64_t meshRev = mr.MeshData ? AssetManager::GetHandleRevision(mr.MeshData) : 0;
                if (mr.MeshData && (!mr.MeshCached || mr.CachedMeshHandle != mr.MeshData || mr.CachedMeshRevision != meshRev || !mr.MeshCachedLoaded)) {
                    mr.MeshCached         = AssetManager::GetMesh(mr.MeshData);
                    mr.CachedMeshHandle   = mr.MeshData;
                    mr.CachedMeshRevision = meshRev;
                    mr.MeshCachedLoaded   = AssetManager::IsAssetLoaded(mr.MeshData);
                    if (!mr.MeshCached) {
                        mr.MeshCached = Renderer3D::GetCubeMesh();
                    }
                } else if (!mr.MeshData && !mr.MeshCached) {
                    mr.MeshCached       = Renderer3D::GetCubeMesh();
                    mr.CachedMeshHandle = 0;
                    mr.MeshCachedLoaded = true;
                }

                if (mr.MeshData && !mr.MeshCachedLoaded) {
                    allPointShadowMeshesLoaded = false;
                }

                Ref<Mesh> mesh = mr.MeshCached;
                if (!mesh && mr.MeshData) mesh = AssetManager::GetMesh(mr.MeshData);
                if (!mesh) mesh = Renderer3D::GetCubeMesh();
                if (!mesh) continue;

                // Material cache: re-resolve when handle changes, revision changes, or until underlying asset finishes loading
                bool mrNeedsUpdate = !mr.MaterialCached ||
                                     mr.CachedMaterialHandle != mr.Material ||
                                     !mr.MaterialCachedLoaded ||
                                     (mr.MaterialCached && mr.CachedMaterialRevision != mr.MaterialCached->GetEffectiveRevision());

                if (mr.Material && mrNeedsUpdate) {
                    mr.MaterialCached       = AssetManager::GetMaterial(mr.Material);
                    mr.CachedMaterialHandle = mr.Material;
                    if (mr.MaterialCached) {
                        mr.RuntimeMaterialCached   = ToRuntimeMaterial(*mr.MaterialCached);
                        mr.MaterialCachedLoaded    = AssetManager::IsAssetLoaded(mr.Material);
                        mr.CachedMaterialRevision = mr.MaterialCached->GetEffectiveRevision();
                    } else {
                        mr.RuntimeMaterialCached.SetDefaults();
                        mr.MaterialCachedLoaded    = false;
                        mr.CachedMaterialRevision = 0;
                    }
                } else if (!mr.Material && mr.CachedMaterialHandle != 0) {
                    mr.MaterialCached = nullptr;
                    mr.CachedMaterialHandle = 0;
                    mr.MaterialCachedLoaded = false;
                    mr.CachedMaterialRevision = 0;
                    mr.RuntimeMaterialCached.SetDefaults();
                }

                if (mr.Material && !mr.MaterialCachedLoaded) {
                    allPointShadowMeshesLoaded = false;
                }

                if (mr.RuntimeMaterialCached.BlendMode != EBlendMode::Opaque && mr.RuntimeMaterialCached.BlendMode != EBlendMode::Masked) {
                    continue;
                }

                bool isMasked = (mr.RuntimeMaterialCached.BlendMode == EBlendMode::Masked);
                bool twoSided = mr.RuntimeMaterialCached.TwoSided;
                float clipValue = mr.RuntimeMaterialCached.GetScalar("OpacityMaskClipValue", 0.3333f);
                glm::vec2 uvScale = mr.RuntimeMaterialCached.GetVector2("UVScale", glm::vec2(1.0f));
                glm::vec2 uvOffset = mr.RuntimeMaterialCached.GetVector2("UVOffset", glm::vec2(0.0f));
                glm::vec3 wpo = mr.RuntimeMaterialCached.GetVector3("WorldPositionOffset", glm::vec3(0.0f));
                float windStrength = mr.RuntimeMaterialCached.GetScalar("WindStrength", 0.0f);
                float windSpeed = mr.RuntimeMaterialCached.GetScalar("WindSpeed", 0.0f);
                Ref<Texture2D> albedoTex = nullptr;
                if (isMasked) {
                    AssetHandle defaultGridHandle = Renderer3D::GetDefaultGridTextureHandle();
                    AssetHandle albedoHandle = mr.RuntimeMaterialCached.GetTexture("OpacityMaskMap");
                    if (!albedoHandle || albedoHandle == defaultGridHandle) {
                        albedoHandle = mr.RuntimeMaterialCached.GetTexture("AlbedoMap");
                    }
                    if (!albedoHandle || albedoHandle == defaultGridHandle) {
                        albedoHandle = mr.RuntimeMaterialCached.GetTexture("BaseColorMap");
                    }
                    if (!albedoHandle || albedoHandle == defaultGridHandle) {
                        albedoHandle = mr.RuntimeMaterialCached.GetTexture("MaskMap");
                    }
                    if (albedoHandle && albedoHandle != defaultGridHandle) {
                        albedoTex = AssetManager::GetTexture2D(albedoHandle);
                        if (!AssetManager::IsAssetLoaded(albedoHandle)) {
                            allPointShadowMeshesLoaded = false;
                        }
                    }
                }

                const std::vector<glm::mat4>* boneMatrices = nullptr;
                if (scene->GetRegistry().all_of<AnimatorComponent>(e)) {
                    auto& anim = scene->GetRegistry().get<AnimatorComponent>(e);
                    if (anim.RuntimeAnimator && !anim.RuntimeAnimator->GetFinalBoneMatrices().empty()) {
                        boneMatrices = &anim.RuntimeAnimator->GetFinalBoneMatrices();
                    }
                }

                InstanceData inst;
                inst.Transform = scene->GetInterpolatedWorldTransform(e, 1.0f);
                inst.PrevTransform = inst.Transform;
                inst.EntityID = (int)e;

                if (boneMatrices) {
                    animatedItems.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, inst, boneMatrices });
                } else {
                    auto it = std::find_if(batches.begin(), batches.end(), [&](const ShadowBatch& b) {
                        if (b.MeshPtr != mesh) return false;
                        if (b.TwoSided != twoSided) return false;
                        if (b.IsMasked != isMasked) return false;
                        if (b.UVScale != uvScale) return false;
                        if (b.UVOffset != uvOffset) return false;
                        if (b.WorldPositionOffset != wpo) return false;
                        if (std::abs(b.WindStrength - windStrength) > 1e-4f) return false;
                        if (std::abs(b.WindSpeed - windSpeed) > 1e-4f) return false;
                        if (isMasked) {
                            if (b.AlbedoMap != albedoTex) return false;
                            if (std::abs(b.OpacityMaskClipValue - clipValue) > 1e-4f) return false;
                        }
                        return true;
                    });
                    if (it == batches.end()) {
                        batches.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, std::vector<InstanceData>{} });
                        it = batches.end() - 1;
                    }
                    it->Instances.push_back(inst);
                }
            }

            auto skelView = scene->GetRegistry().view<TransformComponent, SkeletalMeshComponent>();
            for (auto e : skelView) {
                if (!scene->GetRegistry().all_of<TagComponent>(e)) continue;
                if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                if (scene->GetRegistry().all_of<MeshRendererComponent>(e)) continue;
                auto& sm = skelView.get<SkeletalMeshComponent>(e);
                if (!sm.CastShadows) continue;

                uint64_t smRev = sm.MeshData ? AssetManager::GetHandleRevision(sm.MeshData) : 0;
                if (sm.MeshData && (!sm.MeshCached || sm.CachedMeshHandle != sm.MeshData || sm.CachedMeshRevision != smRev || !sm.MeshCachedLoaded)) {
                    sm.MeshCached         = AssetManager::GetMesh(sm.MeshData);
                    sm.CachedMeshHandle   = sm.MeshData;
                    sm.CachedMeshRevision = smRev;
                    sm.MeshCachedLoaded   = AssetManager::IsAssetLoaded(sm.MeshData);
                    if (!sm.MeshCached && !sm.MeshPath.empty()) {
                        sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                        sm.MeshCached = AssetManager::GetMesh(sm.MeshData);
                        sm.CachedMeshHandle = sm.MeshData;
                        sm.MeshCachedLoaded = AssetManager::IsAssetLoaded(sm.MeshData);
                    }
                    if (!sm.MeshCached) {
                        sm.MeshCached = Renderer3D::GetCubeMesh();
                    }
                } else if (!sm.MeshData && !sm.MeshCached) {
                    if (!sm.MeshPath.empty()) {
                        sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                        sm.MeshCached = AssetManager::GetMesh(sm.MeshData);
                        sm.CachedMeshHandle = sm.MeshData;
                        sm.MeshCachedLoaded = AssetManager::IsAssetLoaded(sm.MeshData);
                    }
                    if (!sm.MeshCached) {
                        sm.MeshCached = Renderer3D::GetCubeMesh();
                        sm.CachedMeshHandle = 0;
                        sm.MeshCachedLoaded = true;
                    }
                }

                if (sm.MeshData && !sm.MeshCachedLoaded) {
                    allPointShadowMeshesLoaded = false;
                }

                Ref<Mesh> mesh = sm.MeshCached;
                if (!mesh && sm.MeshData) mesh = AssetManager::GetMesh(sm.MeshData);
                if (!mesh) mesh = Renderer3D::GetCubeMesh();
                if (!mesh) continue;

                // Material cache: re-resolve when handle changes, revision changes, or until underlying asset finishes loading
                bool smNeedsUpdate = !sm.MaterialCached ||
                                     sm.CachedMaterialHandle != sm.Material ||
                                     !sm.MaterialCachedLoaded ||
                                     (sm.MaterialCached && sm.CachedMaterialRevision != sm.MaterialCached->GetEffectiveRevision());

                if (sm.Material && smNeedsUpdate) {
                    sm.MaterialCached       = AssetManager::GetMaterial(sm.Material);
                    sm.CachedMaterialHandle = sm.Material;
                    if (sm.MaterialCached) {
                        sm.RuntimeMaterialCached   = ToRuntimeMaterial(*sm.MaterialCached);
                        sm.MaterialCachedLoaded    = AssetManager::IsAssetLoaded(sm.Material);
                        sm.CachedMaterialRevision = sm.MaterialCached->GetEffectiveRevision();
                    } else {
                        sm.RuntimeMaterialCached.SetDefaults();
                        sm.MaterialCachedLoaded    = false;
                        sm.CachedMaterialRevision = 0;
                    }
                } else if (!sm.Material && sm.CachedMaterialHandle != 0) {
                    sm.MaterialCached = nullptr;
                    sm.CachedMaterialHandle = 0;
                    sm.MaterialCachedLoaded = false;
                    sm.CachedMaterialRevision = 0;
                    sm.RuntimeMaterialCached.SetDefaults();
                }

                if (sm.Material && !sm.MaterialCachedLoaded) {
                    allPointShadowMeshesLoaded = false;
                }

                if (sm.RuntimeMaterialCached.BlendMode != EBlendMode::Opaque && sm.RuntimeMaterialCached.BlendMode != EBlendMode::Masked) {
                    continue;
                }

                bool isMasked = (sm.RuntimeMaterialCached.BlendMode == EBlendMode::Masked);
                bool twoSided = sm.RuntimeMaterialCached.TwoSided;
                float clipValue = sm.RuntimeMaterialCached.GetScalar("OpacityMaskClipValue", 0.3333f);
                glm::vec2 uvScale = sm.RuntimeMaterialCached.GetVector2("UVScale", glm::vec2(1.0f));
                glm::vec2 uvOffset = sm.RuntimeMaterialCached.GetVector2("UVOffset", glm::vec2(0.0f));
                glm::vec3 wpo = sm.RuntimeMaterialCached.GetVector3("WorldPositionOffset", glm::vec3(0.0f));
                float windStrength = sm.RuntimeMaterialCached.GetScalar("WindStrength", 0.0f);
                float windSpeed = sm.RuntimeMaterialCached.GetScalar("WindSpeed", 0.0f);
                Ref<Texture2D> albedoTex = nullptr;
                if (isMasked) {
                    AssetHandle defaultGridHandle = Renderer3D::GetDefaultGridTextureHandle();
                    AssetHandle albedoHandle = sm.RuntimeMaterialCached.GetTexture("OpacityMaskMap");
                    if (!albedoHandle || albedoHandle == defaultGridHandle) {
                        albedoHandle = sm.RuntimeMaterialCached.GetTexture("AlbedoMap");
                    }
                    if (!albedoHandle || albedoHandle == defaultGridHandle) {
                        albedoHandle = sm.RuntimeMaterialCached.GetTexture("BaseColorMap");
                    }
                    if (!albedoHandle || albedoHandle == defaultGridHandle) {
                        albedoHandle = sm.RuntimeMaterialCached.GetTexture("MaskMap");
                    }
                    if (albedoHandle && albedoHandle != defaultGridHandle) {
                        albedoTex = AssetManager::GetTexture2D(albedoHandle);
                        if (!AssetManager::IsAssetLoaded(albedoHandle)) {
                            allPointShadowMeshesLoaded = false;
                        }
                    }
                }

                const std::vector<glm::mat4>* boneMatrices = nullptr;
                if (scene->GetRegistry().all_of<AnimatorComponent>(e)) {
                    auto& anim = scene->GetRegistry().get<AnimatorComponent>(e);
                    if (anim.RuntimeAnimator && !anim.RuntimeAnimator->GetFinalBoneMatrices().empty()) {
                        boneMatrices = &anim.RuntimeAnimator->GetFinalBoneMatrices();
                    }
                }

                InstanceData inst;
                inst.Transform = scene->GetInterpolatedWorldTransform(e, 1.0f);
                inst.PrevTransform = inst.Transform;
                inst.EntityID = (int)e;

                if (boneMatrices) {
                    animatedItems.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, inst, boneMatrices });
                } else {
                    auto it = std::find_if(batches.begin(), batches.end(), [&](const ShadowBatch& b) {
                        if (b.MeshPtr != mesh) return false;
                        if (b.TwoSided != twoSided) return false;
                        if (b.IsMasked != isMasked) return false;
                        if (b.UVScale != uvScale) return false;
                        if (b.UVOffset != uvOffset) return false;
                        if (b.WorldPositionOffset != wpo) return false;
                        if (std::abs(b.WindStrength - windStrength) > 1e-4f) return false;
                        if (std::abs(b.WindSpeed - windSpeed) > 1e-4f) return false;
                        if (isMasked) {
                            if (b.AlbedoMap != albedoTex) return false;
                            if (std::abs(b.OpacityMaskClipValue - clipValue) > 1e-4f) return false;
                        }
                        return true;
                    });
                    if (it == batches.end()) {
                        batches.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, std::vector<InstanceData>{} });
                        it = batches.end() - 1;
                    }
                    it->Instances.push_back(inst);
                }
            }

            for (unsigned int i = 0; i < 6; ++i)
            {
                GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, depthCube->GetRendererID(), 0);
                GraphicsAPI::Clear(GL_DEPTH_BUFFER_BIT);

                m_OmniShadowShader->SetMat4("u_ViewProjection", captureProjection * captureViews[i]);
                m_OmniShadowShader->SetFloat("u_Time", (float)glfwGetTime());

                bool currentTwoSided = false;
                int currentIsMasked = -1;
                int currentHasAlbedo = -1;
                float currentClip = -1.0f;
                glm::vec2 currentUVScale = glm::vec2(-999.0f);
                glm::vec2 currentUVOffset = glm::vec2(-999.0f);
                glm::vec3 currentWPO = glm::vec3(-999.0f);
                float currentWindStrength = -999.0f;
                float currentWindSpeed = -999.0f;
                uint32_t currentAlbedoID = 0;
                RenderCommand::SetCullFace(true);
                RenderCommand::SetCullFaceMode(ECullMode::Back);

                m_OmniShadowShader->SetInt("u_IsAnimated", 0);
                for (const auto& batch : batches) {
                    if (batch.TwoSided != currentTwoSided) {
                        currentTwoSided = batch.TwoSided;
                        RenderCommand::SetCullFace(!currentTwoSided);
                        if (!currentTwoSided) {
                            RenderCommand::SetCullFaceMode(ECullMode::Back);
                        }
                    }
                    int isMaskedInt = batch.IsMasked ? 1 : 0;
                    if (isMaskedInt != currentIsMasked) {
                        currentIsMasked = isMaskedInt;
                        m_OmniShadowShader->SetInt("u_IsMasked", currentIsMasked);
                    }
                    if (batch.UVScale != currentUVScale) {
                        currentUVScale = batch.UVScale;
                        m_OmniShadowShader->SetFloat2("u_UVScale", currentUVScale);
                    }
                    if (batch.UVOffset != currentUVOffset) {
                        currentUVOffset = batch.UVOffset;
                        m_OmniShadowShader->SetFloat2("u_UVOffset", currentUVOffset);
                    }
                    if (batch.WorldPositionOffset != currentWPO) {
                        currentWPO = batch.WorldPositionOffset;
                        m_OmniShadowShader->SetFloat3("u_WorldPositionOffset", currentWPO.x, currentWPO.y, currentWPO.z);
                    }
                    if (std::abs(batch.WindStrength - currentWindStrength) > 1e-4f) {
                        currentWindStrength = batch.WindStrength;
                        m_OmniShadowShader->SetFloat("u_WindStrength", currentWindStrength);
                    }
                    if (std::abs(batch.WindSpeed - currentWindSpeed) > 1e-4f) {
                        currentWindSpeed = batch.WindSpeed;
                        m_OmniShadowShader->SetFloat("u_WindSpeed", currentWindSpeed);
                    }
                    if (batch.IsMasked) {
                        if (std::abs(batch.OpacityMaskClipValue - currentClip) > 1e-4f) {
                            currentClip = batch.OpacityMaskClipValue;
                            m_OmniShadowShader->SetFloat("u_OpacityMaskClipValue", currentClip);
                        }
                        int hasAlbedoInt = (batch.AlbedoMap != nullptr) ? 1 : 0;
                        if (hasAlbedoInt != currentHasAlbedo) {
                            currentHasAlbedo = hasAlbedoInt;
                            m_OmniShadowShader->SetInt("u_HasAlbedoMap", currentHasAlbedo);
                            m_OmniShadowShader->SetInt("u_AlbedoMap", 0);
                        }
                        uint32_t texID = batch.AlbedoMap ? batch.AlbedoMap->GetRendererID() : 0;
                        if (texID != currentAlbedoID) {
                            currentAlbedoID = texID;
                            if (texID != 0) {
                                batch.AlbedoMap->Bind(0);
                            } else {
                                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                                GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
                            }
                        }
                    }
                    Renderer3D::RenderBatch(batch.MeshPtr, m_OmniShadowShader.get(), batch.Instances);
                }

                if (!animatedItems.empty()) {
                    m_OmniShadowShader->SetInt("u_IsAnimated", 1);
                    for (const auto& item : animatedItems) {
                        if (item.BoneMatrices && !item.BoneMatrices->empty()) {
                            if (item.TwoSided != currentTwoSided) {
                                currentTwoSided = item.TwoSided;
                                RenderCommand::SetCullFace(!currentTwoSided);
                                if (!currentTwoSided) {
                                    RenderCommand::SetCullFaceMode(ECullMode::Back);
                                }
                            }
                            int isMaskedInt = item.IsMasked ? 1 : 0;
                            if (isMaskedInt != currentIsMasked) {
                                currentIsMasked = isMaskedInt;
                                m_OmniShadowShader->SetInt("u_IsMasked", currentIsMasked);
                            }
                            if (item.UVScale != currentUVScale) {
                                currentUVScale = item.UVScale;
                                m_OmniShadowShader->SetFloat2("u_UVScale", currentUVScale);
                            }
                            if (item.UVOffset != currentUVOffset) {
                                currentUVOffset = item.UVOffset;
                                m_OmniShadowShader->SetFloat2("u_UVOffset", currentUVOffset);
                            }
                            if (item.WorldPositionOffset != currentWPO) {
                                currentWPO = item.WorldPositionOffset;
                                m_OmniShadowShader->SetFloat3("u_WorldPositionOffset", currentWPO.x, currentWPO.y, currentWPO.z);
                            }
                            if (std::abs(item.WindStrength - currentWindStrength) > 1e-4f) {
                                currentWindStrength = item.WindStrength;
                                m_OmniShadowShader->SetFloat("u_WindStrength", currentWindStrength);
                            }
                            if (std::abs(item.WindSpeed - currentWindSpeed) > 1e-4f) {
                                currentWindSpeed = item.WindSpeed;
                                m_OmniShadowShader->SetFloat("u_WindSpeed", currentWindSpeed);
                            }
                            if (item.IsMasked) {
                                if (std::abs(item.OpacityMaskClipValue - currentClip) > 1e-4f) {
                                    currentClip = item.OpacityMaskClipValue;
                                    m_OmniShadowShader->SetFloat("u_OpacityMaskClipValue", currentClip);
                                }
                                int hasAlbedoInt = (item.AlbedoMap != nullptr) ? 1 : 0;
                                if (hasAlbedoInt != currentHasAlbedo) {
                                    currentHasAlbedo = hasAlbedoInt;
                                    m_OmniShadowShader->SetInt("u_HasAlbedoMap", currentHasAlbedo);
                                    m_OmniShadowShader->SetInt("u_AlbedoMap", 0);
                                }
                                uint32_t texID = item.AlbedoMap ? item.AlbedoMap->GetRendererID() : 0;
                                if (texID != currentAlbedoID) {
                                    currentAlbedoID = texID;
                                    if (texID != 0) {
                                        item.AlbedoMap->Bind(0);
                                    } else {
                                        GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                                        GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
                                    }
                                }
                            }
                            m_OmniShadowShader->SetMat4Array("u_BoneMatrices[0]", item.BoneMatrices->data(), (uint32_t)std::min<size_t>(item.BoneMatrices->size(), 100));
                            Renderer3D::RenderBatch(item.MeshPtr, m_OmniShadowShader.get(), { item.Instance });
                        }
                    }
                    m_OmniShadowShader->SetInt("u_IsAnimated", 0);
                }

                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
            }

            RenderCommand::SetPolygonOffset(false);
            if (allPointShadowMeshesLoaded && !AssetManager::IsAnyAssetLoading() && animatedItems.empty()) {
                m_PointShadowCacheValid[shadowLightCount] = true;
            } else {
                m_PointShadowCacheValid[shadowLightCount] = false;
            }
            shadowLightCount++;
        }

        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, 0);


        RenderCommand::SetCullFace(false);
        RenderCommand::SetCullFaceMode(ECullMode::Back);

        Renderer3D::SetPointLightShadowData(activeShadowMaps);
        GraphicsAPI::UseProgram(0);
    }

    void RenderPipeline::ShadowMapPass(std::shared_ptr<Scene> scene, const glm::mat4& view, const glm::mat4& proj) {
        if (!scene || !m_GraphicsAPI) return;

        auto dirView = scene->GetRegistry().view<TransformComponent, DirectionalLightComponent>();
        entt::entity lightEntity = entt::null;
        for (auto e : dirView) {
            if (scene->GetRegistry().all_of<TagComponent>(e)) {
                if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
            }
            lightEntity = e;
            break;
        }
        if (lightEntity == entt::null) return;

        auto& dirLight = scene->GetRegistry().get<DirectionalLightComponent>(lightEntity);
        m_CascadeSplitLambda = std::clamp(dirLight.CascadeSplitLambda, 0.0f, 1.0f);

        glm::mat4 worldTransform = scene->GetInterpolatedWorldTransform(lightEntity, 1.0f);
        glm::vec3 lightDir = glm::normalize(glm::vec3(worldTransform * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));

        // Extract near plane directly from active camera projection matrix, and cap max shadow far distance to 150m
        float nearPlane = 0.1f, farPlane = 150.0f;
        if (proj[2][3] != 0.0f && std::abs(proj[2][2] - 1.0f) > 1e-4f) {
            float n = proj[3][2] / (proj[2][2] - 1.0f);
            if (n > 0.001f && n < 10.0f) nearPlane = n;
        } else {
            auto camView = scene->GetRegistry().view<CameraComponent>();
            for (auto e : camView) {
                auto& cam = camView.get<CameraComponent>(e);
                if (cam.Primary) {
                    nearPlane = (cam.ProjectionType == CameraProjectionType::Perspective) ? cam.PerspNear : cam.OrthoNear;
                    farPlane  = (cam.ProjectionType == CameraProjectionType::Perspective) ? cam.PerspFar  : cam.OrthoFar;
                }
            }
        }
        farPlane = std::min(farPlane, 150.0f);

        ComputeCascadeSplits(nearPlane, farPlane);

        // Compute light-space matrices per cascade with overlap for seamless blend bands
        float prevSplit = nearPlane;
        int activeCascades = std::clamp(m_CascadeCount, 1, CSM_CASCADE_COUNT);
        for (int c = 0; c < activeCascades; c++) {
            float splitDist = m_CascadeSplits[c];
            float cascadeLength = splitDist - prevSplit;
            float blendRange = std::max(cascadeLength * 0.15f, 0.5f);
            float cascadeNear = (c == 0) ? nearPlane : std::max(nearPlane, prevSplit - blendRange);
            float cascadeFar = (c == activeCascades - 1) ? splitDist : (splitDist + blendRange);
            m_LightSpaceMatrices[c] = ComputeLightSpaceMatrix(view, proj, lightDir, cascadeNear, cascadeFar,
                                                               &m_CascadeRadii[c], &m_CascadeZFar[c], &m_CascadeOrthoBounds[c]);
            prevSplit = splitDist;
        }

        // Render shadow maps for each cascade: explicitly enable depth test and depth write!
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Less);

        m_ShadowShader->Bind();
        RenderCommand::SetCullFace(true);
        RenderCommand::SetCullFaceMode(ECullMode::Back);

        // Enable slope-scaled depth bias to tightly attach shadows and eliminate shadow acne!
        RenderCommand::SetPolygonOffset(true, 2.0f, 4.0f);

        struct ShadowBatch {
            Ref<Mesh> MeshPtr;
            Ref<Texture2D> AlbedoMap;
            bool IsMasked = false;
            bool TwoSided = false;
            float OpacityMaskClipValue = 0.3333f;
            glm::vec2 UVScale = glm::vec2(1.0f);
            glm::vec2 UVOffset = glm::vec2(0.0f);
            glm::vec3 WorldPositionOffset = glm::vec3(0.0f);
            float WindStrength = 0.0f;
            float WindSpeed = 0.0f;
            std::vector<InstanceData> Instances;
            std::vector<glm::vec3> InstancesCenterLS;
            std::vector<float> InstancesWorldRadius;
        };
        struct AnimatedShadowItem {
            Ref<Mesh> MeshPtr;
            Ref<Texture2D> AlbedoMap;
            bool IsMasked = false;
            bool TwoSided = false;
            float OpacityMaskClipValue = 0.3333f;
            glm::vec2 UVScale = glm::vec2(1.0f);
            glm::vec2 UVOffset = glm::vec2(0.0f);
            glm::vec3 WorldPositionOffset = glm::vec3(0.0f);
            float WindStrength = 0.0f;
            float WindSpeed = 0.0f;
            InstanceData Instance;
            const std::vector<glm::mat4>* BoneMatrices = nullptr;
            glm::vec3 CenterLS{0.0f};
            float WorldRadius = 1.0f;
        };
        std::vector<ShadowBatch> batches;
        std::vector<AnimatedShadowItem> animatedItems;

        bool allShadowMeshesLoaded = true;
        auto meshView = scene->GetRegistry().view<TransformComponent, MeshRendererComponent>();
        for (auto e : meshView) {
            if (!scene->GetRegistry().all_of<TagComponent>(e)) continue;
            if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
            auto& mt = meshView.get<TransformComponent>(e);
            auto& mr = meshView.get<MeshRendererComponent>(e);

            // Re-resolve mesh cache if handle/revision changed or if it was not yet loaded
            uint64_t meshRev = mr.MeshData ? AssetManager::GetHandleRevision(mr.MeshData) : 0;
            if (mr.MeshData && (!mr.MeshCached || mr.CachedMeshHandle != mr.MeshData || mr.CachedMeshRevision != meshRev || !mr.MeshCachedLoaded)) {
                mr.MeshCached         = AssetManager::GetMesh(mr.MeshData);
                mr.CachedMeshHandle   = mr.MeshData;
                mr.CachedMeshRevision = meshRev;
                mr.MeshCachedLoaded   = AssetManager::IsAssetLoaded(mr.MeshData);
                if (!mr.MeshCached) {
                    mr.MeshCached = Renderer3D::GetCubeMesh();
                }
            } else if (!mr.MeshData && !mr.MeshCached) {
                mr.MeshCached       = Renderer3D::GetCubeMesh();
                mr.CachedMeshHandle = 0;
                mr.MeshCachedLoaded = true;
            }

            if (mr.MeshData && !mr.MeshCachedLoaded) {
                allShadowMeshesLoaded = false;
            }

            Ref<Mesh> mesh = mr.MeshCached;
            if (!mesh && mr.MeshData) mesh = AssetManager::GetMesh(mr.MeshData);
            if (!mesh) mesh = Renderer3D::GetCubeMesh();
            if (!mesh) continue;

            // Material cache: re-resolve when handle changes, revision changes, or until underlying asset finishes loading
            bool mrNeedsUpdate = !mr.MaterialCached ||
                                 mr.CachedMaterialHandle != mr.Material ||
                                 !mr.MaterialCachedLoaded ||
                                 (mr.MaterialCached && mr.CachedMaterialRevision != mr.MaterialCached->GetEffectiveRevision());

            if (mr.Material && mrNeedsUpdate) {
                mr.MaterialCached       = AssetManager::GetMaterial(mr.Material);
                mr.CachedMaterialHandle = mr.Material;
                if (mr.MaterialCached) {
                    mr.RuntimeMaterialCached   = ToRuntimeMaterial(*mr.MaterialCached);
                    mr.MaterialCachedLoaded    = AssetManager::IsAssetLoaded(mr.Material);
                    mr.CachedMaterialRevision = mr.MaterialCached->GetEffectiveRevision();
                } else {
                    mr.RuntimeMaterialCached.SetDefaults();
                    mr.MaterialCachedLoaded    = false;
                    mr.CachedMaterialRevision = 0;
                }
            } else if (!mr.Material && mr.CachedMaterialHandle != 0) {
                mr.MaterialCached = nullptr;
                mr.CachedMaterialHandle = 0;
                mr.MaterialCachedLoaded = false;
                mr.CachedMaterialRevision = 0;
                mr.RuntimeMaterialCached.SetDefaults();
            }

            if (mr.Material && !mr.MaterialCachedLoaded) {
                allShadowMeshesLoaded = false;
            }

            if (mr.RuntimeMaterialCached.BlendMode != EBlendMode::Opaque && mr.RuntimeMaterialCached.BlendMode != EBlendMode::Masked) {
                continue;
            }

            bool isMasked = (mr.RuntimeMaterialCached.BlendMode == EBlendMode::Masked);
            bool twoSided = mr.RuntimeMaterialCached.TwoSided;
            float clipValue = mr.RuntimeMaterialCached.GetScalar("OpacityMaskClipValue", 0.3333f);
            glm::vec2 uvScale = mr.RuntimeMaterialCached.GetVector2("UVScale", glm::vec2(1.0f));
            glm::vec2 uvOffset = mr.RuntimeMaterialCached.GetVector2("UVOffset", glm::vec2(0.0f));
            glm::vec3 wpo = mr.RuntimeMaterialCached.GetVector3("WorldPositionOffset", glm::vec3(0.0f));
            float windStrength = mr.RuntimeMaterialCached.GetScalar("WindStrength", 0.0f);
            float windSpeed = mr.RuntimeMaterialCached.GetScalar("WindSpeed", 0.0f);
            Ref<Texture2D> albedoTex = nullptr;
            if (isMasked) {
                AssetHandle defaultGridHandle = Renderer3D::GetDefaultGridTextureHandle();
                AssetHandle albedoHandle = mr.RuntimeMaterialCached.GetTexture("OpacityMaskMap");
                if (!albedoHandle || albedoHandle == defaultGridHandle) {
                    albedoHandle = mr.RuntimeMaterialCached.GetTexture("AlbedoMap");
                }
                if (!albedoHandle || albedoHandle == defaultGridHandle) {
                    albedoHandle = mr.RuntimeMaterialCached.GetTexture("BaseColorMap");
                }
                if (!albedoHandle || albedoHandle == defaultGridHandle) {
                    albedoHandle = mr.RuntimeMaterialCached.GetTexture("MaskMap");
                }
                if (albedoHandle && albedoHandle != defaultGridHandle) {
                    albedoTex = AssetManager::GetTexture2D(albedoHandle);
                    if (!AssetManager::IsAssetLoaded(albedoHandle)) {
                        allShadowMeshesLoaded = false;
                    }
                }
            }

            const std::vector<glm::mat4>* boneMatrices = nullptr;
            if (scene->GetRegistry().all_of<AnimatorComponent>(e)) {
                auto& anim = scene->GetRegistry().get<AnimatorComponent>(e);
                if (anim.RuntimeAnimator && !anim.RuntimeAnimator->GetFinalBoneMatrices().empty()) {
                    boneMatrices = &anim.RuntimeAnimator->GetFinalBoneMatrices();
                }
            }

            InstanceData inst;
            inst.Transform = scene->GetInterpolatedWorldTransform(e, 1.0f);
            inst.PrevTransform = inst.Transform;
            inst.EntityID = (int)e;

            if (boneMatrices) {
                animatedItems.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, inst, boneMatrices });
            } else {
                auto it = std::find_if(batches.begin(), batches.end(), [&](const ShadowBatch& b) {
                    if (b.MeshPtr != mesh) return false;
                    if (b.TwoSided != twoSided) return false;
                    if (b.IsMasked != isMasked) return false;
                    if (b.UVScale != uvScale) return false;
                    if (b.UVOffset != uvOffset) return false;
                    if (b.WorldPositionOffset != wpo) return false;
                    if (std::abs(b.WindStrength - windStrength) > 1e-4f) return false;
                    if (std::abs(b.WindSpeed - windSpeed) > 1e-4f) return false;
                    if (isMasked) {
                        if (b.AlbedoMap != albedoTex) return false;
                        if (std::abs(b.OpacityMaskClipValue - clipValue) > 1e-4f) return false;
                    }
                    return true;
                });
                if (it == batches.end()) {
                    batches.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, std::vector<InstanceData>{} });
                    it = batches.end() - 1;
                }
                it->Instances.push_back(inst);
            }
        }

        auto skelView = scene->GetRegistry().view<TransformComponent, SkeletalMeshComponent>();
        for (auto e : skelView) {
            if (!scene->GetRegistry().all_of<TagComponent>(e)) continue;
            if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
            if (scene->GetRegistry().all_of<MeshRendererComponent>(e)) continue;
            auto& sm = skelView.get<SkeletalMeshComponent>(e);
            if (!sm.CastShadows) continue;

            uint64_t smRev = sm.MeshData ? AssetManager::GetHandleRevision(sm.MeshData) : 0;
            if (sm.MeshData && (!sm.MeshCached || sm.CachedMeshHandle != sm.MeshData || sm.CachedMeshRevision != smRev || !sm.MeshCachedLoaded)) {
                sm.MeshCached         = AssetManager::GetMesh(sm.MeshData);
                sm.CachedMeshHandle   = sm.MeshData;
                sm.CachedMeshRevision = smRev;
                sm.MeshCachedLoaded   = AssetManager::IsAssetLoaded(sm.MeshData);
                if (!sm.MeshCached && !sm.MeshPath.empty()) {
                    sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                    sm.MeshCached = AssetManager::GetMesh(sm.MeshData);
                    sm.CachedMeshHandle = sm.MeshData;
                    sm.MeshCachedLoaded = AssetManager::IsAssetLoaded(sm.MeshData);
                }
                if (!sm.MeshCached) {
                    sm.MeshCached = Renderer3D::GetCubeMesh();
                }
            } else if (!sm.MeshData && !sm.MeshCached) {
                if (!sm.MeshPath.empty()) {
                    sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                    sm.MeshCached = AssetManager::GetMesh(sm.MeshData);
                    sm.CachedMeshHandle = sm.MeshData;
                    sm.MeshCachedLoaded = AssetManager::IsAssetLoaded(sm.MeshData);
                }
                if (!sm.MeshCached) {
                    sm.MeshCached = Renderer3D::GetCubeMesh();
                    sm.CachedMeshHandle = 0;
                    sm.MeshCachedLoaded = true;
                }
            }

            if (sm.MeshData && !sm.MeshCachedLoaded) {
                allShadowMeshesLoaded = false;
            }

            Ref<Mesh> mesh = sm.MeshCached;
            if (!mesh && sm.MeshData) mesh = AssetManager::GetMesh(sm.MeshData);
            if (!mesh) mesh = Renderer3D::GetCubeMesh();
            if (!mesh) continue;

            // Material cache: re-resolve when handle changes, revision changes, or until underlying asset finishes loading
            bool smNeedsUpdate = !sm.MaterialCached ||
                                 sm.CachedMaterialHandle != sm.Material ||
                                 !sm.MaterialCachedLoaded ||
                                 (sm.MaterialCached && sm.CachedMaterialRevision != sm.MaterialCached->GetEffectiveRevision());

            if (sm.Material && smNeedsUpdate) {
                sm.MaterialCached       = AssetManager::GetMaterial(sm.Material);
                sm.CachedMaterialHandle = sm.Material;
                if (sm.MaterialCached) {
                    sm.RuntimeMaterialCached   = ToRuntimeMaterial(*sm.MaterialCached);
                    sm.MaterialCachedLoaded    = AssetManager::IsAssetLoaded(sm.Material);
                    sm.CachedMaterialRevision = sm.MaterialCached->GetEffectiveRevision();
                } else {
                    sm.RuntimeMaterialCached.SetDefaults();
                    sm.MaterialCachedLoaded    = false;
                    sm.CachedMaterialRevision = 0;
                }
            } else if (!sm.Material && sm.CachedMaterialHandle != 0) {
                sm.MaterialCached = nullptr;
                sm.CachedMaterialHandle = 0;
                sm.MaterialCachedLoaded = false;
                sm.CachedMaterialRevision = 0;
                sm.RuntimeMaterialCached.SetDefaults();
            }

            if (sm.Material && !sm.MaterialCachedLoaded) {
                allShadowMeshesLoaded = false;
            }

            if (sm.RuntimeMaterialCached.BlendMode != EBlendMode::Opaque && sm.RuntimeMaterialCached.BlendMode != EBlendMode::Masked) {
                continue;
            }

            bool isMasked = (sm.RuntimeMaterialCached.BlendMode == EBlendMode::Masked);
            bool twoSided = sm.RuntimeMaterialCached.TwoSided;
            float clipValue = sm.RuntimeMaterialCached.GetScalar("OpacityMaskClipValue", 0.3333f);
            glm::vec2 uvScale = sm.RuntimeMaterialCached.GetVector2("UVScale", glm::vec2(1.0f));
            glm::vec2 uvOffset = sm.RuntimeMaterialCached.GetVector2("UVOffset", glm::vec2(0.0f));
            glm::vec3 wpo = sm.RuntimeMaterialCached.GetVector3("WorldPositionOffset", glm::vec3(0.0f));
            float windStrength = sm.RuntimeMaterialCached.GetScalar("WindStrength", 0.0f);
            float windSpeed = sm.RuntimeMaterialCached.GetScalar("WindSpeed", 0.0f);
            Ref<Texture2D> albedoTex = nullptr;
            if (isMasked) {
                AssetHandle defaultGridHandle = Renderer3D::GetDefaultGridTextureHandle();
                AssetHandle albedoHandle = sm.RuntimeMaterialCached.GetTexture("OpacityMaskMap");
                if (!albedoHandle || albedoHandle == defaultGridHandle) {
                    albedoHandle = sm.RuntimeMaterialCached.GetTexture("AlbedoMap");
                }
                if (!albedoHandle || albedoHandle == defaultGridHandle) {
                    albedoHandle = sm.RuntimeMaterialCached.GetTexture("BaseColorMap");
                }
                if (!albedoHandle || albedoHandle == defaultGridHandle) {
                    albedoHandle = sm.RuntimeMaterialCached.GetTexture("MaskMap");
                }
                if (albedoHandle && albedoHandle != defaultGridHandle) {
                    albedoTex = AssetManager::GetTexture2D(albedoHandle);
                    if (!AssetManager::IsAssetLoaded(albedoHandle)) {
                        allShadowMeshesLoaded = false;
                    }
                }
            }

            const std::vector<glm::mat4>* boneMatrices = nullptr;
            if (scene->GetRegistry().all_of<AnimatorComponent>(e)) {
                auto& anim = scene->GetRegistry().get<AnimatorComponent>(e);
                if (anim.RuntimeAnimator && !anim.RuntimeAnimator->GetFinalBoneMatrices().empty()) {
                    boneMatrices = &anim.RuntimeAnimator->GetFinalBoneMatrices();
                }
            }

            InstanceData inst;
            inst.Transform = scene->GetInterpolatedWorldTransform(e, 1.0f);
            inst.PrevTransform = inst.Transform;
            inst.EntityID = (int)e;

            if (boneMatrices) {
                animatedItems.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, inst, boneMatrices });
            } else {
                auto it = std::find_if(batches.begin(), batches.end(), [&](const ShadowBatch& b) {
                    if (b.MeshPtr != mesh) return false;
                    if (b.TwoSided != twoSided) return false;
                    if (b.IsMasked != isMasked) return false;
                    if (b.UVScale != uvScale) return false;
                    if (b.UVOffset != uvOffset) return false;
                    if (b.WorldPositionOffset != wpo) return false;
                    if (std::abs(b.WindStrength - windStrength) > 1e-4f) return false;
                    if (std::abs(b.WindSpeed - windSpeed) > 1e-4f) return false;
                    if (isMasked) {
                        if (b.AlbedoMap != albedoTex) return false;
                        if (std::abs(b.OpacityMaskClipValue - clipValue) > 1e-4f) return false;
                    }
                    return true;
                });
                if (it == batches.end()) {
                    batches.push_back({ mesh, albedoTex, isMasked, twoSided, clipValue, uvScale, uvOffset, wpo, windStrength, windSpeed, std::vector<InstanceData>{} });
                    it = batches.end() - 1;
                }
                it->Instances.push_back(inst);
            }
        }

        RenderCommand::SetScissorTest(false);
        RenderCommand::SetBlend(false);
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Less);

        // Precompute light-space bounding spheres for fast frustum culling per cascade
        glm::vec3 normLightDir = glm::normalize(lightDir);
        glm::vec3 up = (glm::abs(normLightDir.y) > 0.99f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::mat4 lightView = glm::lookAt(glm::vec3(0.0f), normLightDir, up);

        for (auto& batch : batches) {
            const auto& bounds = batch.MeshPtr ? batch.MeshPtr->GetBounds() : Renderer3D::GetCubeMesh()->GetBounds();
            float baseRadius = std::max(bounds.Radius, 0.5f) * 1.05f;
            size_t count = batch.Instances.size();
            batch.InstancesCenterLS.resize(count);
            batch.InstancesWorldRadius.resize(count);
            for (size_t i = 0; i < count; i++) {
                const auto& inst = batch.Instances[i];
                glm::vec3 worldCenter = glm::vec3(inst.Transform * glm::vec4(bounds.Center, 1.0f));
                batch.InstancesCenterLS[i] = glm::vec3(lightView * glm::vec4(worldCenter, 1.0f));
                float scaleX = glm::length(glm::vec3(inst.Transform[0]));
                float scaleY = glm::length(glm::vec3(inst.Transform[1]));
                float scaleZ = glm::length(glm::vec3(inst.Transform[2]));
                float maxScale = glm::max(scaleX, glm::max(scaleY, scaleZ));
                batch.InstancesWorldRadius[i] = baseRadius * maxScale;
            }
        }

        for (auto& item : animatedItems) {
            const auto& bounds = item.MeshPtr ? item.MeshPtr->GetBounds() : Renderer3D::GetCubeMesh()->GetBounds();
            float baseRadius = std::max(bounds.Radius, 0.5f) * 1.5f;
            glm::vec3 worldCenter = glm::vec3(item.Instance.Transform * glm::vec4(bounds.Center, 1.0f));
            item.CenterLS = glm::vec3(lightView * glm::vec4(worldCenter, 1.0f));
            float scaleX = glm::length(glm::vec3(item.Instance.Transform[0]));
            float scaleY = glm::length(glm::vec3(item.Instance.Transform[1]));
            float scaleZ = glm::length(glm::vec3(item.Instance.Transform[2]));
            float maxScale = glm::max(scaleX, glm::max(scaleY, scaleZ));
            item.WorldRadius = baseRadius * maxScale;
        }

        for (int c = 0; c < activeCascades; c++) {
            m_ShadowMaps[c]->Bind();
            RenderCommand::SetViewport(0, 0, m_ShadowMapRes, m_ShadowMapRes);
            RenderCommand::ClearDepth();

            m_ShadowShader->Bind();
            m_ShadowShader->SetMat4("u_LightSpaceMatrix", m_LightSpaceMatrices[c]);
            m_ShadowShader->SetFloat("u_Time", (float)glfwGetTime());

            bool currentTwoSided = false;
            int currentIsMasked = -1;
            int currentHasAlbedo = -1;
            float currentClip = -1.0f;
            glm::vec2 currentUVScale = glm::vec2(-999.0f);
            glm::vec2 currentUVOffset = glm::vec2(-999.0f);
            glm::vec3 currentWPO = glm::vec3(-999.0f);
            float currentWindStrength = -999.0f;
            float currentWindSpeed = -999.0f;
            uint32_t currentAlbedoID = 0;
            RenderCommand::SetCullFace(true);
            RenderCommand::SetCullFaceMode(ECullMode::Back);

            const auto& cullBox = m_CascadeOrthoBounds[c];
            m_ShadowShader->SetInt("u_IsAnimated", 0);
            for (const auto& batch : batches) {
                // Per-cascade frustum culling: test instances against cascade ortho box
                std::vector<InstanceData> visibleInstances;
                visibleInstances.reserve(batch.Instances.size());
                for (size_t i = 0; i < batch.Instances.size(); i++) {
                    const glm::vec3& cLS = batch.InstancesCenterLS[i];
                    float r = batch.InstancesWorldRadius[i];

                    float distSq = 0.0f;
                    if (cLS.x < cullBox.MinX) { float d = cullBox.MinX - cLS.x; distSq += d * d; }
                    else if (cLS.x > cullBox.MaxX) { float d = cLS.x - cullBox.MaxX; distSq += d * d; }

                    if (cLS.y < cullBox.MinY) { float d = cullBox.MinY - cLS.y; distSq += d * d; }
                    else if (cLS.y > cullBox.MaxY) { float d = cLS.y - cullBox.MaxY; distSq += d * d; }

                    if (cLS.z < cullBox.MinZ) { float d = cullBox.MinZ - cLS.z; distSq += d * d; }
                    else if (cLS.z > cullBox.MaxZ) { float d = cLS.z - cullBox.MaxZ; distSq += d * d; }

                    if (distSq <= (r * r)) {
                        visibleInstances.push_back(batch.Instances[i]);
                    }
                }

                if (visibleInstances.empty()) {
                    continue; // Skip rendering batch in this cascade completely
                }

                if (batch.TwoSided != currentTwoSided) {
                    currentTwoSided = batch.TwoSided;
                    RenderCommand::SetCullFace(!currentTwoSided);
                    if (!currentTwoSided) {
                        RenderCommand::SetCullFaceMode(ECullMode::Back);
                    }
                }
                int isMaskedInt = batch.IsMasked ? 1 : 0;
                if (isMaskedInt != currentIsMasked) {
                    currentIsMasked = isMaskedInt;
                    m_ShadowShader->SetInt("u_IsMasked", currentIsMasked);
                }
                if (batch.UVScale != currentUVScale) {
                    currentUVScale = batch.UVScale;
                    m_ShadowShader->SetFloat2("u_UVScale", currentUVScale);
                }
                if (batch.UVOffset != currentUVOffset) {
                    currentUVOffset = batch.UVOffset;
                    m_ShadowShader->SetFloat2("u_UVOffset", currentUVOffset);
                }
                if (batch.WorldPositionOffset != currentWPO) {
                    currentWPO = batch.WorldPositionOffset;
                    m_ShadowShader->SetFloat3("u_WorldPositionOffset", currentWPO.x, currentWPO.y, currentWPO.z);
                }
                if (std::abs(batch.WindStrength - currentWindStrength) > 1e-4f) {
                    currentWindStrength = batch.WindStrength;
                    m_ShadowShader->SetFloat("u_WindStrength", currentWindStrength);
                }
                if (std::abs(batch.WindSpeed - currentWindSpeed) > 1e-4f) {
                    currentWindSpeed = batch.WindSpeed;
                    m_ShadowShader->SetFloat("u_WindSpeed", currentWindSpeed);
                }
                if (batch.IsMasked) {
                    if (std::abs(batch.OpacityMaskClipValue - currentClip) > 1e-4f) {
                        currentClip = batch.OpacityMaskClipValue;
                        m_ShadowShader->SetFloat("u_OpacityMaskClipValue", currentClip);
                    }
                    int hasAlbedoInt = (batch.AlbedoMap != nullptr) ? 1 : 0;
                    if (hasAlbedoInt != currentHasAlbedo) {
                        currentHasAlbedo = hasAlbedoInt;
                        m_ShadowShader->SetInt("u_HasAlbedoMap", currentHasAlbedo);
                        m_ShadowShader->SetInt("u_AlbedoMap", 0);
                    }
                    uint32_t texID = batch.AlbedoMap ? batch.AlbedoMap->GetRendererID() : 0;
                    if (texID != currentAlbedoID) {
                        currentAlbedoID = texID;
                        if (texID != 0) {
                            batch.AlbedoMap->Bind(0);
                        } else {
                            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                            GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
                        }
                    }
                }
                const std::vector<InstanceData>& instancesToRender =
                    (visibleInstances.size() == batch.Instances.size()) ? batch.Instances : visibleInstances;
                Renderer3D::RenderBatch(batch.MeshPtr, m_ShadowShader.get(), instancesToRender);
            }

            if (!animatedItems.empty()) {
                m_ShadowShader->SetInt("u_IsAnimated", 1);
                for (const auto& item : animatedItems) {
                    if (item.BoneMatrices && !item.BoneMatrices->empty()) {
                        const glm::vec3& cLS = item.CenterLS;
                        float r = item.WorldRadius;
                        float distSq = 0.0f;
                        if (cLS.x < cullBox.MinX) { float d = cullBox.MinX - cLS.x; distSq += d * d; }
                        else if (cLS.x > cullBox.MaxX) { float d = cLS.x - cullBox.MaxX; distSq += d * d; }

                        if (cLS.y < cullBox.MinY) { float d = cullBox.MinY - cLS.y; distSq += d * d; }
                        else if (cLS.y > cullBox.MaxY) { float d = cLS.y - cullBox.MaxY; distSq += d * d; }

                        if (cLS.z < cullBox.MinZ) { float d = cullBox.MinZ - cLS.z; distSq += d * d; }
                        else if (cLS.z > cullBox.MaxZ) { float d = cLS.z - cullBox.MaxZ; distSq += d * d; }

                        if (distSq > (r * r)) {
                            continue; // Skip animated character outside cascade
                        }

                        if (item.TwoSided != currentTwoSided) {
                            currentTwoSided = item.TwoSided;
                            RenderCommand::SetCullFace(!currentTwoSided);
                            if (!currentTwoSided) {
                                RenderCommand::SetCullFaceMode(ECullMode::Back);
                            }
                        }
                        int isMaskedInt = item.IsMasked ? 1 : 0;
                        if (isMaskedInt != currentIsMasked) {
                            currentIsMasked = isMaskedInt;
                            m_ShadowShader->SetInt("u_IsMasked", currentIsMasked);
                        }
                        if (item.UVScale != currentUVScale) {
                            currentUVScale = item.UVScale;
                            m_ShadowShader->SetFloat2("u_UVScale", currentUVScale);
                        }
                        if (item.UVOffset != currentUVOffset) {
                            currentUVOffset = item.UVOffset;
                            m_ShadowShader->SetFloat2("u_UVOffset", currentUVOffset);
                        }
                        if (item.WorldPositionOffset != currentWPO) {
                            currentWPO = item.WorldPositionOffset;
                            m_ShadowShader->SetFloat3("u_WorldPositionOffset", currentWPO.x, currentWPO.y, currentWPO.z);
                        }
                        if (std::abs(item.WindStrength - currentWindStrength) > 1e-4f) {
                            currentWindStrength = item.WindStrength;
                            m_ShadowShader->SetFloat("u_WindStrength", currentWindStrength);
                        }
                        if (std::abs(item.WindSpeed - currentWindSpeed) > 1e-4f) {
                            currentWindSpeed = item.WindSpeed;
                            m_ShadowShader->SetFloat("u_WindSpeed", currentWindSpeed);
                        }
                        if (item.IsMasked) {
                            if (std::abs(item.OpacityMaskClipValue - currentClip) > 1e-4f) {
                                currentClip = item.OpacityMaskClipValue;
                                m_ShadowShader->SetFloat("u_OpacityMaskClipValue", currentClip);
                            }
                            int hasAlbedoInt = (item.AlbedoMap != nullptr) ? 1 : 0;
                            if (hasAlbedoInt != currentHasAlbedo) {
                                currentHasAlbedo = hasAlbedoInt;
                                m_ShadowShader->SetInt("u_HasAlbedoMap", currentHasAlbedo);
                                m_ShadowShader->SetInt("u_AlbedoMap", 0);
                            }
                            uint32_t texID = item.AlbedoMap ? item.AlbedoMap->GetRendererID() : 0;
                            if (texID != currentAlbedoID) {
                                currentAlbedoID = texID;
                                if (texID != 0) {
                                    item.AlbedoMap->Bind(0);
                                } else {
                                    GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
                                }
                            }
                        }
                        m_ShadowShader->SetMat4Array("u_BoneMatrices[0]", item.BoneMatrices->data(), (uint32_t)std::min<size_t>(item.BoneMatrices->size(), 100));
                        Renderer3D::RenderBatch(item.MeshPtr, m_ShadowShader.get(), { item.Instance });
                    }
                }
                m_ShadowShader->SetInt("u_IsAnimated", 0);
            }

            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);

            m_ShadowMaps[c]->Unbind();
        }

        RenderCommand::SetPolygonOffset(false);

        RenderCommand::SetCullFaceMode(ECullMode::Back);
        RenderCommand::SetCullFace(false);
        GraphicsAPI::UseProgram(0);

        if (allShadowMeshesLoaded && !AssetManager::IsAnyAssetLoading() && animatedItems.empty()) {
            m_HasCachedShadows = true;
        } else {
            m_HasCachedShadows = false;
        }
    }

    void RenderPipeline::RenderFrame(std::shared_ptr<Scene> scene, Engivix::UI::UIBackend* uiBackend, float deltaTime,
                                      std::shared_ptr<class Framebuffer> target,
                                      const glm::mat4* editorView, const glm::mat4* editorProj,
                                      bool isMiniPreview) {
        if (!scene || !m_GraphicsAPI) return;

        GPUProfiler::Get().BeginFrame();

        m_FrameCount++;
        m_ActiveTarget = target;

        auto Halton = [](int index, int base) {
            float f = 1.0f;
            float r = 0.0f;
            while (index > 0) {
                f = f / (float)base;
                r = r + f * (float)(index % base);
                index = index / base;
            }
            return r;
        };

        glm::vec2 jitter(0.0f);
        if (m_PostProcess && m_PostProcess->IsTAAEnabled()) {
            int index = (m_FrameCount % 16) + 1;
            jitter.x = Halton(index, 2) - 0.5f;
            jitter.y = Halton(index, 3) - 0.5f;
        }

        std::vector<std::shared_ptr<Scene>> scenesToUpdate;
        std::vector<std::shared_ptr<Scene>> scenesToRender;

        auto& sm = Application::Get().GetSceneManager();
        const auto& stack = sm.GetSceneStack();

        if (stack.empty()) {
            scenesToUpdate.push_back(scene);
            scenesToRender.push_back(scene);
        } else {
            for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
                scenesToUpdate.insert(scenesToUpdate.begin(), it->SceneInstance);
                if (it->BlockUpdate) {
                    break;
                }
            }
            if (stack.front().BlockUpdate == false) {
                scenesToUpdate.insert(scenesToUpdate.begin(), scene);
            }

            for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
                scenesToRender.insert(scenesToRender.begin(), it->SceneInstance);
                if (!it->IsAdditive) {
                    break;
                }
            }
            if (stack.front().IsAdditive) {
                scenesToRender.insert(scenesToRender.begin(), scene);
            }
        }

        if (Application::Get().GetSceneState() == SceneState::Play) {
            for (auto& s : scenesToUpdate) {
                if (s) s->UpdateRuntime(deltaTime);
            }
        }

        // --- Shadow Map Caching Check ---
        // 0. Invalidate shadows when any asset finishes loading asynchronously or is updated
        uint64_t currentAssetRevision = AssetManager::GetAssetRevision();
        if (currentAssetRevision != m_PrevAssetRevision) {
            m_PrevAssetRevision = currentAssetRevision;
            m_HasCachedShadows = false;
            m_PointShadowCacheValid.fill(false);
        }

        // Check if any entity in the scene is still waiting on an unloaded mesh or if background loads are running
        bool sceneHasUnloadedMeshes = false;
        if (scene) {
            auto meshView = scene->GetRegistry().view<TransformComponent, MeshRendererComponent>();
            for (auto e : meshView) {
                if (!scene->GetRegistry().all_of<TagComponent>(e)) continue;
                if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                auto& mr = meshView.get<MeshRendererComponent>(e);
                if (mr.MeshData && (!mr.MeshCached || !mr.MeshCachedLoaded || !AssetManager::IsAssetLoaded(mr.MeshData))) {
                    sceneHasUnloadedMeshes = true;
                    break;
                }
            }
        }
        bool assetsStillLoading = sceneHasUnloadedMeshes || AssetManager::IsAnyAssetLoading();
        if (assetsStillLoading) {
            m_HasCachedShadows = false;
            m_PointShadowCacheValid.fill(false);
        }

        // Compute shadow casters fingerprint (count and hash) to guarantee immediate cache invalidation on add/delete/hide/move
        size_t currentShadowCasterCount = 0;
        uint64_t currentShadowCasterHash = 14695981039346656037ULL;
        if (scene) {
            auto casterView = scene->GetRegistry().view<TransformComponent, MeshRendererComponent>();
            for (auto e : casterView) {
                if (!scene->GetRegistry().all_of<TagComponent>(e)) continue;
                if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                currentShadowCasterCount++;
                auto& mr = casterView.get<MeshRendererComponent>(e);
                auto& tc = casterView.get<TransformComponent>(e);

                uint64_t h = (uint64_t)(uint32_t)e;
                h ^= (uint64_t)mr.MeshData * 1099511628211ULL;
                h ^= (uint64_t)(uintptr_t)mr.MeshCached.get() * 1099511628211ULL;
                auto hashFloat = [](float val) -> uint64_t {
                    uint32_t bits = 0;
                    std::memcpy(&bits, &val, sizeof(float));
                    return (uint64_t)bits;
                };
                h ^= hashFloat(tc.Translation.x) * 1099511628211ULL;
                h ^= hashFloat(tc.Translation.y) * 1099511628211ULL;
                h ^= hashFloat(tc.Translation.z) * 1099511628211ULL;
                h ^= hashFloat(tc.Rotation.x) * 1099511628211ULL;
                h ^= hashFloat(tc.Rotation.y) * 1099511628211ULL;
                h ^= hashFloat(tc.Rotation.z) * 1099511628211ULL;
                h ^= hashFloat(tc.Scale.x) * 1099511628211ULL;
                h ^= hashFloat(tc.Scale.y) * 1099511628211ULL;
                h ^= hashFloat(tc.Scale.z) * 1099511628211ULL;
                currentShadowCasterHash = (currentShadowCasterHash ^ h) * 1099511628211ULL;
            }
        }

        bool castersChanged = (currentShadowCasterCount != m_PrevShadowCasterCount) ||
                              (currentShadowCasterHash != m_PrevShadowCasterHash);

        // Incremental scene transform dirty check (replaces brute-force per-frame entity traversal)
        uint64_t currentTransformRevision = scene->GetTransformRevision();
        bool sceneGeometryDirty = (currentTransformRevision != m_PrevTransformRevision) || scene->IsSceneTransformDirty() || castersChanged;

        // If scene pointer changed or geometry is dirty, invalidate all caches
        bool sceneChanged = (scene.get() != m_PrevScene);
        if (sceneChanged) {
            m_PrevScene = scene.get();
            m_PrevTransformRevision = 0;
            m_PrevShadowCasterHash = 0;
            m_PrevShadowCasterCount = 0;
            m_HasCachedShadows = false;
            m_PointShadowCacheValid.fill(false);
            sceneGeometryDirty = true;
            if (m_PostProcess) {
                m_PostProcess->ResetTemporalHistory();
            }
        }
        if (sceneGeometryDirty) {
            m_HasCachedShadows = false;
            m_PointShadowCacheValid.fill(false);
        }

        // 2. Gather point light states
        std::array<PointLightState, MAX_SHADOW_POINT_LIGHTS> currentPointLightStates;
        int shadowLightCount = 0;
        auto pointLightView = scene->GetRegistry().view<TransformComponent, PointLightComponent, TagComponent>();
        for (auto entity : pointLightView) {
            auto& light = pointLightView.get<PointLightComponent>(entity);
            if (!pointLightView.get<TagComponent>(entity).IsVisible) continue;
            if (!light.CastShadows) continue;
            if (shadowLightCount >= MAX_SHADOW_POINT_LIGHTS) break;

            PointLightState pls;
            pls.Position = glm::vec3(scene->GetInterpolatedWorldTransform(entity, 1.0f)[3]);
            pls.Radius = light.Radius;
            pls.Active = true;
            currentPointLightStates[shadowLightCount] = pls;
            shadowLightCount++;
        }
        for (int i = shadowLightCount; i < MAX_SHADOW_POINT_LIGHTS; i++) {
            currentPointLightStates[i] = PointLightState{};
        }

        // Validate Point Light caches
        for (int i = 0; i < MAX_SHADOW_POINT_LIGHTS; i++) {
            if (m_PointShadowCacheValid[i] && !assetsStillLoading && (currentPointLightStates[i] == m_PrevPointLightStates[i])) {
                m_SkipPointLight[i] = true;
            } else {
                m_SkipPointLight[i] = false;
                m_PointShadowCacheValid[i] = false;
            }
        }

        // 3. Gather Directional Light / Camera states for CSM
        auto dirView = scene->GetRegistry().view<TransformComponent, DirectionalLightComponent>();
        entt::entity lightEntity = entt::null;
        for (auto e : dirView) {
            if (scene->GetRegistry().all_of<TagComponent>(e)) {
                if (!scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
            }
            lightEntity = e;
            break;
        }
        
        glm::vec3 currentLightDir{0.0f};
        bool hasDirLight = (lightEntity != entt::null);
        if (hasDirLight) {
            glm::mat4 worldTransform = scene->GetInterpolatedWorldTransform(lightEntity, 1.0f);
            currentLightDir = glm::normalize(glm::vec3(worldTransform * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
        }

        glm::mat4 currentCameraView = editorView ? *editorView : scene->GetViewMatrix();
        glm::mat4 currentCameraProj = editorProj ? *editorProj : scene->GetProjectionMatrix();

        m_SkipCSM = false;
        m_HasCachedShadows = false;

        // Update stored states for next frame validation
        m_PrevLightDir = currentLightDir;
        m_PrevCameraView = currentCameraView;
        m_PrevCameraProj = currentCameraProj;
        m_PrevTransformRevision = currentTransformRevision;
        m_PrevShadowCasterCount = currentShadowCasterCount;
        m_PrevShadowCasterHash = currentShadowCasterHash;
        scene->ClearSceneTransformDirty();
        m_PrevPointLightStates = currentPointLightStates;
        // ------------------------------------

        if (target) {
            target->CheckAndApplyResize();
        }

        auto& wm = Application::Get().GetWindowManager();
        uint32_t width = target ? target->GetSpecification().Width : wm.GetWidth();
        uint32_t height = target ? target->GetSpecification().Height : wm.GetHeight();
        m_ViewportWidth = width;
        m_ViewportHeight = height;

        if (m_GBufferFBO) {
            m_GBufferFBO->Resize(width, height);
        }

        // ── Build RenderGraph (rebuilt per frame to ensure dynamic scene, lights, cameras, and jitter are fresh) ──
        m_RenderGraph.Reset();

        // Import render targets
        RGHandle backbuffer = m_RenderGraph.ImportTexture("Backbuffer", 0, width, height);
        std::array<RGHandle, CSM_CASCADE_COUNT> shadowHandles;
        for (int c = 0; c < CSM_CASCADE_COUNT; c++) {
            shadowHandles[c] = m_RenderGraph.ImportTexture(
                "ShadowCascade" + std::to_string(c),
                GetShadowMapTexture(c), m_ShadowMapRes, m_ShadowMapRes);
        }

        RGHandle sceneColor = RG_INVALID_HANDLE, entityID = RG_INVALID_HANDLE, sceneDepth = RG_INVALID_HANDLE;
        if (target) {
            sceneColor = m_RenderGraph.ImportTexture("SceneColor", target->GetColorAttachmentRendererID(0), width, height);
            entityID   = m_RenderGraph.ImportTexture("EntityID",   target->GetColorAttachmentRendererID(1), width, height);
            sceneDepth = m_RenderGraph.ImportTexture("SceneDepth", target->GetDepthAttachmentRendererID(),  width, height);
        }

        // Pass 1: Shadow map (active cascades) — writes shadow textures
        {
            int activeCascades = std::clamp(m_CascadeCount, 1, CSM_CASCADE_COUNT);
            std::vector<RGHandle> writes;
            for (int c = 0; c < activeCascades; c++) writes.push_back(shadowHandles[c]);

            m_RenderGraph.AddPass({ "ShadowCSM", {}, writes, [this, scene, currentCameraView, currentCameraProj](RenderGraph&) {
                ENG_GPU_SCOPE("ShadowCSM");
                ShadowMapPass(scene, currentCameraView, currentCameraProj);
            }});
        }

        // Pass 1.5: Point light shadow map
        {
            m_RenderGraph.AddPass({ "PointLightShadows", {}, {}, [this, scene](RenderGraph&) {
                ENG_GPU_SCOPE("PointLightShadows");
                PointLightShadowPass(scene);
            }});
        }

        bool hasEditorView = (editorView != nullptr);
        glm::mat4 optEditorView = hasEditorView ? *editorView : glm::mat4(1.0f);
        bool hasEditorProj = (editorProj != nullptr);
        glm::mat4 optEditorProj = hasEditorProj ? *editorProj : glm::mat4(1.0f);

        // Pass 2: Scene render — reads shadow maps, writes scene color/depth
        {
            int activeCascades = std::clamp(m_CascadeCount, 1, CSM_CASCADE_COUNT);
            std::vector<RGHandle> reads;
            for (int c = 0; c < activeCascades; c++) reads.push_back(shadowHandles[c]);

            std::vector<RGHandle> writes;
            if (target) {
                writes = { sceneColor, entityID, sceneDepth };
            } else {
                writes.push_back(backbuffer);
            }

            m_RenderGraph.AddPass({ "SceneRender", reads, writes, [this, scene, target, width, height, scenesToRender, hasEditorView, optEditorView, hasEditorProj, optEditorProj, jitter](RenderGraph&) {
                Renderer3D::SetCSMData(m_LightSpaceMatrices, m_CascadeSplits,
                    { GetShadowMapTexture(0), GetShadowMapTexture(1),
                      GetShadowMapTexture(2), GetShadowMapTexture(3) },
                    m_CascadeRadii, m_CascadeZFar,
                    m_CascadeCount);

                m_IsRenderingDeferredFrame = true;

                if (target) {
                    target->Bind();
                    target->ClearAttachment(0, glm::vec4(0.15f, 0.15f, 0.15f, 1.0f));
                    target->ClearAttachment(1, -1);
                    RenderCommand::ClearDepth();
                    RenderCommand::SetViewport(0, 0, width, height);
                }

                if (Application::Get().GetSceneState() == SceneState::Play) {
                    for (size_t i = 0; i < scenesToRender.size(); i++) {
                        auto& s = scenesToRender[i];
                        if (!s) continue;

                        glm::mat4 playView = s->GetViewMatrix();
                        glm::mat4 playProj = s->GetProjectionMatrix();
                        glm::mat4 unjitteredProj = playProj;
                        if (m_PostProcess && m_PostProcess->IsTAAEnabled()) {
                            playProj[2][0] += (jitter.x * 2.0f) / (float)width;
                            playProj[2][1] += (jitter.y * 2.0f) / (float)height;
                        }

                        if (i > 0) {
                            RenderCommand::ClearDepth();
                        }

                        s->RenderScene(playView, playProj, unjitteredProj);
                    }
                } else if (hasEditorView && hasEditorProj) {
                    glm::mat4 editorProj = optEditorProj;
                    glm::mat4 unjitteredProj = optEditorProj;
                    if (m_PostProcess && m_PostProcess->IsTAAEnabled()) {
                        editorProj[2][0] += (jitter.x * 2.0f) / (float)width;
                        editorProj[2][1] += (jitter.y * 2.0f) / (float)height;
                    }
                    scene->RenderScene(optEditorView, editorProj, unjitteredProj);
                } else {
                    glm::mat4 view = scene->GetViewMatrix();
                    glm::mat4 proj = scene->GetProjectionMatrix();
                    glm::mat4 unjitteredProj = proj;
                    if (m_PostProcess && m_PostProcess->IsTAAEnabled()) {
                        proj[2][0] += (jitter.x * 2.0f) / (float)width;
                        proj[2][1] += (jitter.y * 2.0f) / (float)height;
                    }
                    scene->RenderScene(view, proj, unjitteredProj);
                }

                if (target) target->Unbind();

                m_IsRenderingDeferredFrame = false;
            }});
        }

        // Pass 3: Post Processing
        {
            // Gather PostProcessVolume settings if present in scene
            if (m_PostProcess && scene) {
                auto ppView = scene->GetRegistry().view<PostProcessVolumeComponent>();
                bool hasVolume = false;
                const auto& scalability = ScalabilityManager::Get().GetCurrentSettings();
                for (auto entity : ppView) {
                    const auto& pp = ppView.get<PostProcessVolumeComponent>(entity);
                    if (pp.Enabled && pp.Unbound) {
                        hasVolume = true;
                        m_PostProcess->SetAutoExposureSettings(pp.AutoExposure);
                        if (pp.OverrideBloom) {
                            m_PostProcess->SetBloomEnabled(pp.BloomEnabled && scalability.BloomEnabled);
                            m_PostProcess->SetBloomThreshold(pp.BloomThreshold);
                            m_PostProcess->SetBloomIntensity(pp.BloomIntensity);
                        } else {
                            m_PostProcess->SetBloomEnabled(scalability.BloomEnabled);
                        }
                        if (pp.OverrideSSAO) {
                            m_PostProcess->SetSSAOEnabled(pp.SSAOEnabled && scalability.SSAOEnabled);
                            m_PostProcess->SetSSAORadius(pp.SSAORadius);
                            m_PostProcess->SetSSAOIntensity(pp.SSAOIntensity);
                        } else {
                            m_PostProcess->SetSSAOEnabled(scalability.SSAOEnabled);
                        }
                        if (pp.OverrideSSR) {
                            m_PostProcess->SetSSREnabled(pp.SSREnabled && scalability.SSREnabled);
                            m_PostProcess->SetSSRMaxRoughness(pp.SSRMaxRoughness);
                            m_PostProcess->SetSSRIntensity(pp.SSRIntensity);
                            m_PostProcess->SetSSRSteps(std::min(pp.SSRSteps, scalability.SSRSteps));
                        } else {
                            m_PostProcess->SetSSREnabled(scalability.SSREnabled);
                            m_PostProcess->SetSSRSteps(scalability.SSRSteps);
                        }
                        m_PostProcess->SetSSGIEnabled(scalability.SSGIEnabled);
                        m_PostProcess->SetSSGIRays(scalability.SSGIRays);
                        m_PostProcess->SetSSGISteps(scalability.SSGISteps);
                        m_PostProcess->SetTAAEnabled(scalability.TAAEnabled);
                        break;
                    }
                }
                if (!hasVolume) {
                    // Standard UE5 Viewport: fixed standard exposure without runaway eye adaptation
                    AutoExposureSettings defaultSettings;
                    defaultSettings.Enabled = false;
                    m_PostProcess->SetAutoExposureSettings(defaultSettings);
                    m_PostProcess->SetExposure(1.0f);

                    // Apply scalability settings even when no PostProcessVolumeComponent exists in scene
                    m_PostProcess->SetBloomEnabled(scalability.BloomEnabled);
                    m_PostProcess->SetSSAOEnabled(scalability.SSAOEnabled);
                    m_PostProcess->SetSSREnabled(scalability.SSREnabled);
                    m_PostProcess->SetSSRSteps(scalability.SSRSteps);
                    m_PostProcess->SetSSGIEnabled(scalability.SSGIEnabled);
                    m_PostProcess->SetSSGIRays(scalability.SSGIRays);
                    m_PostProcess->SetSSGISteps(scalability.SSGISteps);
                    m_PostProcess->SetTAAEnabled(scalability.TAAEnabled);
                }
            } else if (m_PostProcess) {
                const auto& scalability = ScalabilityManager::Get().GetCurrentSettings();
                m_PostProcess->SetBloomEnabled(scalability.BloomEnabled);
                m_PostProcess->SetSSAOEnabled(scalability.SSAOEnabled);
                m_PostProcess->SetSSREnabled(scalability.SSREnabled);
                m_PostProcess->SetSSRSteps(scalability.SSRSteps);
                m_PostProcess->SetSSGIEnabled(scalability.SSGIEnabled);
                m_PostProcess->SetSSGIRays(scalability.SSGIRays);
                m_PostProcess->SetSSGISteps(scalability.SSGISteps);
                m_PostProcess->SetTAAEnabled(scalability.TAAEnabled);
            }

            std::vector<RGHandle> reads;
            if (target) reads.push_back(sceneColor);
            std::vector<RGHandle> writes;
            if (target) writes.push_back(sceneColor); // Effectively in-place logic inside m_PostProcess

            m_RenderGraph.AddPass({ "PostProcess", reads, writes, [this, target, width, height, hasEditorProj, optEditorProj, currentCameraProj, deltaTime](RenderGraph&) {
                if (m_PostProcess && target) {
                    ENG_GPU_SCOPE("PostProcess");
                    m_PostProcess->Resize(width, height);
                    glm::mat4 proj = hasEditorProj ? optEditorProj : currentCameraProj;
                    m_PostProcess->Apply(target, proj, deltaTime);
                }
            }});
        }

        // Pass 4: UI Render (After post-processing)
        {
            std::vector<RGHandle> reads;
            std::vector<RGHandle> writes;
            if (target) {
                writes = { sceneColor };
            } else {
                writes.push_back(backbuffer);
            }

            m_RenderGraph.AddPass({ "UIRender", reads, writes, [target, width, height, scenesToRender](RenderGraph&) {
                ENG_GPU_SCOPE("UIRender");
                if (target) {
                    target->Bind();
                    RenderCommand::SetViewport(0, 0, width, height);
                }

                if (Application::Get().GetSceneState() == SceneState::Play) {
                    for (auto& s : scenesToRender) {
                        if (s) UIEngine::Render(s, s->GetViewportWidth(), s->GetViewportHeight());
                    }
                }

                if (target) target->Unbind();
            }});
        }

        m_RenderGraph.Compile();
        m_RenderGraph.Execute(m_FrameCount);

        RenderGraphResourcePool::Get().Tick(m_FrameCount);

        Renderer::SetViewport(0, 0, wm.GetWidth(), wm.GetHeight());

        GPUProfiler::Get().EndFrame();
    }

    void RenderPipeline::RenderUI(Engivix::UI::UIBackend* uiBackend, float deltaTime, const glm::vec2& viewportSize) {
        if (!uiBackend) return;

        uiBackend->tick(deltaTime);

        auto& wm = Application::Get().GetWindowManager();
        if (GraphicsAPI::GetImpl()) {
            Renderer::SetViewport(0, 0, wm.GetWidth(), wm.GetHeight());

            // Robustly reset active texture unit and blend state before drawing the Editor UI
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            RenderCommand::SetBlend(true);
            GraphicsAPI::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }

        uiBackend->draw(viewportSize);
    }

}
