#pragma once

#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include <glm/glm.hpp>
#include <vector>
#include <map>
#include <memory>
#include <string>

namespace Engivix::UI {

//-----------------------------------------------------------------------------
// MoveNodesCommand - Handle translation of one or more nodes
//-----------------------------------------------------------------------------
class MoveNodesCommand : public Engivix::ICommand {
public:
    struct NodeMove {
        std::string nodeId;
        glm::vec2 oldPos;
        glm::vec2 newPos;
    };

    MoveNodesCommand(Graph* graph, const std::vector<NodeMove>& moves) 
        : m_pGraph(graph), m_moves(moves) {}

    virtual void Execute() override {
        if (!m_pGraph) return;
        for (auto& move : m_moves) {
            if (auto* node = m_pGraph->findNodeById(move.nodeId)) {
                node->position = move.newPos;
            }
        }
    }

    virtual void Undo() override {
        if (!m_pGraph) return;
        for (auto& move : m_moves) {
            if (auto* node = m_pGraph->findNodeById(move.nodeId)) {
                node->position = move.oldPos;
            }
        }
    }

    virtual std::string GetDescription() const override {
        return m_moves.size() == 1 ? "Move Node" : "Move Nodes";
    }

    virtual bool CanMergeWith(const Engivix::ICommand& other) const override {
        const MoveNodesCommand* moveCmd = dynamic_cast<const MoveNodesCommand*>(&other);
        if (!moveCmd || !m_pGraph || moveCmd->m_pGraph != m_pGraph) return false;
        if (moveCmd->m_moves.size() != m_moves.size()) return false;
        
        for (size_t i = 0; i < m_moves.size(); ++i) {
            if (m_moves[i].nodeId != moveCmd->m_moves[i].nodeId) return false;
        }
        return true;
    }

    virtual void MergeWith(const Engivix::ICommand& other) override {
        const MoveNodesCommand* moveCmd = dynamic_cast<const MoveNodesCommand*>(&other);
        if (moveCmd) {
            for (size_t i = 0; i < m_moves.size(); ++i) {
                m_moves[i].newPos = moveCmd->m_moves[i].newPos;
            }
        }
    }

private:
    Graph* m_pGraph;
    std::vector<NodeMove> m_moves;
};

//-----------------------------------------------------------------------------
// ConnectPinsCommand - Handle creating or breaking links
//-----------------------------------------------------------------------------
class ConnectPinsCommand : public Engivix::ICommand {
public:
    ConnectPinsCommand(Graph* graph, GraphPin* start, GraphPin* end, bool bCreate)
        : m_pGraph(graph), m_startId(start ? start->id : ""), m_endId(end ? end->id : ""), m_bCreate(bCreate) {}

    virtual void Execute() override {
        if (!m_pGraph) return;
        auto* start = m_pGraph->findPinById(m_startId);
        auto* end = m_pGraph->findPinById(m_endId);
        if (!start || !end) return;

        if (m_bCreate) {
            m_pGraph->addLink(start, end);
        } else {
            for (auto& l : m_pGraph->getLinks()) {
                if (l->startPin == start && l->endPin == end) {
                    m_pGraph->removeLink(l.get());
                    break;
                }
            }
        }
    }

    virtual void Undo() override {
        if (!m_pGraph) return;
        auto* start = m_pGraph->findPinById(m_startId);
        auto* end = m_pGraph->findPinById(m_endId);
        if (!start || !end) return;

        if (m_bCreate) {
            // Re-find the link that was created to remove it
            for (auto& l : m_pGraph->getLinks()) {
                if (l->startPin == start && l->endPin == end) {
                    m_pGraph->removeLink(l.get());
                    break;
                }
            }
        } else {
            m_pGraph->addLink(start, end);
        }
    }

    virtual std::string GetDescription() const override {
        return m_bCreate ? "Connect Pins" : "Break Link";
    }

private:
    Graph* m_pGraph;
    std::string m_startId;
    std::string m_endId;
    bool m_bCreate;
};

//-----------------------------------------------------------------------------
// DisconnectPinCommand - Handle breaking all links connected to a pin
//-----------------------------------------------------------------------------
class DisconnectPinCommand : public Engivix::ICommand {
public:
    DisconnectPinCommand(Graph* graph, GraphPin* pin)
        : m_pGraph(graph), m_pinId(pin ? pin->id : "") {
        if (!m_pGraph || !pin) return;
        
        // Backup all links connected to this pin
        for (const auto& link : pin->links) {
            if (link) {
                m_removedLinks.push_back({link->startPin->id, link->endPin->id});
            }
        }
    }

    virtual void Execute() override {
        if (!m_pGraph) return;
        auto* pin = m_pGraph->findPinById(m_pinId);
        if (pin) {
            m_pGraph->disconnectPin(pin);
        }
    }

    virtual void Undo() override {
        if (!m_pGraph) return;
        for (const auto& linkData : m_removedLinks) {
            auto* start = m_pGraph->findPinById(linkData.startId);
            auto* end = m_pGraph->findPinById(linkData.endId);
            if (start && end) {
                m_pGraph->addLink(start, end);
            }
        }
    }

    virtual std::string GetDescription() const override {
        return "Disconnect Pin";
    }

private:
    struct LinkData {
        std::string startId;
        std::string endId;
    };
    Graph* m_pGraph;
    std::string m_pinId;
    std::vector<LinkData> m_removedLinks;
};

//-----------------------------------------------------------------------------
// DeleteNodesCommand - Handle deletion of multiple nodes and their links
//-----------------------------------------------------------------------------
class DeleteNodesCommand : public Engivix::ICommand {
public:
    struct LinkBackup {
        std::string startPinId;
        std::string endPinId;
    };

    DeleteNodesCommand(Graph* graph, const std::vector<GraphNode*>& nodes)
        : m_pGraph(graph) {
        if (!m_pGraph) return;
        
        for (auto* n : nodes) {
            if (n) m_nodeIds.push_back(n->id);
        }

        for (auto& link : m_pGraph->getLinks()) {
            bool connected = false;
            for (const auto& id : m_nodeIds) {
                if (link->startPin->node->id == id || link->endPin->node->id == id) {
                    connected = true;
                    break;
                }
            }
            if (connected) m_links.push_back({link->startPin->id, link->endPin->id});
        }
    }

    virtual void Execute() override {
        if (!m_pGraph) return;
        
        // Ensure we have backups before removing
        if (m_nodeBackups.empty()) {
            for (const auto& id : m_nodeIds) {
                if (auto* n = m_pGraph->findNodeById(id)) {
                    // Find the shared_ptr in the graph
                    for (auto& sn : m_pGraph->getNodes()) {
                        if (sn.get() == n) {
                            m_nodeBackups.push_back(sn);
                            break;
                        }
                    }
                }
            }
        }

        for (const auto& id : m_nodeIds) {
            if (auto* n = m_pGraph->findNodeById(id)) {
                m_pGraph->removeNode(n);
            }
        }
    }

    virtual void Undo() override {
        if (!m_pGraph) return;
        for (auto& sn : m_nodeBackups) {
            m_pGraph->addNode(sn);
        }
        for (auto& lb : m_links) {
            auto* start = m_pGraph->findPinById(lb.startPinId);
            auto* end = m_pGraph->findPinById(lb.endPinId);
            if (start && end) {
                m_pGraph->addLink(start, end);
            }
        }
    }

    virtual std::string GetDescription() const override {
        return m_nodeIds.size() == 1 ? "Delete Node" : "Delete Nodes";
    }

private:
    Graph* m_pGraph;
    std::vector<std::string> m_nodeIds;
    std::vector<Ref<GraphNode>> m_nodeBackups;
    std::vector<LinkBackup> m_links;
};

//-----------------------------------------------------------------------------
// CreateNodeCommand - Handle creation of a new node
//-----------------------------------------------------------------------------
class CreateNodeCommand : public Engivix::ICommand {
public:
    CreateNodeCommand(Graph* graph, Ref<GraphNode> node)
        : m_pGraph(graph), m_node(node) {}

    virtual void Execute() override {
        if (m_pGraph && m_node) m_pGraph->addNode(m_node);
    }

    virtual void Undo() override {
        if (m_pGraph && m_node) m_pGraph->removeNode(m_node.get());
    }

    virtual std::string GetDescription() const override {
        return "Create Node";
    }

private:
    Graph* m_pGraph;
    Ref<GraphNode> m_node;
};

//-----------------------------------------------------------------------------
// CreateRerouteNodeCommand - Handle creation and connection split of a reroute node
//-----------------------------------------------------------------------------
class CreateRerouteNodeCommand : public Engivix::ICommand {
public:
    CreateRerouteNodeCommand(Graph* graph, const std::string& nodeId, const glm::vec2& position, PinType pinType, const std::string& startPinId, const std::string& endPinId)
        : m_pGraph(graph), m_nodeId(nodeId), m_position(position), m_pinType(pinType), m_startPinId(startPinId), m_endPinId(endPinId) {}

    virtual void Execute() override {
        if (!m_pGraph) return;

        // 1. Create the Reroute Node
        m_node = CreateRef<GraphNode>(m_nodeId, "Reroute");
        m_node->isReroute = true;
        m_node->position = m_position;

        // 2. Add input and output pins of matching type
        auto* inPin = m_node->addInputPin("In", m_pinType);
        auto* outPin = m_node->addOutputPin("Out", m_pinType);

        // 3. Register the node in the Graph
        m_pGraph->addNode(m_node);

        // 4. Find the pins of the existing connection to break/reroute
        auto* originalStartPin = m_pGraph->findPinById(m_startPinId);
        auto* originalEndPin = m_pGraph->findPinById(m_endPinId);

        if (originalStartPin && originalEndPin) {
            // 5. Break original link
            for (auto& link : m_pGraph->getLinks()) {
                if ((link->startPin == originalStartPin && link->endPin == originalEndPin) ||
                    (link->startPin == originalEndPin && link->endPin == originalStartPin)) {
                    m_pGraph->removeLink(link.get());
                    break;
                }
            }

            // 6. Connect original start to reroute input, and reroute output to original end
            m_pGraph->addLink(originalStartPin, inPin);
            m_pGraph->addLink(outPin, originalEndPin);
        }
    }

    virtual void Undo() override {
        if (!m_pGraph || !m_node) return;

        // Find the newly created pins to remove links
        auto* inPin = m_node->inputPins.empty() ? nullptr : m_node->inputPins[0].get();
        auto* outPin = m_node->outputPins.empty() ? nullptr : m_node->outputPins[0].get();

        if (inPin && outPin) {
            // Remove links connected to reroute pins
            auto* originalStartPin = m_pGraph->findPinById(m_startPinId);
            auto* originalEndPin = m_pGraph->findPinById(m_endPinId);

            std::vector<GraphLink*> linksToRemove;
            for (auto& link : m_pGraph->getLinks()) {
                if (link->startPin == inPin || link->endPin == inPin ||
                    link->startPin == outPin || link->endPin == outPin) {
                    linksToRemove.push_back(link.get());
                }
            }
            for (auto* link : linksToRemove) {
                m_pGraph->removeLink(link);
            }

            // Recreate original link
            if (originalStartPin && originalEndPin) {
                m_pGraph->addLink(originalStartPin, originalEndPin);
            }
        }

        // Remove the Reroute Node
        m_pGraph->removeNode(m_node.get());
        m_node.reset();
    }

    virtual std::string GetDescription() const override {
        return "Create Reroute Node";
    }

private:
    Graph* m_pGraph;
    std::string m_nodeId;
    glm::vec2 m_position;
    PinType m_pinType;
    std::string m_startPinId;
    std::string m_endPinId;
    Ref<GraphNode> m_node;
};


//-----------------------------------------------------------------------------
// PasteNodesCommand - Handle batch addition of nodes and links (Copy/Paste)
//-----------------------------------------------------------------------------
class PasteNodesCommand : public Engivix::ICommand {
public:
    struct LinkData {
        std::string startNodeId;
        std::string startPinId;
        std::string endNodeId;
        std::string endPinId;
    };

    PasteNodesCommand(Graph* graph, 
                      const std::vector<Ref<GraphNode>>& nodes,
                      const std::vector<LinkData>& links)
        : m_pGraph(graph), m_nodes(nodes), m_links(links) {}

    virtual void Execute() override {
        if (!m_pGraph) return;
        for (auto& n : m_nodes) m_pGraph->addNode(n);
        for (const auto& l : m_links) {
            auto* startNode = m_pGraph->findNodeById(l.startNodeId);
            auto* endNode = m_pGraph->findNodeById(l.endNodeId);
            if (startNode && endNode) {
                auto* startPin = startNode->findPin(l.startPinId);
                auto* endPin = endNode->findPin(l.endPinId);
                if (startPin && endPin) {
                    m_pGraph->addLink(startPin, endPin);
                }
            }
        }
    }

    virtual void Undo() override {
        if (!m_pGraph) return;
        for (auto& n : m_nodes) {
            m_pGraph->removeNode(n.get());
        }
    }

    virtual std::string GetDescription() const override {
        return "Paste Nodes";
    }

private:
    Graph* m_pGraph;
    std::vector<Ref<GraphNode>> m_nodes;
    std::vector<LinkData> m_links;
};

//-----------------------------------------------------------------------------
// CompoundEditCommand - Bundles multiple undoable commands into a single transaction step
//-----------------------------------------------------------------------------
class CompoundEditCommand : public Engivix::ICommand {
public:
    CompoundEditCommand(std::string description = "Compound Edit")
        : m_description(std::move(description)) {}

    void AddCommand(std::shared_ptr<Engivix::ICommand> cmd) {
        if (cmd) {
            m_commands.push_back(std::move(cmd));
        }
    }

    virtual void Execute() override {
        for (auto& cmd : m_commands) {
            cmd->Execute();
        }
    }

    virtual void Undo() override {
        for (auto it = m_commands.rbegin(); it != m_commands.rend(); ++it) {
            (*it)->Undo();
        }
    }

    virtual std::string GetDescription() const override {
        return m_description;
    }

private:
    std::string m_description;
    std::vector<std::shared_ptr<Engivix::ICommand>> m_commands;
};

} // namespace Engivix::UI

