#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include <vector>
#include <memory>
#include <algorithm>
#include <concepts>
#include <mutex>
#include <nlohmann/json.hpp>
#include "GraphNode.h"
#include "GraphLink.h"

namespace Engivix::UI {

class Graph : public RefCounted {
public:
    Graph() = default;
    ~Graph() = default;

    std::recursive_mutex& getMutex() const { return m_Mutex; }

    void clear() {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        m_links.clear();
        m_nodes.clear();
        notifyStructureChanged();
    }
    
    // Nodes
    GraphNode* addNode(Ref<GraphNode> node) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (node) {
            m_nodes.push_back(node);
            notifyStructureChanged();
            return node.get();
        }
        return nullptr;
    }
    
    void removeNode(GraphNode* node) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (!node) return;
        
        // First remove all links connected to this node
        auto itLinks = m_links.begin();
        while (itLinks != m_links.end()) {
            auto& link = *itLinks;
            if (link->startPin->node == node || link->endPin->node == node) {
                // Disconnect pins
                if (link->startPin) {
                    auto& pl = link->startPin->links;
                    pl.erase(std::remove(pl.begin(), pl.end(), link), pl.end());
                }
                if (link->endPin) {
                    auto& pl = link->endPin->links;
                    pl.erase(std::remove(pl.begin(), pl.end(), link), pl.end());
                }
                itLinks = m_links.erase(itLinks);
            } else {
                ++itLinks;
            }
        }
        
        // Remove node
        auto it = std::remove_if(m_nodes.begin(), m_nodes.end(), 
            [node](const auto& n) { return n.get() == node; });
        m_nodes.erase(it, m_nodes.end());
        notifyStructureChanged();
    }
    
    // Links
    GraphLink* addLink(Ref<GraphLink> link) {
        if (!link) return nullptr;
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        for (const auto& l : m_links) {
            if (l == link) return link.get();
        }
        m_links.push_back(link);
        notifyStructureChanged();
        return link.get();
    }

    GraphLink* addLink(GraphPin* start, GraphPin* end) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (!start || !end || start == end) return nullptr;
        if (start->node == end->node) return nullptr; // No self connections
        if (start->direction == end->direction) return nullptr; // Must be Input <-> Output
        
        // Ensure start is output, end is input
        if (start->direction == PinDirection::Input) std::swap(start, end);

        // Check type compatibility
        if (!GraphPin::arePinsCompatible(start, end)) return nullptr;
        
        // Check if already exists
        for (const auto& link : m_links) {
            if (link->startPin == start && link->endPin == end) return link.get();
        }
        
        auto link = CreateRef<GraphLink>();
        link->id = "link_" + start->id + "_" + end->id;
        link->startPin = start;
        link->endPin = end;
        link->color = GraphPin::getTypeColor(start->type);
        
        m_links.push_back(link);
        
        start->links.push_back(link);
        end->links.push_back(link);
        
        notifyStructureChanged();
        return link.get();
    }
    
    void removeLink(GraphLink* link) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (!link) return;
        
        auto sharedLink = link->shared_from_this();
        if (link->startPin) {
            auto& pl = link->startPin->links;
            pl.erase(std::remove(pl.begin(), pl.end(), sharedLink), pl.end());
        }
        if (link->endPin) {
            auto& pl = link->endPin->links;
            pl.erase(std::remove(pl.begin(), pl.end(), sharedLink), pl.end());
        }
        
        auto it = std::remove_if(m_links.begin(), m_links.end(),
            [link](const auto& l) { return l.get() == link; });
        m_links.erase(it, m_links.end());
        notifyStructureChanged();
    }
    
    void disconnectPin(GraphPin* pin) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        if (!pin) return;
        
        // Make a copy of links because removeLink modifies the pin's link list
        std::vector<GraphLink*> linksToRemove;
        for (auto& link : pin->links) {
            linksToRemove.push_back(link.get());
        }
        
        for (auto* link : linksToRemove) {
            removeLink(link);
        }
        notifyStructureChanged();
    }
    
    // Lookup utilities
    [[nodiscard]] GraphNode* findNodeById(std::string_view id) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        for (const auto& n : m_nodes) if (n->id == id) return n.get();
        return nullptr;
    }

    [[nodiscard]] GraphLink* findLinkById(std::string_view id) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        for (const auto& l : m_links) if (l->id == id) return l.get();
        return nullptr;
    }

    [[nodiscard]] GraphPin* findPinById(std::string_view id) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        std::string idStr(id);
        for (const auto& n : m_nodes) {
            if (auto* pin = n->findPin(idStr)) return pin;
        }

        // Fallback: If id is formatted as <nodeId>_in_<index> or <nodeId>_out_<index>
        auto inPos = idStr.rfind("_in_");
        auto outPos = idStr.rfind("_out_");
        if (inPos != std::string::npos) {
            std::string nodeId = idStr.substr(0, inPos);
            for (const auto& n : m_nodes) {
                if (n->id == nodeId) {
                    try {
                        size_t idx = std::stoul(idStr.substr(inPos + 4));
                        if (idx < n->inputPins.size()) return n->inputPins[idx].get();
                    } catch (...) {}
                    break;
                }
            }
        } else if (outPos != std::string::npos) {
            std::string nodeId = idStr.substr(0, outPos);
            for (const auto& n : m_nodes) {
                if (n->id == nodeId) {
                    try {
                        size_t idx = std::stoul(idStr.substr(outPos + 5));
                        if (idx < n->outputPins.size()) return n->outputPins[idx].get();
                    } catch (...) {}
                    break;
                }
            }
        }

        return nullptr;
    }

    // Accessors
    [[nodiscard]] const std::vector<Ref<GraphNode>>& getNodes() const { return m_nodes; }
    [[nodiscard]] const std::vector<Ref<GraphLink>>& getLinks() const { return m_links; }
    
    [[nodiscard]] std::size_t getNodeCount() const noexcept { return m_nodes.size(); }
    [[nodiscard]] std::size_t getLinkCount() const noexcept { return m_links.size(); }

    // Iteration
    template<std::invocable<const GraphNode&> Fn>
    void forEachNode(Fn&& fn) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        for (const auto& n : m_nodes) fn(*n);
    }

    template<std::invocable<const GraphLink&> Fn>
    void forEachLink(Fn&& fn) const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        for (const auto& l : m_links) fn(*l);
    }
    
    nlohmann::json toJson() const {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        nlohmann::json j;
        j["nodes"] = nlohmann::json::array();
        for (const auto& node : m_nodes) {
            j["nodes"].push_back(node->toJson());
        }
        j["links"] = nlohmann::json::array();
        for (const auto& link : m_links) {
            j["links"].push_back(link->toJson());
        }
        return j;
    }

    using FOnStructureChanged = std::function<void()>;
    void setOnStructureChanged(FOnStructureChanged cb) { m_onStructureChanged = cb; }
    void notifyStructureChanged() { if (m_onStructureChanged) m_onStructureChanged(); }

    std::vector<Ref<GraphNode>> m_nodes;
    std::vector<Ref<GraphLink>> m_links;
    mutable std::recursive_mutex m_Mutex;
    FOnStructureChanged m_onStructureChanged;
};

} // namespace Engivix::UI
