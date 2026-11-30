#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Delegates.h"
#include "Engivix/GameplayTags/GameplayTag.h"
#include "Engivix/GameplayTags/GameplayTagContainer.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <mutex>

namespace Engivix {

    /**
     * Tree node for a gameplay tag within the hierarchical dictionary.
     */
    struct ENGIVIX_API GameplayTagNode {
        std::string SimpleTagName;   // e.g. "Stun"
        std::string CompleteTagName; // e.g. "Character.State.Debuff.Stun"
        GameplayTag Tag;
        std::weak_ptr<GameplayTagNode> ParentNode;
        std::vector<std::shared_ptr<GameplayTagNode>> ChildNodes;
        std::vector<GameplayTag> ParentChain; // All parent tags up to root
    };

    /**
     * UGameplayTagsManager equivalent in Engivix.
     * Central repository and tree manager for all hierarchical gameplay tags.
     */
    class ENGIVIX_API GameplayTagsManager {
    public:
        static GameplayTagsManager& Get();

        /**
         * Requests or registers a tag from a string ("A.B.C").
         * Automatically builds and registers parent nodes ("A.B", "A").
         */
        GameplayTag RequestGameplayTag(const std::string& tagName, bool errorIfNotFound = false);

        /**
         * Registers a native C++ gameplay tag with optional developer comment.
         */
        GameplayTag AddNativeGameplayTag(const std::string& tagName, const std::string& devComment = "");

        /**
         * Validates syntax of a tag string. Must be period-delimited alphanumeric tokens.
         */
        bool ValidateTagString(const std::string& tagString, std::string* outError = nullptr) const;

        std::shared_ptr<GameplayTagNode> FindTagNode(const GameplayTag& tag) const;
        std::shared_ptr<GameplayTagNode> FindTagNode(const std::string& tagName) const;

        void GetAllTags(std::vector<GameplayTag>& outTags) const;
        void RequestAllChildren(const GameplayTag& parentTag, GameplayTagContainer& outContainer) const;

        DECLARE_MULTICAST_DELEGATE(FOnGameplayTagTreeChanged);
        FOnGameplayTagTreeChanged OnTagTreeChanged;

    private:
        GameplayTagsManager();
        ~GameplayTagsManager() = default;

        GameplayTagsManager(const GameplayTagsManager&) = delete;
        GameplayTagsManager& operator=(const GameplayTagsManager&) = delete;

        uint64_t HashTagName(const std::string& name) const;
        std::shared_ptr<GameplayTagNode> InsertTagNode(const std::string& tagName);

        mutable std::recursive_mutex m_Mutex;
        std::unordered_map<uint64_t, std::shared_ptr<GameplayTagNode>> m_NodesByID;
        std::unordered_map<std::string, std::shared_ptr<GameplayTagNode>> m_NodesByName;
        std::vector<std::shared_ptr<GameplayTagNode>> m_RootNodes;
    };

} // namespace Engivix
