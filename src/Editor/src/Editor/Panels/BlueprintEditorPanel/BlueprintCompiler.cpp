#include "BlueprintCompiler.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "Engivix/Core/GraphSerialization.h"
#include <nlohmann/json.hpp>
#include <unordered_set>
#include <functional>

namespace Engivix {

    std::vector<CompileMessage> BlueprintCompiler::Compile(Ref<Engivix::UI::Graph> graph) {
        return Compile(graph.get());
    }

    std::vector<CompileMessage> BlueprintCompiler::Compile(const Engivix::UI::Graph* graph) {
        std::vector<CompileMessage> messages;
        if (!graph) return messages;

        // 0. Reset error/warning flags on all nodes
        for (const auto& node : graph->getNodes()) {
            if (node) {
                node->hasError = false;
                node->hasWarning = false;
                node->errorMessage.clear();
            }
        }

        // 1. Type Validation
        for (const auto& node : graph->getNodes()) {
            for (const auto& pin : node->inputPins) {
                for (const auto& link : pin->links) {
                    if (link && link->isValid() && link->startPin && link->endPin) {
                        if (!Engivix::UI::GraphPin::arePinsCompatible(link->startPin, link->endPin)) {
                            CompileMessage msg;
                            msg.Severity = CompileMessage::Level::Error;
                            msg.NodeId = node->id;
                            msg.Message = "Type mismatch: Cannot connect pin '" + link->startPin->name + 
                                          "' to pin '" + link->endPin->name + "' (Incompatible types)";
                            node->hasError = true;
                            node->errorMessage = msg.Message;
                            messages.push_back(msg);
                        }
                    }
                }
            }
        }

        // 2. Duplicate Event Prevention
        std::unordered_set<std::string> eventTypes;
        for (const auto& node : graph->getNodes()) {
            if (node->nodeType.find("event_") == 0) {
                if (eventTypes.count(node->nodeType) > 0) {
                    CompileMessage msg;
                    msg.Severity = CompileMessage::Level::Error;
                    msg.NodeId = node->id;
                    msg.Message = "Duplicate event node '" + node->title + "'. A blueprint can only contain one instance of this event.";
                    node->hasError = true;
                    node->errorMessage = msg.Message;
                    messages.push_back(msg);
                }
                eventTypes.insert(node->nodeType);
            }
        }

        // 3. Dead Code Detection (Entry-root BFS for reachability)
        std::unordered_set<std::string> reachableNodes;
        std::vector<const Engivix::UI::GraphNode*> bfsQueue;

        // Collect all entry roots in the graph
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            
            bool isEntry = (node->nodeType.find("event_") == 0 || 
                            node->nodeType == "custom_event" || 
                            node->nodeType == "function_entry" ||
                            (node->nodeType.size() >= 6 && node->nodeType.rfind("_entry") == node->nodeType.size() - 6) ||
                            node->title == "Begin Play" || node->title == "Tick");

            if (!isEntry && !node->isPure && !node->isComment) {
                bool hasInputExec = false;
                bool hasOutputExec = false;
                for (const auto& pin : node->inputPins) {
                    if (pin && pin->type == Engivix::UI::PinType::Execution) {
                        hasInputExec = true;
                        break;
                    }
                }
                for (const auto& pin : node->outputPins) {
                    if (pin && pin->type == Engivix::UI::PinType::Execution) {
                        hasOutputExec = true;
                        break;
                    }
                }
                // An impure node that has execution outputs but no execution inputs acts as an entry root
                if (!hasInputExec && hasOutputExec) {
                    isEntry = true;
                }
            }

            if (isEntry) {
                reachableNodes.insert(node->id);
                bfsQueue.push_back(node.get());
            }
        }

        // BFS traversal forward along execution links
        size_t head = 0;
        while (head < bfsQueue.size()) {
            const auto* current = bfsQueue[head++];
            for (const auto& pin : current->outputPins) {
                if (pin && pin->type == Engivix::UI::PinType::Execution) {
                    for (const auto& link : pin->links) {
                        if (link && link->isValid() && link->endPin && link->endPin->node) {
                            const auto* targetNode = link->endPin->node;
                            if (reachableNodes.insert(targetNode->id).second) {
                                bfsQueue.push_back(targetNode);
                            }
                        }
                    }
                }
            }
        }

        // Detect dead code: any node with input execution pins that is not reachable from any entry root
        for (const auto& node : graph->getNodes()) {
            if (!node || node->isPure || node->isComment) continue;

            if (reachableNodes.count(node->id) > 0) continue;

            bool hasInputExec = false;
            for (const auto& pin : node->inputPins) {
                if (pin && pin->type == Engivix::UI::PinType::Execution) {
                    hasInputExec = true;
                    break;
                }
            }

            if (hasInputExec) {
                CompileMessage msg;
                msg.Severity = CompileMessage::Level::Warning;
                msg.NodeId = node->id;
                msg.Message = "Dead code warning: Node '" + node->title + "' is not connected to any execution path.";
                if (!node->hasError) {
                    node->hasWarning = true;
                    node->errorMessage = msg.Message;
                }
                messages.push_back(msg);
            }
        }

        // 4. Static Pure-Cycle Detection (3-Color DFS on pure nodes only)
        enum class NodeColor { White = 0, Gray, Black };
        std::unordered_map<std::string, NodeColor> pureColors;
        std::unordered_set<std::string> reportedPureCycleNodes;

        std::function<void(const Engivix::UI::GraphNode*)> detectPureCycle = [&](const Engivix::UI::GraphNode* n) {
            if (!n || !n->isPure) return;
            pureColors[n->id] = NodeColor::Gray;

            for (const auto& pin : n->inputPins) {
                if (pin->type == Engivix::UI::PinType::Execution) continue;
                for (const auto& link : pin->links) {
                    if (!link || !link->isValid() || !link->startPin || !link->startPin->node) continue;
                    auto* upstream = link->startPin->node;
                    if (!upstream->isPure) continue; // Pure-cycle DFS only walks pure nodes!

                    NodeColor color = pureColors[upstream->id];
                    if (color == NodeColor::Gray) {
                        // Cycle detected!
                        if (reportedPureCycleNodes.insert(n->id).second) {
                            CompileMessage msg;
                            msg.Severity = CompileMessage::Level::Error;
                            msg.NodeId = n->id;
                            msg.Message = "Cyclic dependency detected: Pure evaluation loop involves node '" + n->title + "'";
                            const_cast<Engivix::UI::GraphNode*>(n)->hasError = true;
                            const_cast<Engivix::UI::GraphNode*>(n)->errorMessage = msg.Message;
                            messages.push_back(msg);
                        }
                    } else if (color == NodeColor::White) {
                        detectPureCycle(upstream);
                    }
                }
            }
            pureColors[n->id] = NodeColor::Black;
        };

        for (const auto& node : graph->getNodes()) {
            if (node && node->isPure && pureColors[node->id] == NodeColor::White) {
                detectPureCycle(node.get());
            }
        }

        // 5. Execution Cycle Detection (Tarjan SCC for exec cycles)
        int tarjanIndex = 0;
        std::unordered_map<std::string, int> nodeIndices;
        std::unordered_map<std::string, int> nodeLowLinks;
        std::unordered_set<std::string> onStack;
        std::vector<const Engivix::UI::GraphNode*> tarjanStack;
        std::vector<std::vector<const Engivix::UI::GraphNode*>> execSccs;

        std::function<void(const Engivix::UI::GraphNode*)> strongConnect = [&](const Engivix::UI::GraphNode* u) {
            nodeIndices[u->id] = tarjanIndex;
            nodeLowLinks[u->id] = tarjanIndex;
            tarjanIndex++;
            tarjanStack.push_back(u);
            onStack.insert(u->id);

            for (const auto& pin : u->outputPins) {
                if (pin->type == Engivix::UI::PinType::Execution) {
                    for (const auto& link : pin->links) {
                        if (!link || !link->isValid() || !link->endPin || !link->endPin->node) continue;
                        const auto* v = link->endPin->node;
                        if (nodeIndices.find(v->id) == nodeIndices.end()) {
                            strongConnect(v);
                            nodeLowLinks[u->id] = std::min(nodeLowLinks[u->id], nodeLowLinks[v->id]);
                        } else if (onStack.count(v->id) > 0) {
                            nodeLowLinks[u->id] = std::min(nodeLowLinks[u->id], nodeIndices[v->id]);
                        }
                    }
                }
            }

            if (nodeLowLinks[u->id] == nodeIndices[u->id]) {
                std::vector<const Engivix::UI::GraphNode*> scc;
                while (true) {
                    const auto* w = tarjanStack.back();
                    tarjanStack.pop_back();
                    onStack.erase(w->id);
                    scc.push_back(w);
                    if (w->id == u->id) break;
                }
                execSccs.push_back(std::move(scc));
            }
        };

        for (const auto& node : graph->getNodes()) {
            if (node && !node->isPure && nodeIndices.find(node->id) == nodeIndices.end()) {
                strongConnect(node.get());
            }
        }

        std::unordered_set<std::string> reportedExecCycleNodes;
        for (const auto& scc : execSccs) {
            bool isCycle = false;
            if (scc.size() > 1) {
                isCycle = true;
            } else if (scc.size() == 1) {
                const auto* u = scc[0];
                for (const auto& pin : u->outputPins) {
                    if (pin->type == Engivix::UI::PinType::Execution) {
                        for (const auto& link : pin->links) {
                            if (link && link->isValid() && link->endPin && link->endPin->node && link->endPin->node->id == u->id) {
                                isCycle = true;
                                break;
                            }
                        }
                    }
                    if (isCycle) break;
                }
            }

            if (isCycle) {
                for (const auto* n : scc) {
                    if (reportedExecCycleNodes.insert(n->id).second) {
                        CompileMessage msg;
                        msg.Severity = CompileMessage::Level::Error;
                        msg.NodeId = n->id;
                        msg.Message = "Cyclic execution flow detected: Infinite execution loop involves node '" + n->title + "'";
                        const_cast<Engivix::UI::GraphNode*>(n)->hasError = true;
                        const_cast<Engivix::UI::GraphNode*>(n)->errorMessage = msg.Message;
                        messages.push_back(msg);
                    }
                }
            }
        }

        return messages;
    }

    void BlueprintCompiler::CompilePin(const Engivix::UI::GraphPin* uiPin, RuntimePin& outPin) {
        if (!uiPin) return;

        outPin.Id = uiPin->id;
        outPin.Name = uiPin->name;
        
        switch (uiPin->type) {
            case Engivix::UI::PinType::Float: outPin.Type = Pins::Float; break;
            case Engivix::UI::PinType::Integer: outPin.Type = Pins::Int; break;
            case Engivix::UI::PinType::Boolean: outPin.Type = Pins::Bool; break;
            case Engivix::UI::PinType::String: outPin.Type = Pins::String; break;
            case Engivix::UI::PinType::Vector2: outPin.Type = Pins::Vector2; break;
            case Engivix::UI::PinType::Vector3: outPin.Type = Pins::Vector3; break;
            case Engivix::UI::PinType::Vector4: outPin.Type = Pins::Vector4; break;
            case Engivix::UI::PinType::Color: outPin.Type = Pins::Color; break;
            case Engivix::UI::PinType::Object: outPin.Type = Pins::Object; break;
            case Engivix::UI::PinType::Delegate: outPin.Type = Pins::Delegate; break;
            case Engivix::UI::PinType::Array: outPin.Type = Pins::Array; break;
            default: outPin.Type = Pins::Exec; break;
        }

        outPin.DefaultValue = uiPin->defaultValue;
        outPin.Direction = (uiPin->direction == Engivix::UI::PinDirection::Input) ? RuntimePinDirection::Input : RuntimePinDirection::Output;
        outPin.IsSplit = uiPin->isSplit;
        outPin.IsSubPin = uiPin->isSubPin;
        if (uiPin->parentPin) outPin.ParentPinId = uiPin->parentPin->id;

        // Compile Links
        for (const auto& link : uiPin->links) {
            if (!link || !link->isValid()) continue;
            if (outPin.Direction == RuntimePinDirection::Input) {
                if (link->startPin && link->startPin->node) {
                    outPin.Links.push_back({link->startPin->node->id, link->startPin->name});
                }
            } else {
                if (link->endPin && link->endPin->node) {
                    outPin.Links.push_back({link->endPin->node->id, link->endPin->name});
                }
            }
        }
    }

    void BlueprintCompiler::CompileGraph(const Engivix::UI::Graph* uiGraph, RuntimeGraph* outRuntimeGraph) {
        if (!uiGraph || !outRuntimeGraph) return;

        outRuntimeGraph->Nodes.clear();

        for (const auto& uiNode : uiGraph->getNodes()) {
            RuntimeNode rtNode;
            rtNode.Id = uiNode->id;
            rtNode.NodeType = uiNode->nodeType;
            rtNode.Title = uiNode->title;
            if (uiNode->nodeType == "function_call") {
                auto it = uiNode->properties.find("FunctionName");
                if (it != uiNode->properties.end() && !it->second.empty()) {
                    rtNode.Title = it->second;
                } else if (rtNode.Title.rfind("Call ", 0) == 0) {
                    rtNode.Title = rtNode.Title.substr(5);
                }
            }
            rtNode.VariableId = uiNode->variableId;
            rtNode.IsPure = uiNode->isPure;
            rtNode.HasBreakpoint = uiNode->hasBreakpoint;

            // Compile Input Pins
            for (const auto& pin : uiNode->inputPins) {
                RuntimePin rtPin;
                CompilePin(pin.get(), rtPin);
                rtNode.InputPins.push_back(rtPin);
            }

            // Compile Output Pins
            for (const auto& pin : uiNode->outputPins) {
                RuntimePin rtPin;
                CompilePin(pin.get(), rtPin);
                rtNode.OutputPins.push_back(rtPin);
            }

            outRuntimeGraph->Nodes[rtNode.Id] = rtNode;
        }
    }

    static BPVariant ParseLiteralVariant(Engivix::UI::PinType pinType, const std::string& dv) {
        if (dv.empty()) {
            switch (pinType) {
                case Engivix::UI::PinType::Boolean: return false;
                case Engivix::UI::PinType::Integer: return 0;
                case Engivix::UI::PinType::Float: return 0.0f;
                case Engivix::UI::PinType::String: return std::string("");
                case Engivix::UI::PinType::Vector2: return glm::vec2(0.0f);
                case Engivix::UI::PinType::Vector3: return glm::vec3(0.0f);
                case Engivix::UI::PinType::Vector4:
                case Engivix::UI::PinType::Color: return glm::vec4(0.0f);
                default: return 0.0f;
            }
        }
        switch (pinType) {
            case Engivix::UI::PinType::Boolean:
                return (dv == "true" || dv == "True" || dv == "1");
            case Engivix::UI::PinType::Integer:
                try { return std::stoi(dv); } catch (...) { return 0; }
            case Engivix::UI::PinType::Float:
                try { return std::stof(dv); } catch (...) { return 0.0f; }
            case Engivix::UI::PinType::String:
                return dv;
            case Engivix::UI::PinType::Vector2: {
                std::string s = dv;
                s.erase(std::remove(s.begin(), s.end(), '('), s.end());
                s.erase(std::remove(s.begin(), s.end(), ')'), s.end());
                float x = 0.0f, y = 0.0f;
                sscanf(s.c_str(), "%f , %f", &x, &y);
                return glm::vec2(x, y);
            }
            case Engivix::UI::PinType::Vector3: {
                std::string s = dv;
                s.erase(std::remove(s.begin(), s.end(), '('), s.end());
                s.erase(std::remove(s.begin(), s.end(), ')'), s.end());
                float x = 0.0f, y = 0.0f, z = 0.0f;
                sscanf(s.c_str(), "%f , %f , %f", &x, &y, &z);
                return glm::vec3(x, y, z);
            }
            case Engivix::UI::PinType::Vector4:
            case Engivix::UI::PinType::Color: {
                std::string s = dv;
                s.erase(std::remove(s.begin(), s.end(), '('), s.end());
                s.erase(std::remove(s.begin(), s.end(), ')'), s.end());
                float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
                sscanf(s.c_str(), "%f , %f , %f , %f", &x, &y, &z, &w);
                return glm::vec4(x, y, z, w);
            }
            default:
                return 0.0f;
        }
    }

    std::shared_ptr<CompiledBlueprintIR> BlueprintCompiler::CompileToIR(
        const Engivix::UI::Graph* uiGraph,
        const std::vector<BlueprintVariable>& variables,
        std::vector<CompileMessage>& outMessages
    ) {
        if (!uiGraph) return nullptr;

        // Pass 1: Validation & Cycle Check
        auto validationMsgs = Compile(uiGraph);
        outMessages.insert(outMessages.end(), validationMsgs.begin(), validationMsgs.end());

        bool hasErrors = false;
        for (const auto& msg : validationMsgs) {
            if (msg.Severity == CompileMessage::Level::Error) {
                hasErrors = true;
                break;
            }
        }

        // Immutable IR Swap on OK: If errors exist, abort emission so existing running IR is untouched!
        if (hasErrors) {
            return nullptr;
        }

        auto ir = std::make_shared<CompiledBlueprintIR>();

        // Pass 2: Variable Slot Allocation (Dense uint16_t slots & UUID-keyed symbols)
        for (const auto& var : variables) {
            uint16_t slotIdx = static_cast<uint16_t>(ir->VariableSlotNames.size());
            ir->VariableSlotNames.push_back(var.Name);
            ir->VariableSlots[var.Name] = slotIdx;
            ir->VariableSlots[std::to_string((uint64_t)var.Id)] = slotIdx;

            // Parse default value
            Engivix::UI::PinType pt = Engivix::UI::PinType::Float;
            switch (var.Type) {
                case BlueprintVariableType::Bool: pt = Engivix::UI::PinType::Boolean; break;
                case BlueprintVariableType::Int: pt = Engivix::UI::PinType::Integer; break;
                case BlueprintVariableType::Float: pt = Engivix::UI::PinType::Float; break;
                case BlueprintVariableType::String: pt = Engivix::UI::PinType::String; break;
                case BlueprintVariableType::Vector3: pt = Engivix::UI::PinType::Vector3; break;
                default: break;
            }
            ir->DefaultVariableValues.push_back(ParseLiteralVariant(pt, var.DefaultValue));
        }

        // Pass 3: Index Nodes & Pin Offsets
        std::unordered_map<std::string, uint32_t> nodeIdToIdx;
        std::unordered_map<std::string, std::pair<uint32_t, uint16_t>> pinIdToNodePin;

        uint32_t currentIdx = 0;
        for (const auto& uiNode : uiGraph->getNodes()) {
            if (!uiNode || uiNode->isComment) continue;

            nodeIdToIdx[uiNode->id] = currentIdx;

            IRNode node;
            node.NodeIdx = currentIdx++;
            node.OriginalNodeId = uiNode->id;
            node.Title = uiNode->title;
            node.NodeType = GetBlueprintNodeType(uiNode->nodeType);
            node.IsPure = uiNode->isPure || IsBlueprintPureNodeType(node.NodeType);
            node.HasBreakpoint = uiNode->hasBreakpoint;

            // Check variable binding
            if (!uiNode->variableId.empty()) {
                auto it = ir->VariableSlots.find(uiNode->variableId);
                if (it != ir->VariableSlots.end()) node.VarSlotIdx = it->second;
            }
            if (node.VarSlotIdx == kInvalidIRVarSlot) {
                auto it = ir->VariableSlots.find(uiNode->title);
                if (it != ir->VariableSlots.end()) node.VarSlotIdx = it->second;
            }

            // Function call target resolution
            if (uiNode->nodeType == "function_call") {
                auto it = uiNode->properties.find("FunctionName");
                if (it != uiNode->properties.end() && !it->second.empty()) {
                    node.CustomIdentifier = it->second;
                } else if (node.Title.rfind("Call ", 0) == 0) {
                    node.CustomIdentifier = node.Title.substr(5);
                }
            }

            node.InputPinOffset = static_cast<uint32_t>(ir->InputPins.size());
            node.InputPinCount = static_cast<uint16_t>(uiNode->inputPins.size());
            node.OutputPinOffset = static_cast<uint32_t>(ir->OutputPins.size());
            node.OutputPinCount = static_cast<uint16_t>(uiNode->outputPins.size());

            // Allocate Input Pins
            for (uint16_t pIdx = 0; pIdx < node.InputPinCount; ++pIdx) {
                const auto& uiPin = uiNode->inputPins[pIdx];
                IRPin pin;
                pin.PinIdx = pIdx;
                pin.Name = uiPin->name;
                pin.Direction = RuntimePinDirection::Input;
                pin.IsSplit = uiPin->isSplit;
                pin.IsSubPin = uiPin->isSubPin;
                if (uiPin->parentPin) {
                    for (uint16_t k = 0; k < node.InputPinCount; ++k) {
                        if (uiNode->inputPins[k].get() == uiPin->parentPin) { pin.ParentPinIdx = k; break; }
                    }
                }
                pinIdToNodePin[uiPin->id] = { node.NodeIdx, pIdx };

                // Pin type string
                switch (uiPin->type) {
                    case Engivix::UI::PinType::Float: pin.Type = Pins::Float; break;
                    case Engivix::UI::PinType::Integer: pin.Type = Pins::Int; break;
                    case Engivix::UI::PinType::Boolean: pin.Type = Pins::Bool; break;
                    case Engivix::UI::PinType::String: pin.Type = Pins::String; break;
                    case Engivix::UI::PinType::Vector2: pin.Type = Pins::Vector2; break;
                    case Engivix::UI::PinType::Vector3: pin.Type = Pins::Vector3; break;
                    case Engivix::UI::PinType::Vector4: pin.Type = Pins::Vector4; break;
                    case Engivix::UI::PinType::Color: pin.Type = Pins::Color; break;
                    case Engivix::UI::PinType::Wildcard: pin.Type = "Wildcard"; break;
                    default: pin.Type = Pins::Exec; break;
                }

                // Variable slot binding (only for GetVar value outputs/inputs)
                if (node.NodeType == ENodeType::GetVar && node.VarSlotIdx != kInvalidIRVarSlot) {
                    pin.VarSlotIdx = node.VarSlotIdx;
                }

                // Pre-parse literal if unlinked
                if (uiPin->links.empty() && uiPin->type != Engivix::UI::PinType::Execution) {
                    BPVariant litVal = ParseLiteralVariant(uiPin->type, uiPin->defaultValue);
                    ir->Literals.push_back(litVal);
                    pin.LiteralIdx = static_cast<uint32_t>(ir->Literals.size() - 1);
                }

                ir->InputPins.push_back(pin);
            }

            // Allocate Output Pins
            for (uint16_t pIdx = 0; pIdx < node.OutputPinCount; ++pIdx) {
                const auto& uiPin = uiNode->outputPins[pIdx];
                IRPin pin;
                pin.PinIdx = pIdx;
                pin.Name = uiPin->name;
                pin.Direction = RuntimePinDirection::Output;
                pin.IsSplit = uiPin->isSplit;
                pin.IsSubPin = uiPin->isSubPin;
                if (uiPin->parentPin) {
                    for (uint16_t k = 0; k < node.OutputPinCount; ++k) {
                        if (uiNode->outputPins[k].get() == uiPin->parentPin) { pin.ParentPinIdx = k; break; }
                    }
                }
                pinIdToNodePin[uiPin->id] = { node.NodeIdx, pIdx };

                switch (uiPin->type) {
                    case Engivix::UI::PinType::Float: pin.Type = Pins::Float; break;
                    case Engivix::UI::PinType::Integer: pin.Type = Pins::Int; break;
                    case Engivix::UI::PinType::Boolean: pin.Type = Pins::Bool; break;
                    case Engivix::UI::PinType::String: pin.Type = Pins::String; break;
                    case Engivix::UI::PinType::Vector2: pin.Type = Pins::Vector2; break;
                    case Engivix::UI::PinType::Vector3: pin.Type = Pins::Vector3; break;
                    case Engivix::UI::PinType::Vector4: pin.Type = Pins::Vector4; break;
                    case Engivix::UI::PinType::Color: pin.Type = Pins::Color; break;
                    case Engivix::UI::PinType::Wildcard: pin.Type = "Wildcard"; break;
                    default: pin.Type = Pins::Exec; break;
                }

                if (node.NodeType == ENodeType::GetVar && node.VarSlotIdx != kInvalidIRVarSlot) {
                    pin.VarSlotIdx = node.VarSlotIdx;
                }

                ir->OutputPins.push_back(pin);
            }

            ir->Nodes.push_back(node);
        }

        // Pass 4: Resolve Pin Links
        for (const auto& uiNode : uiGraph->getNodes()) {
            if (!uiNode || uiNode->isComment) continue;
            auto itNode = nodeIdToIdx.find(uiNode->id);
            if (itNode == nodeIdToIdx.end()) continue;
            uint32_t nodeIdx = itNode->second;
            auto* node = &ir->Nodes[nodeIdx];

            // Resolve Input Pin Links
            for (uint16_t pIdx = 0; pIdx < node->InputPinCount; ++pIdx) {
                const auto& uiPin = uiNode->inputPins[pIdx];
                auto* irPin = &ir->InputPins[node->InputPinOffset + pIdx];

                for (const auto& link : uiPin->links) {
                    if (!link || !link->isValid() || !link->startPin) continue;
                    auto itTarget = pinIdToNodePin.find(link->startPin->id);
                    if (itTarget != pinIdToNodePin.end()) {
                        IRLink irLink{ itTarget->second.first, itTarget->second.second };
                        if (!irPin->PrimaryLink.IsValid()) {
                            irPin->PrimaryLink = irLink;
                        } else {
                            irPin->AdditionalLinks.push_back(irLink);
                        }
                    }
                }
            }

            // Resolve Output Pin Links
            for (uint16_t pIdx = 0; pIdx < node->OutputPinCount; ++pIdx) {
                const auto& uiPin = uiNode->outputPins[pIdx];
                auto* irPin = &ir->OutputPins[node->OutputPinOffset + pIdx];

                for (const auto& link : uiPin->links) {
                    if (!link || !link->isValid() || !link->endPin) continue;
                    auto itTarget = pinIdToNodePin.find(link->endPin->id);
                    if (itTarget != pinIdToNodePin.end()) {
                        IRLink irLink{ itTarget->second.first, itTarget->second.second };
                        if (!irPin->PrimaryLink.IsValid()) {
                            irPin->PrimaryLink = irLink;
                        } else {
                            irPin->AdditionalLinks.push_back(irLink);
                        }
                    }
                }
            }
        }

        // Pass 5: Populate O(1) Event Entry Table
        for (const auto& node : ir->Nodes) {
            if (node.NodeType == ENodeType::PrintString) continue;

            const auto* origUiNode = uiGraph->findNodeById(node.OriginalNodeId);
            std::string nType = origUiNode ? origUiNode->nodeType : "";
            std::string nTitle = node.Title;

            if (nType == "event_tick" || nTitle == "Tick") {
                ir->EventEntryTable["event_tick"] = node.NodeIdx;
            } else if (nType == "event_begin_play" || nTitle == "Begin Play") {
                ir->EventEntryTable["event_begin_play"] = node.NodeIdx;
            } else if (!nType.empty() && nType.rfind("event_", 0) == 0) {
                ir->EventEntryTable[nType] = node.NodeIdx;
            } else if (nType == "custom_event" || node.NodeType == ENodeType::CustomEvent) {
                ir->EventEntryTable["customevent_" + nTitle] = node.NodeIdx;
            } else if (nType == "function_entry" || node.NodeType == ENodeType::FunctionEntry) {
                ir->EventEntryTable["function_" + nTitle] = node.NodeIdx;
            }
        }

        return ir;
    }

    std::string BlueprintCompiler::SerializeEditorGraph(const Engivix::UI::Graph* uiGraph) {
        if (!uiGraph) return "{}";
        nlohmann::json j;
        Engivix::GraphSerialization::SerializeGraph(j, uiGraph);
        return j.dump();
    }

}
