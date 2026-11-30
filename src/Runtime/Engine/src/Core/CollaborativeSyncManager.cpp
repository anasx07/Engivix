#include "Engivix/Core/CollaborativeSyncManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/EventBus.h"
#include "Engivix/Core/Service.h"

namespace Engivix {

    void CollaborativeSyncManager::Initialize() {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (m_Initialized) return;
        m_Initialized = true;
        ENG_CORE_INFO("CollaborativeSyncManager: Initialized.");

        if (Service<EventBus>::IsRegistered()) {
            Service<EventBus>::Get().GetDispatcher().sink<SceneDeltaEvent>().connect<&CollaborativeSyncManager::OnSceneDelta>(this);
        }
    }

    void CollaborativeSyncManager::Shutdown() {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (!m_Initialized) return;
        m_Initialized = false;
        ENG_CORE_INFO("CollaborativeSyncManager: Shutdown.");

        if (Service<EventBus>::IsRegistered()) {
            Service<EventBus>::Get().GetDispatcher().sink<SceneDeltaEvent>().disconnect(this);
        }
    }

    void CollaborativeSyncManager::OnSceneDelta(const SceneDeltaEvent& e) {
        Broadcast(e.EntityID, e.ComponentType, e.Patch);
    }

    void CollaborativeSyncManager::Broadcast(UUID entityID, const std::string& componentType, const nlohmann::json& patch) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (!m_Initialized) return;

        SyncPacket packet;
        packet.EntityID = entityID;
        packet.ComponentType = componentType;
        packet.Patch = patch;

        if (Service<EventBus>::IsRegistered()) {
            Service<EventBus>::Get().Publish(PacketBroadcastEvent{ packet });
        }
    }

    bool CollaborativeSyncManager::ApplyDelta(std::shared_ptr<class Scene> targetScene, const SyncPacket& packet) {
        if (!targetScene) return false;
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        std::lock_guard<std::recursive_mutex> regLock(targetScene->GetRegistryMutex());

        Entity targetEntity = targetScene->FindEntityByUUID(packet.EntityID);
        if (!targetEntity.IsValid()) return false;

        entt::entity ent = targetEntity.GetHandle();

        auto applyPatch = [&]<typename Component>() {
            if (targetScene->GetRegistry().all_of<Component>(ent)) {
                auto& comp = targetScene->GetRegistry().get<Component>(ent);
                nlohmann::json j;
                Reflect::SerializeToJson(comp, j);
                try {
                    j = j.patch(packet.Patch);
                    Reflect::DeserializeFromJson(comp, j);
                    targetScene->GetRegistry().patch<Component>(ent);
                    return true;
                } catch (...) {
                    return false;
                }
            }
            return false;
        };

        const auto& type = packet.ComponentType;
        if (type == "PointLightComponent") return applyPatch.template operator()<PointLightComponent>();
        if (type == "TransformComponent") return applyPatch.template operator()<TransformComponent>();
        if (type == "TagComponent") return applyPatch.template operator()<TagComponent>();
        if (type == "CameraComponent") return applyPatch.template operator()<CameraComponent>();
        if (type == "SpriteRendererComponent") return applyPatch.template operator()<SpriteRendererComponent>();
        if (type == "MeshRendererComponent") return applyPatch.template operator()<MeshRendererComponent>();
        if (type == "DirectionalLightComponent") return applyPatch.template operator()<DirectionalLightComponent>();
        if (type == "ReflectionProbeComponent") return applyPatch.template operator()<ReflectionProbeComponent>();
        if (type == "SkySphereComponent") return applyPatch.template operator()<SkySphereComponent>();
        if (type == "UIComponent") return applyPatch.template operator()<UIComponent>();
        if (type == "BlueprintComponent") return applyPatch.template operator()<BlueprintComponent>();
        if (type == "NativeScriptComponent") return applyPatch.template operator()<NativeScriptComponent>();
        
        return false;
    }

    // --- Backward Compatibility Static Wrappers ---
    void CollaborativeSyncManager::BroadcastDelta(UUID entityID, const std::string& componentType, const nlohmann::json& patch) {
        if (Service<CollaborativeSyncManager>::IsRegistered()) {
            Service<CollaborativeSyncManager>::Get().Broadcast(entityID, componentType, patch);
        }
    }

    bool CollaborativeSyncManager::ApplyReceivedDelta(std::shared_ptr<class Scene> targetScene, const SyncPacket& packet) {
        if (Service<CollaborativeSyncManager>::IsRegistered()) {
            return Service<CollaborativeSyncManager>::Get().ApplyDelta(targetScene, packet);
        }
        return false;
    }

}
