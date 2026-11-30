#pragma once
#include "Engivix/Core.h"
#include "Engivix/GameplayTags/GameplayTag.h"
#include <vector>
#include <string>
#include <initializer_list>
#include <algorithm>

namespace Engivix {

    /**
     * FGameplayTagContainer equivalent in Engivix.
     * Encapsulates a collection of GameplayTags, pre-caching expanded parent tags
     * to provide ultra-fast O(1) hierarchical matching (HasTag, HasAny, HasAll).
     */
    class ENGIVIX_API GameplayTagContainer {
    public:
        GameplayTagContainer() = default;
        GameplayTagContainer(const GameplayTag& singleTag);
        GameplayTagContainer(std::initializer_list<GameplayTag> tags);
        GameplayTagContainer(const std::vector<GameplayTag>& tags);

        // Mutators
        void AddTag(const GameplayTag& tagToAdd);
        void AddTagFast(const GameplayTag& tagToAdd);
        void AppendTags(const GameplayTagContainer& other);
        bool RemoveTag(const GameplayTag& tagToRemove);
        void RemoveTags(const GameplayTagContainer& other);
        void Reset();

        // Hierarchical queries (checks both explicit tags and all expanded parent tags)
        bool HasTag(const GameplayTag& tagToCheck) const;
        bool HasAny(const GameplayTagContainer& containerToCheck) const;
        bool HasAll(const GameplayTagContainer& containerToCheck) const;

        // Exact queries (only matches explicit tags in this container)
        bool HasTagExact(const GameplayTag& tagToCheck) const;
        bool HasAnyExact(const GameplayTagContainer& containerToCheck) const;
        bool HasAllExact(const GameplayTagContainer& containerToCheck) const;

        // Filtering
        GameplayTagContainer Filter(const GameplayTagContainer& otherContainer) const;
        GameplayTagContainer FilterExact(const GameplayTagContainer& otherContainer) const;

        // Accessors
        size_t Num() const { return m_ExplicitTags.size(); }
        bool IsEmpty() const { return m_ExplicitTags.empty(); }
        const std::vector<GameplayTag>& GetExplicitTags() const { return m_ExplicitTags; }
        const std::vector<GameplayTag>& GetParentTags() const { return m_ParentTags; }

        // Iteration
        auto begin() const { return m_ExplicitTags.begin(); }
        auto end() const { return m_ExplicitTags.end(); }

        std::string ToString() const;

        bool operator==(const GameplayTagContainer& other) const;
        bool operator!=(const GameplayTagContainer& other) const { return !(*this == other); }

    private:
        void RefreshParentTags();

        std::vector<GameplayTag> m_ExplicitTags;
        std::vector<GameplayTag> m_ParentTags; // Pre-computed parent expansion for O(1) matching
    };

    /**
     * FGameplayTagQuery equivalent in Engivix.
     * Evaluates composite boolean logic over a GameplayTagContainer:
     * - MatchAnyTags
     * - MatchAllTags
     * - MatchNoTags
     */
    enum class EGameplayTagQueryExprType {
        Undefined,
        MatchAnyTags,
        MatchAllTags,
        MatchNoTags
    };

    class ENGIVIX_API GameplayTagQuery {
    public:
        GameplayTagQuery() = default;

        static GameplayTagQuery MakeQuery_MatchAnyTags(const GameplayTagContainer& tags);
        static GameplayTagQuery MakeQuery_MatchAllTags(const GameplayTagContainer& tags);
        static GameplayTagQuery MakeQuery_MatchNoTags(const GameplayTagContainer& tags);

        bool Matches(const GameplayTagContainer& container) const;
        bool IsEmpty() const { return m_ExprType == EGameplayTagQueryExprType::Undefined; }

    private:
        EGameplayTagQueryExprType m_ExprType = EGameplayTagQueryExprType::Undefined;
        GameplayTagContainer m_Tags;
    };

} // namespace Engivix
