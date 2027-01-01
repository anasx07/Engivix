#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Memory.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include <algorithm>
#include <cmath>
#include <functional>

namespace Engivix {

    namespace {
        struct ShadowCasterItem {
            Ref<Mesh> mesh;
            NVRHISceneRenderer::MeshGeometryGPU geom;
            uint32_t startIndex = 0;
            uint32_t indexCount = 0;
            glm::mat4 model;
            glm::mat4 invModel;
            glm::vec3 worldCenter;
            float worldRadius = 1.0f;
            bool isMasked = false;
            nvrhi::ITexture* albedoTex = nullptr;
            glm::vec4 baseColor{ 1.0f };
            float useAlbedoMap = 0.0f;
            float alphaCutoff = 0.5f;
            uint32_t entityID = 0;
            uint32_t sliceIndex = 0;
            bool isDynamic = false;
            uint32_t boneOffset = 0;
            uint32_t boneCount = 0;
        };
    }

    void NVRHISceneRenderer::RenderShadowPass(
        std::shared_ptr<Scene> scene,
        nvrhi::ICommandList* cl,
        nvrhi::IDevice* dev,
        const glm::vec3& camPos,
        const glm::vec3& sunDir,
        SceneConstantBufferData& cbData,
        const std::vector<ShadowSpotLightInfo>& shadowSpotLights,
        const std::vector<ShadowPointLightInfo>& shadowPointLights
    ) {
        // Pass 1a-c: Shadow Pre-Pass (Directional, Spot, Point) with Light Frustum Culling & Structured Buffer Batching
        // =========================================================================
        FrameVector<ShadowCasterItem> shadowCasters;
        shadowCasters.reserve(256);

        if (scene) {
            auto& reg = scene->GetRegistry();
            auto meshView = reg.view<MeshRendererComponent, TransformComponent>();
            for (auto e : meshView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;

                auto& mrc = meshView.get<MeshRendererComponent>(e);
                auto& tc = meshView.get<TransformComponent>(e);

                bool meshNeedsUpdate = !mrc.MeshCached ||
                                       mrc.CachedMeshHandle != mrc.MeshData ||
                                       !mrc.MeshCachedLoaded;
                if (meshNeedsUpdate && mrc.MeshData != 0) {
                    mrc.MeshCached = AssetManager::GetMesh(mrc.MeshData);
                    mrc.CachedMeshHandle = mrc.MeshData;
                    mrc.MeshCachedLoaded = AssetManager::IsAssetLoaded(mrc.MeshData);
                }
                Ref<Mesh> mesh = mrc.MeshCached;
                if (!mesh) {
                    mesh = m_Impl->DefaultCubeMesh;
                }

                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) {
                    continue;
                }

                glm::mat4 model = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::mat4 invModel = glm::inverse(model);

                const auto& bounds = mesh->GetBounds();
                glm::vec3 worldCenter = glm::vec3(model * glm::vec4(bounds.Center, 1.0f));
                float sX = glm::length(glm::vec3(model[0]));
                float sY = glm::length(glm::vec3(model[1]));
                float sZ = glm::length(glm::vec3(model[2]));
                float maxScale = std::max(sX, std::max(sY, sZ));
                float worldRadius = (bounds.Radius > 0.001f ? bounds.Radius : 1.0f) * maxScale * 1.15f;

                auto slices = CollectMeshDrawSlices(mesh, geom.indexCount);
                FrameVector<Ref<MaterialAsset>> sliceMaterials;
                sliceMaterials.reserve(slices.size());
                bool anyNonOpaque = false;
                for (const auto& s : slices) {
                    Ref<MaterialAsset> m = ResolveSubmeshMaterial(mrc, s.materialIndex);
                    if (m) {
                        const auto bm = m->GetRenderProxy().Properties.BlendMode;
                        if (bm == EBlendMode::Masked || bm == EBlendMode::Translucent || bm == EBlendMode::Additive) {
                            anyNonOpaque = true;
                        }
                    }
                    sliceMaterials.push_back(std::move(m));
                }

                const bool isDynamicEntity =
                    reg.any_of<RigidbodyComponent, VehicleComponent, CharacterControllerComponent, NativeScriptComponent>(e) ||
                    m_Impl->ShadowSubsystem.DynamicCasterKeys.count((static_cast<uint64_t>(static_cast<uint32_t>(e)) << 32)) > 0;

                if (!anyNonOpaque) {
                    ShadowCasterItem scItem;
                    scItem.mesh = mesh;
                    scItem.geom = geom;
                    scItem.startIndex = 0u;
                    scItem.indexCount = geom.indexCount;
                    scItem.model = model;
                    scItem.invModel = invModel;
                    scItem.worldCenter = worldCenter;
                    scItem.worldRadius = worldRadius;
                    scItem.entityID = static_cast<uint32_t>(e);
                    scItem.sliceIndex = 0u;
                    scItem.isDynamic = isDynamicEntity;
                    shadowCasters.push_back(std::move(scItem));
                } else {
                    for (size_t sliceIdx = 0; sliceIdx < slices.size(); ++sliceIdx) {
                        const auto& slice = slices[sliceIdx];
                        const Ref<MaterialAsset>& mat = sliceMaterials[sliceIdx];
                        if (mat) {
                            const auto bm = mat->GetRenderProxy().Properties.BlendMode;
                            if (bm == EBlendMode::Translucent || bm == EBlendMode::Additive) {
                                // Translucent/additive glass submeshes do not cast opaque shadows
                                continue;
                            }
                        }
                        ShadowCasterItem scItem;
                        scItem.mesh = mesh;
                        scItem.geom = geom;
                        scItem.startIndex = slice.startIndex;
                        scItem.indexCount = slice.indexCount;
                        scItem.model = model;
                        scItem.invModel = invModel;
                        scItem.worldCenter = worldCenter;
                        scItem.worldRadius = worldRadius;
                        scItem.entityID = static_cast<uint32_t>(e);
                        scItem.sliceIndex = static_cast<uint32_t>(sliceIdx);
                        scItem.isDynamic = isDynamicEntity;
                        if (mat) {
                            const auto& proxy = mat->GetRenderProxy();
                            if (proxy.Properties.BlendMode == EBlendMode::Masked) {
                                scItem.isMasked = true;
                                glm::vec4 baseColor = mat->GetColor("BaseColor", glm::vec4(0.0f));
                                if (baseColor == glm::vec4(0.0f)) {
                                    baseColor = mat->GetColor("AlbedoColor", glm::vec4(1.0f));
                                }
                                float opacity = mat->GetScalar("Opacity", 1.0f);
                                baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
                                scItem.baseColor = baseColor;
                                scItem.alphaCutoff = proxy.Properties.OpacityMaskClipValue;
                                scItem.albedoTex = m_Impl->DefaultWhiteTexture.Get();
                                AssetHandle hAlb = mat->GetTexture("AlbedoMap");
                                if (!hAlb) hAlb = mat->GetTexture("BaseColorMap");
                                if (hAlb != 0) {
                                    if (auto t = GetOrCreateTexture(hAlb, cl, true)) {
                                        scItem.albedoTex = t.Get();
                                        scItem.useAlbedoMap = 1.0f;
                                    }
                                }
                            }
                        }
                        shadowCasters.push_back(std::move(scItem));
                    }
                }
            }

            // Collect SkeletalMeshComponent shadow casters (zero-copy GPU skinning via g_BoneMatrices)
            auto skelView = reg.view<SkeletalMeshComponent, TransformComponent>();
            for (auto e : skelView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                auto& sm = skelView.get<SkeletalMeshComponent>(e);
                if (!sm.CastShadows) continue;

                Ref<Mesh> mesh;
                const uint64_t entKey = static_cast<uint64_t>(e);
                if (sm.MeshData == 0 && !sm.MeshPath.empty()) {
                    sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                }
                if (sm.MeshData != 0) {
                    mesh = AssetManager::GetMesh(sm.MeshData);
                }
                if (!mesh) continue;

                uint32_t boneOff = 0u, boneCnt = 0u;
                if (auto bIt = m_Impl->EntityBoneSliceMap.find(entKey); bIt != m_Impl->EntityBoneSliceMap.end()) {
                    boneOff = bIt->second.first;
                    boneCnt = bIt->second.second;
                }

                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) continue;

                glm::mat4 model = scene ? scene->GetRenderTransform(e) : skelView.get<TransformComponent>(e).GetTransform();
                glm::mat4 invModel = glm::inverse(model);

                const auto& bounds = mesh->GetBounds();
                glm::vec3 worldCenter = glm::vec3(model * glm::vec4(bounds.Center, 1.0f));
                float sX = glm::length(glm::vec3(model[0]));
                float sY = glm::length(glm::vec3(model[1]));
                float sZ = glm::length(glm::vec3(model[2]));
                float maxScale = std::max(sX, std::max(sY, sZ));
                float worldRadius = (bounds.Radius > 0.001f ? bounds.Radius : 2.5f) * maxScale * 1.35f;

                ShadowCasterItem scItem;
                scItem.mesh = mesh;
                scItem.geom = geom;
                scItem.startIndex = 0u;
                scItem.indexCount = geom.indexCount;
                scItem.model = model;
                scItem.invModel = invModel;
                scItem.worldCenter = worldCenter;
                scItem.worldRadius = worldRadius;
                scItem.entityID = static_cast<uint32_t>(e);
                scItem.sliceIndex = 0u;
                scItem.isDynamic = true; // Skeletal characters are always dynamic casters
                scItem.boneOffset = boneOff;
                scItem.boneCount = boneCnt;
                shadowCasters.push_back(std::move(scItem));
            }
        }

        uint32_t totalShadowPasses = CASCADE_COUNT + static_cast<uint32_t>(shadowSpotLights.size()) + static_cast<uint32_t>(shadowPointLights.size()) * 6;
        m_Impl->Stats.shadowTotalInstances = static_cast<uint32_t>(shadowCasters.size()) * totalShadowPasses;

        struct ShadowFrustumPlanes {
            std::array<glm::vec4, 6> planes{};

            [[nodiscard]] static ShadowFrustumPlanes FromMatrix(const glm::mat4& m) noexcept {
                ShadowFrustumPlanes f;
                // [0, 1] clip space:
                f.planes[0] = glm::vec4(m[0][3] + m[0][0], m[1][3] + m[1][0], m[2][3] + m[2][0], m[3][3] + m[3][0]); // Left
                f.planes[1] = glm::vec4(m[0][3] - m[0][0], m[1][3] - m[1][0], m[2][3] - m[2][0], m[3][3] - m[3][0]); // Right
                f.planes[2] = glm::vec4(m[0][3] + m[0][1], m[1][3] + m[1][1], m[2][3] + m[2][1], m[3][3] + m[3][1]); // Bottom
                f.planes[3] = glm::vec4(m[0][3] - m[0][1], m[1][3] - m[1][1], m[2][3] - m[2][1], m[3][3] - m[3][1]); // Top
                f.planes[4] = glm::vec4(m[0][2],            m[1][2],            m[2][2],            m[3][2]);            // Near
                f.planes[5] = glm::vec4(m[0][3] - m[0][2], m[1][3] - m[1][2], m[2][3] - m[2][2], m[3][3] - m[3][2]); // Far

                for (auto& plane : f.planes) {
                    const float len = glm::length(glm::vec3(plane));
                    if (len > 1e-6f) plane /= len;
                }
                return f;
            }

            [[nodiscard]] bool IntersectsSphere(const glm::vec3& center, float radius) const noexcept {
                for (const auto& plane : planes) {
                    const float dist = glm::dot(glm::vec3(plane), center) + plane.w;
                    if (dist < -radius) return false;
                }
                return true;
            }
        };

        // Reused scratch buffers across all shadow passes (CSM + VSM + Spot + Point) to avoid per-pass heap churn
        struct MeshBatch {
            MeshGeometryGPU geom;
            uint32_t startIndex = 0;
            uint32_t indexCount = 0;
            FrameVector<glm::mat4> transforms;
        };
        struct BatchKey {
            void* vb = nullptr;
            uint32_t startIndex = 0;
            uint32_t indexCount = 0;
            bool operator==(const BatchKey& o) const noexcept {
                return vb == o.vb && startIndex == o.startIndex && indexCount == o.indexCount;
            }
        };
        FrameVector<BatchKey> batchKeys;
        FrameVector<MeshBatch> batches;
        FrameVector<const ShadowCasterItem*> maskedItems;
        FrameVector<const ShadowCasterItem*> skinnedItems;
        batchKeys.reserve(64);
        batches.reserve(64);
        maskedItems.reserve(32);
        skinnedItems.reserve(32);

        // Shadow Mesh Draw Helper Lambda with Light-oriented Frustum Culling and Instanced Transform Batching
        // layerFilter: 0 = all casters, 1 = static only, 2 = dynamic only
        auto renderShadowMeshes = [&](nvrhi::IFramebuffer* fb, uint32_t resolution, const glm::mat4& lightSpaceMatrix, float maxRange = 1000.0f, const glm::vec3& lightPos = glm::vec3(0.0f), bool isPointLight = false, bool isSpotLight = false, uint32_t vpX = 0, uint32_t vpY = 0, uint8_t layerFilter = 0) {
            if (!fb || !m_Impl->ShadowSubsystem.ShadowPipeline || !m_Impl->ShadowSubsystem.ShadowBindingSet || shadowCasters.empty()) return;

            ShadowFrustumPlanes frustum = ShadowFrustumPlanes::FromMatrix(lightSpaceMatrix);

            batchKeys.clear();
            batches.clear();
            maskedItems.clear();
            skinnedItems.clear();

            for (const auto& item : shadowCasters) {
                if (layerFilter == 1 && item.isDynamic) continue;
                if (layerFilter == 2 && !item.isDynamic) continue;
                // Distance / range culling for localized lights
                if (isPointLight || isSpotLight) {
                    float d = glm::distance(item.worldCenter, lightPos);
                    if (d - item.worldRadius > maxRange) {
                        m_Impl->Stats.shadowCulledInstances++;
                        continue;
                    }
                    if (!frustum.IntersectsSphere(item.worldCenter, item.worldRadius)) {
                        m_Impl->Stats.shadowCulledInstances++;
                        continue;
                    }
                } else {
                    // For directional light cascades, avoid aggressive frustum culling that can eliminate
                    // casters between the sun and the camera frustum slices unless scene has many casters.
                    if (shadowCasters.size() > 64) {
                        if (!frustum.IntersectsSphere(item.worldCenter, item.worldRadius * 2.5f)) {
                            m_Impl->Stats.shadowCulledInstances++;
                            continue;
                        }
                    }
                }

                if (item.boneCount > 0) {
                    skinnedItems.push_back(&item);
                    continue;
                }

                if (item.isMasked && m_Impl->ShadowSubsystem.ShadowMaskedPipeline) {
                    maskedItems.push_back(&item);
                    continue;
                }

                BatchKey bk{ item.geom.vertexBuffer.Get(), item.startIndex, item.indexCount };
                int foundIdx = -1;
                for (size_t i = 0; i < batchKeys.size(); ++i) {
                    if (batchKeys[i] == bk) { foundIdx = static_cast<int>(i); break; }
                }
                if (foundIdx < 0) {
                    batchKeys.push_back(bk);
                    batches.push_back({ item.geom, item.startIndex, item.indexCount, { item.model } });
                } else {
                    batches[foundIdx].transforms.push_back(item.model);
                }
            }

            if (batches.empty() && maskedItems.empty() && skinnedItems.empty()) return;

            // 1. Opaque shadow casters (fast depth-only instanced batching)
            const float resF = static_cast<float>(resolution);
            // Track contiguous transform cursor across all batches & cascades in this frame
            // so cl->writeBuffer never overwrites a prior batch/cascade's transforms on D3D12.
            static float s_LastShadowTime = -1.0f;
            static size_t s_ShadowTransformCursor = 0;
            if (s_LastShadowTime != m_Impl->TotalTime) {
                s_LastShadowTime = m_Impl->TotalTime;
                s_ShadowTransformCursor = 0;
            }

            if (!batches.empty()) {
                if (m_Impl->ShadowSubsystem.ShadowTransformsBuffer) {
                    const size_t maxInstances = m_Impl->ShadowSubsystem.ShadowTransformsBuffer->getDesc().byteSize / sizeof(glm::mat4);
                    FrameVector<glm::mat4> packedTransforms;
                    FrameVector<size_t> batchOffsets(batches.size(), 0);
                    FrameVector<size_t> batchCounts(batches.size(), 0);

                    size_t totalNeeded = 0;
                    for (const auto& b : batches) totalNeeded += b.transforms.size();
                    if (s_ShadowTransformCursor + totalNeeded > maxInstances) {
                        s_ShadowTransformCursor = 0;
                    }
                    packedTransforms.reserve(std::min(totalNeeded, maxInstances));

                    for (size_t bi = 0; bi < batches.size(); ++bi) {
                        const auto& b = batches[bi];
                        const size_t remaining = (maxInstances > s_ShadowTransformCursor + packedTransforms.size())
                            ? (maxInstances - (s_ShadowTransformCursor + packedTransforms.size()))
                            : 0;
                        const size_t count = std::min(b.transforms.size(), remaining);
                        batchOffsets[bi] = s_ShadowTransformCursor + packedTransforms.size();
                        batchCounts[bi] = count;
                        for (size_t i = 0; i < count; ++i) {
                            packedTransforms.push_back(b.transforms[i]);
                        }
                    }

                    if (!packedTransforms.empty()) {
                        const size_t byteOffset = s_ShadowTransformCursor * sizeof(glm::mat4);
                        cl->writeBuffer(
                            m_Impl->ShadowSubsystem.ShadowTransformsBuffer.Get(),
                            packedTransforms.data(),
                            packedTransforms.size() * sizeof(glm::mat4),
                            byteOffset
                        );
                        s_ShadowTransformCursor += packedTransforms.size();
                    }

                    for (size_t bi = 0; bi < batches.size(); ++bi) {
                        const auto& b = batches[bi];
                        const size_t instanceCount = batchCounts[bi];
                        if (instanceCount == 0) continue;

                        if (m_Impl->ObjectCB) {
                            ObjectConstantBufferData objData{};
                            objData.BatchStartOffset = static_cast<uint32_t>(batchOffsets[bi]);
                            cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));
                        }

                        nvrhi::GraphicsState shadowState;
                        shadowState.setPipeline(m_Impl->ShadowSubsystem.ShadowPipeline.Get());
                        shadowState.setFramebuffer(fb);
                        shadowState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(static_cast<float>(vpX), static_cast<float>(vpX) + resF, static_cast<float>(vpY), static_cast<float>(vpY) + resF, 0.0f, 1.0f)
                        ));
                        shadowState.addBindingSet(m_Impl->ShadowSubsystem.ShadowBindingSet.Get());
                        shadowState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(b.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                        shadowState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(b.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                        cl->setGraphicsState(shadowState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(b.indexCount > 0 ? b.indexCount : b.geom.indexCount);
                        args.setStartIndexLocation(b.startIndex);
                        args.setInstanceCount(static_cast<uint32_t>(instanceCount));
                        args.setStartInstanceLocation(0);
                        cl->drawIndexed(args);
                        m_Impl->Stats.shadowDrawCalls++;
                    }
                } else {
                    for (const auto& b : batches) {
                        for (const auto& model : b.transforms) {
                            ObjectConstantBufferData objData{};
                            objData.Model = model;
                            objData.InvModel = glm::inverse(model);
                            objData.PrevModel = model;
                            if (m_Impl->ObjectCB) {
                                cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));
                            }

                            nvrhi::GraphicsState shadowState;
                            shadowState.setPipeline(m_Impl->ShadowSubsystem.ShadowPipeline.Get());
                            shadowState.setFramebuffer(fb);
                            shadowState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                                nvrhi::Viewport(static_cast<float>(vpX), static_cast<float>(vpX) + resF, static_cast<float>(vpY), static_cast<float>(vpY) + resF, 0.0f, 1.0f)
                            ));
                            shadowState.addBindingSet(m_Impl->ShadowSubsystem.ShadowBindingSet.Get());
                            shadowState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(b.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                            shadowState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(b.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                            cl->setGraphicsState(shadowState);

                            nvrhi::DrawArguments args;
                            args.setVertexCount(b.indexCount > 0 ? b.indexCount : b.geom.indexCount);
                            args.setStartIndexLocation(b.startIndex);
                            args.setInstanceCount(1);
                            cl->drawIndexed(args);
                            m_Impl->Stats.shadowDrawCalls++;
                        }
                    }
                }
            }

            // 2. GPU-Skinned shadow casters (shared vertex buffer + g_BoneMatrices SRV)
            if (!skinnedItems.empty() && m_Impl->ShadowSubsystem.ShadowPipeline && m_Impl->ObjectCB) {
                for (const ShadowCasterItem* item : skinnedItems) {
                    ObjectConstantBufferData objData{};
                    objData.Model = item->model;
                    objData.InvModel = item->invModel;
                    objData.PrevModel = item->model;
                    objData.PadObj0 = item->boneOffset;
                    objData.PadObj1 = item->boneCount;
                    if (m_Impl->ShadowSubsystem.ShadowTransformsBuffer) {
                        const size_t maxInst = m_Impl->ShadowSubsystem.ShadowTransformsBuffer->getDesc().byteSize / sizeof(glm::mat4);
                        if (s_ShadowTransformCursor + 1 > maxInst) s_ShadowTransformCursor = 0;
                        cl->writeBuffer(m_Impl->ShadowSubsystem.ShadowTransformsBuffer.Get(), &item->model, sizeof(glm::mat4), s_ShadowTransformCursor * sizeof(glm::mat4));
                        objData.BatchStartOffset = static_cast<uint32_t>(s_ShadowTransformCursor);
                        ++s_ShadowTransformCursor;
                    }
                    cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));

                    nvrhi::GraphicsState skState;
                    skState.setPipeline(m_Impl->ShadowSubsystem.ShadowPipeline.Get());
                    skState.setFramebuffer(fb);
                    skState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(static_cast<float>(vpX), static_cast<float>(vpX) + resF, static_cast<float>(vpY), static_cast<float>(vpY) + resF, 0.0f, 1.0f)
                    ));
                    skState.addBindingSet(m_Impl->ShadowSubsystem.ShadowBindingSet.Get());
                    skState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(item->geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                    skState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(item->geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                    cl->setGraphicsState(skState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(item->indexCount > 0 ? item->indexCount : item->geom.indexCount);
                    args.setStartIndexLocation(item->startIndex);
                    args.setInstanceCount(1);
                    cl->drawIndexed(args);
                    m_Impl->Stats.shadowDrawCalls++;
                }
            }

            // 3. Alpha-Masked shadow casters (leaves/grass/cutouts via clip(alpha - clipValue))
            //    Static masked casters are GPU-instanced into 1 draw call per (mesh, material, cutoff) batch!
            if (!maskedItems.empty() && m_Impl->ShadowSubsystem.ShadowMaskedPipeline && m_Impl->ObjectCB && m_Impl->MaterialCB) {
                struct MaskedBatch {
                    MeshGeometryGPU geom;
                    uint32_t startIndex = 0u;
                    uint32_t indexCount = 0u;
                    nvrhi::ITexture* albedoTex = nullptr;
                    glm::vec4 baseColor{ 1.0f };
                    float useAlbedoMap = 0.0f;
                    float alphaCutoff = 0.333f;
                    std::vector<glm::mat4> transforms;
                };

                std::vector<MaskedBatch> maskedBatches;
                std::vector<const ShadowCasterItem*> skinnedMaskedItems;
                std::unordered_map<uint64_t, size_t> maskedBatchMap;
                for (const ShadowCasterItem* item : maskedItems) {
                    if (item->boneCount > 0u) {
                        skinnedMaskedItems.push_back(item);
                        continue;
                    }
                    uint64_t key = reinterpret_cast<uintptr_t>(item->geom.vertexBuffer.Get());
                    key ^= (reinterpret_cast<uintptr_t>(item->geom.indexBuffer.Get()) * 0x9e3779b97f4a7c15ULL);
                    key ^= (reinterpret_cast<uintptr_t>(item->albedoTex) * 0xbf58476d1ce4e5b9ULL);
                    key ^= (static_cast<uint64_t>(item->startIndex) << 32) | static_cast<uint64_t>(item->indexCount);
                    uint32_t cutBits = 0;
                    std::memcpy(&cutBits, &item->alphaCutoff, sizeof(float));
                    key ^= (static_cast<uint64_t>(cutBits) << 1) | (item->useAlbedoMap > 0.5f ? 1ULL : 0ULL);

                    auto it = maskedBatchMap.find(key);
                    if (it == maskedBatchMap.end()) {
                        size_t idx = maskedBatches.size();
                        maskedBatchMap[key] = idx;
                        MaskedBatch b;
                        b.geom = item->geom;
                        b.startIndex = item->startIndex;
                        b.indexCount = item->indexCount;
                        b.albedoTex = item->albedoTex;
                        b.baseColor = item->baseColor;
                        b.useAlbedoMap = item->useAlbedoMap;
                        b.alphaCutoff = item->alphaCutoff;
                        b.transforms.push_back(item->model);
                        maskedBatches.push_back(std::move(b));
                    } else {
                        maskedBatches[it->second].transforms.push_back(item->model);
                    }
                }

                // 3a. Instanced static masked batches (1 writeBuffer + 1 drawIndexed per batch)
                const bool useInstancing = (m_Impl->ShadowSubsystem.ShadowTransformsBuffer != nullptr);
                const size_t maxInst = useInstancing
                    ? (m_Impl->ShadowSubsystem.ShadowTransformsBuffer->getDesc().byteSize / sizeof(glm::mat4))
                    : 0u;

                for (const auto& b : maskedBatches) {
                    auto maskedSet = GetOrCreateShadowMaskedBindingSet(b.albedoTex);
                    if (!maskedSet || b.transforms.empty()) continue;

                    MaterialConstantBufferData matCB{};
                    matCB.BaseColor = b.baseColor;
                    matCB.UseAlbedoMap = b.useAlbedoMap;
                    matCB.AnimationParams.w = 1.0f;
                    matCB.AlphaParams = glm::vec4(1.0f, b.alphaCutoff, 1.0f, 0.0f);
                    cl->writeBuffer(m_Impl->MaterialCB.Get(), &matCB, sizeof(matCB));

                    if (useInstancing && maxInst > 0) {
                        const size_t instCount = std::min(b.transforms.size(), maxInst);
                        if (s_ShadowTransformCursor + instCount > maxInst) s_ShadowTransformCursor = 0;
                        const size_t baseOff = s_ShadowTransformCursor;
                        cl->writeBuffer(
                            m_Impl->ShadowSubsystem.ShadowTransformsBuffer.Get(),
                            b.transforms.data(),
                            instCount * sizeof(glm::mat4),
                            baseOff * sizeof(glm::mat4)
                        );
                        s_ShadowTransformCursor += instCount;

                        ObjectConstantBufferData objData{};
                        objData.Model = b.transforms[0];
                        objData.InvModel = glm::inverse(b.transforms[0]);
                        objData.PrevModel = b.transforms[0];
                        objData.BatchStartOffset = static_cast<uint32_t>(baseOff);
                        objData.PadObj0 = 0u;
                        objData.PadObj1 = 0u;
                        cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));

                        nvrhi::GraphicsState maskedState;
                        maskedState.setPipeline(m_Impl->ShadowSubsystem.ShadowMaskedPipeline.Get());
                        maskedState.setFramebuffer(fb);
                        maskedState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(static_cast<float>(vpX), static_cast<float>(vpX) + float(resolution), static_cast<float>(vpY), static_cast<float>(vpY) + float(resolution), 0.0f, 1.0f)
                        ));
                        maskedState.addBindingSet(maskedSet.Get());
                        maskedState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(b.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                        maskedState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(b.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                        cl->setGraphicsState(maskedState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(b.indexCount > 0 ? b.indexCount : b.geom.indexCount);
                        args.setStartIndexLocation(b.startIndex);
                        args.setInstanceCount(static_cast<uint32_t>(instCount));
                        args.setStartInstanceLocation(0);
                        cl->drawIndexed(args);
                        m_Impl->Stats.shadowDrawCalls++;
                    }
                }

                // 3b. GPU-skinned masked casters (individual bone slices)
                for (const ShadowCasterItem* item : skinnedMaskedItems) {
                    auto maskedSet = GetOrCreateShadowMaskedBindingSet(item->albedoTex);
                    if (!maskedSet) continue;

                    ObjectConstantBufferData objData{};
                    objData.Model = item->model;
                    objData.InvModel = item->invModel;
                    objData.PrevModel = item->model;
                    objData.PadObj0 = item->boneOffset;
                    objData.PadObj1 = item->boneCount;
                    cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));

                    MaterialConstantBufferData matCB{};
                    matCB.BaseColor = item->baseColor;
                    matCB.UseAlbedoMap = item->useAlbedoMap;
                    matCB.AnimationParams.w = 1.0f;
                    matCB.AlphaParams = glm::vec4(1.0f, item->alphaCutoff, 1.0f, 0.0f);
                    cl->writeBuffer(m_Impl->MaterialCB.Get(), &matCB, sizeof(matCB));

                    nvrhi::GraphicsState maskedState;
                    maskedState.setPipeline(m_Impl->ShadowSubsystem.ShadowMaskedPipeline.Get());
                    maskedState.setFramebuffer(fb);
                    maskedState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(static_cast<float>(vpX), static_cast<float>(vpX) + float(resolution), static_cast<float>(vpY), static_cast<float>(vpY) + float(resolution), 0.0f, 1.0f)
                    ));
                    maskedState.addBindingSet(maskedSet.Get());
                    maskedState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(item->geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                    maskedState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(item->geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                    cl->setGraphicsState(maskedState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(item->indexCount > 0 ? item->indexCount : item->geom.indexCount);
                    args.setStartIndexLocation(item->startIndex);
                    args.setInstanceCount(1);
                    cl->drawIndexed(args);
                    m_Impl->Stats.shadowDrawCalls++;
                }
            }
        };

        // VSM requests are conservatively generated from caster bounds for every clipmap.
        // The CSM receiver pass remains the safety net for pages not resident this frame.
        const bool vsmActive = m_Impl->ShadowSubsystem.VSMEnabled && m_Impl->ShadowSubsystem.VirtualShadowMapInstance && m_Impl->ShadowSubsystem.VirtualShadowMapInstance->IsInitialized();
        if (m_Impl->ShadowSubsystem.VirtualShadowMapInstance && m_Impl->ShadowSubsystem.VirtualShadowMapInstance->IsInitialized())
            m_Impl->ShadowSubsystem.VirtualShadowMapInstance->SetEnabled(m_Impl->ShadowSubsystem.VSMEnabled);
        if (vsmActive) {
            auto* vsm = m_Impl->ShadowSubsystem.VirtualShadowMapInstance.get();
            vsm->UpdateClipmaps(camPos, sunDir);
            vsm->BeginFrame();
            vsm->AgePagesAndEvict();

            // Prefer GPU-driven compute page marking for O(1) CPU cost on large open worlds (2,000+ props)
            std::vector<glm::vec4> casterBounds;
            casterBounds.reserve(shadowCasters.size());
            for (const auto& caster : shadowCasters) {
                casterBounds.emplace_back(caster.worldCenter, caster.worldRadius);
            }
            if (!vsm->DispatchGPUPageMarking(cl, casterBounds)) {
                const uint32_t clipCount = vsm->GetStats().ClipmapLevels;
                for (const auto& caster : shadowCasters) {
                    const glm::vec3 extent(caster.worldRadius);
                    const glm::vec3 boundsMin = caster.worldCenter - extent;
                    const glm::vec3 boundsMax = caster.worldCenter + extent;
                    for (uint32_t level = 0; level < clipCount; ++level)
                        vsm->RequestPagesForBounds(level, boundsMin, boundsMax);
                }
            }
        }

        // =========================================================================
        // Pass 1a-c: Shadow Pre-Pass (Directional, Spot, Point)
        // =========================================================================
        {
            GPUProfileScope scopeShadow("Shadow Pre-Pass");
            cbData.Padding[1] = (m_Impl->ShadowSubsystem.ShadowTransformsBuffer != nullptr) ? 1.0f : 0.0f;
            if (m_Impl->ObjectCB) {
                ObjectConstantBufferData dummyObj{};
                dummyObj.Model = glm::mat4(1.0f);
                dummyObj.InvModel = glm::mat4(1.0f);
                dummyObj.PrevModel = glm::mat4(1.0f);
                cl->writeBuffer(m_Impl->ObjectCB.Get(), &dummyObj, sizeof(dummyObj));
            }

            if (m_Impl->ShadowSubsystem.ShadowDepthTexture && m_Impl->ShadowSubsystem.ShadowPipeline && m_Impl->ShadowSubsystem.ShadowBindingSet) {
                cl->setTextureState(m_Impl->ShadowSubsystem.ShadowDepthTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                cl->commitBarriers();

                cl->clearDepthStencilTexture(m_Impl->ShadowSubsystem.ShadowDepthTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
                for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
                    if (m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[c]) {
                        cbData.LightSpaceMatrix = m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[c];
                        if (m_Impl->SceneCB) {
                            cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
                        }
                        renderShadowMeshes(m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[c].Get(), SHADOW_MAP_RESOLUTION, m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[c]);
                    }
                }
                cbData.LightSpaceMatrix = m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[0];

                cl->setTextureState(m_Impl->ShadowSubsystem.ShadowDepthTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            if (vsmActive && m_Impl->ShadowSubsystem.ShadowPipeline && m_Impl->ShadowSubsystem.ShadowBindingSet) {
                auto* vsm = m_Impl->ShadowSubsystem.VirtualShadowMapInstance.get();
                auto* depthPages = vsm->GetPhysicalDepthTexture();
                if (depthPages) {
                    cl->setTextureState(depthPages, nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                    cl->commitBarriers();
                    const auto dirtyPages = vsm->GetDirtyPages();
                    constexpr size_t MAX_VSM_PAGES_RENDERED_PER_VIEWPORT = 2;
                    const size_t pageCount = std::min(dirtyPages.size(), MAX_VSM_PAGES_RENDERED_PER_VIEWPORT);
                    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex) {
                        const auto& page = dirtyPages[pageIndex];
                        const uint16_t physicalPage = vsm->GetResidentPhysicalPage(page);
                        auto* framebuffer = vsm->GetPhysicalPageFramebuffer(physicalPage);
                        if (physicalPage == 0xFFFF || !framebuffer) {
                            vsm->ClearDirtyPage(page);
                            continue;
                        }
                        cl->clearDepthStencilTexture(depthPages,
                            nvrhi::TextureSubresourceSet().setArraySlices(physicalPage, 1), true, 1.0f, false, 0);
                        cbData.LightSpaceMatrix = vsm->GetPageViewProjection(page);
                        if (m_Impl->SceneCB) cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
                        renderShadowMeshes(framebuffer, vsm->GetStats().PageSize, cbData.LightSpaceMatrix);
                        vsm->ClearDirtyPage(page);
                    }
                    cl->setTextureState(depthPages, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                    cl->commitBarriers();
                    vsm->UpdateGPUBuffers(cl);
                    cbData.LightSpaceMatrix = m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[0];
                    if (m_Impl->SceneCB) cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
                }
            }
            else if (m_Impl->ShadowSubsystem.VirtualShadowMapInstance && m_Impl->ShadowSubsystem.VirtualShadowMapInstance->IsInitialized()) {
                m_Impl->ShadowSubsystem.VirtualShadowMapInstance->UpdateGPUBuffers(cl);
            }

            // Dynamic Shadow Map Caching: Compute per-caster dirty spheres split into
            // STATIC vs DYNAMIC layers (UE5 / Frostbite / Doom Eternal standard).
            // When a dynamic caster (character/vehicle/scripted prop) moves near a light,
            // we blit the pre-baked Static tile via GPU copyTexture and ONLY re-render
            // the dynamic casters — static walls/pillars/floors are never re-drawn!
            size_t geomHash = 0;
            FrameVector<glm::vec4> staticDirtySpheres;
            FrameVector<glm::vec4> dynamicDirtySpheres;
            std::unordered_map<uint64_t, NVRHIShadowSubsystem::CasterSnapshot> currentSnapshots;
            currentSnapshots.reserve(shadowCasters.size());

            for (size_t ci = 0; ci < shadowCasters.size(); ++ci) {
                const auto& item = shadowCasters[ci];
                size_t tHash = 0;
                for (int col = 0; col < 4; ++col) {
                    for (int row = 0; row < 4; ++row) {
                        tHash ^= std::hash<float>()(item.model[col][row]) + 0x9e3779b9 + (tHash << 6) + (tHash >> 2);
                    }
                }
                geomHash ^= std::hash<void*>()(item.mesh.get()) + 0x9e3779b9 + (geomHash << 6) + (geomHash >> 2);
                geomHash ^= tHash + 0x9e3779b9 + (geomHash << 6) + (geomHash >> 2);

                const uint64_t casterKey = (static_cast<uint64_t>(item.entityID) << 32) | static_cast<uint64_t>(item.sliceIndex);
                const glm::vec4 curSphere(item.worldCenter, item.worldRadius);
                bool effectiveDynamic = item.isDynamic || (m_Impl->ShadowSubsystem.DynamicCasterKeys.count(casterKey) > 0);

                auto prevIt = m_Impl->ShadowSubsystem.LastCasterSnapshots.find(casterKey);
                if (prevIt == m_Impl->ShadowSubsystem.LastCasterSnapshots.end()) {
                    if (effectiveDynamic) dynamicDirtySpheres.push_back(curSphere);
                    else staticDirtySpheres.push_back(curSphere);
                } else if (prevIt->second.transformHash != tHash) {
                    // Promote any moved caster to the dynamic layer so static tiles stay clean.
                    if (!effectiveDynamic) {
                        m_Impl->ShadowSubsystem.DynamicCasterKeys.insert(casterKey);
                        effectiveDynamic = true;
                        staticDirtySpheres.push_back(prevIt->second.sphere); // Bake static tile without it once
                    }
                    dynamicDirtySpheres.push_back(prevIt->second.sphere);
                    dynamicDirtySpheres.push_back(curSphere);
                }
                currentSnapshots[casterKey] = { curSphere, tHash, effectiveDynamic };
            }
            for (const auto& [prevKey, prevSnap] : m_Impl->ShadowSubsystem.LastCasterSnapshots) {
                if (currentSnapshots.find(prevKey) == currentSnapshots.end()) {
                    if (prevSnap.isDynamic) dynamicDirtySpheres.push_back(prevSnap.sphere);
                    else staticDirtySpheres.push_back(prevSnap.sphere);
                }
            }
            const bool firstSnapshot = m_Impl->ShadowSubsystem.LastCasterSnapshots.empty() && !currentSnapshots.empty();
            m_Impl->ShadowSubsystem.LastCasterSnapshots = std::move(currentSnapshots);
            m_Impl->ShadowSubsystem.LastShadowGeometryHash = geomHash;

            // =========================================================================
            // Pass 1b: Shared Dynamic 2D Local Light Shadow Atlas (4096x4096 D32)
            // Static/Dynamic split layer:
            //   1) StaticAtlas holds pre-baked static walls/floors/pillars per tile.
            //   2) WorkingAtlas receives a hardware GPU blit (cl->copyTexture) of only
            //      dirty tiles, then overlays ONLY dynamic casters (characters/vehicles).
            // =========================================================================
            const bool hasStaticLayer =
                m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture != nullptr &&
                m_Impl->ShadowSubsystem.PointShadowAtlasStaticFramebuffer != nullptr;

            if (m_Impl->ShadowSubsystem.PointShadowAtlasTexture &&
                m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer &&
                m_Impl->ShadowSubsystem.ShadowPipeline &&
                m_Impl->ShadowSubsystem.ShadowBindingSet &&
                (!shadowPointLights.empty() || !shadowSpotLights.empty()))
            {
                // Lazily build minimal scissored depth-clear fullscreen triangle pipeline.
                if (!m_Impl->ShadowSubsystem.AtlasDepthClearPipeline) {
                    static const char* kDepthClearHLSL =
                        "float4 mainVS(uint vid : SV_VertexID) : SV_Position {\n"
                        "    float2 uv = float2((vid << 1) & 2, vid & 2);\n"
                        "    return float4(uv * 2.0f - 1.0f, 1.0f, 1.0f);\n"
                        "}\n";
                    ShaderCompileOptions vsOpt;
                    vsOpt.source = kDepthClearHLSL;
                    vsOpt.entryPoint = "mainVS";
                    vsOpt.stage = nvrhi::ShaderType::Vertex;
                    vsOpt.targetBackend = NVRHIContext::GetBackend();
                    vsOpt.debugName = "ShadowAtlas_DepthClearVS";
                    m_Impl->ShadowSubsystem.AtlasDepthClearVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, vsOpt);

                    if (m_Impl->ShadowSubsystem.AtlasDepthClearVS) {
                        nvrhi::GraphicsPipelineDesc clearPipeDesc;
                        clearPipeDesc.setVertexShader(m_Impl->ShadowSubsystem.AtlasDepthClearVS.Get());
                        clearPipeDesc.setPixelShader(nullptr);
                        clearPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                        nvrhi::RenderState rs;
                        rs.rasterState.setCullNone();
                        rs.depthStencilState.setDepthTestEnable(true);
                        rs.depthStencilState.setDepthWriteEnable(true);
                        rs.depthStencilState.setDepthFunc(nvrhi::ComparisonFunc::Always);
                        clearPipeDesc.setRenderState(rs);
                        m_Impl->ShadowSubsystem.AtlasDepthClearPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                            dev,
                            clearPipeDesc,
                            m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer->getFramebufferInfo(),
                            0x41544C434C454152ULL
                        );
                    }
                }

                struct DirtyTileJob {
                    uint32_t entityID = 0;
                    uint32_t face = 0;
                    bool isSpot = false;
                    bool staticDirty = false;
                    uint32_t x = 0;
                    uint32_t y = 0;
                    uint32_t size = 0;
                    float range = 0.0f;
                    glm::vec3 position{ 0.0f };
                    glm::mat4 matrix{ 1.0f };
                    DynamicShadowAtlas::LightKey key;
                };

                FrameVector<DirtyTileJob> dirtyJobs;
                dirtyJobs.reserve(shadowSpotLights.size() + shadowPointLights.size() * 6);
                std::unordered_set<uint64_t> activeTileIDs;
                activeTileIDs.reserve(shadowSpotLights.size() + shadowPointLights.size() * 6);
                uint32_t cachedTiles = 0;
                const bool fullClear = firstSnapshot || m_Impl->ShadowSubsystem.PointShadowAtlas.IsFullClearPending();
                bool anyStaticDirty = false;

                auto enqueueTileIfDirty = [&](uint32_t entityID, uint32_t face, bool isSpot, uint32_t x, uint32_t y, uint32_t size, float range, const glm::vec3& pos, const glm::mat4& mat, const DynamicShadowAtlas::LightKey& key) {
                    activeTileIDs.insert(DynamicShadowAtlas::MakeTileID(entityID, face, isSpot));
                    const bool sDirty = fullClear || m_Impl->ShadowSubsystem.PointShadowAtlas.IsTileDirty(
                        entityID, face, isSpot, x, y, size, key, staticDirtySpheres);
                    bool dDirty = sDirty;
                    if (!dDirty) {
                        for (const glm::vec4& sp : dynamicDirtySpheres) {
                            const glm::vec3 delta = glm::vec3(sp) - key.position;
                            const float sumR = sp.w + key.radius;
                            if (glm::dot(delta, delta) <= sumR * sumR) {
                                dDirty = true;
                                break;
                            }
                        }
                    }
                    if (sDirty || dDirty) {
                        if (sDirty) anyStaticDirty = true;
                        dirtyJobs.push_back({ entityID, face, isSpot, sDirty, x, y, size, range, pos, mat, key });
                    } else {
                        ++cachedTiles;
                    }
                };

                for (const auto& spot : shadowSpotLights) {
                    if (spot.atlasSpotIndex < 0 || spot.atlasTileSize == 0) continue;
                    DynamicShadowAtlas::LightKey key;
                    key.entityID = spot.entityID;
                    key.position = spot.position;
                    key.direction = spot.direction;
                    key.radius = spot.range;
                    key.outerAngle = spot.outerAngle;
                    key.tileSize = spot.atlasTileSize;
                    key.isSpot = true;
                    enqueueTileIfDirty(spot.entityID, 0, true, spot.atlasTileX, spot.atlasTileY, spot.atlasTileSize, spot.range, spot.position, spot.lightSpaceMatrix, key);
                }

                for (const auto& pt : shadowPointLights) {
                    if (pt.atlasFaceBase < 0 || pt.atlasTileSize == 0) continue;
                    DynamicShadowAtlas::LightKey key;
                    key.entityID = pt.entityID;
                    key.position = pt.position;
                    key.radius = pt.radius;
                    key.tileSize = pt.atlasTileSize;
                    key.isSpot = false;
                    for (uint32_t face = 0; face < 6; ++face) {
                        enqueueTileIfDirty(pt.entityID, face, false, pt.atlasTileX[face], pt.atlasTileY[face], pt.atlasTileSize, pt.radius, pt.position, pt.faceMatrices[face], key);
                    }
                }

                m_Impl->ShadowSubsystem.PointShadowAtlas.PruneStaleTiles(activeTileIDs);
                m_Impl->Stats.cachedShadowsUsed += cachedTiles;

                if (!dirtyJobs.empty()) {
                    if (m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer && !m_Impl->ShadowSubsystem.PointShadowAtlasRects.empty()) {
                        cl->writeBuffer(
                            m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer.Get(),
                            m_Impl->ShadowSubsystem.PointShadowAtlasRects.data(),
                            m_Impl->ShadowSubsystem.PointShadowAtlasRects.size() * sizeof(glm::vec4)
                        );
                    }
                    if (m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer && !m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.empty()) {
                        cl->writeBuffer(
                            m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer.Get(),
                            m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.data(),
                            m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.size() * sizeof(glm::mat4)
                        );
                    }

                    const bool useScissorClear = !fullClear && m_Impl->ShadowSubsystem.AtlasDepthClearPipeline != nullptr;

                    if (hasStaticLayer) {
                        // Step 1: Bake ONLY static-dirty tiles into the Static Atlas layer.
                        if (anyStaticDirty) {
                            cl->setTextureState(m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                            cl->commitBarriers();

                            if (!useScissorClear) {
                                cl->clearDepthStencilTexture(
                                    m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture.Get(),
                                    nvrhi::AllSubresources,
                                    true, 1.0f, false, 0
                                );
                            }

                            for (const auto& job : dirtyJobs) {
                                if (!job.staticDirty) continue;
                                if (useScissorClear) {
                                    const float x0 = static_cast<float>(job.x);
                                    const float y0 = static_cast<float>(job.y);
                                    const float sz = static_cast<float>(job.size);
                                    nvrhi::GraphicsState clearState;
                                    clearState.setPipeline(m_Impl->ShadowSubsystem.AtlasDepthClearPipeline.Get());
                                    clearState.setFramebuffer(m_Impl->ShadowSubsystem.PointShadowAtlasStaticFramebuffer.Get());
                                    clearState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                                        nvrhi::Viewport(x0, x0 + sz, y0, y0 + sz, 0.0f, 1.0f)
                                    ));
                                    cl->setGraphicsState(clearState);
                                    nvrhi::DrawArguments clearArgs;
                                    clearArgs.setVertexCount(3);
                                    clearArgs.setInstanceCount(1);
                                    cl->draw(clearArgs);
                                }

                                cbData.LightSpaceMatrix = job.matrix;
                                if (m_Impl->SceneCB) {
                                    cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
                                }
                                renderShadowMeshes(
                                    m_Impl->ShadowSubsystem.PointShadowAtlasStaticFramebuffer.Get(),
                                    job.size,
                                    job.matrix,
                                    job.range,
                                    job.position,
                                    !job.isSpot,
                                    job.isSpot,
                                    job.x,
                                    job.y,
                                    1 // Static casters ONLY
                                );
                            }

                            cl->setTextureState(m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::CopySource);
                            cl->commitBarriers();
                        }

                        // Step 2: Hardware blit ONLY dirty tile rects from StaticAtlas -> WorkingAtlas.
                        cl->setTextureState(m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest);
                        cl->commitBarriers();
                        for (const auto& job : dirtyJobs) {
                            nvrhi::TextureSlice slice;
                            slice.x = job.x;
                            slice.y = job.y;
                            slice.z = 0;
                            slice.width = job.size;
                            slice.height = job.size;
                            slice.depth = 1;
                            slice.mipLevel = 0;
                            slice.arraySlice = 0;
                            cl->copyTexture(
                                m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(), slice,
                                m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture.Get(), slice
                            );
                        }

                        // Step 3: Overlay ONLY dynamic casters onto the dirty tiles in WorkingAtlas.
                        cl->setTextureState(m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                        cl->commitBarriers();
                        for (const auto& job : dirtyJobs) {
                            cbData.LightSpaceMatrix = job.matrix;
                            if (m_Impl->SceneCB) {
                                cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
                            }
                            renderShadowMeshes(
                                m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer.Get(),
                                job.size,
                                job.matrix,
                                job.range,
                                job.position,
                                !job.isSpot,
                                job.isSpot,
                                job.x,
                                job.y,
                                2 // Dynamic casters ONLY
                            );
                            m_Impl->ShadowSubsystem.PointShadowAtlas.CommitTileState(
                                job.entityID, job.face, job.isSpot, job.x, job.y, job.size, job.key
                            );
                        }
                    } else {
                        // Fallback single-layer path
                        cl->setTextureState(m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                        cl->commitBarriers();
                        if (!useScissorClear) {
                            cl->clearDepthStencilTexture(
                                m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(),
                                nvrhi::AllSubresources,
                                true, 1.0f, false, 0
                            );
                        }
                        for (const auto& job : dirtyJobs) {
                            cbData.LightSpaceMatrix = job.matrix;
                            if (m_Impl->SceneCB) {
                                cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
                            }
                            renderShadowMeshes(
                                m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer.Get(),
                                job.size,
                                job.matrix,
                                job.range,
                                job.position,
                                !job.isSpot,
                                job.isSpot,
                                job.x,
                                job.y,
                                0
                            );
                            m_Impl->ShadowSubsystem.PointShadowAtlas.CommitTileState(
                                job.entityID, job.face, job.isSpot, job.x, job.y, job.size, job.key
                            );
                        }
                    }

                    cl->setTextureState(m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                    cl->commitBarriers();
                    m_Impl->ShadowSubsystem.PointShadowAtlas.ClearFullClearPending();
                }
            } else {
                m_Impl->ShadowSubsystem.PointShadowAtlas.InvalidateCache();
            }

            cbData.Padding[1] = 0.0f;
        }

    }

} // namespace Engivix
