#include "Engivix/GAS/GameplayCueManager.h"
#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    GameplayCueManager& GameplayCueManager::Get() {
        static GameplayCueManager s_Instance;
        return s_Instance;
    }

    void GameplayCueManager::RegisterHandler(const GameplayTag& cueTag, GameplayCueHandler handler) {
        if (!cueTag.IsValid() || !handler) return;
        m_Handlers[cueTag].push_back(std::move(handler));
    }

    void GameplayCueManager::RegisterHandler(const std::string& cueTagStr, GameplayCueHandler handler) {
        GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(cueTagStr);
        RegisterHandler(tag, std::move(handler));
    }

    void GameplayCueManager::UnregisterHandler(const GameplayTag& cueTag) {
        m_Handlers.erase(cueTag);
    }

    void GameplayCueManager::UnregisterHandler(const std::string& cueTagStr) {
        GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(cueTagStr);
        UnregisterHandler(tag);
    }

    void GameplayCueManager::DispatchToHandlers(
        const GameplayTag& cueTag,
        EGameplayCueEvent eventType,
        const GameplayCueParameters& params
    ) {
        if (!cueTag.IsValid()) return;

        // Record diagnostic execution (capped to prevent unbounded growth)
        constexpr size_t kMaxRecentCueRecords = 512;
        if (m_RecentRecords.size() >= kMaxRecentCueRecords) {
            m_RecentRecords.erase(m_RecentRecords.begin(), m_RecentRecords.begin() + (kMaxRecentCueRecords / 2));
        }
        m_RecentRecords.push_back({
            eventType,
            cueTag,
            params.Location,
            params.Magnitude,
            params.CueData
        });

        // 1. Direct tag handlers (snapshot to prevent iterator invalidation on reentrant Register/Unregister)
        auto it = m_Handlers.find(cueTag);
        if (it != m_Handlers.end()) {
            auto handlersCopy = it->second;
            for (const auto& handler : handlersCopy) {
                if (handler) handler(eventType, params);
            }
        } else {
            // 2. Hierarchical parent fallback (e.g. GameplayCue.Combat.HitImpact -> GameplayCue.Combat)
            GameplayTag parent = cueTag.RequestDirectParent();
            while (parent.IsValid()) {
                auto pIt = m_Handlers.find(parent);
                if (pIt != m_Handlers.end()) {
                    auto handlersCopy = pIt->second;
                    for (const auto& handler : handlersCopy) {
                        if (handler) handler(eventType, params);
                    }
                    break;
                }
                parent = parent.RequestDirectParent();
            }
        }

        // 3. Audio & VFX automatic triggers
        if (!params.CueData.empty()) {
            if (m_AudioCallback && (eventType == EGameplayCueEvent::OnExecute || eventType == EGameplayCueEvent::OnActive)) {
                m_AudioCallback(params.CueData, params.Location, params.Magnitude);
            }
            if (m_VFXCallback && (eventType == EGameplayCueEvent::OnExecute || eventType == EGameplayCueEvent::OnActive)) {
                m_VFXCallback(params.CueData, params.Location, params.Normal, params.Magnitude);
            }
        }
    }

    void GameplayCueManager::ExecuteGameplayCue(
        Entity target,
        const GameplayTag& cueTag,
        const GameplayCueParameters& params
    ) {
        GameplayCueParameters actualParams = params;
        if (target && !actualParams.Target) actualParams.Target = target;
        DispatchToHandlers(cueTag, EGameplayCueEvent::OnExecute, actualParams);
    }

    void GameplayCueManager::ExecuteGameplayCue(
        Entity target,
        const std::string& cueTagStr,
        const GameplayCueParameters& params
    ) {
        GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(cueTagStr);
        ExecuteGameplayCue(target, tag, params);
    }

    uint64_t GameplayCueManager::AddGameplayCue(
        Entity target,
        const GameplayTag& cueTag,
        const GameplayCueParameters& params
    ) {
        GameplayCueParameters actualParams = params;
        if (target && !actualParams.Target) actualParams.Target = target;

        ActiveGameplayCue cue;
        cue.InstanceId = m_NextInstanceId++;
        cue.Target = target;
        cue.Tag = cueTag;
        cue.Parameters = actualParams;
        cue.ElapsedTime = 0.0f;

        m_ActiveCues.push_back(cue);
        DispatchToHandlers(cueTag, EGameplayCueEvent::OnActive, actualParams);
        return cue.InstanceId;
    }

    uint64_t GameplayCueManager::AddGameplayCue(
        Entity target,
        const std::string& cueTagStr,
        const GameplayCueParameters& params
    ) {
        GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(cueTagStr);
        return AddGameplayCue(target, tag, params);
    }

    void GameplayCueManager::RemoveGameplayCue(
        Entity target,
        const GameplayTag& cueTag,
        const GameplayCueParameters& params
    ) {
        std::vector<std::pair<GameplayTag, GameplayCueParameters>> removed;
        auto it = std::remove_if(m_ActiveCues.begin(), m_ActiveCues.end(), [&](const ActiveGameplayCue& cue) {
            if ((!target || cue.Target == target) && (cue.Tag == cueTag || cue.Tag.MatchesTag(cueTag))) {
                GameplayCueParameters p = params.Target ? params : cue.Parameters;
                removed.emplace_back(cue.Tag, std::move(p));
                return true;
            }
            return false;
        });
        m_ActiveCues.erase(it, m_ActiveCues.end());

        for (const auto& [tag, p] : removed) {
            DispatchToHandlers(tag, EGameplayCueEvent::OnRemove, p);
        }
    }

    void GameplayCueManager::RemoveGameplayCue(
        Entity target,
        const std::string& cueTagStr,
        const GameplayCueParameters& params
    ) {
        GameplayTag tag = GameplayTagsManager::Get().RequestGameplayTag(cueTagStr);
        RemoveGameplayCue(target, tag, params);
    }

    void GameplayCueManager::RemoveGameplayCueById(uint64_t instanceId) {
        std::vector<std::pair<GameplayTag, GameplayCueParameters>> removed;
        auto it = std::remove_if(m_ActiveCues.begin(), m_ActiveCues.end(), [&](const ActiveGameplayCue& cue) {
            if (cue.InstanceId == instanceId) {
                removed.emplace_back(cue.Tag, cue.Parameters);
                return true;
            }
            return false;
        });
        m_ActiveCues.erase(it, m_ActiveCues.end());

        for (const auto& [tag, p] : removed) {
            DispatchToHandlers(tag, EGameplayCueEvent::OnRemove, p);
        }
    }

    void GameplayCueManager::UpdateActiveCues(float deltaTime) {
        if (!std::isfinite(deltaTime) || deltaTime < 0.0f) return;
        for (auto& cue : m_ActiveCues) {
            cue.ElapsedTime += deltaTime;
        }
        auto cuesSnapshot = m_ActiveCues;
        for (const auto& cue : cuesSnapshot) {
            DispatchToHandlers(cue.Tag, EGameplayCueEvent::WhileActive, cue.Parameters);
        }
    }

    bool GameplayCueManager::HasActiveCue(Entity target, const GameplayTag& cueTag) const {
        for (const auto& cue : m_ActiveCues) {
            if (cue.Target == target && (cue.Tag == cueTag || cue.Tag.MatchesTag(cueTag))) {
                return true;
            }
        }
        return false;
    }

}
