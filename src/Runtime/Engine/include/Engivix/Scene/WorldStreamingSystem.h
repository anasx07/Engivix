#pragma once
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Renderer/Mesh.h"
#include <glm/glm.hpp>
#include <unordered_map>
#include <unordered_set>
#include <cmath>
#include <string>

namespace Engivix {

    class WorldStreamingSystem {
    public:
        static inline uint64_t PackCellKey(int cx, int cz) {
            return (static_cast<uint64_t>(static_cast<uint32_t>(cx)) << 32) |
                   static_cast<uint64_t>(static_cast<uint32_t>(cz));
        }

        /// Runtime cell streaming & HLOD visibility transition around streamingOrigin (camera/player).
        static void Update(Scene* scene, const glm::vec3& streamingOrigin) {
            if (!scene) return;
            auto& reg = scene->GetRegistry();

            auto volView = reg.view<WorldStreamingVolumeComponent>();
            WorldStreamingVolumeComponent* activeVol = nullptr;
            for (auto e : volView) {
                auto& vol = volView.get<WorldStreamingVolumeComponent>(e);
                if (vol.Enabled) {
                    activeVol = &vol;
                    break;
                }
            }
            if (!activeVol) return;

            const float cellSize = std::max(16.0f, activeVol->CellSize);
            const float loadR = std::max(cellSize * 0.5f, activeVol->LoadRadius);
            const float hlodR = std::max(loadR, activeVol->HLODRadius);
            const float unloadR = std::max(hlodR, activeVol->UnloadRadius);

            std::unordered_set<uint64_t> activeCellSet;
            std::unordered_set<uint64_t> hlodCellSet;
            int streamedOutCount = 0;

            // 1. Stream static detail entities in/out by cell distance
            auto meshView = reg.view<TagComponent, TransformComponent, MeshRendererComponent>();
            for (auto e : meshView) {
                if (reg.any_of<HLODProxyComponent, VehicleComponent, CameraComponent, PlayerControllerComponent, NativeScriptComponent, RoadSplineComponent>(e)) {
                    continue;
                }
                if (reg.all_of<RelationshipComponent>(e) && reg.get<RelationshipComponent>(e).Parent != entt::null) {
                    continue; // Child of vehicle/character/prefab streams with its root
                }

                const glm::vec3 pos = glm::vec3(scene->GetWorldTransform(e)[3]);
                const int cx = static_cast<int>(std::floor(pos.x / cellSize));
                const int cz = static_cast<int>(std::floor(pos.z / cellSize));
                const glm::vec2 cellCenter((static_cast<float>(cx) + 0.5f) * cellSize, (static_cast<float>(cz) + 0.5f) * cellSize);
                const float dist = glm::length(cellCenter - glm::vec2(streamingOrigin.x, streamingOrigin.z));

                auto& tag = meshView.get<TagComponent>(e);
                if (dist <= loadR) {
                    tag.IsVisible = true;
                    activeCellSet.insert(PackCellKey(cx, cz));
                } else {
                    tag.IsVisible = false;
                    streamedOutCount++;
                }
            }

            // 2. Toggle HLOD proxy actors in the (LoadRadius, HLODRadius] ring
            auto hlodView = reg.view<TagComponent, TransformComponent, HLODProxyComponent>();
            for (auto e : hlodView) {
                const auto& hlod = hlodView.get<HLODProxyComponent>(e);
                const glm::vec2 cellCenter((static_cast<float>(hlod.CellX) + 0.5f) * cellSize, (static_cast<float>(hlod.CellZ) + 0.5f) * cellSize);
                const float dist = glm::length(cellCenter - glm::vec2(streamingOrigin.x, streamingOrigin.z));
                auto& tag = hlodView.get<TagComponent>(e);

                if (dist > loadR && dist <= hlodR && dist <= unloadR) {
                    tag.IsVisible = true;
                    hlodCellSet.insert(PackCellKey(hlod.CellX, hlod.CellZ));
                } else {
                    tag.IsVisible = false;
                }
            }

            activeVol->ActiveCells = static_cast<int>(activeCellSet.size());
            activeVol->HLODCells = static_cast<int>(hlodCellSet.size());
            activeVol->StreamedOutEntities = streamedOutCount;
        }

        /// Remove all existing HLOD proxy actors from the scene.
        static int ClearHLODs(Scene* scene) {
            if (!scene) return 0;
            auto& reg = scene->GetRegistry();
            std::vector<entt::entity> toDestroy;
            auto view = reg.view<HLODProxyComponent>();
            for (auto e : view) toDestroy.push_back(e);
            for (auto e : toDestroy) {
                if (reg.valid(e)) scene->DestroyEntity({ e, scene });
            }
            return static_cast<int>(toDestroy.size());
        }

        /// 1-click HLOD Builder: clusters static meshes into 2D grid cells and generates
        /// 1-draw-call bounding proxy actors per populated cell.
        static int BuildHLODs(Scene* scene, float cellSize = 128.0f, int minEntitiesPerCell = 2) {
            if (!scene) return 0;
            ClearHLODs(scene);

            cellSize = std::max(16.0f, cellSize);
            auto& reg = scene->GetRegistry();

            struct CellAccum {
                int cx = 0;
                int cz = 0;
                glm::vec3 minB{ 1e9f };
                glm::vec3 maxB{ -1e9f };
                int count = 0;
            };
            std::unordered_map<uint64_t, CellAccum> cells;

            auto meshView = reg.view<TransformComponent, MeshRendererComponent>();
            for (auto e : meshView) {
                if (reg.any_of<HLODProxyComponent, VehicleComponent, CameraComponent, PlayerControllerComponent, NativeScriptComponent, RoadSplineComponent>(e)) {
                    continue;
                }
                if (reg.all_of<RelationshipComponent>(e) && reg.get<RelationshipComponent>(e).Parent != entt::null) {
                    continue;
                }

                const glm::mat4 worldM = scene->GetWorldTransform(e);
                const glm::vec3 pos = glm::vec3(worldM[3]);
                const glm::vec3 scl = glm::abs(meshView.get<TransformComponent>(e).Scale);
                const glm::vec3 halfExt = glm::max(scl * 0.5f, glm::vec3(0.5f));

                const int cx = static_cast<int>(std::floor(pos.x / cellSize));
                const int cz = static_cast<int>(std::floor(pos.z / cellSize));
                auto& acc = cells[PackCellKey(cx, cz)];
                acc.cx = cx;
                acc.cz = cz;
                acc.minB = glm::min(acc.minB, pos - halfExt);
                acc.maxB = glm::max(acc.maxB, pos + halfExt);
                acc.count++;
            }

            int created = 0;
            AssetHandle cubeMesh = AssetManager::ImportAsset("enginecontent/models/cube.glb");
            for (const auto& [key, acc] : cells) {
                if (acc.count < minEntitiesPerCell) continue;
                const glm::vec3 center = 0.5f * (acc.minB + acc.maxB);
                const glm::vec3 size = glm::max(acc.maxB - acc.minB, glm::vec3(1.0f));

                Entity proxy = scene->CreateEntity("HLOD_Cell_" + std::to_string(acc.cx) + "_" + std::to_string(acc.cz));
                auto& tc = proxy.GetComponent<TransformComponent>();
                tc.Translation = center;
                tc.Scale = size;

                auto& tag = proxy.GetComponent<TagComponent>();
                tag.IsVisible = false; // Hidden until camera moves past LoadRadius

                auto& mrc = proxy.AddComponent<MeshRendererComponent>();
                mrc.MeshData = cubeMesh;

                auto& hlod = proxy.AddComponent<HLODProxyComponent>();
                hlod.CellX = acc.cx;
                hlod.CellZ = acc.cz;
                hlod.SourceEntityCount = acc.count;
                hlod.IsHLODProxy = true;
                created++;
            }

            ENG_CORE_INFO("[WorldStreaming] Built {} HLOD cell proxy actors (CellSize={}m).", created, cellSize);
            return created;
        }
    };

}
