#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/GameplayTags/GameplayTag.h"
#include "Engivix/GameplayTags/GameplayTagContainer.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include <cstdint>
#include <memory>

namespace Engivix {

    // -------------------------------------------------------------------------
    // EGameplayCueEvent: Gameplay Cue Execution Lifecycle Event
    // -------------------------------------------------------------------------
    enum class EGameplayCueEvent : uint8_t {
        OnExecute = 0,   ///< One-off instant burst (Impact sound, hit particle, spark, screen shake)
        OnActive = 1,    ///< Looping/stateful cue activation (Aura glow, burning fire loop, channel FX)
        WhileActive = 2, ///< Per-frame/tick update while looping cue is active
        OnRemove = 3     ///< Clean-up on cue deactivation (Extinguish flames, fading audio)
    };

    // -------------------------------------------------------------------------
    // GameplayCueParameters: Contextual payload delivered with a Gameplay Cue
    // -------------------------------------------------------------------------
    struct ENGIVIX_API GameplayCueParameters {
        Entity Instigator;
        Entity Target;
        glm::vec3 Location = glm::vec3(0.0f);
        glm::vec3 Normal = glm::vec3(0.0f, 1.0f, 0.0f);
        float Magnitude = 1.0f;
        float NormalizedMagnitude = 1.0f;
        int32_t AbilityLevel = 1;
        float RawDamage = 0.0f;
        std::string CueData; ///< Sound cue name, particle path, or custom script parameter

        GameplayTagContainer AggregatedSourceTags;
        GameplayTagContainer AggregatedTargetTags;

        GameplayCueParameters() = default;
        GameplayCueParameters(Entity target, const glm::vec3& loc = glm::vec3(0.0f), float mag = 1.0f)
            : Target(target), Location(loc), Magnitude(mag) {}
    };

    // -------------------------------------------------------------------------
    // ActiveGameplayCue: State tracking for duration/looping cues
    // -------------------------------------------------------------------------
    struct ActiveGameplayCue {
        uint64_t InstanceId = 0;
        Entity Target;
        GameplayTag Tag;
        GameplayCueParameters Parameters;
        float ElapsedTime = 0.0f;
    };

    // -------------------------------------------------------------------------
    // CueExecutionRecord: Diagnostic record for profiling & tests
    // -------------------------------------------------------------------------
    struct CueExecutionRecord {
        EGameplayCueEvent Event = EGameplayCueEvent::OnExecute;
        GameplayTag Tag;
        glm::vec3 Location = glm::vec3(0.0f);
        float Magnitude = 1.0f;
        std::string Data;
    };

    // -------------------------------------------------------------------------
    // GameplayCueManager: Central Audio/VFX Dispatcher driven by Gameplay Tags
    // -------------------------------------------------------------------------
    class ENGIVIX_API GameplayCueManager {
    public:
        using GameplayCueHandler = std::function<void(EGameplayCueEvent eventType, const GameplayCueParameters& params)>;

        static GameplayCueManager& Get();

        GameplayCueManager() = default;
        ~GameplayCueManager() = default;

        GameplayCueManager(const GameplayCueManager&) = delete;
        GameplayCueManager& operator=(const GameplayCueManager&) = delete;

        // Handler Registration
        void RegisterHandler(const GameplayTag& cueTag, GameplayCueHandler handler);
        void RegisterHandler(const std::string& cueTagStr, GameplayCueHandler handler);
        void UnregisterHandler(const GameplayTag& cueTag);
        void UnregisterHandler(const std::string& cueTagStr);

        // Core Cue Dispatching
        void ExecuteGameplayCue(Entity target, const GameplayTag& cueTag, const GameplayCueParameters& params);
        void ExecuteGameplayCue(Entity target, const std::string& cueTagStr, const GameplayCueParameters& params);

        uint64_t AddGameplayCue(Entity target, const GameplayTag& cueTag, const GameplayCueParameters& params);
        uint64_t AddGameplayCue(Entity target, const std::string& cueTagStr, const GameplayCueParameters& params);

        void RemoveGameplayCue(Entity target, const GameplayTag& cueTag, const GameplayCueParameters& params = {});
        void RemoveGameplayCue(Entity target, const std::string& cueTagStr, const GameplayCueParameters& params = {});
        void RemoveGameplayCueById(uint64_t instanceId);

        // Frame updates for looping cues (WhileActive)
        void UpdateActiveCues(float deltaTime);

        // Global sound/emitter delegates
        void SetAudioCallback(std::function<void(const std::string& soundName, const glm::vec3& location, float volume)> callback) {
            m_AudioCallback = std::move(callback);
        }

        void SetVFXCallback(std::function<void(const std::string& vfxName, const glm::vec3& location, const glm::vec3& normal, float scale)> callback) {
            m_VFXCallback = std::move(callback);
        }

        // Diagnostics & Testing
        [[nodiscard]] const std::vector<CueExecutionRecord>& GetRecentRecords() const noexcept { return m_RecentRecords; }
        void ClearRecords() { m_RecentRecords.clear(); }
        [[nodiscard]] size_t GetActiveCueCount() const noexcept { return m_ActiveCues.size(); }
        [[nodiscard]] bool HasActiveCue(Entity target, const GameplayTag& cueTag) const;

    private:
        void DispatchToHandlers(const GameplayTag& cueTag, EGameplayCueEvent eventType, const GameplayCueParameters& params);

        std::unordered_map<GameplayTag, std::vector<GameplayCueHandler>> m_Handlers;
        std::vector<ActiveGameplayCue> m_ActiveCues;
        std::vector<CueExecutionRecord> m_RecentRecords;

        std::function<void(const std::string&, const glm::vec3&, float)> m_AudioCallback;
        std::function<void(const std::string&, const glm::vec3&, const glm::vec3&, float)> m_VFXCallback;

        uint64_t m_NextInstanceId = 1;
    };

}
