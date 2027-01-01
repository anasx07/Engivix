#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Renderer/MeshLODAutomation.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/StaticMeshMerger.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include <filesystem>
#include <algorithm>
#include <unordered_set>
#include <unordered_map>
#include <fstream>
#include <cmath>
#include <nlohmann/json.hpp>

namespace Engivix {

    PerformanceDiagnosticsManager& PerformanceDiagnosticsManager::Get() {
        static PerformanceDiagnosticsManager s_Instance;
        return s_Instance;
    }

    void PerformanceDiagnosticsManager::Initialize() {
        std::lock_guard lock(m_Mutex);
        m_Alerts.clear();
        m_WarningCount = 0;
        m_CriticalCount = 0;
        m_Timer = 0.0f;
    }

    void PerformanceDiagnosticsManager::Shutdown() {
        ClearAlerts();
    }

    void PerformanceDiagnosticsManager::Update(float deltaTime, SceneManager& sceneManager) {
        if (!m_Enabled || !std::isfinite(deltaTime) || deltaTime < 0.0f) return;

        m_Timer += deltaTime;
        if (m_Timer >= m_CheckInterval) {
            m_Timer = 0.0f;
            RunDiagnostics(sceneManager);
        }
    }

    void PerformanceDiagnosticsManager::RunDiagnostics(SceneManager& sceneManager) {
        auto activeScene = sceneManager.GetActiveScene();
        Scene* scene = activeScene.get();

        std::vector<PerformanceAlert> newAlerts;

        // 1. Scan Textures for missing mipmaps & excessive VRAM usage
        auto texAlerts = ScanTextures();
        newAlerts.insert(newAlerts.end(), texAlerts.begin(), texAlerts.end());

        // 2. Scan Meshes for high vertex counts without LODs
        if (scene) {
            auto meshAlerts = ScanMeshes(scene);
            newAlerts.insert(newAlerts.end(), meshAlerts.begin(), meshAlerts.end());
        }

        // 3. Scan Blueprints for heavy logic on Tick
        auto bpAlerts = ScanBlueprints(scene);
        newAlerts.insert(newAlerts.end(), bpAlerts.begin(), bpAlerts.end());

        // 4. Scan Scene lighting & dynamic shadow casters
        if (scene) {
            auto lightAlerts = ScanSceneLighting(scene);
            newAlerts.insert(newAlerts.end(), lightAlerts.begin(), lightAlerts.end());

            // 5. Scan Dense Static Mesh Clusters
            auto clusterAlerts = ScanDenseMeshClusters(scene);
            newAlerts.insert(newAlerts.end(), clusterAlerts.begin(), clusterAlerts.end());
        }

        {
            std::lock_guard lock(m_Mutex);
            m_Alerts = std::move(newAlerts);
            RecalculateCounts();
        }
    }

    std::vector<PerformanceAlert> PerformanceDiagnosticsManager::ScanTextures() {
        std::vector<PerformanceAlert> alerts;

        AssetManager::ForEachLoadedAsset([&](AssetHandle handle, const Ref<Asset>& asset) {
            auto tex = dynamic_pointer_cast<Texture2D>(asset);
            if (!tex) return;

            // Skip internal in-memory/procedural textures (e.g. DynamicUIAtlas, icon atlases, LUTs)
            // that have no source asset path on disk and must never be flagged or downscaled.
            if (tex->GetPath().empty()) return;

            uint32_t width = tex->GetWidth();
            uint32_t height = tex->GetHeight();
            uint32_t mipLevels = tex->GetMipLevels();

            if (width == 0 || height == 0) return;

            // Memory estimation: 4 bytes per pixel (RGBA8)
            uint64_t bytes = static_cast<uint64_t>(width) * height * 4ULL;
            uint32_t mb = static_cast<uint32_t>(bytes / (1024ULL * 1024ULL));

            // Warning trigger: texture is large (>= 2048 or >= threshold MB) with no mipmaps (m_MipLevels <= 1)
            if (mipLevels <= 1 && (mb >= m_TextureNoMipmapVramThresholdMB || width >= 2048 || height >= 2048)) {
                std::string filename;
                if (!tex->GetPath().empty()) {
                    filename = std::filesystem::path(tex->GetPath()).filename().string();
                }
                if (filename.empty()) {
                    filename = "Texture_" + std::to_string(tex->GetRendererID());
                }

                if (mb == 0) mb = 1;

                PerformanceAlert alert;
                alert.Id = "tex_mip_" + std::to_string(static_cast<uint64_t>(handle));
                alert.Severity = (mb >= 64) ? DiagnosticSeverity::Critical : DiagnosticSeverity::Warning;
                alert.Category = DiagnosticCategory::Texture;
                alert.Title = "Texture Missing Mipmaps";
                alert.Message = "Warning: Texture '" + filename + "' has no mipmaps and consumes " + std::to_string(mb) + "MB.";
                alert.SuggestedFix = "Enable Mipmaps in texture import settings to reduce GPU memory bandwidth and cache thrashing.";
                alert.AssetPath = tex->GetPath();
                alert.HasFixAction = true;
                alert.FixActionLabel = "Enable Mipmaps";

                alerts.push_back(alert);
            }

            // Oversized texture check (4K / 2K)
            if (width >= 2048 || height >= 2048) {
                std::string filename;
                if (!tex->GetPath().empty()) {
                    filename = std::filesystem::path(tex->GetPath()).filename().string();
                }
                if (filename.empty()) {
                    filename = "Texture_" + std::to_string(tex->GetRendererID());
                }

                PerformanceAlert alert;
                alert.Id = "tex_oversized_" + std::to_string(static_cast<uint64_t>(handle));
                alert.Severity = (width >= 4096 || height >= 4096) ? DiagnosticSeverity::Critical : DiagnosticSeverity::Warning;
                alert.Category = DiagnosticCategory::Texture;
                alert.Title = "Oversized Texture Resolution (" + std::to_string(width) + "x" + std::to_string(height) + ")";
                alert.Message = "Warning: Texture '" + filename + "' is " + std::to_string(width) + "x" + std::to_string(height) + " consuming " + std::to_string(mb) + "MB VRAM.";
                alert.SuggestedFix = "Compress and downscale texture to 1024x1024 (1K) to save 75%+ memory bandwidth and VRAM.";
                alert.AssetPath = tex->GetPath();
                alert.HasFixAction = true;
                alert.FixActionLabel = "Compress to 1K";

                alerts.push_back(alert);
            }
        });

        return alerts;
    }

    std::vector<PerformanceAlert> PerformanceDiagnosticsManager::ScanMeshes(Scene* scene) {
        std::vector<PerformanceAlert> alerts;
        if (!scene) return alerts;

        auto view = scene->GetRegistry().view<MeshRendererComponent>();
        for (auto entityID : view) {
            Entity entity = { entityID, scene };
            if (!entity) continue;

            const auto& mrc = entity.GetComponent<MeshRendererComponent>();
            Ref<Mesh> mesh = mrc.MeshCached ? mrc.MeshCached : AssetManager::GetMesh(mrc.MeshData);
            if (!mesh) continue;

            uint32_t vertexCount = mesh->GetVertexCount();

            // Trigger if vertices >= threshold (default 50,000) and no LODs configured (nor sibling _LOD1.exmesh on disk/VFS)
            bool hasLODs = !mrc.LODMeshes.empty();
            if (!hasLODs && !mesh->GetPath().empty()) {
                std::filesystem::path p(mesh->GetPath());
                const std::string stem = p.stem().string();
                const std::filesystem::path parent = p.parent_path();
                const std::string candidates[] = {
                    (parent / (stem + "_LOD1.exmesh")).generic_string(),
                    (parent / (stem + "_lod1.exmesh")).generic_string(),
                    (parent / (stem + "_LOD1.glb")).generic_string(),
                    (parent / (stem + "_LOD1.fbx")).generic_string()
                };
                std::error_code ec;
                for (const std::string& cand : candidates) {
                    if (std::filesystem::exists(cand, ec) || VFS::Exists(cand)) {
                        hasLODs = true;
                        break;
                    }
                }
            }
            if (vertexCount >= m_MeshHighPolyThreshold && !hasLODs) {
                std::string meshName;
                if (!mesh->GetPath().empty()) {
                    meshName = std::filesystem::path(mesh->GetPath()).stem().string();
                }
                if (meshName.empty() && entity.HasComponent<TagComponent>()) {
                    meshName = entity.GetComponent<TagComponent>().Tag;
                }
                if (meshName.empty()) {
                    meshName = "HighPolyMesh";
                }

                PerformanceAlert alert;
                alert.Id = "mesh_" + std::to_string(static_cast<uint64_t>(entity.GetComponent<IDComponent>().ID));
                alert.Severity = (vertexCount >= 100000) ? DiagnosticSeverity::Critical : DiagnosticSeverity::Warning;
                alert.Category = DiagnosticCategory::Mesh;
                alert.Title = "High-Poly Mesh Missing LODs";
                alert.Message = "Warning: Mesh '" + meshName + "' has " + FormatNumber(vertexCount) + " vertices and no LODs.";
                alert.SuggestedFix = "Auto-Generate LODs (50%, 20%) to optimize rendering distance and reduce overdraw.";
                alert.AssetPath = mesh->GetPath();
                if (entity.HasComponent<TagComponent>()) {
                    alert.EntityName = entity.GetComponent<TagComponent>().Tag;
                }
                alert.EntityID = entity.GetComponent<IDComponent>().ID;
                alert.HasFixAction = true;
                alert.FixActionLabel = "Auto-Generate LODs";

                alerts.push_back(alert);
            }
        }

        return alerts;
    }

    std::vector<PerformanceAlert> PerformanceDiagnosticsManager::ScanBlueprints(Scene* scene) {
        std::vector<PerformanceAlert> alerts;
        std::unordered_set<std::string> checkedBlueprints;

        AssetManager::ForEachLoadedAsset([&](AssetHandle handle, const Ref<Asset>& asset) {
            auto bp = dynamic_pointer_cast<BlueprintAsset>(asset);
            if (!bp) return;

            std::string bpPath = AssetManager::GetPath(handle);
            std::string bpName = bp->BlueprintName;
            if (bpName.empty() && !bpPath.empty()) {
                bpName = std::filesystem::path(bpPath).stem().string();
            }
            if (bpName.empty()) bpName = "Blueprint";

            if (!checkedBlueprints.insert(bpName).second) return;

            if (bp->GeneratedClass && bp->GeneratedClass->MainGraph) {
                auto& graph = bp->GeneratedClass->MainGraph;

                // Check for event_tick node
                for (const auto& [nodeId, node] : graph->Nodes) {
                    if (node.NodeType == "event_tick" || node.Title == "Event Tick" || node.Id == "event_tick") {
                        auto reachable = graph->CollectReachableNodes(&node);

                        bool hasLoop = false;
                        for (const auto* rNode : reachable) {
                            if (rNode->NodeType == "while_loop" || rNode->NodeType == "for_each") {
                                hasLoop = true;
                                break;
                            }
                        }

                        if (reachable.size() >= m_BlueprintTickHeavyNodeThreshold || hasLoop) {
                            PerformanceAlert alert;
                            alert.Id = "bp_" + bpName;
                            alert.Severity = DiagnosticSeverity::Warning;
                            alert.Category = DiagnosticCategory::Blueprint;
                            alert.Title = "Heavy Logic on Tick";
                            alert.Message = "Warning: Blueprint '" + bpName + "' is running heavy logic on Tick.";
                            alert.SuggestedFix = "Move heavy calculations from Tick to Timer, Event Dispatcher, or Async Task.";
                            alert.AssetPath = bpPath;
                            alert.HasFixAction = false;

                            alerts.push_back(alert);
                            break;
                        }
                    }
                }
            }
        });

        return alerts;
    }

    std::vector<PerformanceAlert> PerformanceDiagnosticsManager::ScanSceneLighting(Scene* scene) {
        std::vector<PerformanceAlert> alerts;
        if (!scene) return alerts;

        uint32_t shadowCasterCount = 0;

        auto pointView = scene->GetRegistry().view<PointLightComponent>();
        for (auto entityID : pointView) {
            const auto& light = pointView.get<PointLightComponent>(entityID);
            if (light.CastShadows) shadowCasterCount++;
        }

        if (shadowCasterCount > 2) {
            PerformanceAlert alert;
            alert.Id = "scene_lighting_shadows";
            alert.Severity = (shadowCasterCount >= 6) ? DiagnosticSeverity::Critical : DiagnosticSeverity::Warning;
            alert.Category = DiagnosticCategory::Lighting;
            alert.Title = "Excessive Shadow-Casting Point Lights";
            alert.Message = "Warning: Scene has " + std::to_string(shadowCasterCount) + " shadow-casting point lights active simultaneously. Omni shadows render 6 faces each.";
            alert.SuggestedFix = "Optimize Shadow Lights: keep shadows on primary key lights and disable on accent lights to boost GPU frame rate.";
            alert.HasFixAction = true;
            alert.FixActionLabel = "Optimize Shadow Lights";

            alerts.push_back(alert);
        }

        return alerts;
    }

    std::vector<PerformanceAlert> PerformanceDiagnosticsManager::ScanDenseMeshClusters(Scene* scene) {
        std::vector<PerformanceAlert> alerts;
        if (!scene) return alerts;

        uint32_t smallMeshCount = 0;
        auto view = scene->GetRegistry().view<TransformComponent, MeshRendererComponent>();
        for (auto entityID : view) {
            Entity e = { entityID, scene };

            bool hasParentOrChildren = false;
            if (e.HasComponent<RelationshipComponent>()) {
                const auto& rel = e.GetComponent<RelationshipComponent>();
                hasParentOrChildren = (rel.Parent != entt::null || rel.FirstChild != entt::null);
            }

            const auto& mrc = e.GetComponent<MeshRendererComponent>();
            bool isMeshFromDisk = (mrc.MeshData != 0 || (mrc.MeshCached && !mrc.MeshCached->GetPath().empty()));

            if (!hasParentOrChildren && isMeshFromDisk &&
                !e.HasComponent<RigidbodyComponent>() &&
                !e.HasComponent<CharacterControllerComponent>() &&
                !e.HasComponent<PlayerControllerComponent>() &&
                !e.HasComponent<NativeScriptComponent>()) {
                
                Ref<Mesh> mesh = mrc.MeshCached ? mrc.MeshCached : AssetManager::GetMesh(mrc.MeshData);
                if (mesh && mesh->GetVertexCount() < 5000) {
                    smallMeshCount++;
                }
            }
        }

        if (smallMeshCount >= m_DenseMeshClusterThreshold) {
            PerformanceAlert alert;
            alert.Id = "mesh_dense_cluster";
            // GPU-Driven Instancing batches repeated meshes automatically; only escalate to Critical at 200+ loose entities
            alert.Severity = (smallMeshCount >= 200) ? DiagnosticSeverity::Critical : DiagnosticSeverity::Warning;
            alert.Category = DiagnosticCategory::Mesh;
            alert.Title = "Dense Static Mesh Cluster";
            alert.Message = "Found " + std::to_string(smallMeshCount) + " small static meshes in scene causing draw call / scene-graph overhead.";
            alert.SuggestedFix = "Merge static meshes into a single combined actor using StaticMeshMerger or InstancedStaticMeshComponent.";
            alert.HasFixAction = true;
            alert.FixActionLabel = "Merge Meshes";

            alerts.push_back(alert);
        }

        return alerts;
    }

    bool PerformanceDiagnosticsManager::ExecuteFix(const std::string& alertId, SceneManager& sceneManager) {
        PerformanceAlert targetAlert;
        bool found = false;

        {
            std::lock_guard lock(m_Mutex);
            for (const auto& a : m_Alerts) {
                if (a.Id == alertId) {
                    targetAlert = a;
                    found = true;
                    break;
                }
            }
        }

        if (!found) {
            if (alertId == "scene_lighting_shadows") {
                targetAlert.Id = alertId;
                targetAlert.HasFixAction = true;
                targetAlert.FixActionLabel = "Optimize Shadow Lights";
                found = true;
            } else if (alertId == "mesh_dense_cluster") {
                targetAlert.Id = alertId;
                targetAlert.HasFixAction = true;
                targetAlert.FixActionLabel = "Merge Meshes";
                found = true;
            } else if (alertId.find("tex_oversized") != std::string::npos) {
                targetAlert.Id = alertId;
                targetAlert.HasFixAction = true;
                targetAlert.FixActionLabel = "Compress to 1K";
                found = true;
            } else if (alertId.find("tex_mip") != std::string::npos || (alertId.find("tex_") != std::string::npos && alertId.find("tex_oversized") == std::string::npos)) {
                targetAlert.Id = alertId;
                targetAlert.HasFixAction = true;
                targetAlert.FixActionLabel = "Enable Mipmaps";
                found = true;
            }
        }

        if (!found || !targetAlert.HasFixAction) return false;

        // Auto-Fix 4: Compress to 1K / Enable Mipmaps (does not require active scene)
        if (targetAlert.FixActionLabel == "Compress to 1K" || targetAlert.FixActionLabel == "Enable Mipmaps" ||
            alertId.find("tex_oversized") != std::string::npos || alertId.find("tex_mip") != std::string::npos ||
            (alertId.find("tex_") != std::string::npos && alertId.find("tex_oversized") == std::string::npos)) {
            bool anyOptimized = false;
            AssetManager::ForEachLoadedAsset([&](AssetHandle h, const Ref<Asset>& asset) {
                auto tex = dynamic_pointer_cast<Texture2D>(asset);
                if (!tex) return;
                bool match = false;
                if (!targetAlert.AssetPath.empty() && tex->GetPath() == targetAlert.AssetPath) match = true;
                if (alertId.find(std::to_string(static_cast<uint64_t>(h))) != std::string::npos) match = true;
                if (targetAlert.AssetPath.empty()) match = true;

                if (match) {
                    bool isCompress = (targetAlert.FixActionLabel == "Compress to 1K" || alertId.find("tex_oversized") != std::string::npos);
                    bool isMipmaps = (targetAlert.FixActionLabel == "Enable Mipmaps" || alertId.find("tex_mip") != std::string::npos ||
                                      (alertId.find("tex_") != std::string::npos && alertId.find("tex_oversized") == std::string::npos));

                    if (isCompress) {
                        if (GraphicsAPI::GetImpl() && tex->GetRendererID() != 0) {
                            if (!tex->ResizeToMaxDimension(1024)) return;
                        } else {
                            // Headless / non-GPU-resident texture: update logical dimensions & .meta settings
                            const uint32_t w = tex->GetWidth();
                            const uint32_t h = tex->GetHeight();
                            const uint32_t maxDim = std::max(w, h);
                            if (maxDim > 1024) {
                                const double scale = 1024.0 / static_cast<double>(maxDim);
                                const uint32_t newW = std::max(1u, static_cast<uint32_t>(std::round(w * scale)));
                                const uint32_t newH = std::max(1u, static_cast<uint32_t>(std::round(h * scale)));
                                tex->SetDimensions(newW, newH);
                                const uint32_t newMax = std::max(newW, newH);
                                const uint32_t levels = static_cast<uint32_t>(std::floor(std::log2(static_cast<double>(newMax)))) + 1u;
                                tex->SetMipLevels(std::max(1u, levels));
                            }
                        }

                        if (!tex->GetPath().empty()) {
                            std::string metaPath = tex->GetPath() + ".meta";
                            nlohmann::json metaJson;
                            std::error_code ec;
                            if (std::filesystem::exists(metaPath, ec)) {
                                try {
                                    std::ifstream inFile(metaPath);
                                    if (inFile.is_open()) {
                                        inFile >> metaJson;
                                    }
                                } catch (...) {
                                    metaJson = nlohmann::json::object();
                                }
                            }
                            metaJson["MaxResolution"] = 1024;
                            metaJson["Compress"] = true;
                            auto parent = std::filesystem::path(metaPath).parent_path();
                            if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
                                std::filesystem::create_directories(parent, ec);
                            }
                            try {
                                std::ofstream outFile(metaPath);
                                if (outFile.is_open()) {
                                    outFile << metaJson.dump(4);
                                }
                            } catch (...) {}
                        }
                        anyOptimized = true;
                    }

                    if (isMipmaps) {
                        const uint32_t maxDim = std::max(tex->GetWidth(), tex->GetHeight());
                        uint32_t levels = (maxDim > 0) ? (static_cast<uint32_t>(std::floor(std::log2(static_cast<double>(maxDim)))) + 1u) : 4u;
                        if (levels <= 1) levels = 4;
                        tex->SetMipLevels(levels);

                        if (GraphicsAPI::GetImpl() && tex->GetRendererID()) {
                            GraphicsAPI::TextureParameteri(tex->GetRendererID(), GraphicsAPI::TextureMinFilter, GL_LINEAR_MIPMAP_LINEAR);
                            GraphicsAPI::GenerateTextureMipmap(tex->GetRendererID());
                        }

                        if (!tex->GetPath().empty()) {
                            std::string metaPath = tex->GetPath() + ".meta";
                            nlohmann::json metaJson;
                            std::error_code ec;
                            if (std::filesystem::exists(metaPath, ec)) {
                                try {
                                    std::ifstream inFile(metaPath);
                                    if (inFile.is_open()) {
                                        inFile >> metaJson;
                                    }
                                } catch (...) {
                                    metaJson = nlohmann::json::object();
                                }
                            }
                            metaJson["GenerateMipmaps"] = true;
                            auto parent = std::filesystem::path(metaPath).parent_path();
                            if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
                                std::filesystem::create_directories(parent, ec);
                            }
                            try {
                                std::ofstream outFile(metaPath);
                                if (outFile.is_open()) {
                                    outFile << metaJson.dump(4);
                                }
                            } catch (...) {}
                        }
                        anyOptimized = true;
                    }
                }
            });
            ENG_CORE_INFO("PerformanceDiagnosticsManager: Optimized texture '{}' (Mipmaps enabled / compressed to 1K)", targetAlert.AssetPath);
            if (sceneManager.GetActiveScene()) RunDiagnostics(sceneManager);
            return anyOptimized;
        }

        auto scene = sceneManager.GetActiveScene();
        if (!scene) return false;

        // Auto-Fix 1: Generate Mesh LODs
        if (targetAlert.FixActionLabel == "Auto-Generate LODs") {
            if (targetAlert.EntityID != 0) {
                for (auto entityID : scene->GetRegistry().view<IDComponent, MeshRendererComponent>()) {
                    if (scene->GetRegistry().get<IDComponent>(entityID).ID == targetAlert.EntityID) {
                        Entity entity = { entityID, scene.get() };
                        MeshLODAutomation::GenerateAndAssign(entity, targetAlert.AssetPath);
                        break;
                    }
                }
            }
            RunDiagnostics(sceneManager);
            return true;
        }

        // Auto-Fix 2: Optimize Shadow Lights ("Optimize Shadow Lights")
        if (targetAlert.FixActionLabel == "Optimize Shadow Lights" || alertId == "scene_lighting_shadows") {
            std::vector<std::pair<float, entt::entity>> lightsByIntensity;
            auto pointView = scene->GetRegistry().view<PointLightComponent>();
            for (auto entityID : pointView) {
                const auto& plc = pointView.get<PointLightComponent>(entityID);
                if (plc.CastShadows) {
                    const float score = plc.Intensity * plc.Radius;
                    lightsByIntensity.emplace_back(std::isfinite(score) ? score : 0.0f, entityID);
                }
            }

            // Keep top 2 lights with shadows enabled, disable on remaining accent lights
            std::sort(lightsByIntensity.begin(), lightsByIntensity.end(), [](const auto& a, const auto& b) {
                return a.first > b.first;
            });

            for (size_t i = 2; i < lightsByIntensity.size(); ++i) {
                auto& plc = scene->GetRegistry().get<PointLightComponent>(lightsByIntensity[i].second);
                plc.CastShadows = false;
            }

            ENG_CORE_INFO("PerformanceDiagnosticsManager: Optimized shadow lights (turned off shadows on {} accent lights)",
                lightsByIntensity.size() > 2 ? lightsByIntensity.size() - 2 : 0);
            RunDiagnostics(sceneManager);
            return true;
        }

        // Auto-Fix 3: Merge Meshes ("Merge Meshes")
        if (targetAlert.FixActionLabel == "Merge Meshes" || alertId == "mesh_dense_cluster") {
            std::unordered_map<AssetHandle, std::vector<Entity>> meshesByMaterial;
            auto view = scene->GetRegistry().view<TransformComponent, MeshRendererComponent>();
            for (auto entityID : view) {
                Entity e = { entityID, scene.get() };

                bool hasParentOrChildren = false;
                if (e.HasComponent<RelationshipComponent>()) {
                    const auto& rel = e.GetComponent<RelationshipComponent>();
                    hasParentOrChildren = (rel.Parent != entt::null || rel.FirstChild != entt::null);
                }

                const auto& mrc = e.GetComponent<MeshRendererComponent>();
                bool isMeshFromDisk = (mrc.MeshData != 0 || (mrc.MeshCached && !mrc.MeshCached->GetPath().empty()));

                if (!hasParentOrChildren && isMeshFromDisk &&
                    !e.HasComponent<RigidbodyComponent>() &&
                    !e.HasComponent<CharacterControllerComponent>() &&
                    !e.HasComponent<PlayerControllerComponent>() &&
                    !e.HasComponent<NativeScriptComponent>()) {
                    
                    Ref<Mesh> mesh = mrc.MeshCached ? mrc.MeshCached : AssetManager::GetMesh(mrc.MeshData);
                    if (mesh && mesh->GetVertexCount() < 5000) {
                        meshesByMaterial[mrc.Material].push_back(e);
                    }
                }
            }

            int clusterIndex = 0;
            bool anyMerged = false;
            for (auto& [matHandle, group] : meshesByMaterial) {
                if (group.size() >= 2) {
                    std::string mergedPath = (meshesByMaterial.size() == 1 && clusterIndex == 0)
                        ? "Assets/Meshes/MergedCluster.obj"
                        : ("Assets/Meshes/MergedCluster_" + std::to_string(matHandle) + "_" + std::to_string(clusterIndex++) + ".obj");

                    Entity merged = StaticMeshMerger::MergeStaticMeshes(scene, group, mergedPath);
                    if (merged) {
                        anyMerged = true;
                        if (matHandle != 0 && merged.HasComponent<MeshRendererComponent>()) {
                            merged.GetComponent<MeshRendererComponent>().Material = matHandle;
                        }
                        // Remove old separated individual entities to avoid duplication
                        for (auto& oldEntity : group) {
                            if (oldEntity != merged) {
                                scene->DestroyEntity(oldEntity);
                            }
                        }
                        ENG_CORE_INFO("PerformanceDiagnosticsManager: Successfully merged {} small meshes with material {} into '{}'",
                            group.size(), matHandle, mergedPath);
                    }
                }
            }

            RunDiagnostics(sceneManager);
            return anyMerged;
        }

        return false;
    }

    uint32_t PerformanceDiagnosticsManager::FixAllFPSIssues(SceneManager& sceneManager) {
        std::vector<std::string> fixableIds;
        {
            std::lock_guard lock(m_Mutex);
            for (const auto& a : m_Alerts) {
                if (a.HasFixAction) {
                    fixableIds.push_back(a.Id);
                }
            }
        }

        uint32_t count = 0;
        for (const auto& id : fixableIds) {
            if (ExecuteFix(id, sceneManager)) {
                count++;
            }
        }

        RunDiagnostics(sceneManager);
        return count;
    }

    std::vector<PerformanceAlert> PerformanceDiagnosticsManager::GetAlerts() const {
        std::lock_guard lock(m_Mutex);
        return m_Alerts;
    }

    uint32_t PerformanceDiagnosticsManager::GetWarningCount() const {
        std::lock_guard lock(m_Mutex);
        return m_WarningCount;
    }

    uint32_t PerformanceDiagnosticsManager::GetCriticalCount() const {
        std::lock_guard lock(m_Mutex);
        return m_CriticalCount;
    }

    uint32_t PerformanceDiagnosticsManager::GetTotalAlertCount() const {
        std::lock_guard lock(m_Mutex);
        return static_cast<uint32_t>(m_Alerts.size());
    }

    bool PerformanceDiagnosticsManager::HasAlerts() const {
        std::lock_guard lock(m_Mutex);
        return !m_Alerts.empty();
    }

    void PerformanceDiagnosticsManager::AddAlert(const PerformanceAlert& alert) {
        std::lock_guard lock(m_Mutex);
        m_Alerts.push_back(alert);
        RecalculateCounts();
    }

    void PerformanceDiagnosticsManager::ClearAlerts() {
        std::lock_guard lock(m_Mutex);
        m_Alerts.clear();
        m_WarningCount = 0;
        m_CriticalCount = 0;
    }

    void PerformanceDiagnosticsManager::RecalculateCounts() {
        m_WarningCount = 0;
        m_CriticalCount = 0;
        for (const auto& a : m_Alerts) {
            if (a.Severity == DiagnosticSeverity::Critical) {
                m_CriticalCount++;
            } else if (a.Severity == DiagnosticSeverity::Warning) {
                m_WarningCount++;
            }
        }
    }

    std::string PerformanceDiagnosticsManager::FormatNumber(uint64_t num) {
        std::string s = std::to_string(num);
        int n = static_cast<int>(s.length()) - 3;
        while (n > 0) {
            s.insert(n, ",");
            n -= 3;
        }
        return s;
    }

}
