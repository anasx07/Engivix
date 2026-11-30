#pragma once
#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <cstdint>
#include <functional>

namespace Engivix {

    class GameplayTagsManager;
    class GameplayTagContainer;

    /**
     * FGameplayTag equivalent in Engivix.
     * Represents a single hierarchical gameplay tag (e.g. "Damage.Fire.Explosive", "State.Debuff.Stun").
     * Fast comparison, hashing, and hierarchical matching in O(1).
     */
    struct ENGIVIX_API GameplayTag {
    public:
        GameplayTag() : m_TagID(0) {}
        GameplayTag(uint64_t tagID, std::string tagName)
            : m_TagID(tagID), m_TagName(std::move(tagName)) {}

        static GameplayTag RequestGameplayTag(const std::string& tagName, bool errorIfNotFound = false);
        static bool IsValidGameplayTagString(const std::string& tagString);

        bool IsValid() const { return m_TagID != 0; }
        uint64_t GetTagID() const { return m_TagID; }
        const std::string& GetTagName() const { return m_TagName; }
        const std::string& ToString() const { return m_TagName; }

        /**
         * UE5 Hierarchical matching:
         * "A.B.C".MatchesTag("A.B") -> true
         * "A.B.C".MatchesTag("A")   -> true
         * "A".MatchesTag("A.B")     -> false
         */
        bool MatchesTag(const GameplayTag& other) const;
        bool MatchesTagExact(const GameplayTag& other) const { return m_TagID == other.m_TagID; }
        bool MatchesAny(const GameplayTagContainer& container) const;

        /**
         * Returns direct parent tag.
         * e.g. "Weapon.Ranged.Pistol" -> "Weapon.Ranged"
         * Returns empty tag if this is a root tag or invalid.
         */
        GameplayTag RequestDirectParent() const;

        bool operator==(const GameplayTag& other) const { return m_TagID == other.m_TagID; }
        bool operator!=(const GameplayTag& other) const { return m_TagID != other.m_TagID; }
        bool operator<(const GameplayTag& other) const { return m_TagID < other.m_TagID; }

        static const GameplayTag EmptyTag;

    private:
        uint64_t m_TagID = 0;
        std::string m_TagName;
    };

} // namespace Engivix

namespace std {
    template<>
    struct hash<Engivix::GameplayTag> {
        size_t operator()(const Engivix::GameplayTag& tag) const noexcept {
            return static_cast<size_t>(tag.GetTagID());
        }
    };
}
