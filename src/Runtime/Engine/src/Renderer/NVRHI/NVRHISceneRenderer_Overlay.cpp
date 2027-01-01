#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "EmbeddedShaders.h"
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <sstream>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <mutex>

namespace Engivix {

    namespace {
        Ref<Mesh> LoadCameraVisualizerMesh(bool& loadedFromGLB) {
            static std::mutex cacheMutex;
            static Ref<Mesh> cachedMesh;
            static bool cachedFromGLB = false;
            std::lock_guard<std::mutex> lock(cacheMutex);

            if (!cachedMesh) {
                std::vector<std::string> searchPaths = {
                    "EngineContent/models/Camera.glb",
                    "../EngineContent/models/Camera.glb",
                    "../../EngineContent/models/Camera.glb"
                };
                std::string vfsPath = VFS::Resolve("EngineContent/models/Camera.glb");
                if (!vfsPath.empty()) searchPaths.insert(searchPaths.begin(), vfsPath);

                for (const auto& path : searchPaths) {
                    if (!std::filesystem::exists(path)) continue;
                    std::vector<Vertex> vertices;
                    std::vector<uint32_t> indices;
                    if (Mesh::LoadFromFile(path, vertices, indices) && !vertices.empty()) {
                        cachedMesh = CreateRef<Mesh>(vertices, indices);
                        cachedMesh->Handle = AssetHandle();
                        cachedFromGLB = true;
                        break;
                    }
                }

                if (!cachedMesh) {
                    cachedMesh = Mesh::CreateCamera();
                    cachedFromGLB = false;
                }
            }

            loadedFromGLB = cachedFromGLB;
            return cachedMesh;
        }
    }

    struct alignas(16) SelectionSilhouetteCBData {
        glm::mat4 WorldViewProj;
    };
    static_assert(offsetof(SelectionSilhouetteCBData, WorldViewProj) == 0);
    static_assert(sizeof(SelectionSilhouetteCBData) == 64);
    static_assert((sizeof(SelectionSilhouetteCBData) % 16) == 0);

    struct alignas(16) SelectionOutlineCBData {
        glm::vec4 OutlineColor;
        glm::vec4 ScreenParams;
        glm::vec4 OutlineParams; // x: radius, y: innerFillAlpha, zw: 0
    };
    static_assert(offsetof(SelectionOutlineCBData, OutlineColor) == 0);
    static_assert(offsetof(SelectionOutlineCBData, ScreenParams) == 16);
    static_assert(offsetof(SelectionOutlineCBData, OutlineParams) == 32);
    static_assert(sizeof(SelectionOutlineCBData) == 48);
    static_assert((sizeof(SelectionOutlineCBData) % 16) == 0);

    struct alignas(16) GizmoCBData {
        glm::mat4 WorldViewProj;
        glm::vec4 GizmoColor;
    };
    static_assert(offsetof(GizmoCBData, WorldViewProj) == 0);
    static_assert(offsetof(GizmoCBData, GizmoColor) == 64);
    static_assert(sizeof(GizmoCBData) == 80);
    static_assert((sizeof(GizmoCBData) % 16) == 0);

    struct alignas(16) EditorGridCBData {
        glm::mat4 ViewProj;
        glm::mat4 InvViewProj;
        glm::vec4 CameraPos;
        glm::vec4 GridParams; // x = cellSize, y = fadeDistance, z = opacity, w = reversedZ
    };
    static_assert(offsetof(EditorGridCBData, ViewProj) == 0);
    static_assert(offsetof(EditorGridCBData, InvViewProj) == 64);
    static_assert(offsetof(EditorGridCBData, CameraPos) == 128);
    static_assert(offsetof(EditorGridCBData, GridParams) == 144);
    static_assert(sizeof(EditorGridCBData) == 160);
    static_assert((sizeof(EditorGridCBData) % 16) == 0);

    std::string NVRHISceneRenderer::LoadOverlaySource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/EditorOverlay.hlsl",
            "../EngineContent/Shaders/NVRHI/EditorOverlay.hlsl",
            "../../EngineContent/Shaders/NVRHI/EditorOverlay.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/EditorOverlay.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string c = buffer.str();
                if (!c.empty()) return c;
            }
        }

        return std::string(EmbeddedShaders::EditorOverlay);
    }

    bool NVRHISceneRenderer::InitOverlayPipelines() {
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadOverlaySource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->SelectionSilhouette_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "selectionSilhouetteVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SelectionSilhouette_VS";
            m_Impl->SelectionSilhouette_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SelectionSilhouette_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "selectionSilhouettePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SelectionSilhouette_PS";
            m_Impl->SelectionSilhouette_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SelectionOutline_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "selectionOutlineVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SelectionOutline_VS";
            m_Impl->SelectionOutline_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SelectionOutline_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "selectionOutlinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SelectionOutline_PS";
            m_Impl->SelectionOutline_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->Gizmo_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gizmoVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "Gizmo_VS";
            m_Impl->Gizmo_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->Gizmo_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gizmoPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Gizmo_PS";
            m_Impl->Gizmo_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->EditorGrid_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "editorGridPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "EditorGrid_PS";
            m_Impl->EditorGrid_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        // Binding Layouts
        if (!m_Impl->SelectionSilhouetteBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            m_Impl->SelectionSilhouetteBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->SelectionOutlineBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->SelectionOutlineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->GizmoBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            m_Impl->GizmoBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->EditorGridBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            m_Impl->EditorGridBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->SelectionSilhouette_VS && m_Impl->SelectionSilhouette_PS &&
               m_Impl->SelectionOutline_VS && m_Impl->SelectionOutline_PS &&
               m_Impl->Gizmo_VS && m_Impl->Gizmo_PS &&
               m_Impl->EditorGrid_PS &&
               m_Impl->SelectionSilhouetteBindingLayout &&
               m_Impl->SelectionOutlineBindingLayout &&
               m_Impl->GizmoBindingLayout &&
               m_Impl->EditorGridBindingLayout;
    }

    bool NVRHISceneRenderer::CreateOverlayResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        bool needsResize = (!m_Impl->SelectionMaskTexture || 
                            m_Impl->SelectionMaskTexture->getDesc().width != width || 
                            m_Impl->SelectionMaskTexture->getDesc().height != height);

        if (needsResize) {
            nvrhi::TextureDesc maskDesc;
            maskDesc.width = width;
            maskDesc.height = height;
            maskDesc.format = nvrhi::Format::R8_UNORM;
            maskDesc.isRenderTarget = true;
            maskDesc.initialState = nvrhi::ResourceStates::RenderTarget;
            maskDesc.keepInitialState = true;
            maskDesc.debugName = "NVRHI_SelectionMask_Color";
            m_Impl->SelectionMaskTexture = dev->createTexture(maskDesc);

            nvrhi::TextureDesc depthDesc;
            depthDesc.width = width;
            depthDesc.height = height;
            depthDesc.format = nvrhi::Format::D32;
            depthDesc.dimension = nvrhi::TextureDimension::Texture2D;
            depthDesc.isRenderTarget = true;
            depthDesc.isShaderResource = true;
            depthDesc.isTypeless = true;
            depthDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            depthDesc.keepInitialState = true;
            depthDesc.debugName = "NVRHI_SelectionMask_Depth";
            m_Impl->SelectionMaskDepth = dev->createTexture(depthDesc);

            if (m_Impl->SelectionMaskTexture && m_Impl->SelectionMaskDepth) {
                nvrhi::FramebufferDesc fbDesc;
                fbDesc.addColorAttachment(m_Impl->SelectionMaskTexture.Get());
                fbDesc.setDepthAttachment(m_Impl->SelectionMaskDepth.Get());
                m_Impl->SelectionMaskFramebuffer = dev->createFramebuffer(fbDesc);
            }

            m_Impl->SelectionOutlineBindingSet = nullptr;
            m_Impl->SelectionSilhouettePipeline = nullptr;
        }

        if (!m_Impl->SelectionSilhouetteCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(SelectionSilhouetteCBData);
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 64;
            bDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
            bDesc.keepInitialState = true;
            bDesc.debugName = "NVRHI_SelectionSilhouette_CB";
            m_Impl->SelectionSilhouetteCB = dev->createBuffer(bDesc);
        }

        if (!m_Impl->SelectionOutlineCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(SelectionOutlineCBData);
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 16;
            bDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
            bDesc.keepInitialState = true;
            bDesc.debugName = "NVRHI_SelectionOutline_CB";
            m_Impl->SelectionOutlineCB = dev->createBuffer(bDesc);
        }

        if (!m_Impl->GizmoCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(GizmoCBData);
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 128;
            bDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
            bDesc.keepInitialState = true;
            bDesc.debugName = "NVRHI_Gizmo_CB";
            m_Impl->GizmoCB = dev->createBuffer(bDesc);
        }

        if (!m_Impl->EditorGridCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(EditorGridCBData);
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 16;
            bDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
            bDesc.keepInitialState = true;
            bDesc.debugName = "NVRHI_EditorGrid_CB";
            m_Impl->EditorGridCB = dev->createBuffer(bDesc);
        }

        // Binding sets
        if (!m_Impl->SelectionSilhouetteBindingSet && m_Impl->SelectionSilhouetteCB && m_Impl->SelectionSilhouetteBindingLayout) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SelectionSilhouetteCB.Get()));
            m_Impl->SelectionSilhouetteBindingSet = dev->createBindingSet(setDesc, m_Impl->SelectionSilhouetteBindingLayout.Get());
        }

        if (!m_Impl->SelectionOutlineBindingSet && m_Impl->SelectionOutlineCB && m_Impl->SelectionMaskTexture && m_Impl->SelectionOutlineBindingLayout) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SelectionOutlineCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->SelectionMaskTexture.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get()));
            m_Impl->SelectionOutlineBindingSet = dev->createBindingSet(setDesc, m_Impl->SelectionOutlineBindingLayout.Get());
        }

        if (!m_Impl->GizmoBindingSet && m_Impl->GizmoCB && m_Impl->GizmoBindingLayout) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->GizmoCB.Get()));
            m_Impl->GizmoBindingSet = dev->createBindingSet(setDesc, m_Impl->GizmoBindingLayout.Get());
        }

        if (!m_Impl->EditorGridBindingSet && m_Impl->EditorGridCB && m_Impl->EditorGridBindingLayout) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->EditorGridCB.Get()));
            m_Impl->EditorGridBindingSet = dev->createBindingSet(setDesc, m_Impl->EditorGridBindingLayout.Get());
        }

        return m_Impl->SelectionMaskFramebuffer != nullptr &&
               m_Impl->SelectionSilhouetteCB != nullptr &&
               m_Impl->SelectionOutlineCB != nullptr &&
               m_Impl->GizmoCB != nullptr &&
               m_Impl->EditorGridCB != nullptr;
    }

    void NVRHISceneRenderer::DestroyOverlayResources() {
        m_Impl->SelectionMaskTexture = nullptr;
        m_Impl->SelectionMaskDepth = nullptr;
        m_Impl->SelectionMaskFramebuffer = nullptr;

        m_Impl->SelectionSilhouetteCB = nullptr;
        m_Impl->SelectionOutlineCB = nullptr;
        m_Impl->GizmoCB = nullptr;
        m_Impl->EditorGridCB = nullptr;

        m_Impl->SelectionSilhouette_VS = nullptr;
        m_Impl->SelectionSilhouette_PS = nullptr;
        m_Impl->SelectionOutline_VS = nullptr;
        m_Impl->SelectionOutline_PS = nullptr;
        m_Impl->Gizmo_VS = nullptr;
        m_Impl->Gizmo_PS = nullptr;
        m_Impl->EditorGrid_PS = nullptr;

        m_Impl->SelectionSilhouetteBindingLayout = nullptr;
        m_Impl->SelectionSilhouetteBindingSet = nullptr;
        m_Impl->SelectionSilhouettePipeline = nullptr;

        m_Impl->SelectionOutlineBindingLayout = nullptr;
        m_Impl->SelectionOutlineBindingSet = nullptr;
        m_Impl->SelectionOutlinePipeline = nullptr;

        m_Impl->GizmoBindingLayout = nullptr;
        m_Impl->GizmoBindingSet = nullptr;
        m_Impl->GizmoSolidPipeline = nullptr;
        m_Impl->GizmoXRayPipeline = nullptr;

        m_Impl->EditorGridBindingLayout = nullptr;
        m_Impl->EditorGridBindingSet = nullptr;
        m_Impl->EditorGridPipeline = nullptr;

        m_Impl->GizmoFramebuffer = nullptr;

        m_Impl->GizmoCylinderMesh = nullptr;
        m_Impl->GizmoConeMesh = nullptr;
        m_Impl->GizmoCubeMesh = nullptr;
        m_Impl->GizmoTorusMesh = nullptr;
        m_Impl->CameraVisualizerMesh = nullptr;
    }

    bool NVRHISceneRenderer::EnsureOverlayColorDepthFramebuffer(nvrhi::IDevice* dev, NVRHIViewport* viewport, nvrhi::ITexture* depthTex) {
        if (!dev || !viewport || !viewport->GetColorTexture() || !depthTex) return false;
        if (!m_Impl->GizmoFramebuffer ||
            m_Impl->GizmoFramebuffer->getDesc().colorAttachments[0].texture != viewport->GetColorTexture() ||
            m_Impl->GizmoFramebuffer->getDesc().depthAttachment.texture != depthTex)
        {
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(viewport->GetColorTexture());
            fbDesc.setDepthAttachment(depthTex);
            m_Impl->GizmoFramebuffer = dev->createFramebuffer(fbDesc);
            m_Impl->GizmoSolidPipeline = nullptr;
            m_Impl->GizmoXRayPipeline = nullptr;
            m_Impl->EditorGridPipeline = nullptr;
        }
        return m_Impl->GizmoFramebuffer != nullptr;
    }

    void NVRHISceneRenderer::RenderEditorGridPass(
        nvrhi::ICommandList* cl,
        const glm::mat4& view,
        const glm::mat4& proj,
        NVRHIViewport* viewport
    ) {
        if (!cl || !viewport || !m_Impl->ShowGrid) return;
        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : viewport->GetDepthTexture();
        if (!depthTex) return;

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;
        if (!InitOverlayPipelines()) return;
        if (!CreateOverlayResources(viewport->GetWidth(), viewport->GetHeight())) return;
        if (!EnsureOverlayColorDepthFramebuffer(dev, viewport, depthTex)) return;

        if (!m_Impl->EditorGridPipeline || !(m_Impl->CurrentGizmoFbInfo == m_Impl->GizmoFramebuffer->getFramebufferInfo())) {
            m_Impl->CurrentGizmoFbInfo = m_Impl->GizmoFramebuffer->getFramebufferInfo();

            nvrhi::GraphicsPipelineDesc gridDesc;
            gridDesc.setInputLayout(nullptr);
            gridDesc.setVertexShader(m_Impl->SelectionOutline_VS.Get());
            gridDesc.setPixelShader(m_Impl->EditorGrid_PS.Get());
            gridDesc.addBindingLayout(m_Impl->EditorGridBindingLayout.Get());
            gridDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            rs.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::One)
                .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOpAlpha(nvrhi::BlendOp::Add);
            gridDesc.setRenderState(rs);

            m_Impl->EditorGridPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                gridDesc,
                m_Impl->CurrentGizmoFbInfo,
                m_Impl->ReversedZEnabled ? 0x47524944ULL : 0x47524945ULL // "GRID"
            );
        }

        if (!m_Impl->EditorGridPipeline || !m_Impl->EditorGridBindingSet) return;

        cl->setTextureState(depthTex, nvrhi::AllSubresources, nvrhi::ResourceStates::DepthRead);
        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->commitBarriers();

        glm::mat4 viewProj = proj * view;
        glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);

        EditorGridCBData gridCB{};
        gridCB.ViewProj = viewProj;
        gridCB.InvViewProj = glm::inverse(viewProj);
        gridCB.CameraPos = glm::vec4(camPos, 1.0f);
        gridCB.GridParams = glm::vec4(m_Impl->GridCellSize, 220.0f, 1.0f, m_Impl->ReversedZEnabled ? 1.0f : 0.0f);
        cl->writeBuffer(m_Impl->EditorGridCB.Get(), &gridCB, sizeof(gridCB));

        nvrhi::GraphicsState state;
        state.setPipeline(m_Impl->EditorGridPipeline.Get());
        state.setFramebuffer(m_Impl->GizmoFramebuffer.Get());
        state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
        ));
        state.addBindingSet(m_Impl->EditorGridBindingSet.Get());
        cl->setGraphicsState(state);

        nvrhi::DrawArguments args;
        args.setVertexCount(3);
        args.setInstanceCount(1);
        cl->draw(args);
        m_Impl->Stats.drawCalls++;

        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
    }

    void NVRHISceneRenderer::RenderSelectionOutlinePass(
        nvrhi::ICommandList* cl,
        std::shared_ptr<Scene> scene,
        const glm::mat4& view,
        const glm::mat4& proj,
        NVRHIViewport* viewport
    ) {
        if (!cl || !scene || !viewport || m_Impl->SelectedEntities.empty()) return;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;

        if (!InitOverlayPipelines()) return;
        if (!CreateOverlayResources(viewport->GetWidth(), viewport->GetHeight())) return;

        // 1. Collect all selected entities and their hierarchy children that have MeshRendererComponent or CameraComponent
        std::vector<entt::entity> meshEntities;
        std::vector<entt::entity> cameraEntities;
        auto collectEntity = [&](auto self, entt::entity e) -> void {
            if (e == entt::null || !scene->GetRegistry().valid(e)) return;
            if (scene->GetRegistry().all_of<MeshRendererComponent>(e)) {
                meshEntities.push_back(e);
            }
            if (scene->GetRegistry().all_of<CameraComponent, TransformComponent>(e)) {
                cameraEntities.push_back(e);
            }
            if (scene->GetRegistry().all_of<RelationshipComponent>(e)) {
                const auto& rel = scene->GetRegistry().get<RelationshipComponent>(e);
                entt::entity child = rel.FirstChild;
                while (child != entt::null && scene->GetRegistry().valid(child)) {
                    self(self, child);
                    if (scene->GetRegistry().all_of<RelationshipComponent>(child)) {
                        child = scene->GetRegistry().get<RelationshipComponent>(child).NextSibling;
                    } else {
                        break;
                    }
                }
            }
        };

        for (auto e : m_Impl->SelectedEntities) {
            collectEntity(collectEntity, e);
        }

        if (meshEntities.empty() && cameraEntities.empty()) return;
        std::sort(meshEntities.begin(), meshEntities.end());
        meshEntities.erase(std::unique(meshEntities.begin(), meshEntities.end()), meshEntities.end());

        // 2. Render silhouette of selected meshes into m_Impl->SelectionMaskFramebuffer
        if (!m_Impl->SelectionSilhouettePipeline && m_Impl->SelectionMaskFramebuffer && m_Impl->InputLayout && m_Impl->SelectionSilhouetteBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(m_Impl->InputLayout.Get());
            pipeDesc.setVertexShader(m_Impl->SelectionSilhouette_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SelectionSilhouette_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SelectionSilhouetteBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SelectionSilhouettePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->SelectionMaskFramebuffer->getFramebufferInfo(),
                0x53454C53ULL // "SELS"
            );
        }

        if (!m_Impl->SelectionSilhouettePipeline || !m_Impl->SelectionSilhouetteBindingSet) return;

        cl->setTextureState(m_Impl->SelectionMaskTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->setTextureState(m_Impl->SelectionMaskDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
        cl->commitBarriers();

        cl->clearTextureFloat(m_Impl->SelectionMaskTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
        cl->clearDepthStencilTexture(m_Impl->SelectionMaskDepth.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);

        nvrhi::ViewportState vpState;
        vpState.addViewportAndScissorRect(nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight())));

        glm::mat4 viewProj = proj * view;

        for (auto entity : meshEntities) {
            auto& mrc = scene->GetRegistry().get<MeshRendererComponent>(entity);
            Ref<Mesh> mesh = mrc.MeshCached;
            if (!mesh && mrc.MeshData != 0) {
                mesh = AssetManager::GetMesh(mrc.MeshData);
                mrc.MeshCached = mesh;
                mrc.MeshCachedLoaded = true;
            }
            if (!mesh && scene->GetRegistry().all_of<TagComponent>(entity)) {
                const auto& tag = scene->GetRegistry().get<TagComponent>(entity).Tag;
                if (tag == "Cone") mesh = Renderer3D::GetConeMesh();
                else if (tag == "Sphere") mesh = Renderer3D::GetSphereMesh();
                else if (tag == "Cylinder") mesh = Renderer3D::GetCylinderMesh();
                else if (tag == "Torus") mesh = Renderer3D::GetTorusMesh();
                if (mesh) {
                    mrc.MeshCached = mesh;
                    mrc.MeshCachedLoaded = true;
                }
            }
            if (!mesh) {
                mesh = Renderer3D::GetCubeMesh();
                if (!mesh) mesh = Mesh::CreateCube();
            }
            if (!mesh) continue;

            auto geom = GetOrCreateMeshGeometry(mesh, cl);
            if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) continue;

            glm::mat4 worldMat = scene->GetWorldTransform(entity);
            SelectionSilhouetteCBData cbData{};
            cbData.WorldViewProj = viewProj * worldMat;
            cl->writeBuffer(m_Impl->SelectionSilhouetteCB.Get(), &cbData, sizeof(cbData));

            nvrhi::GraphicsState state;
            state.setPipeline(m_Impl->SelectionSilhouettePipeline.Get());
            state.setFramebuffer(m_Impl->SelectionMaskFramebuffer.Get());
            state.setViewport(vpState);
            state.addBindingSet(m_Impl->SelectionSilhouetteBindingSet.Get());
            state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()));
            state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT));
            cl->setGraphicsState(state);

            nvrhi::DrawArguments args;
            args.setVertexCount(geom.indexCount);
            args.setInstanceCount(1);
            cl->drawIndexed(args);
            m_Impl->Stats.drawCalls++;
        }

        if (!cameraEntities.empty()) {
            auto camMesh = GetOrCreateCameraVisualizerMesh();
            if (camMesh) {
                auto camGeom = GetOrCreateMeshGeometry(camMesh, cl);
                if (camGeom.vertexBuffer && camGeom.indexBuffer && camGeom.indexCount > 0) {
                    for (auto entity : cameraEntities) {
                        auto& tc = scene->GetRegistry().get<TransformComponent>(entity);
                        glm::mat4 worldMat = scene ? scene->GetWorldTransform(entity) : tc.GetTransform();
                        glm::mat4 modelTransform = m_Impl->CameraVisualizerFromGLB
                            ? (worldMat * glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(0.4f)))
                            : (worldMat * glm::scale(glm::mat4(1.0f), glm::vec3(0.6f)));

                        SelectionSilhouetteCBData cbData{};
                        cbData.WorldViewProj = viewProj * modelTransform;
                        cl->writeBuffer(m_Impl->SelectionSilhouetteCB.Get(), &cbData, sizeof(cbData));

                        nvrhi::GraphicsState state;
                        state.setPipeline(m_Impl->SelectionSilhouettePipeline.Get());
                        state.setFramebuffer(m_Impl->SelectionMaskFramebuffer.Get());
                        state.setViewport(vpState);
                        state.addBindingSet(m_Impl->SelectionSilhouetteBindingSet.Get());
                        state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(camGeom.vertexBuffer.Get()));
                        state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(camGeom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT));
                        cl->setGraphicsState(state);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(camGeom.indexCount);
                        args.setInstanceCount(1);
                        cl->drawIndexed(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }
            }
        }

        // 3. Composite Selection Outline onto viewport->GetFramebuffer()
        if (!m_Impl->SelectionOutlinePipeline || !(m_Impl->CurrentOverlayFbInfo == viewport->GetFramebuffer()->getFramebufferInfo())) {
            m_Impl->CurrentOverlayFbInfo = viewport->GetFramebuffer()->getFramebufferInfo();

            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->SelectionOutline_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SelectionOutline_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SelectionOutlineBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::One)
                .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOpAlpha(nvrhi::BlendOp::Add);
            pipeDesc.setRenderState(rs);

            m_Impl->SelectionOutlinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->CurrentOverlayFbInfo,
                0x53454C4FULL // "SELO"
            );
        }

        if (!m_Impl->SelectionOutlinePipeline || !m_Impl->SelectionOutlineBindingSet) return;

        cl->setTextureState(m_Impl->SelectionMaskTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->commitBarriers();

        SelectionOutlineCBData outlineCBData{};
        outlineCBData.OutlineColor = m_Impl->SelectionOutlineColor;
        outlineCBData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()),
                                               1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
        outlineCBData.OutlineParams = glm::vec4(m_Impl->SelectionOutlineWidth, 0.08f, 0.0f, 0.0f);
        cl->writeBuffer(m_Impl->SelectionOutlineCB.Get(), &outlineCBData, sizeof(outlineCBData));

        nvrhi::GraphicsState outlineState;
        outlineState.setPipeline(m_Impl->SelectionOutlinePipeline.Get());
        outlineState.setFramebuffer(viewport->GetFramebuffer());
        outlineState.setViewport(vpState);
        outlineState.addBindingSet(m_Impl->SelectionOutlineBindingSet.Get());
        cl->setGraphicsState(outlineState);

        nvrhi::DrawArguments args;
        args.setVertexCount(3);
        args.setInstanceCount(1);
        cl->draw(args);
        m_Impl->Stats.drawCalls++;
    }

    void NVRHISceneRenderer::RenderGizmoPass(
        nvrhi::ICommandList* cl,
        const glm::mat4& view,
        const glm::mat4& proj,
        NVRHIViewport* viewport
    ) {
        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : viewport->GetDepthTexture();
        if (!cl || !viewport || !m_Impl->GizmoParams.Enabled || !depthTex) return;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;

        if (!InitOverlayPipelines()) return;
        if (!CreateOverlayResources(viewport->GetWidth(), viewport->GetHeight())) return;
        if (!EnsureOverlayColorDepthFramebuffer(dev, viewport, depthTex)) return;

        // Pipelines
        if (!m_Impl->GizmoSolidPipeline || !(m_Impl->CurrentGizmoFbInfo == m_Impl->GizmoFramebuffer->getFramebufferInfo())) {
            m_Impl->CurrentGizmoFbInfo = m_Impl->GizmoFramebuffer->getFramebufferInfo();

            nvrhi::GraphicsPipelineDesc solidDesc;
            solidDesc.setInputLayout(m_Impl->InputLayout.Get());
            solidDesc.setVertexShader(m_Impl->Gizmo_VS.Get());
            solidDesc.setPixelShader(m_Impl->Gizmo_PS.Get());
            solidDesc.addBindingLayout(m_Impl->GizmoBindingLayout.Get());
            solidDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rsSolid;
            rsSolid.rasterState.setCullNone();
            rsSolid.rasterState.setDepthBias(m_Impl->ReversedZEnabled ? 100 : -100);
            rsSolid.rasterState.setSlopeScaleDepthBias(m_Impl->ReversedZEnabled ? 1.0f : -1.0f);
            rsSolid.depthStencilState.setDepthTestEnable(true);
            rsSolid.depthStencilState.setDepthWriteEnable(false);
            rsSolid.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            rsSolid.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::One)
                .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOpAlpha(nvrhi::BlendOp::Add);
            solidDesc.setRenderState(rsSolid);

            m_Impl->GizmoSolidPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                solidDesc,
                m_Impl->CurrentGizmoFbInfo,
                m_Impl->ReversedZEnabled ? 0x47495A53ULL : 0x47495A54ULL // "GIZS"
            );

            nvrhi::GraphicsPipelineDesc xrayDesc = solidDesc;
            nvrhi::RenderState rsXRay = rsSolid;
            rsXRay.rasterState.setDepthBias(0);
            rsXRay.rasterState.setSlopeScaleDepthBias(0.0f);
            rsXRay.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::Less : nvrhi::ComparisonFunc::Greater);
            xrayDesc.setRenderState(rsXRay);

            m_Impl->GizmoXRayPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                xrayDesc,
                m_Impl->CurrentGizmoFbInfo,
                m_Impl->ReversedZEnabled ? 0x47495A58ULL : 0x47495A59ULL // "GIZX"
            );
        }

        if (!m_Impl->GizmoSolidPipeline || !m_Impl->GizmoXRayPipeline || !m_Impl->GizmoBindingSet) return;

        cl->setTextureState(depthTex, nvrhi::AllSubresources, nvrhi::ResourceStates::DepthRead);
        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->commitBarriers();

        glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
        float distance = glm::distance(camPos, m_Impl->GizmoParams.Translation);
        float scaleFactor = std::max(0.05f, distance * 0.12f);

        glm::mat4 rotation = glm::mat4(1.0f);
        if (!m_Impl->GizmoParams.IsWorldSpace) {
            rotation = glm::rotate(glm::mat4(1.0f), m_Impl->GizmoParams.Rotation.z, glm::vec3(0,0,1))
                     * glm::rotate(glm::mat4(1.0f), m_Impl->GizmoParams.Rotation.y, glm::vec3(0,1,0))
                     * glm::rotate(glm::mat4(1.0f), m_Impl->GizmoParams.Rotation.x, glm::vec3(1,0,0));
        }
        glm::mat4 gizmoMatrix = glm::translate(glm::mat4(1.0f), m_Impl->GizmoParams.Translation) * rotation;

        const glm::mat4 alignY = glm::mat4(1.0f);
        const glm::mat4 alignX = glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        const glm::mat4 alignZ = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));

        const glm::vec4 colorX(1.0f, 0.15f, 0.15f, 1.0f);
        const glm::vec4 colorY(0.15f, 1.0f, 0.15f, 1.0f);
        const glm::vec4 colorZ(0.2f, 0.45f, 1.0f, 1.0f);

        if (!m_Impl->GizmoCylinderMesh) m_Impl->GizmoCylinderMesh = Mesh::CreateCylinder();
        if (!m_Impl->GizmoConeMesh)     m_Impl->GizmoConeMesh     = Mesh::CreateCone();
        if (!m_Impl->GizmoCubeMesh)     m_Impl->GizmoCubeMesh     = Mesh::CreateCube();
        if (!m_Impl->GizmoTorusMesh)    m_Impl->GizmoTorusMesh    = Mesh::CreateGizmoTorus();

        auto cylinderMesh = m_Impl->GizmoCylinderMesh;
        auto coneMesh = m_Impl->GizmoConeMesh;
        auto cubeMesh = m_Impl->GizmoCubeMesh;
        auto torusMesh = m_Impl->GizmoTorusMesh;

        nvrhi::ViewportState vpState;
        vpState.addViewportAndScissorRect(nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight())));
        glm::mat4 viewProj = proj * view;

        auto renderGizmoGeometry = [&](nvrhi::IGraphicsPipeline* pipeline, bool isOccludedPass) {
            auto drawHandle = [&](const Ref<Mesh>& mesh, const glm::mat4& modelMat, uint32_t handleType, const glm::vec4& color, bool isPlane = false) {
                if (!mesh) return;
                auto geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) return;

                bool isHovered = (m_Impl->GizmoParams.HoveredType == handleType);
                glm::vec4 finalColor;
                if (isOccludedPass) {
                    float alpha = isPlane ? (isHovered ? 0.45f : 0.2f) : (isHovered ? 0.6f : 0.3f);
                    glm::vec3 rgb = isHovered ? glm::vec3(1.0f, 1.0f, 0.0f) : glm::vec3(color);
                    finalColor = glm::vec4(rgb, alpha);
                } else {
                    float alpha = isPlane ? (isHovered ? 0.85f : 0.55f) : 1.0f;
                    glm::vec3 rgb = isHovered ? glm::vec3(1.0f, 1.0f, 0.0f) : glm::vec3(color);
                    finalColor = glm::vec4(rgb, alpha);
                }

                GizmoCBData cbData{};
                cbData.WorldViewProj = viewProj * modelMat;
                cbData.GizmoColor = finalColor;
                cl->writeBuffer(m_Impl->GizmoCB.Get(), &cbData, sizeof(cbData));

                nvrhi::GraphicsState state;
                state.setPipeline(pipeline);
                state.setFramebuffer(m_Impl->GizmoFramebuffer.Get());
                state.setViewport(vpState);
                state.addBindingSet(m_Impl->GizmoBindingSet.Get());
                state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()));
                state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT));
                cl->setGraphicsState(state);

                nvrhi::DrawArguments args;
                args.setVertexCount(geom.indexCount);
                args.setInstanceCount(1);
                cl->drawIndexed(args);
                m_Impl->Stats.drawCalls++;
            };

            if (m_Impl->GizmoParams.Mode == 0) { // Translate
                float rodLength = 0.72f * scaleFactor;
                float rodDiameter = 0.035f * scaleFactor;
                float coneLength = 0.22f * scaleFactor;
                float coneDiameter = 0.12f * scaleFactor;

                // +X Axis (TranslateX = 1)
                glm::mat4 shaftX = gizmoMatrix * alignX * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 coneX  = gizmoMatrix * alignX * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, rodLength, 0.0f))
                                                        * glm::scale(glm::mat4(1.0f), glm::vec3(coneDiameter, coneLength, coneDiameter));
                drawHandle(cylinderMesh, shaftX, 1, colorX);
                drawHandle(coneMesh, coneX, 1, colorX);

                // +Y Axis (TranslateY = 2)
                glm::mat4 shaftY = gizmoMatrix * alignY * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 coneY  = gizmoMatrix * alignY * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, rodLength, 0.0f))
                                                        * glm::scale(glm::mat4(1.0f), glm::vec3(coneDiameter, coneLength, coneDiameter));
                drawHandle(cylinderMesh, shaftY, 2, colorY);
                drawHandle(coneMesh, coneY, 2, colorY);

                // +Z Axis (TranslateZ = 3)
                glm::mat4 shaftZ = gizmoMatrix * alignZ * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 coneZ  = gizmoMatrix * alignZ * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, rodLength, 0.0f))
                                                        * glm::scale(glm::mat4(1.0f), glm::vec3(coneDiameter, coneLength, coneDiameter));
                drawHandle(cylinderMesh, shaftZ, 3, colorZ);
                drawHandle(coneMesh, coneZ, 3, colorZ);

                // Planar handles: TranslateXY = 4, TranslateYZ = 5, TranslateXZ = 6
                glm::mat4 planeXY = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.24f * scaleFactor, 0.24f * scaleFactor, 0.0f))
                                                * glm::scale(glm::mat4(1.0f), glm::vec3(0.18f * scaleFactor, 0.18f * scaleFactor, 0.015f * scaleFactor));
                glm::mat4 planeYZ = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.24f * scaleFactor, 0.24f * scaleFactor))
                                                * glm::scale(glm::mat4(1.0f), glm::vec3(0.015f * scaleFactor, 0.18f * scaleFactor, 0.18f * scaleFactor));
                glm::mat4 planeXZ = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.24f * scaleFactor, 0.0f, 0.24f * scaleFactor))
                                                * glm::scale(glm::mat4(1.0f), glm::vec3(0.18f * scaleFactor, 0.015f * scaleFactor, 0.18f * scaleFactor));
                drawHandle(cubeMesh, planeXY, 4, glm::vec4(0.0f, 0.85f, 1.0f, 0.55f), true);
                drawHandle(cubeMesh, planeYZ, 5, glm::vec4(1.0f, 0.15f, 0.85f, 0.55f), true);
                drawHandle(cubeMesh, planeXZ, 6, glm::vec4(1.0f, 0.9f, 0.1f, 0.55f), true);

            } else if (m_Impl->GizmoParams.Mode == 1) { // Rotate (RotateX = 7, RotateY = 8, RotateZ = 9)
                float ringRadius = 0.75f * scaleFactor;
                glm::mat4 ringScale = glm::scale(glm::mat4(1.0f), glm::vec3(ringRadius));

                // Y Ring (Green) - around Y axis
                glm::mat4 ringModelY = gizmoMatrix * ringScale;
                drawHandle(torusMesh, ringModelY, 8, colorY);

                // X Ring (Red) - around X axis
                glm::mat4 ringModelX = gizmoMatrix * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f)) * ringScale;
                drawHandle(torusMesh, ringModelX, 7, colorX);

                // Z Ring (Blue) - around Z axis
                glm::mat4 ringModelZ = gizmoMatrix * glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)) * ringScale;
                drawHandle(torusMesh, ringModelZ, 9, colorZ);

            } else if (m_Impl->GizmoParams.Mode == 2) { // Scale (ScaleX = 10, ScaleY = 11, ScaleZ = 12, ScaleGlobal = 13)
                float rodLength = 0.72f * scaleFactor;
                float rodDiameter = 0.035f * scaleFactor;
                float capSize = 0.12f * scaleFactor;
                float capPos = 0.78f * scaleFactor;

                // +X Axis
                glm::mat4 shaftX = gizmoMatrix * alignX * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 capX   = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(capPos, 0.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(capSize));
                drawHandle(cylinderMesh, shaftX, 10, colorX);
                drawHandle(cubeMesh, capX, 10, colorX);

                // +Y Axis
                glm::mat4 shaftY = gizmoMatrix * alignY * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 capY   = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, capPos, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(capSize));
                drawHandle(cylinderMesh, shaftY, 11, colorY);
                drawHandle(cubeMesh, capY, 11, colorY);

                // +Z Axis
                glm::mat4 shaftZ = gizmoMatrix * alignZ * glm::scale(glm::mat4(1.0f), glm::vec3(rodDiameter, rodLength, rodDiameter));
                glm::mat4 capZ   = gizmoMatrix * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, capPos)) * glm::scale(glm::mat4(1.0f), glm::vec3(capSize));
                drawHandle(cylinderMesh, shaftZ, 12, colorZ);
                drawHandle(cubeMesh, capZ, 12, colorZ);

                // Center Box (Global Scale = 13)
                float centerSize = 0.18f * scaleFactor;
                glm::mat4 centerModel = gizmoMatrix * glm::scale(glm::mat4(1.0f), glm::vec3(centerSize));
                drawHandle(cubeMesh, centerModel, 13, glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
            }
        };

        // PASS 1: Occluded / X-Ray pass (Greater depth func)
        renderGizmoGeometry(m_Impl->GizmoXRayPipeline.Get(), true);

        // PASS 2: Unoccluded / Solid pass (LessOrEqual depth func)
        renderGizmoGeometry(m_Impl->GizmoSolidPipeline.Get(), false);

        // Finish by transitioning viewport color texture back to ShaderResource for UI display
        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
    }

    Ref<Mesh> NVRHISceneRenderer::GetOrCreateCameraVisualizerMesh() {
        if (m_Impl->CameraVisualizerMesh) return m_Impl->CameraVisualizerMesh;
        m_Impl->CameraVisualizerMesh = LoadCameraVisualizerMesh(m_Impl->CameraVisualizerFromGLB);
        return m_Impl->CameraVisualizerMesh;
    }

    void NVRHISceneRenderer::PreloadCameraVisualizerMesh() {
        bool loadedFromGLB = false;
        LoadCameraVisualizerMesh(loadedFromGLB);
    }

    void NVRHISceneRenderer::RenderCameraVisualizerPass(
        nvrhi::ICommandList* cl,
        std::shared_ptr<Scene> scene,
        const glm::mat4& view,
        const glm::mat4& proj,
        NVRHIViewport* viewport
    ) {
        if (!cl || !scene || !viewport) return;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;

        auto camView = scene->GetRegistry().view<TransformComponent, CameraComponent>();
        if (camView.begin() == camView.end()) return;

        if (!InitOverlayPipelines()) return;
        if (!CreateOverlayResources(viewport->GetWidth(), viewport->GetHeight())) return;

        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : viewport->GetDepthTexture();
        if (!EnsureOverlayColorDepthFramebuffer(dev, viewport, depthTex)) return;

        if (!m_Impl->GizmoSolidPipeline || !m_Impl->GizmoXRayPipeline || !m_Impl->GizmoBindingSet) return;

        auto camMesh = GetOrCreateCameraVisualizerMesh();
        if (!camMesh) return;
        auto geom = GetOrCreateMeshGeometry(camMesh, cl);
        if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) return;

        cl->setTextureState(depthTex, nvrhi::AllSubresources, nvrhi::ResourceStates::DepthRead);
        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->commitBarriers();

        nvrhi::ViewportState vpState;
        vpState.addViewportAndScissorRect(nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight())));
        glm::mat4 viewProj = proj * view;

        glm::vec3 eyePos = glm::vec3(glm::inverse(view)[3]);
        float vpHeight = float(viewport->GetHeight() > 0 ? viewport->GetHeight() : 1080);
        float proj11 = std::abs(proj[1][1]);
        if (proj11 < 1e-4f) proj11 = 1.732f;
        bool isPersp = (std::abs(proj[3][3]) < 1e-4f);

        auto drawMeshDirect = [&](const glm::mat4& modelMat, const glm::vec4& color, bool isOccluded) {
            nvrhi::IGraphicsPipeline* pipeline = isOccluded ? m_Impl->GizmoXRayPipeline.Get() : m_Impl->GizmoSolidPipeline.Get();

            GizmoCBData cbData{};
            cbData.WorldViewProj = viewProj * modelMat;
            cbData.GizmoColor = color;
            cl->writeBuffer(m_Impl->GizmoCB.Get(), &cbData, sizeof(cbData));

            nvrhi::GraphicsState state;
            state.setPipeline(pipeline);
            state.setFramebuffer(m_Impl->GizmoFramebuffer.Get());
            state.setViewport(vpState);
            state.addBindingSet(m_Impl->GizmoBindingSet.Get());
            state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()));
            state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT));
            cl->setGraphicsState(state);

            nvrhi::DrawArguments args;
            args.setVertexCount(geom.indexCount);
            args.setInstanceCount(1);
            cl->drawIndexed(args);
            m_Impl->Stats.drawCalls++;
        };

        auto drawCylinderLine = [&](const glm::vec3& p0, const glm::vec3& p1, float thickness, const glm::vec4& color) {
            if (!m_Impl->GizmoCylinderMesh) m_Impl->GizmoCylinderMesh = Mesh::CreateCylinder();
            auto cylGeom = GetOrCreateMeshGeometry(m_Impl->GizmoCylinderMesh, cl);
            if (!cylGeom.vertexBuffer || !cylGeom.indexBuffer || cylGeom.indexCount == 0) return;

            glm::vec3 dir = p1 - p0;
            float len = glm::length(dir);
            if (len < 1e-4f) return;
            glm::vec3 normDir = dir / len;

            glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
            glm::mat4 rotMat(1.0f);
            float dotVal = glm::dot(up, normDir);
            if (std::abs(dotVal - 1.0f) < 1e-5f) {
                rotMat = glm::mat4(1.0f);
            } else if (std::abs(dotVal + 1.0f) < 1e-5f) {
                rotMat = glm::rotate(glm::mat4(1.0f), glm::radians(180.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            } else {
                glm::vec3 axis = glm::normalize(glm::cross(up, normDir));
                float angle = std::acos(glm::clamp(dotVal, -1.0f, 1.0f));
                rotMat = glm::rotate(glm::mat4(1.0f), angle, axis);
            }

            float distToEye = isPersp ? glm::distance(eyePos, (p0 + p1) * 0.5f) : 1.0f;
            float pixelWorldSize = isPersp ? (2.0f * distToEye / (proj11 * vpHeight)) : (2.0f / (proj11 * vpHeight));
            float effectiveThickness = glm::max(thickness, 3.5f * pixelWorldSize);

            glm::mat4 lineMat = glm::translate(glm::mat4(1.0f), p0) * rotMat * glm::scale(glm::mat4(1.0f), glm::vec3(effectiveThickness, len, effectiveThickness));

            nvrhi::GraphicsState state;
            state.setFramebuffer(m_Impl->GizmoFramebuffer.Get());
            state.setViewport(vpState);
            state.addBindingSet(m_Impl->GizmoBindingSet.Get());
            state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(cylGeom.vertexBuffer.Get()));
            state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(cylGeom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT));

            nvrhi::DrawArguments args;
            args.setVertexCount(cylGeom.indexCount);
            args.setInstanceCount(1);

            // Pass 1: Occluded / X-Ray pass (behind obstacles/terrain at 30% alpha)
            if (color.a > 0.1f) {
                GizmoCBData xrayCB{};
                xrayCB.WorldViewProj = viewProj * lineMat;
                xrayCB.GizmoColor = glm::vec4(glm::vec3(color), color.a * 0.30f);
                cl->writeBuffer(m_Impl->GizmoCB.Get(), &xrayCB, sizeof(xrayCB));

                state.setPipeline(m_Impl->GizmoXRayPipeline.Get());
                cl->setGraphicsState(state);
                cl->drawIndexed(args);
                m_Impl->Stats.drawCalls++;
            }

            // Pass 2: Solid unoccluded pass (in front / against sky at full opacity)
            GizmoCBData solidCB{};
            solidCB.WorldViewProj = viewProj * lineMat;
            solidCB.GizmoColor = color;
            cl->writeBuffer(m_Impl->GizmoCB.Get(), &solidCB, sizeof(solidCB));

            state.setPipeline(m_Impl->GizmoSolidPipeline.Get());
            cl->setGraphicsState(state);
            cl->drawIndexed(args);
            m_Impl->Stats.drawCalls++;
        };

        for (auto entity : camView) {
            if (scene->GetRegistry().all_of<TagComponent>(entity) && !scene->GetRegistry().get<TagComponent>(entity).IsVisible) continue;

            auto& transform = camView.get<TransformComponent>(entity);
            auto& cam = camView.get<CameraComponent>(entity);

            bool isSelected = (std::find(m_Impl->SelectedEntities.begin(), m_Impl->SelectedEntities.end(), entity) != m_Impl->SelectedEntities.end());

            glm::mat4 worldMat = scene ? scene->GetWorldTransform(entity) : transform.GetTransform();

            glm::mat4 modelTransform = m_Impl->CameraVisualizerFromGLB
                ? (worldMat * glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(0.4f)))
                : (worldMat * glm::scale(glm::mat4(1.0f), glm::vec3(0.6f)));

            glm::vec4 solidColor = isSelected ? glm::vec4(1.0f, 0.65f, 0.05f, 1.0f) : glm::vec4(0.24f, 0.26f, 0.30f, 1.0f);
            glm::vec4 xrayColor = isSelected ? glm::vec4(1.0f, 0.65f, 0.05f, 0.40f) : glm::vec4(0.24f, 0.26f, 0.30f, 0.25f);

            // Pass 1: Occluded / X-Ray pass
            drawMeshDirect(modelTransform, xrayColor, true);

            // Pass 2: Solid unoccluded pass
            drawMeshDirect(modelTransform, solidColor, false);

            // If selected, draw the Camera Frustum Pyramid lines, Focus Plane & Filmback Guides
            if (isSelected) {
                float drawNear = glm::max(cam.ProjectionType == CameraProjectionType::Perspective ? cam.PerspNear : cam.OrthoNear, 0.25f);
                float drawFar = glm::clamp(cam.ProjectionType == CameraProjectionType::Perspective ? cam.PerspFar : cam.OrthoFar, drawNear + 1.0f, glm::max(15.0f, cam.FocusDistance * 1.5f));
                float aspect = cam.AutoAspectRatio ? cam.AspectRatio : cam.GetFilmbackAspectRatio();

                // ── Camera Basis Vectors (Direct World Basis) ──
                glm::vec3 camPos = glm::vec3(worldMat[3]);
                glm::vec3 camRight = glm::length(glm::vec3(worldMat[0])) > 1e-4f ? glm::normalize(glm::vec3(worldMat[0])) : glm::vec3(1.0f, 0.0f, 0.0f);
                glm::vec3 camUp    = glm::length(glm::vec3(worldMat[1])) > 1e-4f ? glm::normalize(glm::vec3(worldMat[1])) : glm::vec3(0.0f, 1.0f, 0.0f);
                glm::vec3 camFwd   = glm::length(glm::vec3(worldMat[2])) > 1e-4f ? -glm::normalize(glm::vec3(worldMat[2])) : glm::vec3(0.0f, 0.0f, -1.0f);

                // Calculate extents at near and far planes
                float nearH, nearW, farH, farW;
                if (cam.ProjectionType == CameraProjectionType::Perspective) {
                    float halfFovTan = std::tan(cam.PerspFOV * 0.5f);
                    nearH = drawNear * halfFovTan;
                    nearW = nearH * aspect;
                    farH = drawFar * halfFovTan;
                    farW = farH * aspect;
                } else {
                    nearH = farH = cam.OrthoSize * 0.5f;
                    nearW = farW = nearH * aspect;
                }

                glm::vec3 nearCenter = camPos + camFwd * drawNear;
                glm::vec3 farCenter  = camPos + camFwd * drawFar;

                // 4 Near Plane Corners
                glm::vec3 nTL = nearCenter - camRight * nearW + camUp * nearH;
                glm::vec3 nTR = nearCenter + camRight * nearW + camUp * nearH;
                glm::vec3 nBL = nearCenter - camRight * nearW - camUp * nearH;
                glm::vec3 nBR = nearCenter + camRight * nearW - camUp * nearH;

                // 4 Far Plane Corners
                glm::vec3 fTL = farCenter - camRight * farW + camUp * farH;
                glm::vec3 fTR = farCenter + camRight * farW + camUp * farH;
                glm::vec3 fBL = farCenter - camRight * farW - camUp * farH;
                glm::vec3 fBR = farCenter + camRight * farW - camUp * farH;

                glm::vec4 frustumColor = glm::vec4(1.0f, 0.65f, 0.05f, 0.90f); // Warm Orange (UE5 style)
                float lineThickness = 0.035f;

                // 1. Near Plane Rectangular Frame (Sensor / Aperture)
                drawCylinderLine(nTL, nTR, lineThickness, frustumColor);
                drawCylinderLine(nTR, nBR, lineThickness, frustumColor);
                drawCylinderLine(nBR, nBL, lineThickness, frustumColor);
                drawCylinderLine(nBL, nTL, lineThickness, frustumColor);

                // 2. Far Plane Rectangular Frame
                drawCylinderLine(fTL, fTR, lineThickness, frustumColor);
                drawCylinderLine(fTR, fBR, lineThickness, frustumColor);
                drawCylinderLine(fBR, fBL, lineThickness, frustumColor);
                drawCylinderLine(fBL, fTL, lineThickness, frustumColor);

                // 3. Four Pyramid Rays: From Camera Apex (camPos) to 4 Far Corners
                if (cam.ProjectionType == CameraProjectionType::Perspective) {
                    drawCylinderLine(camPos, fTL, lineThickness, frustumColor);
                    drawCylinderLine(camPos, fTR, lineThickness, frustumColor);
                    drawCylinderLine(camPos, fBL, lineThickness, frustumColor);
                    drawCylinderLine(camPos, fBR, lineThickness, frustumColor);
                } else {
                    drawCylinderLine(nTL, fTL, lineThickness, frustumColor);
                    drawCylinderLine(nTR, fTR, lineThickness, frustumColor);
                    drawCylinderLine(nBL, fBL, lineThickness, frustumColor);
                    drawCylinderLine(nBR, fBR, lineThickness, frustumColor);
                }

                // 4. Orientation "Up" Indicator Tick (UE5 Frustum style on near frame top edge)
                glm::vec3 nearTopCenter = (nTL + nTR) * 0.5f;
                glm::vec3 nearUpTick = nearTopCenter + camUp * (nearH * 0.35f);
                drawCylinderLine(nearTopCenter, nearUpTick, lineThickness * 1.3f, frustumColor);

                // ── 1. CineCamera Focus Plane (Green Grid Plane at FocusDistance) ──
                if (cam.DrawDebugFocusPlane && cam.FocusDistance > 0.05f) {
                    float focusDist = cam.FocusDistance;
                    float fH = (cam.ProjectionType == CameraProjectionType::Perspective)
                        ? (focusDist * std::tan(cam.PerspFOV * 0.5f))
                        : (cam.OrthoSize * 0.5f);
                    float fW = fH * aspect;
                    glm::vec3 focusCenter = camPos + camFwd * focusDist;

                    glm::vec3 cTL = focusCenter - camRight * fW + camUp * fH;
                    glm::vec3 cTR = focusCenter + camRight * fW + camUp * fH;
                    glm::vec3 cBL = focusCenter - camRight * fW - camUp * fH;
                    glm::vec3 cBR = focusCenter + camRight * fW - camUp * fH;

                    glm::vec4 focusBorderColor = glm::vec4(0.18f, 0.98f, 0.35f, 0.95f); // Vibrant Cine Green
                    glm::vec4 focusGridColor   = glm::vec4(0.18f, 0.98f, 0.35f, 0.35f); // Subtle Grid Green
                    float borderThick = 0.032f;
                    float gridThick   = 0.018f;

                    // Focus plane outer border
                    drawCylinderLine(cTL, cTR, borderThick, focusBorderColor);
                    drawCylinderLine(cTR, cBR, borderThick, focusBorderColor);
                    drawCylinderLine(cBR, cBL, borderThick, focusBorderColor);
                    drawCylinderLine(cBL, cTL, borderThick, focusBorderColor);

                    // Focus plane 4x4 inner grid
                    for (int step = 1; step <= 3; ++step) {
                        float t = (float)step / 4.0f;
                        float x = -fW + 2.0f * fW * t;
                        drawCylinderLine(focusCenter + camRight * x + camUp * fH, focusCenter + camRight * x - camUp * fH, gridThick, focusGridColor);
                    }
                    for (int step = 1; step <= 3; ++step) {
                        float t = (float)step / 4.0f;
                        float y = -fH + 2.0f * fH * t;
                        drawCylinderLine(focusCenter - camRight * fW + camUp * y, focusCenter + camRight * fW + camUp * y, gridThick, focusGridColor);
                    }

                    // Optical Center Crosshair (Yellow)
                    float crossSize = fH * 0.10f;
                    drawCylinderLine(focusCenter - camRight * crossSize, focusCenter + camRight * crossSize, 0.018f, glm::vec4(1.0f, 0.95f, 0.20f, 0.95f));
                    drawCylinderLine(focusCenter - camUp * crossSize, focusCenter + camUp * crossSize, 0.018f, glm::vec4(1.0f, 0.95f, 0.20f, 0.95f));

                    // Translucent Green Sheet Fill (Occluded X-Ray Pass for clear plane intersections)
                    if (!m_Impl->GizmoCubeMesh) m_Impl->GizmoCubeMesh = Mesh::CreateCube();
                    auto cubeGeom = GetOrCreateMeshGeometry(m_Impl->GizmoCubeMesh, cl);
                    if (cubeGeom.vertexBuffer && cubeGeom.indexBuffer && cubeGeom.indexCount > 0) {
                        glm::mat4 focusFillMat = glm::translate(glm::mat4(1.0f), focusCenter)
                            * glm::mat4(glm::mat3(camRight, camUp, -camFwd))
                            * glm::scale(glm::mat4(1.0f), glm::vec3(fW * 2.0f, fH * 2.0f, 0.002f));

                        GizmoCBData cbData{};
                        cbData.WorldViewProj = viewProj * focusFillMat;
                        cbData.GizmoColor = glm::vec4(0.15f, 0.92f, 0.32f, 0.12f);
                        cl->writeBuffer(m_Impl->GizmoCB.Get(), &cbData, sizeof(cbData));

                        nvrhi::GraphicsState focusState;
                        focusState.setPipeline(m_Impl->GizmoXRayPipeline.Get());
                        focusState.setFramebuffer(m_Impl->GizmoFramebuffer.Get());
                        focusState.setViewport(vpState);
                        focusState.addBindingSet(m_Impl->GizmoBindingSet.Get());
                        focusState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(cubeGeom.vertexBuffer.Get()));
                        focusState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(cubeGeom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT));
                        cl->setGraphicsState(focusState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(cubeGeom.indexCount);
                        args.setInstanceCount(1);
                        cl->drawIndexed(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }

                // ── 2. Safe Frames & Cinemascope Crop Guides ──
                if (cam.ShowSafeFrames) {
                    float frameDist = glm::min(drawFar * 0.95f, 12.0f);
                    float sfH = (cam.ProjectionType == CameraProjectionType::Perspective)
                        ? (frameDist * std::tan(cam.PerspFOV * 0.5f))
                        : (cam.OrthoSize * 0.5f);
                    float sfW = sfH * aspect;
                    glm::vec3 sfCenter = camPos + camFwd * frameDist;

                    // Action Safe: 90% (Warm Yellow)
                    float asW = sfW * 0.90f;
                    float asH = sfH * 0.90f;
                    glm::vec4 actionSafeColor = glm::vec4(0.95f, 0.82f, 0.20f, 0.70f);
                    glm::vec3 asTL = sfCenter - camRight * asW + camUp * asH;
                    glm::vec3 asTR = sfCenter + camRight * asW + camUp * asH;
                    glm::vec3 asBL = sfCenter - camRight * asW - camUp * asH;
                    glm::vec3 asBR = sfCenter + camRight * asW - camUp * asH;
                    drawCylinderLine(asTL, asTR, 0.018f, actionSafeColor);
                    drawCylinderLine(asTR, asBR, 0.018f, actionSafeColor);
                    drawCylinderLine(asBR, asBL, 0.018f, actionSafeColor);
                    drawCylinderLine(asBL, asTL, 0.018f, actionSafeColor);

                    // Title Safe: 80% (Cyan)
                    float tsW = sfW * 0.80f;
                    float tsH = sfH * 0.80f;
                    glm::vec4 titleSafeColor = glm::vec4(0.20f, 0.85f, 0.95f, 0.70f);
                    glm::vec3 tsTL = sfCenter - camRight * tsW + camUp * tsH;
                    glm::vec3 tsTR = sfCenter + camRight * tsW + camUp * tsH;
                    glm::vec3 tsBL = sfCenter - camRight * tsW - camUp * tsH;
                    glm::vec3 tsBR = sfCenter + camRight * tsW - camUp * tsH;
                    drawCylinderLine(tsTL, tsTR, 0.015f, titleSafeColor);
                    drawCylinderLine(tsTR, tsBR, 0.015f, titleSafeColor);
                    drawCylinderLine(tsBR, tsBL, 0.015f, titleSafeColor);
                    drawCylinderLine(tsBL, tsTL, 0.015f, titleSafeColor);

                    // Cinemascope 2.39:1 Aspect Ratio Letterbox Guides (Magenta)
                    if (cam.FilmbackPreset == 1 || std::abs(aspect - 2.39f) < 0.05f) {
                        float scopeH = sfW / 2.39f;
                        if (scopeH < sfH) {
                            glm::vec4 scopeColor = glm::vec4(0.95f, 0.25f, 0.75f, 0.85f);
                            drawCylinderLine(sfCenter - camRight * sfW + camUp * scopeH, sfCenter + camRight * sfW + camUp * scopeH, 0.020f, scopeColor);
                            drawCylinderLine(sfCenter - camRight * sfW - camUp * scopeH, sfCenter + camRight * sfW - camUp * scopeH, 0.020f, scopeColor);
                        }
                    }
                }
            }
        }

        cl->setTextureState(viewport->GetColorTexture(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
    }

} // namespace Engivix
