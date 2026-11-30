#pragma once

#include "Graph.h"
#include <string>
#include <vector>
#include <memory>
#include <utility>

namespace Engivix::UI {

class FNodeBuilder;

class FGraphBuilder {
public:
    FGraphBuilder(Graph* graph) : m_Graph(graph) {}

    template <typename NodeType = GraphNode>
    FNodeBuilder SpawnNode(const std::string& title, const glm::vec2& pos);

    Graph* getGraph() { return m_Graph; }

private:
    Graph* m_Graph;
};

class FNodeBuilder {
public:
    FNodeBuilder(FGraphBuilder& graphBuilder, GraphNode* node)
        : m_GraphBuilder(graphBuilder), m_Node(node) {}

    template <typename NodeType = GraphNode>
    FNodeBuilder SpawnNode(const std::string& title, const glm::vec2& pos) {
        return m_GraphBuilder.SpawnNode<NodeType>(title, pos);
    }

    FNodeBuilder& Input(const std::string& name, PinType type = PinType::Float) {
        m_LastPin = m_Node->findInputPin(name);
        if (!m_LastPin) {
            m_LastPin = m_Node->addInputPin(name, type);
        }
        return *this;
    }

    FNodeBuilder& Output(const std::string& name, PinType type = PinType::Float) {
        m_LastPin = m_Node->findOutputPin(name);
        if (!m_LastPin) {
            m_LastPin = m_Node->addOutputPin(name, type);
        }
        return *this;
    }

    FNodeBuilder& Value(const std::string& value) {
        if (m_LastPin) {
            m_LastPin->defaultValue = value;
        }
        return *this;
    }

    FNodeBuilder& Value(float value) {
        if (m_LastPin) {
            m_LastPin->defaultValue = std::to_string(value);
        }
        return *this;
    }

    FNodeBuilder& Value(int value) {
        if (m_LastPin) {
            m_LastPin->defaultValue = std::to_string(value);
        }
        return *this;
    }

    FNodeBuilder& Value(bool value) {
        if (m_LastPin) {
            m_LastPin->defaultValue = value ? "true" : "false";
        }
        return *this;
    }

    FNodeBuilder& ConnectTo(GraphNode* otherNode, const std::string& otherPinName) {
        if (m_LastPin && otherNode) {
            GraphPin* otherPin = otherNode->findOutputPin(otherPinName);
            if (!otherPin) {
                otherPin = otherNode->findInputPin(otherPinName);
            }
            if (otherPin) {
                m_GraphBuilder.getGraph()->addLink(m_LastPin, otherPin);
            }
        }
        return *this;
    }

    FNodeBuilder& ConnectTo(FNodeBuilder& otherNodeBuilder, const std::string& otherPinName) {
        return ConnectTo(otherNodeBuilder.getNode(), otherPinName);
    }

    FNodeBuilder& ConnectFrom(GraphNode* otherNode, const std::string& otherPinName) {
        if (m_LastPin && otherNode) {
            GraphPin* otherPin = otherNode->findOutputPin(otherPinName);
            if (!otherPin) {
                otherPin = otherNode->findInputPin(otherPinName);
            }
            if (otherPin) {
                m_GraphBuilder.getGraph()->addLink(otherPin, m_LastPin);
            }
        }
        return *this;
    }

    FNodeBuilder& ConnectFrom(FNodeBuilder& otherNodeBuilder, const std::string& otherPinName) {
        return ConnectFrom(otherNodeBuilder.getNode(), otherPinName);
    }

    FNodeBuilder& ConnectExecTo(GraphNode* otherNode, const std::string& ourExecName = "Then", const std::string& otherExecName = "Execute") {
        GraphPin* ourExec = m_Node->findOutputPin(ourExecName);
        if (!ourExec) ourExec = m_Node->addOutputPin(ourExecName, PinType::Execution);

        GraphPin* otherExec = otherNode->findInputPin(otherExecName);
        if (!otherExec) otherExec = otherNode->addInputPin(otherExecName, PinType::Execution);

        m_GraphBuilder.getGraph()->addLink(ourExec, otherExec);
        return *this;
    }

    FNodeBuilder& ConnectExecTo(FNodeBuilder& otherNodeBuilder, const std::string& ourExecName = "Then", const std::string& otherExecName = "Execute") {
        return ConnectExecTo(otherNodeBuilder.getNode(), ourExecName, otherExecName);
    }

    FNodeBuilder& ConnectExecFrom(GraphNode* otherNode, const std::string& otherExecName = "Then", const std::string& ourExecName = "Execute") {
        GraphPin* otherExec = otherNode->findOutputPin(otherExecName);
        if (!otherExec) otherExec = otherNode->addOutputPin(otherExecName, PinType::Execution);

        GraphPin* ourExec = m_Node->findInputPin(ourExecName);
        if (!ourExec) ourExec = m_Node->addInputPin(ourExecName, PinType::Execution);

        m_GraphBuilder.getGraph()->addLink(otherExec, ourExec);
        return *this;
    }

    FNodeBuilder& ConnectExecFrom(FNodeBuilder& otherNodeBuilder, const std::string& otherExecName = "Then", const std::string& ourExecName = "Execute") {
        return ConnectExecFrom(otherNodeBuilder.getNode(), otherExecName, ourExecName);
    }

    GraphNode* getNode() const { return m_Node; }
    operator GraphNode*() const { return m_Node; }

private:
    FGraphBuilder& m_GraphBuilder;
    GraphNode* m_Node = nullptr;
    GraphPin* m_LastPin = nullptr;
};

template <typename NodeType>
FNodeBuilder FGraphBuilder::SpawnNode(const std::string& title, const glm::vec2& pos) {
    static int s_NodeCounter = 0;
    std::string id = "node_" + std::to_string(++s_NodeCounter);
    
    auto node = Engivix::CreateRef<NodeType>(id, title);
    node->position = pos;
    m_Graph->addNode(node);
    return FNodeBuilder(*this, node.get());
}

inline FGraphBuilder BuildNodeGraph(Graph& graph) {
    return FGraphBuilder(&graph);
}

inline FGraphBuilder BuildNodeGraph(const Ref<Graph>& graph) {
    return FGraphBuilder(graph.get());
}

} // namespace Engivix::UI
