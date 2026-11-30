#pragma once
#include "Engivix/Core.h"
#include "Engivix/Events.h"
#include "Engivix/Scene/SceneEvents.h"
#include <nlohmann/json.hpp>
#include <string>
#include <vector>
#include <mutex>

namespace Engivix {

    struct ENGIVIX_API SyncPacket {
        UUID EntityID;
        std::string ComponentType;
        nlohmann::json Patch;
    };

    struct ENGIVIX_API PacketBroadcastEvent : public Event {
        PacketBroadcastEvent(const SyncPacket& packet)
            : Packet(packet) {}

        SyncPacket Packet;

        EVENT_CLASS_BOILERPLATE(PacketBroadcast)

        virtual EventCategory GetCategoryFlags() const override { return EventCategory::Application; }
    };

    class ENGIVIX_API CollaborativeSyncManager {
    public:
        CollaborativeSyncManager() = default;
        ~CollaborativeSyncManager() { Shutdown(); }

        void Initialize();
        void Shutdown();

        // Instance methods
        void Broadcast(UUID entityID, const std::string& componentType, const nlohmann::json& patch);
        bool ApplyDelta(std::shared_ptr<class Scene> targetScene, const SyncPacket& packet);

        // --- Backward Compatibility Static Wrappers ---
        static void BroadcastDelta(UUID entityID, const std::string& componentType, const nlohmann::json& patch);
        static bool ApplyReceivedDelta(std::shared_ptr<class Scene> targetScene, const SyncPacket& packet);

    private:
        void OnSceneDelta(const SceneDeltaEvent& e);

        std::recursive_mutex m_Mutex;
        bool m_Initialized = false;
    };

}
