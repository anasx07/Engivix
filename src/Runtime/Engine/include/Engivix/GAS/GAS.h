#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/GameplayTags/GameplayTagContainer.h"
#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include "Engivix/GAS/CurveTable.h"
#include "Engivix/GAS/AttributeAggregator.h"
#include "Engivix/GAS/GameplayCueManager.h"
#include "Engivix/GAS/AbilityTask.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <memory>

namespace Engivix {

    // ────── 1. Gameplay Tags System ──────

    struct GameplayTagComponent {
        GameplayTagContainer TagContainer;
        std::vector<std::string> Tags;

        void SynchronizeFromTags() {
            TagContainer.Reset();
            for (const auto& str : Tags) {
                TagContainer.AddTag(GameplayTagsManager::Get().RequestGameplayTag(str));
            }
        }

        bool AddTag(const std::string& tag) {
            EnsureSynchronized();
            GameplayTag gt = GameplayTagsManager::Get().RequestGameplayTag(tag);
            TagContainer.AddTag(gt);
            if (std::find(Tags.begin(), Tags.end(), tag) == Tags.end()) {
                Tags.push_back(tag);
                return true;
            }
            return false;
        }

        bool AddTag(const GameplayTag& tag) {
            EnsureSynchronized();
            TagContainer.AddTag(tag);
            std::string str = tag.ToString();
            if (std::find(Tags.begin(), Tags.end(), str) == Tags.end()) {
                Tags.push_back(str);
                return true;
            }
            return false;
        }

        bool RemoveTag(const std::string& tag) {
            EnsureSynchronized();
            GameplayTag gt = GameplayTagsManager::Get().RequestGameplayTag(tag);
            TagContainer.RemoveTag(gt);
            auto it = std::find(Tags.begin(), Tags.end(), tag);
            if (it != Tags.end()) {
                Tags.erase(it);
                return true;
            }
            return false;
        }

        bool RemoveTag(const GameplayTag& tag) {
            EnsureSynchronized();
            TagContainer.RemoveTag(tag);
            std::string str = tag.ToString();
            auto it = std::find(Tags.begin(), Tags.end(), str);
            if (it != Tags.end()) {
                Tags.erase(it);
                return true;
            }
            return false;
        }

        bool HasTag(const std::string& tag) const {
            EnsureSynchronized();
            GameplayTag gt = GameplayTagsManager::Get().RequestGameplayTag(tag);
            return TagContainer.HasTag(gt);
        }

        bool HasTag(const GameplayTag& tag) const {
            EnsureSynchronized();
            return TagContainer.HasTag(tag);
        }

        bool HasTagExact(const GameplayTag& tag) const {
            EnsureSynchronized();
            return TagContainer.HasTagExact(tag);
        }

        bool HasAny(const GameplayTagContainer& other) const {
            EnsureSynchronized();
            return TagContainer.HasAny(other);
        }

        bool HasAll(const GameplayTagContainer& other) const {
            EnsureSynchronized();
            return TagContainer.HasAll(other);
        }

        bool MatchesQuery(const GameplayTagQuery& query) const {
            EnsureSynchronized();
            return query.Matches(TagContainer);
        }

        GameplayTagComponent() = default;
        GameplayTagComponent(const GameplayTagComponent& other)
            : TagContainer(other.TagContainer), Tags(other.Tags) {}

        GameplayTagComponent& operator=(const GameplayTagComponent& other) {
            if (this != &other) {
                TagContainer = other.TagContainer;
                Tags = other.Tags;
            }
            return *this;
        }

        ENG_COMPONENT(GameplayTagComponent, 1,
            Reflect::MakeField("Tags", &GameplayTagComponent::Tags)
        )

    private:
        void EnsureSynchronized() const {
            if (TagContainer.IsEmpty() && !Tags.empty()) {
                const_cast<GameplayTagComponent*>(this)->SynchronizeFromTags();
            }
        }
    };

    // ────── 2. Attributes and Modifiers ──────

    struct AttributeModifier {
        enum class ModifierType {
            FlatAdd,
            PercentMultiply
        };

        ModifierType Type = ModifierType::FlatAdd;
        float Value = 0.0f;
        uint32_t SourceId = 0; // The ID of the GameplayEffectSpec that applied this modifier
    };

    struct AttributeValue {
        float BaseValue = 0.0f;
        float CurrentValue = 0.0f;
        std::vector<AttributeModifier> Modifiers;
    };

    struct AttributeSetComponent {
        std::unordered_map<std::string, AttributeValue> Attributes;
        std::unordered_map<std::string, AttributeAggregator> Aggregators;
        uint32_t Level = 1;

        void SetBaseValue(const std::string& type, float base) {
            auto& val = Attributes[type];
            val.BaseValue = base;
            auto it = Aggregators.find(type);
            if (it != Aggregators.end()) {
                it->second.ManualBaseValue = base;
            }
            Recalculate(type);
        }

        void SetLevel(uint32_t newLevel) {
            Level = std::max(1u, newLevel);
            for (const auto& [type, _] : Attributes) {
                Recalculate(type);
            }
        }

        void LevelUp() {
            SetLevel(Level + 1);
        }

        void BindCurve(const std::string& type, const std::string& curveName, std::shared_ptr<CurveTable> curveTable) {
            auto& agg = Aggregators[type];
            agg.AttributeName = type;
            agg.BindCurve(curveName, curveTable);
            Recalculate(type);
        }

        void SetClamp(const std::string& type, float minVal, float maxVal) {
            auto& agg = Aggregators[type];
            agg.AttributeName = type;
            agg.SetClamp(minVal, maxVal);
            Recalculate(type);
        }

        void SetDynamicMaxClamp(const std::string& type, const std::string& maxAttr, float minVal = 0.0f) {
            auto& agg = Aggregators[type];
            agg.AttributeName = type;
            agg.SetDynamicMaxClamp(maxAttr, minVal);
            Recalculate(type);
        }

        float GetCurrentValue(const std::string& type) const {
            auto it = Attributes.find(type);
            return (it != Attributes.end()) ? it->second.CurrentValue : 0.0f;
        }

        float GetBaseValue(const std::string& type) const {
            auto it = Attributes.find(type);
            return (it != Attributes.end()) ? it->second.BaseValue : 0.0f;
        }

        void AddModifier(const std::string& type, AttributeModifier::ModifierType modType, float val, uint32_t sourceId) {
            Attributes[type].Modifiers.push_back({ modType, val, sourceId });
            Recalculate(type);
        }

        void RemoveModifiersFromSource(uint32_t sourceId) {
            for (auto& [type, val] : Attributes) {
                val.Modifiers.erase(std::remove_if(val.Modifiers.begin(), val.Modifiers.end(), [sourceId](const AttributeModifier& m) {
                    return m.SourceId == sourceId;
                }), val.Modifiers.end());
                Recalculate(type);
            }
        }

        void Recalculate(const std::string& type) {
            auto& val = Attributes[type];
            auto it = Aggregators.find(type);
            if (it != Aggregators.end()) {
                val.BaseValue = it->second.EvaluateBase(Level);
                float dynamicMax = -1.0f;
                if (!it->second.DynamicMaxAttribute.empty()) {
                    dynamicMax = GetCurrentValue(it->second.DynamicMaxAttribute);
                }
                val.CurrentValue = it->second.CalculateCurrent(Level, val.Modifiers, dynamicMax);
            } else {
                float flatSum = 0.0f;
                float percentMult = 1.0f;
                for (const auto& mod : val.Modifiers) {
                    if (mod.Type == AttributeModifier::ModifierType::FlatAdd) {
                        flatSum += mod.Value;
                    } else if (mod.Type == AttributeModifier::ModifierType::PercentMultiply) {
                        percentMult += mod.Value;
                    }
                }
                val.CurrentValue = (val.BaseValue + flatSum) * percentMult;
            }
        }

        AttributeSetComponent() = default;
        AttributeSetComponent(const AttributeSetComponent&) = default;

        static constexpr const char* GetTypeName() { return "AttributeSetComponent"; }
        static constexpr uint32_t GetVersion() { return 1; }
        static constexpr auto GetFields() { return std::make_tuple(); }
    };

    // ────── 3. Gameplay Effects ──────

    struct GameplayEffectModifier {
        std::string Attribute = "Health";
        AttributeModifier::ModifierType Type = AttributeModifier::ModifierType::FlatAdd;
        float Value = 0.0f;
    };

    struct GameplayEffectSpec {
        uint32_t Id = 0;
        std::vector<GameplayEffectModifier> Modifiers;
        std::vector<std::string> GrantedTags;
        GameplayTagContainer GrantedTagContainer;
        
        // Gameplay Cues automatically executed / activated
        std::vector<GameplayTag> GameplayCues;
        GameplayCueParameters CueParameters;

        float Duration = 0.0f; // <= 0.0f means Infinite or Instant
        float Period = 0.0f;   // Periodic tick interval (<= 0.0f means no periodic ticking)
        
        TimerHandle DurationTimer;
        TimerHandle PeriodTimer;
    };

    class GameplayAbility {
    public:
        virtual ~GameplayAbility() {
            CancelAllTasks();
        }

        std::vector<std::string> AbilityTags;
        std::vector<std::string> CancelAbilitiesWithTag;
        std::vector<std::string> BlockAbilitiesWithTag;

        GameplayTagContainer AbilityTagContainer;
        GameplayTagContainer CancelAbilitiesWithTagContainer;
        GameplayTagContainer BlockAbilitiesWithTagContainer;

        GameplayEffectSpec CostEffect;
        GameplayEffectSpec CooldownEffect;

        std::vector<std::shared_ptr<AbilityTask>> ActiveTasks;

        void RegisterTask(std::shared_ptr<AbilityTask> task) {
            if (task) ActiveTasks.push_back(task);
        }

        void CancelAllTasks() {
            for (auto& task : ActiveTasks) {
                if (task && task->IsActive()) {
                    task->Cancel();
                }
            }
            ActiveTasks.clear();
        }

        void TickTasks(float dt) {
            for (auto& task : ActiveTasks) {
                if (task && task->IsActive()) {
                    task->Tick(dt);
                }
            }
            ActiveTasks.erase(std::remove_if(ActiveTasks.begin(), ActiveTasks.end(), [](const std::shared_ptr<AbilityTask>& t) {
                return !t || t->IsFinished();
            }), ActiveTasks.end());
        }

        virtual bool CanActivateAbility(Entity actor) const;
        virtual void ActivateAbility(Entity actor);
        virtual void CommitAbility(Entity actor);
        virtual void CancelAbility(Entity actor);

    protected:
        virtual void OnActivate(Entity actor) = 0;
        virtual void OnCancel(Entity actor) {}
    };

    struct AbilitySystemComponent {
        std::vector<GameplayEffectSpec> AppliedEffects;
        std::vector<std::shared_ptr<GameplayAbility>> GrantedAbilities;
        uint32_t NextEffectId = 1;

        AbilitySystemComponent() = default;
        AbilitySystemComponent(const AbilitySystemComponent&) = default;

        void GrantAbility(std::shared_ptr<GameplayAbility> ability) {
            GrantedAbilities.push_back(ability);
        }

        bool ActivateAbilityByTag(Entity actor, const std::string& tag);
        bool ActivateAbilityByTag(Entity actor, const GameplayTag& tag);

        static constexpr const char* GetTypeName() { return "AbilitySystemComponent"; }
        static constexpr uint32_t GetVersion() { return 1; }
        static constexpr auto GetFields() { return std::make_tuple(); }
    };

    // ────── 4. GAS Operations ──────

    inline void RemoveGameplayEffect(Entity target, uint32_t effectId) {
        if (!target.HasComponent<AbilitySystemComponent>() || !target.HasComponent<AttributeSetComponent>()) {
            return;
        }

        auto& asc = target.GetComponent<AbilitySystemComponent>();
        auto& attrs = target.GetComponent<AttributeSetComponent>();

        auto it = std::find_if(asc.AppliedEffects.begin(), asc.AppliedEffects.end(), [effectId](const GameplayEffectSpec& s) {
            return s.Id == effectId;
        });

        if (it != asc.AppliedEffects.end()) {
            auto& timerManager = target.GetScene()->GetTimerManager();
            if (it->DurationTimer) timerManager.ClearTimer(it->DurationTimer);
            if (it->PeriodTimer) timerManager.ClearTimer(it->PeriodTimer);

            attrs.RemoveModifiersFromSource(effectId);

            if (target.HasComponent<GameplayTagComponent>()) {
                auto& tags = target.GetComponent<GameplayTagComponent>();
                for (const auto& tag : it->GrantedTags) {
                    tags.RemoveTag(tag);
                }
                for (const auto& tag : it->GrantedTagContainer) {
                    tags.RemoveTag(tag);
                }
            }

            // Clean up duration/looping Gameplay Cues
            for (const auto& cueTag : it->GameplayCues) {
                GameplayCueParameters p = it->CueParameters;
                if (!p.Target) p.Target = target;
                GameplayCueManager::Get().RemoveGameplayCue(target, cueTag, p);
            }

            asc.AppliedEffects.erase(it);
        }
    }

    inline void ApplyGameplayEffect(Entity target, const GameplayEffectSpec& spec) {
        if (!target.HasComponent<AbilitySystemComponent>() || !target.HasComponent<AttributeSetComponent>()) {
            return;
        }

        auto& asc = target.GetComponent<AbilitySystemComponent>();
        auto& attrs = target.GetComponent<AttributeSetComponent>();

        GameplayEffectSpec activeSpec = spec;
        activeSpec.Id = asc.NextEffectId++;

        // Instant Effect (duration < 0.0f)
        if (spec.Duration < 0.0f) {
            for (const auto& mod : spec.Modifiers) {
                float currentBase = attrs.GetBaseValue(mod.Attribute);
                if (mod.Type == AttributeModifier::ModifierType::FlatAdd) {
                    attrs.SetBaseValue(mod.Attribute, currentBase + mod.Value);
                } else if (mod.Type == AttributeModifier::ModifierType::PercentMultiply) {
                    attrs.SetBaseValue(mod.Attribute, currentBase * (1.0f + mod.Value));
                }
            }

            // Automatic Gameplay Cue execution for instant effects
            for (const auto& cueTag : spec.GameplayCues) {
                GameplayCueParameters p = activeSpec.CueParameters;
                if (!p.Target) p.Target = target;
                GameplayCueManager::Get().ExecuteGameplayCue(target, cueTag, p);
            }
            return;
        }

        // Apply tags
        if (target.HasComponent<GameplayTagComponent>()) {
            auto& tags = target.GetComponent<GameplayTagComponent>();
            for (const auto& tag : spec.GrantedTags) {
                tags.AddTag(tag);
            }
            for (const auto& tag : spec.GrantedTagContainer) {
                tags.AddTag(tag);
            }
        }

        // Apply duration/looping Gameplay Cues (OnActive)
        for (const auto& cueTag : spec.GameplayCues) {
            GameplayCueParameters p = activeSpec.CueParameters;
            if (!p.Target) p.Target = target;
            GameplayCueManager::Get().AddGameplayCue(target, cueTag, p);
        }

        // Apply modifiers (only if NOT periodic!)
        if (spec.Period <= 0.0f) {
            for (const auto& mod : spec.Modifiers) {
                attrs.AddModifier(mod.Attribute, mod.Type, mod.Value, activeSpec.Id);
            }
        }

        // Periodic Ticking
        if (spec.Period > 0.0f) {
            auto& timerManager = target.GetScene()->GetTimerManager();
            activeSpec.PeriodTimer = timerManager.SetTimer(spec.Period, [target, activeSpec]() mutable {
                if (target && target.HasComponent<AttributeSetComponent>()) {
                    auto& attrs = target.GetComponent<AttributeSetComponent>();
                    for (const auto& mod : activeSpec.Modifiers) {
                        float currentBase = attrs.GetBaseValue(mod.Attribute);
                        if (mod.Type == AttributeModifier::ModifierType::FlatAdd) {
                            attrs.SetBaseValue(mod.Attribute, currentBase + mod.Value);
                        } else if (mod.Type == AttributeModifier::ModifierType::PercentMultiply) {
                            attrs.SetBaseValue(mod.Attribute, currentBase * (1.0f + mod.Value));
                        }
                    }

                    // Periodic Cue execution if any
                    for (const auto& cueTag : activeSpec.GameplayCues) {
                        GameplayCueParameters p = activeSpec.CueParameters;
                        if (!p.Target) p.Target = target;
                        GameplayCueManager::Get().ExecuteGameplayCue(target, cueTag, p);
                    }
                }
            }, true);
        }

        // Duration expiration
        if (spec.Duration > 0.0f) {
            auto& timerManager = target.GetScene()->GetTimerManager();
            activeSpec.DurationTimer = timerManager.SetTimer(spec.Duration, [target, effectId = activeSpec.Id]() mutable {
                RemoveGameplayEffect(target, effectId);
            });
        }

        asc.AppliedEffects.push_back(activeSpec);
    }

    inline bool GameplayAbility::CanActivateAbility(Entity actor) const {
        if (!actor.HasComponent<AbilitySystemComponent>() || !actor.HasComponent<AttributeSetComponent>()) {
            return false;
        }

        if (actor.HasComponent<GameplayTagComponent>()) {
            auto& tags = actor.GetComponent<GameplayTagComponent>();
            for (const auto& tag : BlockAbilitiesWithTag) {
                if (tags.HasTag(tag)) {
                    return false;
                }
            }
            if (!BlockAbilitiesWithTagContainer.IsEmpty() && tags.HasAny(BlockAbilitiesWithTagContainer)) {
                return false;
            }
        }

        auto& asc = actor.GetComponent<AbilitySystemComponent>();
        for (const auto& tag : CooldownEffect.GrantedTags) {
            if (actor.HasComponent<GameplayTagComponent>() && actor.GetComponent<GameplayTagComponent>().HasTag(tag)) {
                return false;
            }
        }
        if (actor.HasComponent<GameplayTagComponent>() && !CooldownEffect.GrantedTagContainer.IsEmpty() &&
            actor.GetComponent<GameplayTagComponent>().HasAny(CooldownEffect.GrantedTagContainer)) {
            return false;
        }

        auto& attrs = actor.GetComponent<AttributeSetComponent>();
        for (const auto& mod : CostEffect.Modifiers) {
            float currentVal = attrs.GetCurrentValue(mod.Attribute);
            if (mod.Value < 0.0f && currentVal < -mod.Value) {
                return false;
            }
        }

        return true;
    }

    inline void GameplayAbility::ActivateAbility(Entity actor) {
        if (!CanActivateAbility(actor)) return;

        CommitAbility(actor);
        OnActivate(actor);
    }

    inline void GameplayAbility::CommitAbility(Entity actor) {
        ApplyGameplayEffect(actor, CostEffect);
        ApplyGameplayEffect(actor, CooldownEffect);
    }

    inline void GameplayAbility::CancelAbility(Entity actor) {
        CancelAllTasks();
        OnCancel(actor);
    }

    inline bool AbilitySystemComponent::ActivateAbilityByTag(Entity actor, const std::string& tag) {
        GameplayTag gt = GameplayTagsManager::Get().RequestGameplayTag(tag);
        for (auto& ability : GrantedAbilities) {
            if (std::find(ability->AbilityTags.begin(), ability->AbilityTags.end(), tag) != ability->AbilityTags.end() ||
                ability->AbilityTagContainer.HasTag(gt)) {
                if (ability->CanActivateAbility(actor)) {
                    ability->ActivateAbility(actor);
                    return true;
                }
            }
        }
        return false;
    }

    inline bool AbilitySystemComponent::ActivateAbilityByTag(Entity actor, const GameplayTag& tag) {
        for (auto& ability : GrantedAbilities) {
            if (ability->AbilityTagContainer.HasTag(tag) ||
                std::find(ability->AbilityTags.begin(), ability->AbilityTags.end(), tag.ToString()) != ability->AbilityTags.end()) {
                if (ability->CanActivateAbility(actor)) {
                    ability->ActivateAbility(actor);
                    return true;
                }
            }
        }
        return false;
    }

}
