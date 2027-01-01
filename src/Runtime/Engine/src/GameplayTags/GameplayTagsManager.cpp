#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include "Engivix/Core/Log.h"
#include <sstream>
#include <string_view>

namespace Engivix {

    const GameplayTag GameplayTag::EmptyTag{};

    // ─────────────────────────────────────────────────────────────────────────────
    // GameplayTag Implementation
    // ─────────────────────────────────────────────────────────────────────────────

    GameplayTag GameplayTag::RequestGameplayTag(const std::string& tagName, bool errorIfNotFound) {
        return GameplayTagsManager::Get().RequestGameplayTag(tagName, errorIfNotFound);
    }

    bool GameplayTag::IsValidGameplayTagString(const std::string& tagString) {
        return GameplayTagsManager::Get().ValidateTagString(tagString);
    }

    bool GameplayTag::MatchesTag(const GameplayTag& other) const {
        if (!IsValid() || !other.IsValid()) return false;
        if (m_TagID == other.m_TagID) return true;

        auto node = GameplayTagsManager::Get().FindTagNode(*this);
        if (node) {
            for (const auto& parentTag : node->ParentChain) {
                if (parentTag.m_TagID == other.m_TagID) {
                    return true;
                }
            }
        }
        return false;
    }

    bool GameplayTag::MatchesAny(const GameplayTagContainer& container) const {
        return container.HasTag(*this);
    }

    GameplayTag GameplayTag::RequestDirectParent() const {
        auto node = GameplayTagsManager::Get().FindTagNode(*this);
        if (node) {
            auto parent = node->ParentNode.lock();
            if (parent) {
                return parent->Tag;
            }
        }
        return GameplayTag::EmptyTag;
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // GameplayTagContainer Implementation
    // ─────────────────────────────────────────────────────────────────────────────

    GameplayTagContainer::GameplayTagContainer(const GameplayTag& singleTag) {
        AddTag(singleTag);
    }

    GameplayTagContainer::GameplayTagContainer(std::initializer_list<GameplayTag> tags) {
        for (const auto& tag : tags) {
            if (tag.IsValid() && std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tag) == m_ExplicitTags.end()) {
                m_ExplicitTags.push_back(tag);
            }
        }
        RefreshParentTags();
    }

    GameplayTagContainer::GameplayTagContainer(const std::vector<GameplayTag>& tags) {
        for (const auto& tag : tags) {
            if (tag.IsValid() && std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tag) == m_ExplicitTags.end()) {
                m_ExplicitTags.push_back(tag);
            }
        }
        RefreshParentTags();
    }

    void GameplayTagContainer::AddTag(const GameplayTag& tagToAdd) {
        if (!tagToAdd.IsValid()) return;
        if (std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tagToAdd) == m_ExplicitTags.end()) {
            m_ExplicitTags.push_back(tagToAdd);
            RefreshParentTags();
        }
    }

    void GameplayTagContainer::AddTagFast(const GameplayTag& tagToAdd) {
        AddTag(tagToAdd);
    }

    void GameplayTagContainer::AppendTags(const GameplayTagContainer& other) {
        bool changed = false;
        for (const auto& tag : other.m_ExplicitTags) {
            if (std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tag) == m_ExplicitTags.end()) {
                m_ExplicitTags.push_back(tag);
                changed = true;
            }
        }
        if (changed) {
            RefreshParentTags();
        }
    }

    bool GameplayTagContainer::RemoveTag(const GameplayTag& tagToRemove) {
        auto it = std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tagToRemove);
        if (it != m_ExplicitTags.end()) {
            m_ExplicitTags.erase(it);
            RefreshParentTags();
            return true;
        }
        return false;
    }

    void GameplayTagContainer::RemoveTags(const GameplayTagContainer& other) {
        bool changed = false;
        for (const auto& tag : other.m_ExplicitTags) {
            auto it = std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tag);
            if (it != m_ExplicitTags.end()) {
                m_ExplicitTags.erase(it);
                changed = true;
            }
        }
        if (changed) {
            RefreshParentTags();
        }
    }

    void GameplayTagContainer::Reset() {
        m_ExplicitTags.clear();
        m_ParentTags.clear();
    }

    bool GameplayTagContainer::HasTag(const GameplayTag& tagToCheck) const {
        if (!tagToCheck.IsValid()) return false;

        // Check explicit tags
        if (std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tagToCheck) != m_ExplicitTags.end()) {
            return true;
        }

        // Check expanded parent tags
        return std::find(m_ParentTags.begin(), m_ParentTags.end(), tagToCheck) != m_ParentTags.end();
    }

    bool GameplayTagContainer::HasTagExact(const GameplayTag& tagToCheck) const {
        if (!tagToCheck.IsValid()) return false;
        return std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), tagToCheck) != m_ExplicitTags.end();
    }

    bool GameplayTagContainer::HasAny(const GameplayTagContainer& containerToCheck) const {
        for (const auto& tag : containerToCheck.m_ExplicitTags) {
            if (HasTag(tag)) {
                return true;
            }
        }
        return false;
    }

    bool GameplayTagContainer::HasAnyExact(const GameplayTagContainer& containerToCheck) const {
        for (const auto& tag : containerToCheck.m_ExplicitTags) {
            if (HasTagExact(tag)) {
                return true;
            }
        }
        return false;
    }

    bool GameplayTagContainer::HasAll(const GameplayTagContainer& containerToCheck) const {
        for (const auto& tag : containerToCheck.m_ExplicitTags) {
            if (!HasTag(tag)) {
                return false;
            }
        }
        return true;
    }

    bool GameplayTagContainer::HasAllExact(const GameplayTagContainer& containerToCheck) const {
        for (const auto& tag : containerToCheck.m_ExplicitTags) {
            if (!HasTagExact(tag)) {
                return false;
            }
        }
        return true;
    }

    GameplayTagContainer GameplayTagContainer::Filter(const GameplayTagContainer& otherContainer) const {
        GameplayTagContainer result;
        for (const auto& tag : m_ExplicitTags) {
            if (otherContainer.HasTag(tag)) {
                result.AddTag(tag);
            }
        }
        return result;
    }

    GameplayTagContainer GameplayTagContainer::FilterExact(const GameplayTagContainer& otherContainer) const {
        GameplayTagContainer result;
        for (const auto& tag : m_ExplicitTags) {
            if (otherContainer.HasTagExact(tag)) {
                result.AddTag(tag);
            }
        }
        return result;
    }

    std::string GameplayTagContainer::ToString() const {
        std::string result;
        for (size_t i = 0; i < m_ExplicitTags.size(); i++) {
            if (i > 0) result += ", ";
            result += m_ExplicitTags[i].ToString();
        }
        return result;
    }

    bool GameplayTagContainer::operator==(const GameplayTagContainer& other) const {
        if (m_ExplicitTags.size() != other.m_ExplicitTags.size()) return false;
        for (const auto& tag : m_ExplicitTags) {
            if (!other.HasTagExact(tag)) return false;
        }
        return true;
    }

    void GameplayTagContainer::RefreshParentTags() {
        m_ParentTags.clear();
        for (const auto& tag : m_ExplicitTags) {
            auto node = GameplayTagsManager::Get().FindTagNode(tag);
            if (node) {
                for (const auto& parent : node->ParentChain) {
                    if (std::find(m_ParentTags.begin(), m_ParentTags.end(), parent) == m_ParentTags.end() &&
                        std::find(m_ExplicitTags.begin(), m_ExplicitTags.end(), parent) == m_ExplicitTags.end()) {
                        m_ParentTags.push_back(parent);
                    }
                }
            }
        }
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // GameplayTagQuery Implementation
    // ─────────────────────────────────────────────────────────────────────────────

    GameplayTagQuery GameplayTagQuery::MakeQuery_MatchAnyTags(const GameplayTagContainer& tags) {
        GameplayTagQuery q;
        q.m_ExprType = EGameplayTagQueryExprType::MatchAnyTags;
        q.m_Tags = tags;
        return q;
    }

    GameplayTagQuery GameplayTagQuery::MakeQuery_MatchAllTags(const GameplayTagContainer& tags) {
        GameplayTagQuery q;
        q.m_ExprType = EGameplayTagQueryExprType::MatchAllTags;
        q.m_Tags = tags;
        return q;
    }

    GameplayTagQuery GameplayTagQuery::MakeQuery_MatchNoTags(const GameplayTagContainer& tags) {
        GameplayTagQuery q;
        q.m_ExprType = EGameplayTagQueryExprType::MatchNoTags;
        q.m_Tags = tags;
        return q;
    }

    bool GameplayTagQuery::Matches(const GameplayTagContainer& container) const {
        switch (m_ExprType) {
            case EGameplayTagQueryExprType::MatchAnyTags:
                return container.HasAny(m_Tags);
            case EGameplayTagQueryExprType::MatchAllTags:
                return container.HasAll(m_Tags);
            case EGameplayTagQueryExprType::MatchNoTags:
                return !container.HasAny(m_Tags);
            case EGameplayTagQueryExprType::Undefined:
            default:
                return true;
        }
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // GameplayTagsManager Implementation
    // ─────────────────────────────────────────────────────────────────────────────

    GameplayTagsManager& GameplayTagsManager::Get() {
        static GameplayTagsManager s_Instance;
        return s_Instance;
    }

    GameplayTagsManager::GameplayTagsManager() {
    }

    uint64_t GameplayTagsManager::HashTagName(const std::string& name) const {
        // FNV-1a 64-bit hash
        uint64_t hash = 14695981039346656037ull;
        for (char c : name) {
            hash ^= static_cast<uint64_t>(c);
            hash *= 1099511628211ull;
        }
        return hash;
    }

    bool GameplayTagsManager::ValidateTagString(const std::string& tagString, std::string* outError) const {
        if (tagString.empty()) {
            if (outError) *outError = "Tag string cannot be empty";
            return false;
        }

        if (tagString.front() == '.' || tagString.back() == '.') {
            if (outError) *outError = "Tag cannot begin or end with a period";
            return false;
        }

        std::string_view view(tagString);
        size_t pos = 0;
        while (pos <= view.size()) {
            const size_t dot = view.find('.', pos);
            const std::string_view token = (dot == std::string_view::npos) ? view.substr(pos) : view.substr(pos, dot - pos);
            if (token.empty()) {
                if (outError) *outError = "Tag segment cannot be empty";
                return false;
            }
            for (char c : token) {
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
                    if (outError) *outError = std::string("Invalid character in tag segment: '") + c + "'";
                    return false;
                }
            }
            if (dot == std::string_view::npos) break;
            pos = dot + 1;
        }
        return true;
    }

    GameplayTag GameplayTagsManager::RequestGameplayTag(const std::string& tagName, bool errorIfNotFound) {
        if (tagName.empty()) {
            return GameplayTag::EmptyTag;
        }

        std::lock_guard<std::recursive_mutex> lock(m_Mutex);

        auto it = m_NodesByName.find(tagName);
        if (it != m_NodesByName.end()) {
            return it->second->Tag;
        }

        if (errorIfNotFound) {
            ENG_CORE_ERROR("GameplayTagsManager: Requested tag '{0}' was not found in dictionary!", tagName);
            return GameplayTag::EmptyTag;
        }

        std::string err;
        if (!ValidateTagString(tagName, &err)) {
            ENG_CORE_ERROR("GameplayTagsManager: Invalid tag format '{0}': {1}", tagName, err);
            return GameplayTag::EmptyTag;
        }

        auto leafNode = InsertTagNode(tagName);
        OnTagTreeChanged.Broadcast();
        return leafNode->Tag;
    }

    GameplayTag GameplayTagsManager::AddNativeGameplayTag(const std::string& tagName, const std::string& /*devComment*/) {
        return RequestGameplayTag(tagName, false);
    }

    std::shared_ptr<GameplayTagNode> GameplayTagsManager::InsertTagNode(const std::string& tagName) {
        std::stringstream ss(tagName);
        std::string segment;
        std::string accumulatedPath;
        std::shared_ptr<GameplayTagNode> parentNode = nullptr;

        while (std::getline(ss, segment, '.')) {
            if (!accumulatedPath.empty()) {
                accumulatedPath += ".";
            }
            accumulatedPath += segment;

            auto it = m_NodesByName.find(accumulatedPath);
            if (it != m_NodesByName.end()) {
                parentNode = it->second;
            } else {
                auto newNode = std::make_shared<GameplayTagNode>();
                newNode->SimpleTagName = segment;
                newNode->CompleteTagName = accumulatedPath;
                newNode->Tag = GameplayTag(HashTagName(accumulatedPath), accumulatedPath);
                newNode->ParentNode = parentNode;

                if (parentNode) {
                    parentNode->ChildNodes.push_back(newNode);
                    newNode->ParentChain = parentNode->ParentChain;
                    newNode->ParentChain.push_back(parentNode->Tag);
                } else {
                    m_RootNodes.push_back(newNode);
                }

                m_NodesByName[accumulatedPath] = newNode;
                m_NodesByID[newNode->Tag.GetTagID()] = newNode;
                parentNode = newNode;
            }
        }

        return parentNode;
    }

    std::shared_ptr<GameplayTagNode> GameplayTagsManager::FindTagNode(const GameplayTag& tag) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        auto it = m_NodesByID.find(tag.GetTagID());
        return (it != m_NodesByID.end()) ? it->second : nullptr;
    }

    std::shared_ptr<GameplayTagNode> GameplayTagsManager::FindTagNode(const std::string& tagName) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        auto it = m_NodesByName.find(tagName);
        return (it != m_NodesByName.end()) ? it->second : nullptr;
    }

    void GameplayTagsManager::GetAllTags(std::vector<GameplayTag>& outTags) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        outTags.clear();
        outTags.reserve(m_NodesByID.size());
        for (const auto& [id, node] : m_NodesByID) {
            outTags.push_back(node->Tag);
        }
    }

    void GameplayTagsManager::RequestAllChildren(const GameplayTag& parentTag, GameplayTagContainer& outContainer) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        auto parentNode = FindTagNode(parentTag);
        if (!parentNode) return;

        std::function<void(const std::shared_ptr<GameplayTagNode>&)> gather = [&](const std::shared_ptr<GameplayTagNode>& node) {
            outContainer.AddTag(node->Tag);
            for (const auto& child : node->ChildNodes) {
                gather(child);
            }
        };

        for (const auto& child : parentNode->ChildNodes) {
            gather(child);
        }
    }

} // namespace Engivix
