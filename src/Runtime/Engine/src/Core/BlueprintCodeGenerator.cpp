#include "Engivix/Core/BlueprintCodeGenerator.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include <algorithm>
#include <set>
#include <map>
#include <unordered_set>
#include <filesystem>
#include <cctype>

namespace Engivix {

    static Engivix::UI::GraphNode* GetTargetNode(Engivix::UI::GraphPin* p) {
        if (!p || !p->isConnected() || p->links.empty()) return nullptr;
        auto link = p->links[0];
        if (!link || !link->endPin) return nullptr;
        return link->endPin->node;
    }

    static Engivix::UI::GraphNode* GetSourceNode(Engivix::UI::GraphPin* p) {
        if (!p || !p->isConnected() || p->links.empty()) return nullptr;
        auto link = p->links[0];
        if (!link || !link->startPin) return nullptr;
        return link->startPin->node;
    }

    std::string BlueprintCodeGenerator::SanitizeIdentifier(const std::string& name) {
        if (name.empty()) return "Var";
        std::string result;
        result.reserve(name.size());
        for (char c : name) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') {
                result += c;
            } else {
                result += '_';
            }
        }
        if (std::isdigit(static_cast<unsigned char>(result[0]))) {
            result = "_" + result;
        }
        static const std::unordered_set<std::string> kReservedKeywords = {
            "auto", "bool", "break", "case", "char", "class", "const", "continue", "default", "do",
            "double", "else", "enum", "extern", "false", "float", "for", "goto", "if", "int",
            "long", "namespace", "new", "operator", "private", "protected", "public", "return",
            "short", "signed", "sizeof", "static", "struct", "switch", "template", "this",
            "true", "typedef", "union", "unsigned", "using", "virtual", "void", "volatile", "while",
            "and", "or", "not", "nil", "end", "then", "function", "local", "repeat", "until"
        };
        if (kReservedKeywords.count(result)) {
            result += "_var";
        }
        return result;
    }

    static std::string GetCppType(Engivix::UI::PinType type) {
        switch (type) {
            case Engivix::UI::PinType::Boolean: return "bool";
            case Engivix::UI::PinType::Integer: return "int";
            case Engivix::UI::PinType::Byte: return "uint8_t";
            case Engivix::UI::PinType::Float: return "float";
            case Engivix::UI::PinType::Double: return "double";
            case Engivix::UI::PinType::String:
            case Engivix::UI::PinType::Name:
            case Engivix::UI::PinType::Text: return "std::string";
            case Engivix::UI::PinType::Vector2: return "glm::vec2";
            case Engivix::UI::PinType::Vector3: return "glm::vec3";
            case Engivix::UI::PinType::Vector4:
            case Engivix::UI::PinType::Color: return "glm::vec4";
            default: return "float";
        }
    }

    static std::string GetCppDefaultValue(Engivix::UI::PinType type) {
        switch (type) {
            case Engivix::UI::PinType::Boolean: return "false";
            case Engivix::UI::PinType::Integer:
            case Engivix::UI::PinType::Byte: return "0";
            case Engivix::UI::PinType::Float: return "0.0f";
            case Engivix::UI::PinType::Double: return "0.0";
            case Engivix::UI::PinType::String:
            case Engivix::UI::PinType::Name:
            case Engivix::UI::PinType::Text: return "\"\"";
            case Engivix::UI::PinType::Vector2: return "glm::vec2(0.0f)";
            case Engivix::UI::PinType::Vector3: return "glm::vec3(0.0f)";
            case Engivix::UI::PinType::Vector4:
            case Engivix::UI::PinType::Color: return "glm::vec4(0.0f)";
            default: return "0.0f";
        }
    }

    static std::string GetLuaDefaultValue(Engivix::UI::PinType type) {
        switch (type) {
            case Engivix::UI::PinType::Boolean: return "false";
            case Engivix::UI::PinType::Integer:
            case Engivix::UI::PinType::Byte: return "0";
            case Engivix::UI::PinType::Float:
            case Engivix::UI::PinType::Double: return "0";
            case Engivix::UI::PinType::String:
            case Engivix::UI::PinType::Name:
            case Engivix::UI::PinType::Text: return "\"\"";
            case Engivix::UI::PinType::Vector2: return "glm.vec2(0.0, 0.0)";
            case Engivix::UI::PinType::Vector3: return "glm.vec3(0.0, 0.0, 0.0)";
            case Engivix::UI::PinType::Vector4:
            case Engivix::UI::PinType::Color: return "glm.vec4(0.0, 0.0, 0.0, 0.0)";
            default: return "0";
        }
    }

    std::string BlueprintCodeGenerator::ResolveInputPinValue(Engivix::UI::GraphPin* pin, const std::string& lang) {
        std::unordered_set<const Engivix::UI::GraphNode*> visitedNodes;
        return ResolveInputPinValue(pin, lang, visitedNodes, 0);
    }

    std::string BlueprintCodeGenerator::ResolveInputPinValue(Engivix::UI::GraphPin* pin, const std::string& lang, std::unordered_set<const Engivix::UI::GraphNode*>& visitedNodes, int depth) {
        if (!pin) return lang == "Lua" ? "nil" : "0";
        
        if (pin->isConnected()) {
            Engivix::UI::GraphNode* sourceNode = GetSourceNode(pin);
            if (!sourceNode) return lang == "Lua" ? "nil" : "0";

            if (depth > 64 || !visitedNodes.insert(sourceNode).second) {
                // Cycle guard or maximum depth exceeded
                return lang == "Lua" ? "nil" : "0";
            }

            std::string result;
            if (sourceNode->nodeType == "add" || sourceNode->nodeType == "math_add" || sourceNode->title == "Add" || sourceNode->title == "Add (Float)") {
                std::string a = ResolveInputPinValue(sourceNode->findInputPin("A"), lang, visitedNodes, depth + 1);
                std::string b = ResolveInputPinValue(sourceNode->findInputPin("B"), lang, visitedNodes, depth + 1);
                result = "(" + a + " + " + b + ")";
            }
            else if (sourceNode->nodeType == "sub" || sourceNode->nodeType == "math_subtract" || sourceNode->title == "Subtract" || sourceNode->title == "Subtract (Float)") {
                std::string a = ResolveInputPinValue(sourceNode->findInputPin("A"), lang, visitedNodes, depth + 1);
                std::string b = ResolveInputPinValue(sourceNode->findInputPin("B"), lang, visitedNodes, depth + 1);
                result = "(" + a + " - " + b + ")";
            }
            else if (sourceNode->nodeType == "mul" || sourceNode->nodeType == "math_multiply" || sourceNode->title == "Multiply" || sourceNode->title == "Multiply (Float)") {
                std::string a = ResolveInputPinValue(sourceNode->findInputPin("A"), lang, visitedNodes, depth + 1);
                std::string b = ResolveInputPinValue(sourceNode->findInputPin("B"), lang, visitedNodes, depth + 1);
                result = "(" + a + " * " + b + ")";
            }
            else if (sourceNode->nodeType == "div" || sourceNode->nodeType == "math_divide" || sourceNode->title == "Divide" || sourceNode->title == "Divide (Float)") {
                std::string a = ResolveInputPinValue(sourceNode->findInputPin("A"), lang, visitedNodes, depth + 1);
                std::string b = ResolveInputPinValue(sourceNode->findInputPin("B"), lang, visitedNodes, depth + 1);
                result = "(" + a + " / " + b + ")";
            }
            else if (sourceNode->nodeType == "math_dot_product" || sourceNode->title == "Dot Product") {
                std::string a = ResolveInputPinValue(sourceNode->findInputPin("A"), lang, visitedNodes, depth + 1);
                std::string b = ResolveInputPinValue(sourceNode->findInputPin("B"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? "glm.dot(" + a + ", " + b + ")" : "glm::dot(" + a + ", " + b + ")";
            }
            else if (sourceNode->nodeType == "vector_length" || sourceNode->title == "Vector Length") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("V"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? "glm.length(" + v + ")" : "glm::length(" + v + ")";
            }
            else if (sourceNode->nodeType == "cast_to_int") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("Value"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? ("math.floor(" + v + ")") : ("static_cast<int>(" + v + ")");
            }
            else if (sourceNode->nodeType == "cast_to_float") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("Value"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? ("tonumber(" + v + ")") : ("static_cast<float>(" + v + ")");
            }
            else if (sourceNode->nodeType == "cast_to_string") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("Value"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? ("tostring(" + v + ")") : ("std::to_string(" + v + ")");
            }
            else if (sourceNode->nodeType == "cast_to_bool") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("Value"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? ("(" + v + " ~= 0 and " + v + " ~= nil and " + v + " ~= false)") : ("static_cast<bool>(" + v + ")");
            }
            else if (sourceNode->nodeType == "vector3_to_vector2") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("Vector"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? ("glm.vec2(" + v + ".x, " + v + ".y)") : ("glm::vec2(" + v + ".x, " + v + ".y)");
            }
            else if (sourceNode->nodeType == "vector2_to_vector3") {
                std::string v = ResolveInputPinValue(sourceNode->findInputPin("Vector"), lang, visitedNodes, depth + 1);
                std::string z = ResolveInputPinValue(sourceNode->findInputPin("Z"), lang, visitedNodes, depth + 1);
                result = lang == "Lua" ? ("glm.vec3(" + v + ".x, " + v + ".y, " + z + ")") : ("glm::vec3(" + v + ".x, " + v + ".y, " + z + ")");
            }
            else if (sourceNode->nodeType == "get_var" || sourceNode->title == "Get Variable" || sourceNode->title == "Get") {
                std::string varName;
                if (sourceNode->properties.count("VarName") && !sourceNode->properties.at("VarName").empty()) {
                    varName = sourceNode->properties.at("VarName");
                } else if (!sourceNode->title.empty() && sourceNode->title != "Get Variable" && sourceNode->title != "Get") {
                    varName = sourceNode->title;
                } else if (!sourceNode->variableId.empty()) {
                    varName = sourceNode->variableId;
                }
                if (varName.empty()) varName = "MyVar";
                std::string safeName = SanitizeIdentifier(varName);
                result = (lang == "Lua") ? safeName : ("m_" + safeName);
            } else {
                result = (lang == "Lua") ? "nil" : "0";
            }

            visitedNodes.erase(sourceNode);
            return result;
        }
        
        std::string val = pin->defaultValue;
        if (val.empty()) {
            if (pin->type == Engivix::UI::PinType::String) return "\"\"";
            if (pin->type == Engivix::UI::PinType::Boolean) return "false";
            return "0";
        }
        
        if (pin->type == Engivix::UI::PinType::String) {
            if (val.front() != '"') {
                val = "\"" + val + "\"";
            }
        }
        return val;
    }

    void BlueprintCodeGenerator::GenerateExecutionChain(Engivix::UI::GraphNode* startNode, std::string& outCode, int indent, const std::string& lang) {
        std::unordered_set<const Engivix::UI::GraphNode*> visitedExecNodes;
        GenerateExecutionChain(startNode, outCode, indent, lang, visitedExecNodes, 0);
    }

    void BlueprintCodeGenerator::GenerateExecutionChain(Engivix::UI::GraphNode* startNode, std::string& outCode, int indent, const std::string& lang, std::unordered_set<const Engivix::UI::GraphNode*>& visitedExecNodes, int depth) {
        if (!startNode || depth > 100) return;

        Engivix::UI::GraphNode* curr = startNode;
        while (curr) {
            if (!visitedExecNodes.insert(curr).second) {
                // Cycle detected in execution chain
                break;
            }

            std::unordered_set<const Engivix::UI::GraphNode*> exprVisited;
            std::string indentStr(static_cast<size_t>(std::max(0, indent)) * 4, ' ');
            
            if (curr->nodeType == "print" || curr->title == "Print String") {
                std::string value = ResolveInputPinValue(curr->findInputPin("String"), lang, exprVisited, 0);
                if (lang == "Lua") {
                    outCode += indentStr + "print(" + value + ")\n";
                } else {
                    outCode += indentStr + "ENG_CORE_INFO(" + value + ");\n";
                }
            }
            else if (curr->nodeType == "set_var" || curr->title == "Set Variable" || curr->title == "Set") {
                std::string varName;
                if (curr->properties.count("VarName") && !curr->properties.at("VarName").empty()) {
                    varName = curr->properties.at("VarName");
                } else if (!curr->title.empty() && curr->title != "Set Variable" && curr->title != "Set") {
                    varName = curr->title;
                } else if (!curr->variableId.empty()) {
                    varName = curr->variableId;
                }
                if (varName.empty()) varName = "MyVar";
                std::string safeName = SanitizeIdentifier(varName);
                std::string value = ResolveInputPinValue(curr->findInputPin("Value"), lang, exprVisited, 0);
                if (lang == "Lua") {
                    outCode += indentStr + safeName + " = " + value + "\n";
                } else {
                    outCode += indentStr + "m_" + safeName + " = " + value + ";\n";
                }
            }
            else if (curr->nodeType == "branch" || curr->title == "Branch") {
                std::string cond = ResolveInputPinValue(curr->findInputPin("Condition"), lang, exprVisited, 0);
                if (lang == "Lua") {
                    outCode += indentStr + "if " + cond + " then\n";
                    
                    Engivix::UI::GraphPin* truePin = curr->findOutputPin("True");
                    Engivix::UI::GraphNode* trueTarget = GetTargetNode(truePin);
                    if (trueTarget) {
                        GenerateExecutionChain(trueTarget, outCode, indent + 1, lang, visitedExecNodes, depth + 1);
                    }
                    
                    Engivix::UI::GraphPin* falsePin = curr->findOutputPin("False");
                    Engivix::UI::GraphNode* falseTarget = GetTargetNode(falsePin);
                    if (falseTarget) {
                        outCode += indentStr + "else\n";
                        GenerateExecutionChain(falseTarget, outCode, indent + 1, lang, visitedExecNodes, depth + 1);
                    }
                    
                    outCode += indentStr + "end\n";
                } else {
                    outCode += indentStr + "if (" + cond + ") {\n";
                    
                    Engivix::UI::GraphPin* truePin = curr->findOutputPin("True");
                    Engivix::UI::GraphNode* trueTarget = GetTargetNode(truePin);
                    if (trueTarget) {
                        GenerateExecutionChain(trueTarget, outCode, indent + 1, lang, visitedExecNodes, depth + 1);
                    }
                    
                    outCode += indentStr + "}";
                    
                    Engivix::UI::GraphPin* falsePin = curr->findOutputPin("False");
                    Engivix::UI::GraphNode* falseTarget = GetTargetNode(falsePin);
                    if (falseTarget) {
                        outCode += " else {\n";
                        GenerateExecutionChain(falseTarget, outCode, indent + 1, lang, visitedExecNodes, depth + 1);
                        outCode += indentStr + "}\n";
                    } else {
                        outCode += "\n";
                    }
                }
                break; // Branch controls execution branches recursively
            }
            else if (curr->nodeType == "sequence" || curr->title == "Sequence") {
                for (const auto& pin : curr->outputPins) {
                    if (pin && pin->isConnected() && (pin->type == Engivix::UI::PinType::Execution || pin->name.find("Then") == 0)) {
                        Engivix::UI::GraphNode* seqTarget = GetTargetNode(pin.get());
                        if (seqTarget) {
                            GenerateExecutionChain(seqTarget, outCode, indent, lang, visitedExecNodes, depth + 1);
                        }
                    }
                }
                break;
            }

            Engivix::UI::GraphPin* nextExec = curr->findOutputPin("Then");
            if (!nextExec) nextExec = curr->findOutputPin("Exec");
            if (!nextExec) nextExec = curr->findOutputPin("Completed");
            curr = GetTargetNode(nextExec);
        }
    }

    std::string BlueprintCodeGenerator::GenerateLua(Engivix::UI::Graph* graph, const std::string& className) {
        if (!graph) return "";

        std::string code = "-- Procedurally generated Lua Script from Blueprint Graph: " + className + "\n";
        
        // Scan for variable nodes to list variable headers
        struct VarInfo {
            std::string RawName;
            std::string SanitizedName;
            Engivix::UI::PinType Type = Engivix::UI::PinType::Float;
            std::string DefaultVal;
        };
        std::map<std::string, VarInfo> uniqueVars;
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType == "get_var" || node->nodeType == "set_var" || node->title == "Get Variable" || node->title == "Set Variable") {
                std::string v;
                if (node->properties.count("VarName") && !node->properties.at("VarName").empty()) {
                    v = node->properties.at("VarName");
                } else if (!node->title.empty() && node->title != "Get Variable" && node->title != "Set Variable" && node->title != "Get" && node->title != "Set") {
                    v = node->title;
                } else if (!node->variableId.empty()) {
                    v = node->variableId;
                }
                if (v.empty()) continue;

                Engivix::UI::PinType pinType = Engivix::UI::PinType::Float;
                std::string defVal;
                if (auto p = node->findOutputPin("Value")) {
                    pinType = p->type;
                    if (!p->defaultValue.empty()) defVal = p->defaultValue;
                } else if (auto p = node->findInputPin("Value")) {
                    pinType = p->type;
                    if (!p->defaultValue.empty()) defVal = p->defaultValue;
                }

                auto it = uniqueVars.find(v);
                if (it == uniqueVars.end()) {
                    uniqueVars[v] = { v, SanitizeIdentifier(v), pinType, defVal };
                } else {
                    if (it->second.Type == Engivix::UI::PinType::Float && pinType != Engivix::UI::PinType::Float) {
                        it->second.Type = pinType;
                    }
                    if (it->second.DefaultVal.empty() && !defVal.empty()) {
                        it->second.DefaultVal = defVal;
                    }
                }
            }
        }

        if (!uniqueVars.empty()) {
            code += "-- Variables:\n";
            for (const auto& [rawName, info] : uniqueVars) {
                std::string defaultVal = GetLuaDefaultValue(info.Type);
                code += "-- " + info.SanitizedName + " = " + defaultVal + "\n";
            }
            code += "\n";
        }

        // Process Begin Play event
        Engivix::UI::GraphNode* beginPlayNode = nullptr;
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType == "event_begin_play" || node->title == "Begin Play") {
                beginPlayNode = node.get();
                break;
            }
        }

        code += "function OnCreate()\n";
        if (beginPlayNode) {
            Engivix::UI::GraphPin* thenPin = beginPlayNode->findOutputPin("Then");
            auto target = GetTargetNode(thenPin);
            if (target) {
                GenerateExecutionChain(target, code, 1, "Lua");
            }
        }
        code += "end\n\n";

        // Process Tick event
        Engivix::UI::GraphNode* tickNode = nullptr;
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType == "event_tick" || node->title == "Tick") {
                tickNode = node.get();
                break;
            }
        }

        code += "function OnUpdate(dt)\n";
        if (tickNode) {
            Engivix::UI::GraphPin* thenPin = tickNode->findOutputPin("Then");
            auto target = GetTargetNode(thenPin);
            if (target) {
                GenerateExecutionChain(target, code, 1, "Lua");
            }
        }
        code += "end\n";

        return code;
    }

    std::string BlueprintCodeGenerator::GenerateCpp(Engivix::UI::Graph* graph, const std::string& className) {
        if (!graph) return "";

        std::string safeClassName = SanitizeIdentifier(className);

        std::string code = "#pragma once\n\n";
        code += "#include \"Engivix/Core.h\"\n";
        code += "#include \"Engivix/Scene/ScriptableEntity.h\"\n";
        code += "#include <glm/glm.hpp>\n";
        code += "#include <string>\n\n";
        code += "class " + safeClassName + " : public Engivix::ScriptableEntity {\n";
        code += "public:\n";
        
        // OnCreate / BeginPlay
        Engivix::UI::GraphNode* beginPlayNode = nullptr;
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType == "event_begin_play" || node->title == "Begin Play") {
                beginPlayNode = node.get();
                break;
            }
        }

        code += "    void OnCreate() override {\n";
        if (beginPlayNode) {
            Engivix::UI::GraphPin* thenPin = beginPlayNode->findOutputPin("Then");
            auto target = GetTargetNode(thenPin);
            if (target) {
                GenerateExecutionChain(target, code, 2, "C++");
            }
        }
        code += "    }\n\n";

        // OnUpdate / Tick
        Engivix::UI::GraphNode* tickNode = nullptr;
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType == "event_tick" || node->title == "Tick") {
                tickNode = node.get();
                break;
            }
        }

        code += "    void OnUpdate(float dt) override {\n";
        if (tickNode) {
            Engivix::UI::GraphPin* thenPin = tickNode->findOutputPin("Then");
            auto target = GetTargetNode(thenPin);
            if (target) {
                GenerateExecutionChain(target, code, 2, "C++");
            }
        }
        code += "    }\n";

        // Variables
        struct VarInfo {
            std::string RawName;
            std::string SanitizedName;
            Engivix::UI::PinType Type = Engivix::UI::PinType::Float;
            std::string DefaultVal;
        };
        std::map<std::string, VarInfo> uniqueVars;
        for (const auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType == "get_var" || node->nodeType == "set_var" || node->title == "Get Variable" || node->title == "Set Variable") {
                std::string v;
                if (node->properties.count("VarName") && !node->properties.at("VarName").empty()) {
                    v = node->properties.at("VarName");
                } else if (!node->title.empty() && node->title != "Get Variable" && node->title != "Set Variable" && node->title != "Get" && node->title != "Set") {
                    v = node->title;
                } else if (!node->variableId.empty()) {
                    v = node->variableId;
                }
                if (v.empty()) continue;

                Engivix::UI::PinType pinType = Engivix::UI::PinType::Float;
                std::string defVal;
                if (auto p = node->findOutputPin("Value")) {
                    pinType = p->type;
                    if (!p->defaultValue.empty()) defVal = p->defaultValue;
                } else if (auto p = node->findInputPin("Value")) {
                    pinType = p->type;
                    if (!p->defaultValue.empty()) defVal = p->defaultValue;
                }

                auto it = uniqueVars.find(v);
                if (it == uniqueVars.end()) {
                    uniqueVars[v] = { v, SanitizeIdentifier(v), pinType, defVal };
                } else {
                    if (it->second.Type == Engivix::UI::PinType::Float && pinType != Engivix::UI::PinType::Float) {
                        it->second.Type = pinType;
                    }
                    if (it->second.DefaultVal.empty() && !defVal.empty()) {
                        it->second.DefaultVal = defVal;
                    }
                }
            }
        }

        if (!uniqueVars.empty()) {
            code += "\nprivate:\n";
            for (const auto& [rawName, info] : uniqueVars) {
                std::string cppType = GetCppType(info.Type);
                std::string defaultVal = GetCppDefaultValue(info.Type);
                code += "    " + cppType + " m_" + info.SanitizedName + " = " + defaultVal + ";\n";
            }
        }

        code += "};\n";
        return code;
    }

}
