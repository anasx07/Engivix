#include "Engivix/Renderer/MaterialGraph.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include <algorithm>
#include <functional>
#include <mutex>
#include <unordered_set>

namespace Engivix {

using PT = Engivix::UI::PinType;

static std::string SanitizeName(const std::string& s) {
    std::string r;
    for (char c : s) { if (isalnum(c) || c == '_') r += c; else r += '_'; }
    return r;
}

static std::string GetPinVar(Engivix::UI::GraphPin* pin) {
    if (pin->node) {
        if (pin->node->nodeType == "Texture2DParameter") {
            return "u_" + SanitizeName(pin->node->title);
        }
        if (pin->node->nodeType == "TextureObject") {
            return "u_mat_" + pin->node->id + "_" + SanitizeName(pin->name);
        }
    }
    return "mat_" + pin->node->id + "_" + SanitizeName(pin->name);
}

enum class TextureSemantic {
    Color,     // BaseColor, Emissive Color -> sRGB to Linear
    Normal,    // Normal -> unpack [-1, 1] (* 2.0 - 1.0)
    Data       // Roughness, Metallic, AO, Opacity -> raw [0, 1]
};

static TextureSemantic DetermineTextureSemantic(Engivix::UI::GraphNode* node) {
    if (!node) return TextureSemantic::Color;

    if (node->nodeType == "NormalMapSample") {
        return TextureSemantic::Normal;
    }

    // Explicit IsNormalMap boolean property if set
    auto itNormal = node->properties.find("IsNormalMap");
    if (itNormal != node->properties.end()) {
        const std::string& val = itNormal->second;
        if (val == "1" || val == "true" || val == "True") return TextureSemantic::Normal;
    }
    auto itNormalSpace = node->properties.find("Is Normal Map");
    if (itNormalSpace != node->properties.end()) {
        const std::string& val = itNormalSpace->second;
        if (val == "1" || val == "true" || val == "True") return TextureSemantic::Normal;
    }

    // Explicit sampler type property if set
    auto itProp = node->properties.find("SamplerType");
    if (itProp != node->properties.end()) {
        const std::string& st = itProp->second;
        if (st == "Normal" || st == "NormalMap") return TextureSemantic::Normal;
        if (st == "LinearColor" || st == "Mask" || st == "Data" || st == "Linear") return TextureSemantic::Data;
        if (st == "Color" || st == "sRGB") return TextureSemantic::Color;
    }

    // Check upstream Texture pin link to Texture2DParameter or TextureObject
    auto* texPin = node->findInputPin("Texture");
    if (texPin && !texPin->links.empty() && texPin->links[0]->startPin && texPin->links[0]->startPin->node) {
        auto* srcNode = texPin->links[0]->startPin->node;
        auto itSrcNormal = srcNode->properties.find("IsNormalMap");
        if (itSrcNormal != srcNode->properties.end() && (itSrcNormal->second == "true" || itSrcNormal->second == "1")) {
            return TextureSemantic::Normal;
        }
        auto itSrcSampler = srcNode->properties.find("SamplerType");
        if (itSrcSampler != srcNode->properties.end()) {
            if (itSrcSampler->second == "Normal" || itSrcSampler->second == "NormalMap") return TextureSemantic::Normal;
            if (itSrcSampler->second == "LinearColor" || itSrcSampler->second == "Mask" || itSrcSampler->second == "Data" || itSrcSampler->second == "Linear") return TextureSemantic::Data;
            if (itSrcSampler->second == "Color" || itSrcSampler->second == "sRGB") return TextureSemantic::Color;
        }
        std::string srcTitle = srcNode->title;
        std::transform(srcTitle.begin(), srcTitle.end(), srcTitle.begin(), [](unsigned char c) { return (char)::tolower(c); });
        if (srcTitle.find("normal") != std::string::npos) {
            return TextureSemantic::Normal;
        }
        if (auto* defPin = srcNode->findInputPin("Default")) {
            std::string defPath = defPin->defaultValue;
            std::transform(defPath.begin(), defPath.end(), defPath.begin(), [](unsigned char c) { return (char)::tolower(c); });
            if (defPath.find("normal") != std::string::npos || defPath.find("_norm") != std::string::npos ||
                defPath.find("_n.") != std::string::npos || defPath.find("_nrm") != std::string::npos) {
                return TextureSemantic::Normal;
            }
            if (defPath.find("_rough") != std::string::npos || defPath.find("_metal") != std::string::npos ||
                defPath.find("_ao") != std::string::npos || defPath.find("_orm") != std::string::npos ||
                defPath.find("_mask") != std::string::npos) {
                return TextureSemantic::Data;
            }
        }
    }

    // Check title
    std::string titleLower = node->title;
    std::transform(titleLower.begin(), titleLower.end(), titleLower.begin(), [](unsigned char c) { return (char)::tolower(c); });
    if (titleLower.find("normal") != std::string::npos) {
        return TextureSemantic::Normal;
    }

    // Check texture filename / default value if specified
    if (texPin && !texPin->defaultValue.empty()) {
        std::string pathLower = texPin->defaultValue;
        std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), [](unsigned char c) { return (char)::tolower(c); });
        if (pathLower.find("normal") != std::string::npos ||
            pathLower.find("_norm") != std::string::npos ||
            pathLower.find("_n.") != std::string::npos ||
            pathLower.find("_nrm") != std::string::npos) {
            return TextureSemantic::Normal;
        }
        if (pathLower.find("_rough") != std::string::npos ||
            pathLower.find("_metal") != std::string::npos ||
            pathLower.find("_ao") != std::string::npos ||
            pathLower.find("_orm") != std::string::npos ||
            pathLower.find("_mask") != std::string::npos) {
            return TextureSemantic::Data;
        }
    }

    // Downstream traversal to see where the outputs of this texture sample flow
    std::unordered_set<Engivix::UI::GraphNode*> visitedNodes;
    bool feedsNormal = false;
    bool feedsColor = false;
    bool feedsData = false;

    std::function<void(Engivix::UI::GraphNode*)> traverseDownstream;
    traverseDownstream = [&](Engivix::UI::GraphNode* currNode) {
        if (!currNode || !visitedNodes.insert(currNode).second) return;

        for (auto& outPin : currNode->outputPins) {
            for (auto& link : outPin->links) {
                if (!link || !link->endPin || !link->endPin->node) continue;
                auto* targetNode = link->endPin->node;
                const std::string& targetType = targetNode->nodeType;

                if (targetType == "BlendAngleCorrectedNormals") {
                    feedsNormal = true;
                    return;
                }
                if (targetType == "MaterialOutput") {
                    const std::string& pinName = link->endPin->name;
                    if (pinName == "Normal") {
                        feedsNormal = true;
                    } else if (pinName == "BaseColor" || pinName == "Emissive Color") {
                        feedsColor = true;
                    } else if (pinName == "Metallic" || pinName == "Roughness" || pinName == "Specular" ||
                               pinName == "AmbientOcclusion" || pinName == "Opacity" || pinName == "OpacityMask") {
                        feedsData = true;
                    }
                } else {
                    // Intermediate math or transform node (Lerp, Multiply, Add, ComponentMask, Transform, etc.)
                    traverseDownstream(targetNode);
                }
            }
        }
    };

    traverseDownstream(node);

    if (feedsNormal) return TextureSemantic::Normal;
    if (feedsData && !feedsColor) return TextureSemantic::Data;
    if (feedsColor) return TextureSemantic::Color;

    return TextureSemantic::Color;
}

static std::string GetPinDefaultValue(Engivix::UI::GraphPin* pin) {
    if (!pin) return "0.0";
    auto& dv = pin->defaultValue;
    std::string glslDv = dv;
    std::replace(glslDv.begin(), glslDv.end(), ' ', ',');

    std::vector<std::string> parts;
    size_t start = 0;
    while (start < glslDv.size()) {
        size_t comma = glslDv.find(',', start);
        if (comma == std::string::npos) {
            std::string sub = glslDv.substr(start);
            if (!sub.empty()) parts.push_back(sub);
            break;
        }
        std::string sub = glslDv.substr(start, comma - start);
        if (!sub.empty()) parts.push_back(sub);
        start = comma + 1;
    }

    auto joinParts = [](const std::vector<std::string>& p, size_t maxCount, const std::string& defVal) {
        if (p.empty()) return defVal;
        std::string res;
        size_t count = std::min(maxCount, p.size());
        for (size_t i = 0; i < count; ++i) {
            if (i > 0) res += ", ";
            std::string item = p[i];
            item.erase(0, item.find_first_not_of(" \t\r\n"));
            item.erase(item.find_last_not_of(" \t\r\n") + 1);
            if (item.empty()) {
                item = defVal;
            } else if (item.find('.') == std::string::npos && item.find('e') == std::string::npos && item.find('E') == std::string::npos) {
                item += ".0";
            }
            res += item;
        }
        return res;
    };

    switch (pin->type) {
        case PT::Boolean: return (glslDv == "1" || glslDv == "true" || glslDv == "True") ? "true" : "false";
        case PT::Float: {
            if (parts.empty()) return "0.0";
            std::string item = parts[0];
            item.erase(0, item.find_first_not_of(" \t\r\n"));
            item.erase(item.find_last_not_of(" \t\r\n") + 1);
            if (item.empty()) return "0.0";
            if (item.find('.') == std::string::npos && item.find('e') == std::string::npos && item.find('E') == std::string::npos) {
                item += ".0";
            }
            return item;
        }
        case PT::Vector2: return parts.empty() ? "vec2(0.0)" : "vec2(" + joinParts(parts, 2, "0.0") + ")";
        case PT::Vector3: return parts.empty() ? "vec3(0.0)" : "vec3(" + joinParts(parts, 3, "0.0") + ")";
        case PT::Vector4: return parts.empty() ? "vec4(0.0)" : "vec4(" + joinParts(parts, 4, "0.0") + ")";
        case PT::Object:  return "u_AlbedoMap";
        case PT::Color:   return parts.empty() ? "vec4(0.0)" : "vec4(" + joinParts(parts, 4, "0.0") + ")";
        default: return "float";
    }
}

static std::string GetInputValue(Engivix::UI::GraphPin* pin) {
    if (!pin) return "0.0";
    for (auto& link : pin->links) {
        if (link->startPin) return GetPinVar(link->startPin);
    }
    return GetPinDefaultValue(pin);
}

static std::string GetInputGLSLType(Engivix::UI::GraphPin* pin, std::unordered_set<std::string>& visited, const MaterialGraphCompiler* compiler = nullptr) {
    if (!pin) return "float";
    Engivix::UI::GraphPin* srcPin = pin;
    if (!pin->links.empty() && pin->links.front()->startPin) {
        srcPin = pin->links.front()->startPin;
    }
    
    if (!srcPin->node) {
        switch (srcPin->type) {
            case PT::Float: return "float";
            case PT::Vector2: return "vec2";
            case PT::Vector3: return "vec3";
            case PT::Vector4: return "vec4";
            case PT::Color: return "vec4";
            case PT::Boolean: return "bool";
            default: return "float";
        }
    }

    if (visited.count(srcPin->node->id)) {
        return "float";
    }

    visited.insert(srcPin->node->id);
    
    std::string result = "float";
    if (srcPin->node->nodeType == "ComponentMask") {
        int count = 0;
        auto isTrue = [](Engivix::UI::GraphPin* p) { return p && (p->defaultValue == "1" || p->defaultValue == "true" || p->defaultValue == "True"); };
        if (isTrue(srcPin->node->findInputPin("R"))) count++;
        if (isTrue(srcPin->node->findInputPin("G"))) count++;
        if (isTrue(srcPin->node->findInputPin("B"))) count++;
        if (isTrue(srcPin->node->findInputPin("A"))) count++;
        if (count <= 1) result = "float";
        else result = "vec" + std::to_string(count);
    }
    else if (srcPin->node->nodeType == "AppendVector") {
        std::string typeA = GetInputGLSLType(srcPin->node->findInputPin("A"), visited, compiler);
        std::string typeB = GetInputGLSLType(srcPin->node->findInputPin("B"), visited, compiler);
        int sizeA = typeA == "vec4" ? 4 : typeA == "vec3" ? 3 : typeA == "vec2" ? 2 : 1;
        int sizeB = typeB == "vec4" ? 4 : typeB == "vec3" ? 3 : typeB == "vec2" ? 2 : 1;
        int total = std::min(4, sizeA + sizeB);
        result = "vec" + std::to_string(total);
    }
    else if (srcPin->node->nodeType == "StaticSwitch" ||
             (srcPin->node->nodeType == "StaticSwitchParameter" && srcPin->node->findInputPin("True") && srcPin->node->findInputPin("False"))) {
        bool cond = compiler ? compiler->EvaluateStaticSwitchCondition(srcPin->node) : false;
        auto* activePin = cond ? srcPin->node->findInputPin("True") : srcPin->node->findInputPin("False");
        if (activePin) {
            result = GetInputGLSLType(activePin, visited, compiler);
        }
    }
    else {
        switch (srcPin->type) {
            case PT::Float: result = "float"; break;
            case PT::Vector2: result = "vec2"; break;
            case PT::Vector3: result = "vec3"; break;
            case PT::Vector4: result = "vec4"; break;
            case PT::Color: result = "vec4"; break;
            case PT::Boolean: result = "bool"; break;
            default: result = "float"; break;
        }
    }

    visited.erase(srcPin->node->id);
    return result;
}

static std::string GetInputGLSLType(Engivix::UI::GraphPin* pin, const MaterialGraphCompiler* compiler = nullptr) {
    std::unordered_set<std::string> visited;
    return GetInputGLSLType(pin, visited, compiler);
}

static std::string ResolveHighestType(Engivix::UI::GraphPin* a, Engivix::UI::GraphPin* b, std::unordered_set<std::string>& visited, const MaterialGraphCompiler* compiler = nullptr) {
    std::string typeA = GetInputGLSLType(a, visited, compiler);
    std::string typeB = GetInputGLSLType(b, visited, compiler);
    if (typeA == "vec4" || typeB == "vec4") return "vec4";
    if (typeA == "vec3" || typeB == "vec3") return "vec3";
    if (typeA == "vec2" || typeB == "vec2") return "vec2";
    return "float";
}

static std::string ResolveHighestType(Engivix::UI::GraphPin* a, Engivix::UI::GraphPin* b, const MaterialGraphCompiler* compiler = nullptr) {
    std::unordered_set<std::string> visited;
    return ResolveHighestType(a, b, visited, compiler);
}

static std::string CastToGLSL(const std::string& expr, const std::string& fromType, const std::string& toType) {
    if (fromType == toType || fromType.empty() || toType.empty()) return expr;
    if (toType == "vec4") {
        if (fromType == "vec3") return "vec4(" + expr + ", 1.0)";
        if (fromType == "vec2") return "vec4(" + expr + ", 0.0, 1.0)";
        if (fromType == "float") return "vec4(vec3(" + expr + "), 1.0)";
    } else if (toType == "vec3") {
        if (fromType == "vec4") return "(" + expr + ").rgb";
        if (fromType == "vec2") return "vec3(" + expr + ", 0.0)";
        if (fromType == "float") return "vec3(" + expr + ")";
    } else if (toType == "vec2") {
        if (fromType == "vec4" || fromType == "vec3") return "(" + expr + ").xy";
        if (fromType == "float") return "vec2(" + expr + ")";
    } else if (toType == "float") {
        if (fromType == "vec4" || fromType == "vec3" || fromType == "vec2") return "(" + expr + ").r";
    }
    return expr;
}

MaterialGraphCompiler::MaterialGraphCompiler(Ref<MaterialAsset> mat) : m_Material(std::move(mat)) {}

std::string MaterialGraphCompiler::PinTypeToHLSL(PT pt) const {
    switch (pt) {
        case PT::Float:   return "float";
        case PT::Vector2: return "float2";
        case PT::Vector3: return "float3";
        case PT::Vector4: return "float4";
        case PT::Color:   return "float4";
        case PT::Integer: return "int";
        case PT::Boolean: return "bool";
        case PT::Object:  return "Texture2D";
        default: return "float";
    }
}

std::string MaterialGraphCompiler::PinTypeToGLSL(PT pt) const {
    switch (pt) {
        case PT::Float:   return "float";
        case PT::Vector2: return "vec2";
        case PT::Vector3: return "vec3";
        case PT::Vector4: return "vec4";
        case PT::Color:   return "vec4";
        case PT::Integer: return "int";
        case PT::Boolean: return "bool";
        case PT::Object:  return "sampler2D";
        default: return "float";
    }
}

bool MaterialGraphCompiler::EvaluateStaticSwitchCondition(Engivix::UI::GraphNode* node, std::unordered_set<std::string>& evalVisited) const {
    if (!node) return false;
    if (evalVisited.count(node->id)) return false;
    evalVisited.insert(node->id);

    if (node->nodeType == "StaticSwitchParameter") {
        if (m_Material && !node->title.empty()) {
            auto effective = m_Material->GetEffectiveMaterial();
            if (effective.Data.HasParameter(node->title)) {
                return effective.GetBool(node->title);
            }
            if (m_Material->Data.HasParameter(node->title)) {
                return m_Material->GetBool(node->title);
            }
        }
        auto* defPin = node->findInputPin("Default");
        if (defPin && !defPin->defaultValue.empty()) {
            const std::string& dv = defPin->defaultValue;
            return (dv == "1" || dv == "true" || dv == "True");
        }
        if (node->properties.count("DefaultValue")) {
            const std::string& pv = node->properties.at("DefaultValue");
            return (pv == "1" || pv == "true" || pv == "True");
        }
        return false;
    }

    if (node->nodeType == "StaticSwitch") {
        auto* valPin = node->findInputPin("Value");
        if (!valPin) return false;

        if (!valPin->links.empty() && valPin->links.front()->startPin) {
            auto* startPin = valPin->links.front()->startPin;
            if (startPin && startPin->node) {
                return EvaluateStaticSwitchCondition(startPin->node, evalVisited);
            }
        }

        if (!valPin->defaultValue.empty()) {
            const std::string& dv = valPin->defaultValue;
            return (dv == "1" || dv == "true" || dv == "True");
        }
        return false;
    }

    if (node->nodeType == "ConstantBool") {
        auto* outPin = node->findOutputPin("Value");
        if (outPin && !outPin->defaultValue.empty()) {
            const std::string& dv = outPin->defaultValue;
            return (dv == "1" || dv == "true" || dv == "True");
        }
    }

    return false;
}

bool MaterialGraphCompiler::EvaluateStaticSwitchCondition(Engivix::UI::GraphNode* node) const {
    std::unordered_set<std::string> evalVisited;
    return EvaluateStaticSwitchCondition(node, evalVisited);
}

void MaterialGraphCompiler::CollectNodes(Engivix::UI::GraphNode* node, std::unordered_set<std::string>& visited, std::vector<Engivix::UI::GraphNode*>& order) {
    if (!node || visited.count(node->id)) return;
    visited.insert(node->id);

    bool isStaticSwitch = (node->nodeType == "StaticSwitch") ||
                          (node->nodeType == "StaticSwitchParameter" && node->findInputPin("True") && node->findInputPin("False"));

    if (isStaticSwitch) {
        bool cond = EvaluateStaticSwitchCondition(node);
        auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
        if (activePin) {
            for (auto& link : activePin->links) {
                if (link->startPin && link->startPin->node) {
                    CollectNodes(link->startPin->node, visited, order);
                }
            }
        }
        // Inactive branch is completely pruned (Dead Branch Elimination)
    } else {
        for (auto& pin : node->inputPins) {
            for (auto& link : pin->links) {
                if (link->startPin && link->startPin->node) {
                    CollectNodes(link->startPin->node, visited, order);
                }
            }
        }
    }
    order.push_back(node);
}

static std::string ValidateGraph(Engivix::UI::GraphNode* outputNode, const std::vector<Engivix::UI::GraphNode*>& nodes, const MaterialGraphCompiler* compiler = nullptr) {
    std::stringstream errors;

    // --- Cycle detection ---
    std::unordered_set<std::string> inStack;
    std::unordered_set<std::string> done;
    std::function<bool(Engivix::UI::GraphNode*)> detectCycle;
    detectCycle = [&](Engivix::UI::GraphNode* node) -> bool {
        if (!node) return false;
        if (done.count(node->id)) return false;
        if (inStack.count(node->id)) {
            errors << "Cycle detected at node: " << node->title << " (" << node->nodeType << ")\n";
            return true;
        }
        inStack.insert(node->id);
        bool isStaticSwitch = (node->nodeType == "StaticSwitch") ||
                              (node->nodeType == "StaticSwitchParameter" && node->findInputPin("True") && node->findInputPin("False"));
        if (isStaticSwitch) {
            bool cond = compiler ? compiler->EvaluateStaticSwitchCondition(node) : false;
            auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
            if (activePin) {
                for (auto& link : activePin->links) {
                    if (link->startPin && link->startPin->node) {
                        if (detectCycle(link->startPin->node)) return true;
                    }
                }
            }
        } else {
            for (auto& pin : node->inputPins) {
                for (auto& link : pin->links) {
                    if (link->startPin && link->startPin->node) {
                        if (detectCycle(link->startPin->node)) return true;
                    }
                }
            }
        }
        inStack.erase(node->id);
        done.insert(node->id);
        return false;
    };
    if (detectCycle(outputNode))
        return "Error: Graph contains a cycle\n";

    // --- Type mismatch validation ---
    for (auto* node : nodes) {
        for (auto& pin : node->inputPins) {
            for (auto& link : pin->links) {
                if (link->startPin && link->endPin) {
                    if (pin->type == Engivix::UI::PinType::Execution || link->startPin->type == Engivix::UI::PinType::Execution) continue;
                    if (!Engivix::UI::GraphPin::areTypesCompatible(link->startPin->type, pin->type)) {
                        errors << "Type mismatch - '" << link->startPin->node->title << "' (" << link->startPin->name 
                               << ") connected to '" << node->title << "' (" << pin->name << ")\n";
                    }
                }
            }
        }
    }

    return errors.str();
}

std::string MaterialGraphCompiler::GenerateVariableName(const std::string& nodeId, const std::string& pinName) const {
    return "mat_" + nodeId + "_" + SanitizeName(pinName);
}

void MaterialGraphCompiler::EmitNodeGLSL(Engivix::UI::GraphNode* node, std::stringstream& ss) {
    if (!node) return;
    std::string typeName = node->nodeType;

    if (typeName == "ConstantFloat") {
        ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Constant2Vector") {
        ss << "  vec2 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Constant3Vector") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Constant4Vector") {
        ss << "  vec4 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Add" || typeName == "Multiply" || typeName == "Subtract" || typeName == "Divide") {
        char op = typeName == "Add" ? '+' : typeName == "Multiply" ? '*' : typeName == "Subtract" ? '-' : '/';
        std::string outType = ResolveHighestType(node->findInputPin("A"), node->findInputPin("B"), this);
        std::string typeA = GetInputGLSLType(node->findInputPin("A"), this);
        std::string typeB = GetInputGLSLType(node->findInputPin("B"), this);
        std::string valA = CastToGLSL(GetInputValue(node->findInputPin("A")), typeA, outType);
        std::string valB = CastToGLSL(GetInputValue(node->findInputPin("B")), typeB, outType);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = (" << valA << " " << op << " " << valB << ");\n";
    } else if (typeName == "Power") {
        std::string outType = GetInputGLSLType(node->findInputPin("Base"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = pow(" << GetInputValue(node->findInputPin("Base")) << ", " << GetInputValue(node->findInputPin("Exp")) << ");\n";
    } else if (typeName == "Saturate") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = clamp(" << GetInputValue(node->findInputPin("Value")) << ", 0.0, 1.0);\n";
    } else if (typeName == "Clamp") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = clamp(" << GetInputValue(node->findInputPin("Value")) << ", " << GetInputValue(node->findInputPin("Min")) << ", " << GetInputValue(node->findInputPin("Max")) << ");\n";
    } else if (typeName == "Abs") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = abs(" << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Lerp" || typeName == "LinearInterpolate") {
        std::string outType = ResolveHighestType(node->findInputPin("A"), node->findInputPin("B"), this);
        std::string typeA = GetInputGLSLType(node->findInputPin("A"), this);
        std::string typeB = GetInputGLSLType(node->findInputPin("B"), this);
        std::string valA = CastToGLSL(GetInputValue(node->findInputPin("A")), typeA, outType);
        std::string valB = CastToGLSL(GetInputValue(node->findInputPin("B")), typeB, outType);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = mix(" << valA << ", " << valB << ", " << GetInputValue(node->findInputPin("Alpha")) << ");\n";
    } else if (typeName == "OneMinus") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = 1.0 - " << GetInputValue(node->findInputPin("Value")) << ";\n";
    } else if (typeName == "Dot" || typeName == "DotProduct") {
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = dot(" << GetInputValue(node->findInputPin("A")) << ", " << GetInputValue(node->findInputPin("B")) << ");\n";
    } else if (typeName == "Normalize") {
        std::string outType = GetInputGLSLType(node->findInputPin("Vector"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = normalize(" << GetInputValue(node->findInputPin("Vector")) << ");\n";
    } else if (typeName == "Cross" || typeName == "CrossProduct") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = cross(" << GetInputValue(node->findInputPin("A")) << ", " << GetInputValue(node->findInputPin("B")) << ");\n";
    } else if (typeName == "ComponentMask") {
        auto inVal = GetInputValue(node->findInputPin("Input"));
        std::string mask = "";
        auto isTrue = [](Engivix::UI::GraphPin* p) { return p && (p->defaultValue == "1" || p->defaultValue == "true" || p->defaultValue == "True"); };
        if (isTrue(node->findInputPin("R"))) mask += "x";
        if (isTrue(node->findInputPin("G"))) mask += "y";
        if (isTrue(node->findInputPin("B"))) mask += "z";
        if (isTrue(node->findInputPin("A"))) mask += "w";
        if (mask.empty()) mask = "x";
        
        std::string outType = mask.length() == 1 ? "float" : "vec" + std::to_string(mask.length());
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = " << inVal << "." << mask << ";\n";
    } else if (typeName == "AppendVector") {
        std::string typeA = GetInputGLSLType(node->findInputPin("A"), this);
        std::string typeB = GetInputGLSLType(node->findInputPin("B"), this);
        int sizeA = typeA == "vec4" ? 4 : typeA == "vec3" ? 3 : typeA == "vec2" ? 2 : 1;
        int sizeB = typeB == "vec4" ? 4 : typeB == "vec3" ? 3 : typeB == "vec2" ? 2 : 1;
        int totalSize = std::min(4, sizeA + sizeB);
        std::string outType = "vec" + std::to_string(totalSize);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = " << outType << "(" << GetInputValue(node->findInputPin("A")) << ", " << GetInputValue(node->findInputPin("B")) << ");\n";
    } else if (typeName == "TextureCoordinate") {
        ss << "  vec2 " << GetPinVar(node->findOutputPin("UV")) << " = v_TexCoord;\n";
    } else if (typeName == "TextureSample" || typeName == "NormalMapSample") {
        auto uvPin = node->findInputPin("UVs");
        std::string uvVal = (uvPin && !uvPin->links.empty()) ? GetInputValue(uvPin) : "v_TexCoord";
        auto texPin = node->findInputPin("Texture");
        std::string texSampler = "u_AlbedoMap";
        if (texPin && !texPin->links.empty()) {
            texSampler = GetInputValue(texPin);
        } else if (texPin && !texPin->defaultValue.empty()) {
            texSampler = "u_mat_" + node->id + "_Tex";
        }
        TextureSemantic sem = DetermineTextureSemantic(node);
        auto* rgbaPin = node->findOutputPin("RGBA");
        std::string outVar = rgbaPin ? GetPinVar(rgbaPin) : ("mat_" + node->id + "_RGBA");
        std::string rawVar = outVar + "_raw";

        ss << "  vec4 " << rawVar << " = texture(" << texSampler << ", " << uvVal << ");\n";
        if (sem == TextureSemantic::Normal) {
            ss << "  vec4 " << outVar << " = vec4(" << rawVar << ".xyz * 2.0 - 1.0, " << rawVar << ".a);\n";
        } else if (sem == TextureSemantic::Color) {
            ss << "  vec4 " << outVar << " = vec4(sRGBToLinear(" << rawVar << ".rgb), " << rawVar << ".a);\n";
        } else {
            ss << "  vec4 " << outVar << " = " << rawVar << ";\n";
        }

        auto* rgbPin = node->findOutputPin("RGB");
        if (rgbPin) {
            ss << "  vec3 " << GetPinVar(rgbPin) << " = " << outVar << ".rgb;\n";
        }
        auto* resPin = node->findOutputPin("Result");
        if (resPin) {
            ss << "  vec3 " << GetPinVar(resPin) << " = " << outVar << ".rgb;\n";
        }
        auto* normPin = node->findOutputPin("Normal");
        if (normPin) {
            ss << "  vec3 " << GetPinVar(normPin) << " = " << outVar << ".rgb;\n";
        }
        if (auto* rPin = node->findOutputPin("R")) ss << "  float " << GetPinVar(rPin) << " = " << outVar << ".r;\n";
        if (auto* gPin = node->findOutputPin("G")) ss << "  float " << GetPinVar(gPin) << " = " << outVar << ".g;\n";
        if (auto* bPin = node->findOutputPin("B")) ss << "  float " << GetPinVar(bPin) << " = " << outVar << ".b;\n";
        if (auto* aPin = node->findOutputPin("A")) ss << "  float " << GetPinVar(aPin) << " = " << outVar << ".a;\n";
    } else if (typeName == "Fresnel") {
        auto normPin = node->findInputPin("Normal");
        std::string normVal = (normPin && !normPin->links.empty()) ? GetInputValue(normPin) : "v_Normal";
        auto expPin = node->findInputPin("Exponent");
        if (!expPin) expPin = node->findInputPin("Power");
        std::string expVal = (expPin && (!expPin->links.empty() || !expPin->defaultValue.empty())) ? GetInputValue(expPin) : "5.0";
        auto f0Pin = node->findInputPin("BaseReflectFraction");
        std::string f0Val = (f0Pin && (!f0Pin->links.empty() || !f0Pin->defaultValue.empty())) ? GetInputValue(f0Pin) : "0.04";
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  float " << outVar << "_ndotv = clamp(dot(normalize(" << normVal << "), normalize(u_CameraPos - v_WorldPos)), 0.0, 1.0);\n";
        ss << "  float " << outVar << " = (" << f0Val << ") + (1.0 - (" << f0Val << ")) * pow(1.0 - " << outVar << "_ndotv, " << expVal << ");\n";
    } else if (typeName == "Desaturation") {
        auto col = GetInputValue(node->findInputPin("Color"));
        auto frac = GetInputValue(node->findInputPin("Fraction"));
        std::string inType = GetInputGLSLType(node->findInputPin("Color"), this);
        if (inType == "vec4") {
            std::string outVar = GetPinVar(node->findOutputPin("Result"));
            ss << "  vec3 " << outVar << "_rgb_ = mix(" << col << ".rgb, vec3(dot(" << col << ".rgb, vec3(0.299, 0.587, 0.114))), " << frac << ");\n";
            ss << "  vec4 " << outVar << " = vec4(" << outVar << "_rgb_, " << col << ".a);\n";
        } else {
            ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = mix(" << col << ", vec3(dot(" << col << ", vec3(0.299, 0.587, 0.114))), " << frac << ");\n";
        }
    } else if (typeName == "Time") {
        ss << "  float " << GetPinVar(node->findOutputPin("Time")) << " = " << m_CurrentTimeVariable << ";\n";
    } else if (typeName == "WorldPosition") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Position")) << " = v_WorldPos;\n";
    } else if (typeName == "VertexNormalWS") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Normal")) << " = v_Normal;\n";
    } else if (typeName == "CameraPositionWS") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Position")) << " = u_CameraPos;\n";
    } else if (typeName == "CameraVectorWS") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Vector")) << " = normalize(u_CameraPos - v_WorldPos);\n";
    } else if (typeName == "ScalarParameter") {
        auto* defPin = node->findInputPin("Default");
        if (defPin && !defPin->links.empty()) {
            ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = " << GetInputValue(defPin) << ";\n";
        } else {
            ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = u_" << SanitizeName(node->title) << ";\n";
        }
    } else if (typeName == "VectorParameter") {
        auto* defPin = node->findInputPin("Default");
        if (defPin && !defPin->links.empty()) {
            ss << "  vec3 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetInputValue(defPin) << ";\n";
        } else {
            ss << "  vec3 " << GetPinVar(node->findOutputPin("Value")) << " = u_" << SanitizeName(node->title) << ";\n";
        }
    } else if (typeName == "Texture2DParameter") {
        // Sampler uniform declared in preamble; GetPinVar resolves output to u_<title> directly
    } else if (typeName == "TextureObject") {
        // Sampler uniform declared in preamble; GetPinVar resolves output to u_mat_<id>_Texture directly
    } else if (typeName == "Sine") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = sin(" << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Cosine") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = cos(" << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Floor") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = floor(" << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Ceil") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = ceil(" << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Frac") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = fract(" << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "SmoothStep") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = smoothstep(" << GetInputValue(node->findInputPin("Min")) << ", " << GetInputValue(node->findInputPin("Max")) << ", " << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Min") {
        std::string outType = ResolveHighestType(node->findInputPin("A"), node->findInputPin("B"), this);
        std::string typeA = GetInputGLSLType(node->findInputPin("A"), this);
        std::string typeB = GetInputGLSLType(node->findInputPin("B"), this);
        std::string valA = CastToGLSL(GetInputValue(node->findInputPin("A")), typeA, outType);
        std::string valB = CastToGLSL(GetInputValue(node->findInputPin("B")), typeB, outType);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = min(" << valA << ", " << valB << ");\n";
    } else if (typeName == "Max") {
        std::string outType = ResolveHighestType(node->findInputPin("A"), node->findInputPin("B"), this);
        std::string typeA = GetInputGLSLType(node->findInputPin("A"), this);
        std::string typeB = GetInputGLSLType(node->findInputPin("B"), this);
        std::string valA = CastToGLSL(GetInputValue(node->findInputPin("A")), typeA, outType);
        std::string valB = CastToGLSL(GetInputValue(node->findInputPin("B")), typeB, outType);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = max(" << valA << ", " << valB << ");\n";
    } else if (typeName == "Panner") {
        auto coordPin = node->findInputPin("Coordinate");
        std::string coord = (coordPin && !coordPin->links.empty()) ? GetInputValue(coordPin) : "v_TexCoord";
        std::string timeVal = GetInputValue(node->findInputPin("Time"));
        if (timeVal == "0.0" || timeVal == "0") timeVal = m_CurrentTimeVariable;
        ss << "  vec2 " << GetPinVar(node->findOutputPin("Result")) << " = " << coord << " + vec2(" << GetInputValue(node->findInputPin("Speed X")) << ", " << GetInputValue(node->findInputPin("Speed Y")) << ") * " << timeVal << ";\n";
    } else if (typeName == "MakeFloat3") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = vec3(" << GetInputValue(node->findInputPin("R")) << ", " << GetInputValue(node->findInputPin("G")) << ", " << GetInputValue(node->findInputPin("B")) << ");\n";
    } else if (typeName == "MakeFloat4") {
        ss << "  vec4 " << GetPinVar(node->findOutputPin("Result")) << " = vec4(" << GetInputValue(node->findInputPin("R")) << ", " << GetInputValue(node->findInputPin("G")) << ", " << GetInputValue(node->findInputPin("B")) << ", " << GetInputValue(node->findInputPin("A")) << ");\n";
    } else if (typeName == "StaticSwitchParameter") {
        if (node->findInputPin("True") && node->findInputPin("False")) {
            bool cond = EvaluateStaticSwitchCondition(node);
            auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
            std::string outType = GetInputGLSLType(activePin, this);
            std::string activeVal = GetInputValue(activePin);
            if (activeVal.empty() || activeVal == "0.0") activeVal = GetPinDefaultValue(activePin);
            auto* resPin = node->findOutputPin("Result");
            if (resPin) {
                ss << "  // StaticSwitchParameter [" << node->title << " = " << (cond ? "true" : "false") << "] (Branch Eliminated)\n";
                ss << "  " << outType << " " << GetPinVar(resPin) << " = " << activeVal << ";\n";
            }
        } else {
            bool cond = EvaluateStaticSwitchCondition(node);
            auto* valPin = node->findOutputPin("Value");
            if (valPin) ss << "  bool " << GetPinVar(valPin) << " = " << (cond ? "true" : "false") << ";\n";
        }
    } else if (typeName == "StaticSwitch") {
        bool cond = EvaluateStaticSwitchCondition(node);
        auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
        std::string outType = GetInputGLSLType(activePin, this);
        std::string activeVal = GetInputValue(activePin);
        if (activeVal.empty() || activeVal == "0.0") activeVal = GetPinDefaultValue(activePin);
        auto* resPin = node->findOutputPin("Result");
        if (resPin) {
            ss << "  // StaticSwitch [" << (cond ? "True" : "False") << " branch active] (Branch Eliminated)\n";
            ss << "  " << outType << " " << GetPinVar(resPin) << " = " << activeVal << ";\n";
        }
    } else if (typeName == "If") {
        std::string outType = ResolveHighestType(node->findInputPin("A >= B"), node->findInputPin("A < B"), this);
        auto aPin = node->findInputPin("A");
        auto bPin = node->findInputPin("B");
        auto gtePin = node->findInputPin("A >= B");
        auto eqPin = node->findInputPin("A == B");
        auto ltPin = node->findInputPin("A < B");
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = (" << GetInputValue(aPin) << " > " << GetInputValue(bPin) << ") ? (" << GetInputValue(gtePin) << ") : (abs(" << GetInputValue(aPin) << " - " << GetInputValue(bPin) << ") < 0.00001 ? (" << GetInputValue(eqPin) << ") : (" << GetInputValue(ltPin) << "));\n";
    } else if (typeName == "Rotator") {
        auto coordPin = node->findInputPin("Coordinate");
        std::string coord = (coordPin && !coordPin->links.empty()) ? GetInputValue(coordPin) : "v_TexCoord";
        std::string timeVal = GetInputValue(node->findInputPin("Time"));
        if (timeVal == "0.0" || timeVal == "0") timeVal = m_CurrentTimeVariable;
        std::string speed = GetInputValue(node->findInputPin("Speed"));
        std::string center = GetInputValue(node->findInputPin("Center"));
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  vec2 " << outVar << "_c = " << coord << " - (" << center << ");\n";
        ss << "  float " << outVar << "_a = (" << timeVal << ") * (" << speed << ") * 6.2831853;\n";
        ss << "  float " << outVar << "_cos = cos(" << outVar << "_a);\n";
        ss << "  float " << outVar << "_sin = sin(" << outVar << "_a);\n";
        ss << "  vec2 " << outVar << " = vec2(" << outVar << "_c.x * " << outVar << "_cos - " << outVar << "_c.y * " << outVar << "_sin, "
           << outVar << "_c.x * " << outVar << "_sin + " << outVar << "_c.y * " << outVar << "_cos) + (" << center << ");\n";
    } else if (typeName == "Step") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = step(" << GetInputValue(node->findInputPin("Edge")) << ", " << GetInputValue(node->findInputPin("Value")) << ");\n";
    } else if (typeName == "Distance") {
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = distance(" << GetInputValue(node->findInputPin("A")) << ", " << GetInputValue(node->findInputPin("B")) << ");\n";
    } else if (typeName == "Length") {
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = length(" << GetInputValue(node->findInputPin("Vector")) << ");\n";
    } else if (typeName == "VertexColor") {
        ss << "  vec4 " << GetPinVar(node->findOutputPin("RGBA")) << " = vec4(1.0);\n";
        ss << "  float " << GetPinVar(node->findOutputPin("R")) << " = " << GetPinVar(node->findOutputPin("RGBA")) << ".r;\n";
        ss << "  float " << GetPinVar(node->findOutputPin("G")) << " = " << GetPinVar(node->findOutputPin("RGBA")) << ".g;\n";
        ss << "  float " << GetPinVar(node->findOutputPin("B")) << " = " << GetPinVar(node->findOutputPin("RGBA")) << ".b;\n";
        ss << "  float " << GetPinVar(node->findOutputPin("A")) << " = " << GetPinVar(node->findOutputPin("RGBA")) << ".a;\n";
    } else if (typeName == "BlendAngleCorrectedNormals") {
        auto basePin = node->findInputPin("BaseNormal");
        auto detPin = node->findInputPin("DetailNormal");
        std::string baseVal = (basePin && (!basePin->links.empty() || !basePin->defaultValue.empty())) ? GetInputValue(basePin) : "vec3(0.0, 0.0, 1.0)";
        std::string detVal = (detPin && (!detPin->links.empty() || !detPin->defaultValue.empty())) ? GetInputValue(detPin) : "vec3(0.0, 0.0, 1.0)";
        std::string baseType = GetInputGLSLType(basePin, this);
        std::string detType = GetInputGLSLType(detPin, this);
        if (baseType == "vec4") baseVal = "(" + baseVal + ").xyz";
        if (detType == "vec4") detVal = "(" + detVal + ").xyz";
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = BlendAngleCorrectedNormals(" << baseVal << ", " << detVal << ");\n";
    } else if (typeName == "BumpOffset") {
        auto coordPin = node->findInputPin("Coordinate");
        std::string coord = (coordPin && !coordPin->links.empty()) ? GetInputValue(coordPin) : "v_TexCoord";
        std::string height = GetInputValue(node->findInputPin("Height"));
        std::string heightRatio = GetInputValue(node->findInputPin("HeightRatio"));
        std::string refPlane = GetInputValue(node->findInputPin("ReferencePlane"));
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  vec3 " << outVar << "_vTS = transpose(v_TBN) * normalize(u_CameraPos - v_WorldPos);\n";
        ss << "  vec2 " << outVar << "_off = ((" << height << ") - (" << refPlane << ")) * (" << outVar << "_vTS.xy / max(abs(" << outVar << "_vTS.z), 0.0001)) * (" << heightRatio << ");\n";
        ss << "  vec2 " << outVar << " = " << coord << " + " << outVar << "_off;\n";
    } else if (typeName == "Noise") {
        auto uvPin = node->findInputPin("Coordinate");
        std::string uvVal = (uvPin && !uvPin->links.empty()) ? GetInputValue(uvPin) : "v_TexCoord";
        auto scalePin = node->findInputPin("Scale");
        std::string scaleVal = (scalePin && (!scalePin->links.empty() || !scalePin->defaultValue.empty())) ? GetInputValue(scalePin) : "1.0";
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = ValueNoise2D((" << uvVal << ") * (" << scaleVal << "));\n";
    } else if (typeName == "TransformVector" || typeName == "Transform") {
        auto vPin = node->findInputPin("Vector");
        std::string vVal = (vPin && !vPin->links.empty()) ? GetInputValue(vPin) : "vec3(0.0, 0.0, 1.0)";
        auto t2wPin = node->findInputPin("TangentToWorld");
        bool t2w = !t2wPin || (t2wPin->defaultValue != "0" && t2wPin->defaultValue != "false");
        if (t2w) {
            ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = v_TBN * (" << vVal << ");\n";
        } else {
            ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = transpose(v_TBN) * (" << vVal << ");\n";
        }
    } else if (typeName == "MapRange") {
        std::string outType = GetInputGLSLType(node->findInputPin("Value"), this);
        std::string val = GetInputValue(node->findInputPin("Value"));
        std::string inMin = GetInputValue(node->findInputPin("InRangeMin"));
        std::string inMax = GetInputValue(node->findInputPin("InRangeMax"));
        std::string outMin = GetInputValue(node->findInputPin("OutRangeMin"));
        std::string outMax = GetInputValue(node->findInputPin("OutRangeMax"));
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  " << outType << " " << outVar << " = mix(" << outMin << ", " << outMax << ", clamp((" << val << " - (" << inMin << ")) / max(" << inMax << " - (" << inMin << "), 0.00001), 0.0, 1.0));\n";
    } else if (typeName == "MultiplyAdd") {
        std::string outType = ResolveHighestType(node->findInputPin("A"), node->findInputPin("B"), this);
        std::string valA = GetInputValue(node->findInputPin("A"));
        std::string valB = GetInputValue(node->findInputPin("B"));
        std::string valC = GetInputValue(node->findInputPin("C"));
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = ((" << valA << ") * (" << valB << ")) + (" << valC << ");\n";
    } else if (typeName == "DepthFade") {
        std::string inVal = GetInputValue(node->findInputPin("In"));
        std::string fadeDist = GetInputValue(node->findInputPin("FadeDistance"));
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = clamp(v_ViewDepth / max(" << fadeDist << ", 0.001), 0.0, 1.0) * (" << inVal << ");\n";
    } else if (typeName == "PixelDepth") {
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = v_ViewDepth;\n";
    } else if (typeName == "BlackBody") {
        std::string tempVal = GetInputValue(node->findInputPin("Temp"));
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Result")) << " = BlackBody(" << tempVal << ");\n";
    } else if (typeName == "CustomRotator") {
        auto uvPin = node->findInputPin("UVs");
        std::string uvVal = (uvPin && !uvPin->links.empty()) ? GetInputValue(uvPin) : "v_TexCoord";
        std::string center = GetInputValue(node->findInputPin("RotationCenter"));
        std::string angle = GetInputValue(node->findInputPin("RotationAngle"));
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  vec2 " << outVar << "_c = " << uvVal << " - (" << center << ");\n";
        ss << "  float " << outVar << "_a = (" << angle << ") * 6.2831853;\n";
        ss << "  vec2 " << outVar << " = vec2(" << outVar << "_c.x * cos(" << outVar << "_a) - " << outVar << "_c.y * sin(" << outVar << "_a), "
           << outVar << "_c.x * sin(" << outVar << "_a) + " << outVar << "_c.y * cos(" << outVar << "_a)) + (" << center << ");\n";
    } else if (typeName == "Custom" || typeName == "CustomGLSL") {
        auto codePin = node->findInputPin("Code");
        std::string userCode = (codePin && !codePin->defaultValue.empty()) ? codePin->defaultValue : "return A * B;";
        std::string valA = GetInputValue(node->findInputPin("A"));
        std::string valB = GetInputValue(node->findInputPin("B"));
        if (valA.empty()) valA = "vec3(1.0)";
        if (valB.empty()) valB = "1.0";

        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  // Custom GLSL Node (" << node->title << ")\n";
        ss << "  vec3 " << outVar << ";\n";
        ss << "  {\n";
        ss << "    vec3 A = " << valA << ";\n";
        ss << "    float B = " << valB << ";\n";

        size_t retPos = userCode.find("return ");
        if (retPos != std::string::npos) {
            std::string expr = userCode.substr(retPos + 7);
            while (!expr.empty() && (expr.back() == ';' || expr.back() == ' ' || expr.back() == '\n' || expr.back() == '\r')) {
                expr.pop_back();
            }
            ss << "    " << outVar << " = (" << expr << ");\n";
        } else {
            ss << "    " << outVar << " = (" << userCode << ");\n";
        }
        ss << "  }\n";
    } else {
        ENG_CORE_WARN("MaterialGraphCompiler: Unhandled node type '{}' - no GLSL emitted", typeName);
    }
}

static std::string GenerateVertexOffsetGLSL(Engivix::UI::GraphPin* wpoPin, const std::vector<Engivix::UI::GraphNode*>& orderWPO, MaterialGraphCompiler* compiler = nullptr) {
    std::stringstream ss;
    ss << "vec3 ComputeVertexOffsetWithTime(float curTime) {\n";
    if (orderWPO.empty()) {
        if (wpoPin && !wpoPin->defaultValue.empty() && wpoPin->defaultValue != "0,0,0" && wpoPin->defaultValue != "0.0") {
            ss << "  return " << GetPinDefaultValue(wpoPin) << ";\n";
        } else {
            ss << "  return vec3(0.0);\n";
        }
    } else {
        if (compiler) compiler->m_CurrentTimeVariable = "curTime";
        for (auto* node : orderWPO) {
            ss << "  // " << node->title << " (" << node->nodeType << ")\n";
            if (compiler) {
                compiler->EmitNodeGLSL(node, ss);
            }
        }
        if (compiler) compiler->m_CurrentTimeVariable = "u_Time";
        std::string retVal = GetInputValue(wpoPin);
        if (wpoPin && !wpoPin->links.empty() && wpoPin->links[0]->startPin) {
            auto sType = wpoPin->links[0]->startPin->type;
            if (sType == PT::Vector4 || sType == PT::Color) {
                retVal += ".xyz";
            } else if (sType == PT::Float) {
                retVal = "vec3(" + retVal + ")";
            }
        }
        ss << "  return " << retVal << ";\n";
    }
    ss << "}\n\n";
    ss << "vec3 ComputeVertexOffset() {\n";
    ss << "  return ComputeVertexOffsetWithTime(u_Time);\n";
    ss << "}\n\n";
    ss << "vec3 ComputePrevVertexOffset() {\n";
    ss << "  return ComputeVertexOffsetWithTime(u_PrevTime);\n";
    ss << "}\n";
    return ss.str();
}

std::string MaterialGraphCompiler::CompileToEXSH(Ref<Engivix::UI::Graph> graph) {
    if (!graph) return "";
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    std::string sig = GenerateGraphSignature(graph);
    if (sig == m_CachedSignatureEXSH) {
        return m_CachedEXSH;
    }

    bool isDeferred = true;
    if (m_Material) {
        if (m_Material->Properties.BlendMode == EBlendMode::Translucent ||
            m_Material->Properties.BlendMode == EBlendMode::Additive ||
            m_Material->Properties.BlendMode == EBlendMode::Modulate) {
            isDeferred = false;
        }
    }

    std::string materialGLSL = CompileToGLSL(graph);
    bool compilationFailed = materialGLSL.empty() || materialGLSL.find("void ComputeMaterial()") == std::string::npos;
    if (compilationFailed) {
        ENG_CORE_ERROR("MaterialGraph compilation failed, using magenta fallback material. Error:\n{0}", materialGLSL);
        
        std::stringstream fallbackExsh;
        fallbackExsh << "#type common\n";
        fallbackExsh << "#include \"ColorUtils.exsh\"\n";
        fallbackExsh << "#include \"Random.exsh\"\n\n";

        fallbackExsh << "#type vertex\n";
        fallbackExsh << "layout(location = 0) in vec3 a_Position;\n";
        fallbackExsh << "layout(location = 1) in vec3 a_Normal;\n";
        fallbackExsh << "layout(location = 2) in vec2 a_TexCoord;\n";
        fallbackExsh << "layout(location = 3) in vec3 a_Tangent;\n";
        fallbackExsh << "layout(location = 4) in vec3 a_Bitangent;\n";
        fallbackExsh << "layout(location = 5) in mat4 a_InstanceTransform;\n";
        fallbackExsh << "layout(location = 9) in int a_InstanceEntityID;\n";
        fallbackExsh << "layout(location = 10) in mat4 a_InstancePrevTransform;\n";
        fallbackExsh << "layout(location = 14) in ivec4 a_BoneIDs;\n";
        fallbackExsh << "layout(location = 15) in vec4 a_BoneWeights;\n\n";
        fallbackExsh << "#define MAX_BONES 100\n";
        fallbackExsh << "uniform mat4 u_BoneMatrices[MAX_BONES];\n";
        fallbackExsh << "uniform int u_IsAnimated;\n";
        fallbackExsh << "uniform int u_ShadowPass;\n";
        fallbackExsh << "uniform mat4 u_LightSpaceMatrix;\n";
        fallbackExsh << "uniform float u_Time;\n";
        fallbackExsh << "uniform float u_PrevTime;\n\n";
        fallbackExsh << "layout(std140) uniform CameraBlock {\n";
        fallbackExsh << "    mat4 u_ViewProjection;\n";
        fallbackExsh << "    mat4 u_View;\n";
        fallbackExsh << "    mat4 u_Projection;\n";
        fallbackExsh << "    mat4 u_InvViewProjection;\n";
        fallbackExsh << "    mat4 u_PrevViewProjection;\n";
        fallbackExsh << "    mat4 u_UnjitteredViewProjection;\n";
        fallbackExsh << "    mat4 u_PrevUnjitteredViewProjection;\n";
        fallbackExsh << "    vec4 CameraPosBlock;\n";
        fallbackExsh << "};\n\n";
        fallbackExsh << "out vec3 v_WorldPos;\n";
        fallbackExsh << "out vec3 v_Normal;\n";
        fallbackExsh << "out vec2 v_TexCoord;\n";
        fallbackExsh << "out mat3 v_TBN;\n";
        fallbackExsh << "flat out int v_EntityID;\n";
        fallbackExsh << "out vec4 v_CurrentClipPos;\n";
        fallbackExsh << "out vec4 v_PrevClipPos;\n";
        fallbackExsh << "out float v_ViewDepth;\n\n";
        fallbackExsh << "vec3 ComputeVertexOffsetWithTime(float curTime) {\n";
        fallbackExsh << "    return vec3(0.0);\n";
        fallbackExsh << "}\n\n";
        fallbackExsh << "vec3 ComputeVertexOffset() {\n";
        fallbackExsh << "    return ComputeVertexOffsetWithTime(u_Time);\n";
        fallbackExsh << "}\n\n";
        fallbackExsh << "vec3 ComputePrevVertexOffset() {\n";
        fallbackExsh << "    return ComputeVertexOffsetWithTime(u_PrevTime);\n";
        fallbackExsh << "}\n\n";
        fallbackExsh << "void main() {\n";
        fallbackExsh << "    vec4 localPos = vec4(a_Position, 1.0);\n";
        fallbackExsh << "    if (u_IsAnimated == 1) {\n";
        fallbackExsh << "        mat4 boneTransform = mat4(0.0);\n";
        fallbackExsh << "        float totalWeight = a_BoneWeights.x + a_BoneWeights.y + a_BoneWeights.z + a_BoneWeights.w;\n";
        fallbackExsh << "        if (totalWeight > 0.0) {\n";
        fallbackExsh << "            for (int i = 0; i < 4; ++i) {\n";
        fallbackExsh << "                int boneID = a_BoneIDs[i];\n";
        fallbackExsh << "                float weight = a_BoneWeights[i];\n";
        fallbackExsh << "                if (boneID >= 0 && boneID < MAX_BONES && weight > 0.0) boneTransform += u_BoneMatrices[boneID] * weight;\n";
        fallbackExsh << "            }\n";
        fallbackExsh << "            localPos = boneTransform * vec4(a_Position, 1.0);\n";
        fallbackExsh << "        }\n";
        fallbackExsh << "    }\n";
        fallbackExsh << "    vec4 worldPos = a_InstanceTransform * localPos;\n";
        fallbackExsh << "    vec4 prevWorldPos = a_InstancePrevTransform * localPos;\n";
        fallbackExsh << "    mat3 normalMatrix = mat3(transpose(inverse(a_InstanceTransform)));\n";
        fallbackExsh << "    vec3 N_in = normalize(vec3(normalMatrix * a_Normal));\n";
        fallbackExsh << "    vec3 T = normalize(vec3(normalMatrix * a_Tangent));\n";
        fallbackExsh << "    T = normalize(T - dot(T, N_in) * N_in);\n";
        fallbackExsh << "    vec3 B_mesh = vec3(normalMatrix * a_Bitangent);\n";
        fallbackExsh << "    float handedness = (dot(cross(N_in, T), B_mesh) < 0.0) ? -1.0 : 1.0;\n";
        fallbackExsh << "    vec3 B = cross(N_in, T) * handedness;\n";
        fallbackExsh << "    v_TBN = mat3(T, B, N_in);\n";
        fallbackExsh << "    v_Normal = N_in;\n";
        fallbackExsh << "    v_TexCoord = a_TexCoord;\n";
        fallbackExsh << "    v_EntityID = a_InstanceEntityID;\n";
        fallbackExsh << "    vec3 mat_WorldPositionOffset = ComputeVertexOffset();\n";
        fallbackExsh << "    vec3 mat_PrevWorldPositionOffset = ComputePrevVertexOffset();\n";
        fallbackExsh << "    worldPos.xyz += mat_WorldPositionOffset;\n";
        fallbackExsh << "    prevWorldPos.xyz += mat_PrevWorldPositionOffset;\n";
        fallbackExsh << "    v_WorldPos = worldPos.xyz;\n";
        fallbackExsh << "    if (u_ShadowPass == 1) {\n";
        fallbackExsh << "        gl_Position = u_LightSpaceMatrix * worldPos;\n";
        fallbackExsh << "    } else {\n";
        fallbackExsh << "        gl_Position = u_ViewProjection * worldPos;\n";
        fallbackExsh << "    }\n";
        fallbackExsh << "    v_CurrentClipPos = u_UnjitteredViewProjection * worldPos;\n";
        fallbackExsh << "    v_PrevClipPos = u_PrevUnjitteredViewProjection * prevWorldPos;\n";
        fallbackExsh << "    vec4 viewPos = u_View * worldPos;\n";
        fallbackExsh << "    v_ViewDepth = -viewPos.z;\n";
        fallbackExsh << "}\n\n";

        fallbackExsh << "#type fragment\n";
        fallbackExsh << "in vec3 v_WorldPos;\n";
        fallbackExsh << "in vec3 v_Normal;\n";
        fallbackExsh << "in vec2 v_TexCoord;\n";
        fallbackExsh << "in mat3 v_TBN;\n";
        fallbackExsh << "flat in int v_EntityID;\n";
        fallbackExsh << "in vec4 v_CurrentClipPos;\n";
        fallbackExsh << "in vec4 v_PrevClipPos;\n";
        fallbackExsh << "in float v_ViewDepth;\n\n";

        fallbackExsh << "vec3 mat_BaseColor;\n";
        fallbackExsh << "float mat_Opacity;\n\n";
        fallbackExsh << "void ComputeMaterial() {\n";
        fallbackExsh << "    mat_BaseColor = vec3(1.0, 0.0, 1.0); // Neon magenta fallback\n";
        fallbackExsh << "    mat_Opacity = 1.0;\n";
        fallbackExsh << "}\n\n";

        if (isDeferred) {
            fallbackExsh << "uniform int u_TwoSided;\n";
            fallbackExsh << "uniform int u_TonemapOutput;\n\n";
            fallbackExsh << "vec2 OctWrap(vec2 v) {\n";
            fallbackExsh << "    return (vec2(1.0) - abs(v.yx)) * (step(vec2(0.0), v) * 2.0 - vec2(1.0));\n";
            fallbackExsh << "}\n";
            fallbackExsh << "vec2 EncodeNormalOctahedron(vec3 n) {\n";
            fallbackExsh << "    n /= (abs(n.x) + abs(n.y) + abs(n.z));\n";
            fallbackExsh << "    vec2 oct = (n.z >= 0.0) ? n.xy : OctWrap(n.xy);\n";
            fallbackExsh << "    return oct * 0.5 + 0.5;\n";
            fallbackExsh << "}\n\n";
            fallbackExsh << "layout(location = 0) out vec4 GBufferA;\n";
            fallbackExsh << "#define FragColor GBufferA\n";
            fallbackExsh << "layout(location = 1) out vec4 GBufferB;\n";
            fallbackExsh << "layout(location = 2) out int o_EntityID;\n";
            fallbackExsh << "layout(location = 3) out vec2 GBufferD;\n";
            fallbackExsh << "layout(location = 4) out vec4 GBufferE;\n";
            fallbackExsh << "layout(location = 5) out vec4 GBufferF;\n\n";
            fallbackExsh << "void main() {\n";
            fallbackExsh << "    ComputeMaterial();\n";
            fallbackExsh << "    if (u_TonemapOutput == 1) {\n";
            fallbackExsh << "        GBufferA = vec4(LinearToSrgb(mat_BaseColor), 1.0);\n";
            fallbackExsh << "        return;\n";
            fallbackExsh << "    }\n";
            fallbackExsh << "    vec3 N = normalize(v_Normal);\n";
            fallbackExsh << "    if (u_TwoSided == 1 && !gl_FrontFacing) N = -N;\n";
            fallbackExsh << "    GBufferA = vec4(mat_BaseColor, 0.0);\n";
            fallbackExsh << "    GBufferB = vec4(EncodeNormalOctahedron(N), 0.5, 1.0);\n";
            fallbackExsh << "    o_EntityID = v_EntityID;\n";
            fallbackExsh << "    GBufferD = vec2(0.0);\n";
            fallbackExsh << "    GBufferE = vec4(0.0, 0.5);\n";
            fallbackExsh << "    GBufferF = vec4(0.0);\n";
            fallbackExsh << "}\n";
        } else {
            fallbackExsh << "uniform int u_TwoSided;\n";
            fallbackExsh << "uniform int u_TonemapOutput;\n\n";
            fallbackExsh << "layout(location = 0) out vec4 FragColor;\n";
            fallbackExsh << "layout(location = 1) out int o_EntityID;\n\n";
            fallbackExsh << "void main() {\n";
            fallbackExsh << "    ComputeMaterial();\n";
            fallbackExsh << "    vec3 c = (u_TonemapOutput == 1) ? LinearToSrgb(ACESFilm(mat_BaseColor)) : mat_BaseColor;\n";
            fallbackExsh << "    FragColor = vec4(c, mat_Opacity);\n";
            fallbackExsh << "    o_EntityID = v_EntityID;\n";
            fallbackExsh << "}\n";
        }

        m_CachedSignatureEXSH = sig;
        m_CachedEXSH = fallbackExsh.str();
        return m_CachedEXSH;
    }

    std::stringstream exsh;

    exsh << "#type common\n";
    exsh << "#include \"ColorUtils.exsh\"\n";
    exsh << "#include \"Random.exsh\"\n\n";

    // Static switch parameter permutation defines
    for (const auto& node : graph->getNodes()) {
        if (node && node->nodeType == "StaticSwitchParameter" && !node->title.empty()) {
            bool cond = EvaluateStaticSwitchCondition(node.get());
            std::string defName = SanitizeName(node->title);
            std::transform(defName.begin(), defName.end(), defName.begin(), ::toupper);
            exsh << "#define STATIC_SWITCH_" << defName << " " << (cond ? "1" : "0") << "\n";
        }
    }
    exsh << "\n";

    exsh << "struct DirLight {\n";
    exsh << "    vec4 Direction;\n";
    exsh << "    vec4 Color;\n";
    exsh << "};\n\n";

    exsh << "struct PointLight {\n";
    exsh << "    vec4 Position;\n";
    exsh << "    vec4 Color;\n";
    exsh << "    vec4 Parameters;\n";
    exsh << "};\n\n";

    exsh << "layout(std140) uniform CameraBlock {\n";
    exsh << "    mat4 u_ViewProjection;\n";
    exsh << "    mat4 u_View;\n";
    exsh << "    mat4 u_Projection;\n";
    exsh << "    mat4 u_InvViewProjection;\n";
    exsh << "    mat4 u_PrevViewProjection;\n";
    exsh << "    mat4 u_UnjitteredViewProjection;\n";
    exsh << "    mat4 u_PrevUnjitteredViewProjection;\n";
    exsh << "    vec4 CameraPosBlock;\n";
    exsh << "};\n";
    exsh << "#define u_CameraPos CameraPosBlock.xyz\n\n";

    exsh << "layout(std140) uniform LightBlock {\n";
    exsh << "    DirLight u_DirLights[4];\n";
    exsh << "    PointLight u_PointLights[16];\n";
    exsh << "    mat4 u_LightSpaceMatrix;\n";
    exsh << "    mat4 u_LightSpaceMatrices[4];\n";
    exsh << "    vec4 CascadeSplitsBlock;\n";
    exsh << "    vec4 CascadeRadiiBlock;\n";
    exsh << "    vec4 CascadeZFarBlock;\n";
    exsh << "    int u_DirLightCount;\n";
    exsh << "    int u_PointLightCount;\n";
    exsh << "    int u_ShadowEnabled;\n";
    exsh << "    int u_CascadeCount;\n";
    exsh << "    int u_ShadowPCFSamples;\n";
    exsh << "    float u_ShadowBias;\n";
    exsh << "};\n";
    exsh << "#define u_CascadeSplits CascadeSplitsBlock\n";
    exsh << "#define u_CascadeRadii CascadeRadiiBlock\n";
    exsh << "#define u_CascadeZFar CascadeZFarBlock\n\n";

    exsh << "layout(std140) uniform SkyBlock {\n";
    exsh << "    vec4 RayleighScatteringBlock;\n";
    exsh << "    vec4 MieParametersBlock;\n";
    exsh << "    vec4 AtmosphereRadiusBlock;\n";
    exsh << "    vec4 SkyTintBlock;\n";
    exsh << "    vec4 HorizonTintBlock;\n";
    exsh << "    vec4 CloudsColorAndSpeedBlock;\n";
    exsh << "    int u_UseReflectionProbe;\n";
    exsh << "    int u_IBLEnabled;\n";
    exsh << "};\n";
    exsh << "#define u_RayleighScattering RayleighScatteringBlock.xyz\n";
    exsh << "#define u_RayleighScaleHeight RayleighScatteringBlock.w\n";
    exsh << "#define u_MieScattering MieParametersBlock.x\n";
    exsh << "#define u_MieScaleHeight MieParametersBlock.y\n";
    exsh << "#define u_MieDirectionalG MieParametersBlock.z\n";
    exsh << "#define u_PlanetRadius AtmosphereRadiusBlock.x\n";
    exsh << "#define u_AtmosphereRadius AtmosphereRadiusBlock.y\n";
    exsh << "#define u_SunIntensity AtmosphereRadiusBlock.z\n";
    exsh << "#define u_IBLIntensity AtmosphereRadiusBlock.w\n\n";

    exsh << "#type vertex\n";
    exsh << "layout(location = 0) in vec3 a_Position;\n";
    exsh << "layout(location = 1) in vec3 a_Normal;\n";
    exsh << "layout(location = 2) in vec2 a_TexCoord;\n";
    exsh << "layout(location = 3) in vec3 a_Tangent;\n";
    exsh << "layout(location = 4) in vec3 a_Bitangent;\n";
    exsh << "layout(location = 5) in mat4 a_InstanceTransform;\n";
    exsh << "layout(location = 9) in int a_InstanceEntityID;\n";
    exsh << "layout(location = 10) in mat4 a_InstancePrevTransform;\n";
    exsh << "layout(location = 14) in ivec4 a_BoneIDs;\n";
    exsh << "layout(location = 15) in vec4 a_BoneWeights;\n\n";
    exsh << "#define MAX_BONES 100\n";
    exsh << "uniform mat4 u_BoneMatrices[MAX_BONES];\n";
    exsh << "uniform int u_IsAnimated;\n";
    exsh << "uniform int u_ShadowPass;\n\n";
    exsh << "out vec3 v_WorldPos;\n";
    exsh << "out vec3 v_Normal;\n";
    exsh << "out vec2 v_TexCoord;\n";
    exsh << "out mat3 v_TBN;\n";
    exsh << "flat out int v_EntityID;\n";
    exsh << "out vec4 v_CurrentClipPos;\n";
    exsh << "out vec4 v_PrevClipPos;\n";
    exsh << "out float v_ViewDepth;\n";
    if (!isDeferred) {
        exsh << "out vec4 v_FragPosLightSpace;\n";
    }
    exsh << "\n";

    // Setup WPO subgraph and uniforms for vertex displacement
    Engivix::UI::GraphNode* outputNode = nullptr;
    for (auto& node : graph->getNodes()) {
        if (node->nodeType == "MaterialOutput") {
            outputNode = node.get();
            break;
        }
    }

    auto* wpoPin = outputNode ? outputNode->findInputPin("World Position Offset") : nullptr;
    std::unordered_set<std::string> visitedWPO;
    std::vector<Engivix::UI::GraphNode*> orderWPO;
    if (wpoPin && !wpoPin->links.empty()) {
        for (auto& link : wpoPin->links) {
            if (link->startPin && link->startPin->node) {
                CollectNodes(link->startPin->node, visitedWPO, orderWPO);
            }
        }
    }

    std::unordered_set<std::string> visitedAll;
    std::vector<Engivix::UI::GraphNode*> orderAll;
    if (outputNode) {
        CollectNodes(outputNode, visitedAll, orderAll);
    }

    std::stringstream vtxUniforms;
    vtxUniforms << "uniform float u_Time;\n";
    vtxUniforms << "uniform float u_PrevTime;\n";
    std::unordered_set<std::string> vtxDeclared;
    for (auto* node : orderAll) {
        if (node->nodeType == "ScalarParameter") {
            std::string pName = SanitizeName(node->title);
            if (vtxDeclared.insert("S_" + pName).second) {
                std::string defVal = GetPinDefaultValue(node->findInputPin("Default"));
                if (defVal.empty()) defVal = "0.0";
                vtxUniforms << "uniform float u_" << pName << " = " << defVal << ";\n";
            }
        } else if (node->nodeType == "VectorParameter") {
            std::string pName = SanitizeName(node->title);
            if (vtxDeclared.insert("V_" + pName).second) {
                std::string defVal = GetPinDefaultValue(node->findInputPin("Default"));
                if (defVal.empty() || defVal == "0.0") defVal = "vec3(1.0)";
                vtxUniforms << "uniform vec3 u_" << pName << " = " << defVal << ";\n";
            }
        } else if (node->nodeType == "Texture2DParameter") {
            std::string pName = SanitizeName(node->title);
            if (vtxDeclared.insert("T_" + pName).second) {
                vtxUniforms << "uniform sampler2D u_" << pName << ";\n";
            }
        }
    }

    std::stringstream vtxHelpers;
    vtxHelpers << "float ValueNoise2D(vec2 p) {\n";
    vtxHelpers << "    vec2 id = floor(p);\n";
    vtxHelpers << "    vec2 f = fract(p);\n";
    vtxHelpers << "    f = f * f * (3.0 - 2.0 * f);\n";
    vtxHelpers << "    float bl = fract(sin(dot(id, vec2(12.9898, 78.233))) * 43758.5453123);\n";
    vtxHelpers << "    float br = fract(sin(dot(id + vec2(1.0, 0.0), vec2(12.9898, 78.233))) * 43758.5453123);\n";
    vtxHelpers << "    float tl = fract(sin(dot(id + vec2(0.0, 1.0), vec2(12.9898, 78.233))) * 43758.5453123);\n";
    vtxHelpers << "    float tr = fract(sin(dot(id + vec2(1.0, 1.0), vec2(12.9898, 78.233))) * 43758.5453123);\n";
    vtxHelpers << "    return mix(mix(bl, br, f.x), mix(tl, tr, f.x), f.y);\n";
    vtxHelpers << "}\n";

    exsh << vtxUniforms.str() << "\n";
    exsh << vtxHelpers.str() << "\n";
    exsh << GenerateVertexOffsetGLSL(wpoPin, orderWPO, this) << "\n";

    exsh << "void main() {\n";
    exsh << "    vec4 localPos = vec4(a_Position, 1.0);\n";
    exsh << "    vec3 localNormal = a_Normal;\n";
    exsh << "    vec3 localTangent = a_Tangent;\n";
    exsh << "    vec3 localBitangent = a_Bitangent;\n\n";
    exsh << "    if (u_IsAnimated == 1) {\n";
    exsh << "        mat4 boneTransform = mat4(0.0);\n";
    exsh << "        float totalWeight = a_BoneWeights.x + a_BoneWeights.y + a_BoneWeights.z + a_BoneWeights.w;\n";
    exsh << "        if (totalWeight > 0.0) {\n";
    exsh << "            for (int i = 0; i < 4; ++i) {\n";
    exsh << "                int boneID = a_BoneIDs[i];\n";
    exsh << "                float weight = a_BoneWeights[i];\n";
    exsh << "                if (boneID >= 0 && boneID < MAX_BONES && weight > 0.0) {\n";
    exsh << "                    boneTransform += u_BoneMatrices[boneID] * weight;\n";
    exsh << "                }\n";
    exsh << "            }\n";
    exsh << "            localPos = boneTransform * vec4(a_Position, 1.0);\n";
    exsh << "            mat3 boneNormalMat = mat3(boneTransform);\n";
    exsh << "            localNormal = boneNormalMat * a_Normal;\n";
    exsh << "            localTangent = boneNormalMat * a_Tangent;\n";
    exsh << "            localBitangent = boneNormalMat * a_Bitangent;\n";
    exsh << "        }\n";
    exsh << "    }\n\n";
    exsh << "    vec4 worldPos = a_InstanceTransform * localPos;\n";
    exsh << "    vec4 prevWorldPos = a_InstancePrevTransform * localPos;\n\n";
    exsh << "    mat3 normalMatrix = mat3(transpose(inverse(a_InstanceTransform)));\n";
    exsh << "    vec3 N = normalize(vec3(normalMatrix * localNormal));\n";
    exsh << "    vec3 T = normalize(vec3(normalMatrix * localTangent));\n";
    exsh << "    T = normalize(T - dot(T, N) * N);\n";
    exsh << "    vec3 B_mesh = vec3(normalMatrix * localBitangent);\n";
    exsh << "    float handedness = (dot(cross(N, T), B_mesh) < 0.0) ? -1.0 : 1.0;\n";
    exsh << "    vec3 B = cross(N, T) * handedness;\n";
    exsh << "    v_TBN = mat3(T, B, N);\n";
    exsh << "    v_Normal = N;\n";
    exsh << "    v_TexCoord = a_TexCoord;\n\n";
    exsh << "    vec3 mat_WorldPositionOffset = ComputeVertexOffset();\n";
    exsh << "    vec3 mat_PrevWorldPositionOffset = ComputePrevVertexOffset();\n";
    exsh << "    worldPos.xyz += mat_WorldPositionOffset;\n";
    exsh << "    prevWorldPos.xyz += mat_PrevWorldPositionOffset;\n";
    exsh << "    v_WorldPos = worldPos.xyz;\n\n";
    exsh << "    if (u_ShadowPass == 1) {\n";
    exsh << "        gl_Position = u_LightSpaceMatrix * vec4(v_WorldPos, 1.0);\n";
    exsh << "    } else {\n";
    exsh << "        gl_Position = u_ViewProjection * vec4(v_WorldPos, 1.0);\n";
    exsh << "    }\n";
    exsh << "    v_CurrentClipPos = u_UnjitteredViewProjection * vec4(v_WorldPos, 1.0);\n";
    exsh << "    v_PrevClipPos = u_PrevUnjitteredViewProjection * vec4(prevWorldPos.xyz, 1.0);\n";
    exsh << "    vec4 viewPos = u_View * vec4(v_WorldPos, 1.0);\n";
    exsh << "    v_ViewDepth = -viewPos.z;\n";
    exsh << "    v_EntityID = a_InstanceEntityID;\n";
    if (!isDeferred) {
        exsh << "    v_FragPosLightSpace = u_LightSpaceMatrix * vec4(v_WorldPos, 1.0);\n";
    }
    exsh << "}\n\n";

    if (isDeferred) {
        exsh << "#type fragment\n";
        exsh << "vec2 OctWrap(vec2 v) {\n";
        exsh << "    return (vec2(1.0) - abs(v.yx)) * (step(vec2(0.0), v) * 2.0 - vec2(1.0));\n";
        exsh << "}\n";
        exsh << "vec2 EncodeNormalOctahedron(vec3 n) {\n";
        exsh << "    n /= (abs(n.x) + abs(n.y) + abs(n.z));\n";
        exsh << "    vec2 oct = (n.z >= 0.0) ? n.xy : OctWrap(n.xy);\n";
        exsh << "    return oct * 0.5 + 0.5;\n";
        exsh << "}\n\n";
        exsh << "layout(location = 0) out vec4 GBufferA; // albedo.rgb + metallic\n";
        exsh << "layout(location = 1) out vec4 GBufferB; // octahedral normal.xy (16-bit) + roughness + ao\n";
        exsh << "layout(location = 2) out int o_EntityID;\n";
        exsh << "layout(location = 3) out vec2 GBufferD; // screen-space velocity\n";
        exsh << "layout(location = 4) out vec4 GBufferE; // emissive.rgb + specular\n";
        exsh << "layout(location = 5) out vec4 GBufferF; // custom data (subsurface/clearcoat) + shadingModelID\n\n";
        exsh << "in vec3 v_WorldPos;\n";
        exsh << "in vec3 v_Normal;\n";
        exsh << "in vec2 v_TexCoord;\n";
        exsh << "in mat3 v_TBN;\n";
        exsh << "flat in int v_EntityID;\n";
        exsh << "in vec4 v_CurrentClipPos;\n";
        exsh << "in vec4 v_PrevClipPos;\n";
        exsh << "in float v_ViewDepth;\n\n";
        exsh << "uniform int u_Unlit;\n";
        exsh << "uniform int u_BlendMode;\n";
        exsh << "uniform float u_OpacityMaskClipValue;\n";
        exsh << "uniform int u_TwoSided;\n";
        exsh << "uniform int u_ShadingModel;\n";
        exsh << "uniform int u_TonemapOutput;\n";
        exsh << "uniform samplerCube u_ReflectionProbe;\n\n";
        exsh << "const float PI = 3.14159265359;\n\n";
        exsh << "#include \"AnalyticalAtmosphere.exsh\"\n\n";
        exsh << "vec2 EnvBRDFApprox(float Roughness, float NoV) {\n";
        exsh << "    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);\n";
        exsh << "    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);\n";
        exsh << "    vec4 r = Roughness * c0 + c1;\n";
        exsh << "    float a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;\n";
        exsh << "    return vec2(-1.04, 1.04) * a004 + r.zw;\n";
        exsh << "}\n\n";
        exsh << "float DistributionGGX(vec3 N, vec3 H, float a2) {\n";
        exsh << "    float NdotH = max(dot(N, H), 0.0);\n";
        exsh << "    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);\n";
        exsh << "    return a2 / max(PI * denom * denom, 1e-12);\n";
        exsh << "}\n\n";
        exsh << "// UE5 Smith Joint GGX Visibility (Exact Cook-Torrance): Vis = G / (4 * NoV * NoL)\n";
        exsh << "float Vis_SmithJointApprox(float a, float NoV, float NoL) {\n";
        exsh << "    float Vis_SmithV = NoL * (NoV * (1.0 - a) + a);\n";
        exsh << "    float Vis_SmithL = NoV * (NoL * (1.0 - a) + a);\n";
        exsh << "    return 0.5 / max(Vis_SmithV + Vis_SmithL, 1e-5);\n";
        exsh << "}\n\n";
        exsh << "vec3 fresnelSchlick(float cosTheta, vec3 F0) {\n";
        exsh << "    float clampedCos = clamp(cosTheta, 0.0, 1.0);\n";
        exsh << "    float p = 1.0 - clampedCos;\n";
        exsh << "    float p2 = p * p;\n";
        exsh << "    return F0 + (1.0 - F0) * p2 * p2 * p;\n";
        exsh << "}\n\n";
        exsh << "vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {\n";
        exsh << "    float clampedCos = clamp(cosTheta, 0.0, 1.0);\n";
        exsh << "    float p = 1.0 - clampedCos;\n";
        exsh << "    float p2 = p * p;\n";
        exsh << "    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * p2 * p2 * p;\n";
        exsh << "}\n\n";
        exsh << materialGLSL << "\n\n";
        exsh << "void main() {\n";
        exsh << "    ComputeMaterial();\n";
        exsh << "    o_EntityID = v_EntityID;\n\n";
        exsh << "    if (u_BlendMode == 1) {\n";
        exsh << "        float clipVal = (u_OpacityMaskClipValue > 0.0) ? u_OpacityMaskClipValue : 0.3333;\n";
        exsh << "        if (mat_Opacity < clipVal) discard;\n";
        exsh << "    }\n\n";
        exsh << "    vec3 N = normalize(v_Normal);\n";
        exsh << "    if (length(mat_Normal) > 0.01) {\n";
        exsh << "        N = normalize(v_TBN * normalize(mat_Normal));\n";
        exsh << "    }\n";
        exsh << "    if (u_TwoSided == 1 && !gl_FrontFacing) {\n";
        exsh << "        N = -N;\n";
        exsh << "    }\n\n";
        exsh << "    float metallic = clamp(mat_Metallic, 0.0, 1.0);\n";
        exsh << "    float roughness = clamp(max(mat_Roughness, 0.04), 0.04, 1.0);\n";
        exsh << "    float ao = clamp(mat_AO, 0.0, 1.0);\n";
        exsh << "    float specular = (mat_Specular > 0.0) ? mat_Specular : 0.5;\n\n";
        exsh << "    vec3 albedo = mat_BaseColor;\n";
        exsh << "    vec3 emissive = mat_Emissive;\n";
        exsh << "    if (u_TonemapOutput == 1) {\n";
        exsh << "        if (u_Unlit == 1) {\n";
        exsh << "            vec3 unlitCol = albedo + emissive;\n";
        exsh << "            unlitCol = ACESFilm(unlitCol);\n";
        exsh << "            unlitCol = LinearToSrgb(unlitCol);\n";
        exsh << "            GBufferA = vec4(unlitCol, 1.0);\n";
        exsh << "            return;\n";
        exsh << "        }\n";
        exsh << "        vec3 V = normalize(u_CameraPos - v_WorldPos);\n";
        exsh << "        vec3 F0 = mix(vec3(0.08 * specular), albedo, metallic);\n";
        exsh << "        float a = roughness * roughness;\n";
        exsh << "        float a2 = a * a;\n";
        exsh << "        float NoV = max(dot(N, V), 0.0);\n";
        exsh << "        int sm = (u_ShadingModel > 0) ? u_ShadingModel : " << (m_Material ? (int)m_Material->Properties.ShadingModel : 0) << ";\n";
        exsh << "        float cc = (sm == 3) ? clamp(mat_ClearCoat, 0.0, 1.0) : 0.0;\n";
        exsh << "        float ccRough = (sm == 3) ? clamp(max(mat_ClearCoatRoughness, 0.04), 0.04, 1.0) : 0.04;\n";
        exsh << "        float a_cc = ccRough * ccRough;\n";
        exsh << "        float a2_cc = a_cc * a_cc;\n";
        exsh << "        vec3 Lo = vec3(0.0);\n";
        exsh << "        for (int i = 0; i < u_DirLightCount; i++) {\n";
        exsh << "            vec3 lightDir = normalize(-u_DirLights[i].Direction.xyz);\n";
        exsh << "            vec3 lightColor = u_DirLights[i].Color.rgb;\n";
        exsh << "            float lightIntensity = u_DirLights[i].Direction.w;\n";
        exsh << "            float specularScale = (u_DirLights[i].Color.w > 0.0) ? u_DirLights[i].Color.w : 1.0;\n";
        exsh << "            vec3 H = normalize(V + lightDir);\n";
        exsh << "            vec3 radiance = lightColor * lightIntensity;\n";
        exsh << "            float NoL = max(dot(N, lightDir), 0.0);\n";
        exsh << "            float VoH = max(dot(V, H), 0.0);\n";
        exsh << "            float NDF = DistributionGGX(N, H, a2);\n";
        exsh << "            float Vis = Vis_SmithJointApprox(a, NoV, NoL);\n";
        exsh << "            vec3 F = fresnelSchlickRoughness(VoH, F0, roughness);\n";
        exsh << "            vec3 spec = NDF * Vis * F * specularScale;\n";
        exsh << "            vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);\n";
        exsh << "            vec3 dirLight = (kD * albedo / PI + spec);\n";
        exsh << "            if (sm == 3 && cc > 0.0) {\n";
        exsh << "                float NDF_cc = DistributionGGX(N, H, a2_cc);\n";
        exsh << "                float Vis_cc = Vis_SmithJointApprox(a_cc, NoV, NoL);\n";
        exsh << "                vec3 F_cc = fresnelSchlickRoughness(VoH, vec3(0.04), ccRough);\n";
        exsh << "                vec3 ccSpec = NDF_cc * Vis_cc * F_cc * cc;\n";
        exsh << "                dirLight = dirLight * (vec3(1.0) - F_cc * cc) + ccSpec;\n";
        exsh << "            }\n";
        exsh << "            if (sm == 2 || sm == 4) {\n";
        exsh << "                float backNoL = clamp(dot(-N, lightDir), 0.0, 1.0);\n";
        exsh << "                float wrapNoL = clamp((dot(N, lightDir) + 0.3) / 1.3, 0.0, 1.0);\n";
        exsh << "                vec3 trans = mat_SubsurfaceColor * (backNoL * 0.8 + wrapNoL * 0.2) * (1.0 - metallic);\n";
        exsh << "                dirLight += trans / PI;\n";
        exsh << "            }\n";
        exsh << "            Lo += dirLight * radiance * NoL;\n";
        exsh << "        }\n";
        exsh << "        for (int i = 0; i < u_PointLightCount; i++) {\n";
        exsh << "            vec3 lightPos = u_PointLights[i].Position.xyz;\n";
        exsh << "            float lightIntensity = u_PointLights[i].Position.w;\n";
        exsh << "            vec3 lightColor = u_PointLights[i].Color.rgb;\n";
        exsh << "            float lightRadius = u_PointLights[i].Color.w;\n";
        exsh << "            float lightFalloff = u_PointLights[i].Parameters.x;\n";
        exsh << "            vec3 lightVec = lightPos - v_WorldPos;\n";
        exsh << "            float distance = length(lightVec);\n";
        exsh << "            vec3 L = normalize(lightVec);\n";
        exsh << "            vec3 H = normalize(V + L);\n";
        exsh << "            float d = max(distance, 0.01);\n";
        exsh << "            float attenuation = 1.0 / (d * d);\n";
        exsh << "            float attenFactor = clamp(1.0 - distance / lightRadius, 0.0, 1.0);\n";
        exsh << "            attenuation *= pow(attenFactor, lightFalloff);\n";
        exsh << "            vec3 radiance = lightColor * lightIntensity * attenuation;\n";
        exsh << "            float NoL = max(dot(N, L), 0.0);\n";
        exsh << "            float VoH = max(dot(V, H), 0.0);\n";
        exsh << "            float NDF = DistributionGGX(N, H, a2);\n";
        exsh << "            float Vis = Vis_SmithJointApprox(a, NoV, NoL);\n";
        exsh << "            vec3 F = fresnelSchlickRoughness(VoH, F0, roughness);\n";
        exsh << "            vec3 spec = NDF * Vis * F;\n";
        exsh << "            vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);\n";
        exsh << "            vec3 ptLight = (kD * albedo / PI + spec);\n";
        exsh << "            if (sm == 3 && cc > 0.0) {\n";
        exsh << "                float NDF_cc = DistributionGGX(N, H, a2_cc);\n";
        exsh << "                float Vis_cc = Vis_SmithJointApprox(a_cc, NoV, NoL);\n";
        exsh << "                float F_cc = fresnelSchlickRoughness(VoH, vec3(0.04), ccRough).r;\n";
        exsh << "                vec3 ccSpec = vec3(NDF_cc * Vis_cc * F_cc * cc);\n";
        exsh << "                ptLight = ptLight * (1.0 - F_cc * cc) + ccSpec;\n";
        exsh << "            }\n";
        exsh << "            if (sm == 2 || sm == 4) {\n";
        exsh << "                float backNoL = clamp(dot(-N, L), 0.0, 1.0);\n";
        exsh << "                float wrapNoL = clamp((dot(N, L) + 0.3) / 1.3, 0.0, 1.0);\n";
        exsh << "                vec3 trans = mat_SubsurfaceColor * (backNoL * 0.8 + wrapNoL * 0.2) * (1.0 - metallic);\n";
        exsh << "                ptLight += trans / PI;\n";
        exsh << "            }\n";
        exsh << "            Lo += ptLight * radiance * NoL;\n";
        exsh << "        }\n";
        exsh << "        vec3 ambient;\n";
        exsh << "        if (u_IBLEnabled == 1) {\n";
        exsh << "            float NdotV = max(dot(N, V), 0.0);\n";
        exsh << "            vec3 kS = fresnelSchlick(NdotV, F0);\n";
        exsh << "            vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);\n";
        exsh << "            vec3 rawIrradiance;\n";
        exsh << "            if (u_UseReflectionProbe == 1) {\n";
        exsh << "                rawIrradiance = textureLod(u_ReflectionProbe, N, 4.0).rgb;\n";
        exsh << "            } else {\n";
        exsh << "                rawIrradiance = ComputeAtmosphereColor(N);\n";
        exsh << "            }\n";
        exsh << "            vec3 irradiance = rawIrradiance * u_IBLIntensity;\n";
        exsh << "            vec3 diffuseIBL = kD * irradiance * albedo;\n";
        exsh << "            vec3 R = reflect(-V, N);\n";
        exsh << "            vec3 rawPrefiltered;\n";
        exsh << "            if (u_UseReflectionProbe == 1) {\n";
        exsh << "                rawPrefiltered = textureLod(u_ReflectionProbe, R, roughness * 4.0).rgb;\n";
        exsh << "            } else {\n";
        exsh << "                vec3 skySpec = ComputeAtmosphereColor(R);\n";
        exsh << "                vec3 skyDiff = ComputeAtmosphereColor(N) * 0.75;\n";
        exsh << "                rawPrefiltered = mix(skySpec, skyDiff, roughness * roughness);\n";
        exsh << "            }\n";
        exsh << "            vec3 prefiltered = rawPrefiltered * u_IBLIntensity;\n";
        exsh << "            vec2 brdf = EnvBRDFApprox(roughness, NdotV);\n";
        exsh << "            float specOcclusion = clamp(pow(NdotV + ao, 2.0) - 1.0 + ao, 0.0, 1.0);\n";
        exsh << "            vec3 specularIBL = prefiltered * (F0 * brdf.x + brdf.y) * specOcclusion;\n";
        exsh << "            ambient = diffuseIBL * ao + specularIBL;\n";
            exsh << "            if (sm == 3 && cc > 0.0) {\n";
            exsh << "                vec3 rawPrefilteredCC = (u_UseReflectionProbe == 1) ? textureLod(u_ReflectionProbe, R, ccRough * 4.0).rgb : ComputeAtmosphereColor(R);\n";
            exsh << "                vec3 prefilteredCC = rawPrefilteredCC * u_IBLIntensity;\n";
            exsh << "                vec2 brdfCC = EnvBRDFApprox(ccRough, NdotV);\n";
            exsh << "                vec3 ccSpecIBL = prefilteredCC * (vec3(0.04) * brdfCC.x + brdfCC.y) * cc;\n";
            exsh << "                ambient = ambient * (vec3(1.0) - fresnelSchlick(NdotV, vec3(0.04)) * cc) + ccSpecIBL;\n";
            exsh << "            }\n";
            exsh << "            if (sm == 2 || sm == 4) {\n";
            exsh << "                ambient += mat_SubsurfaceColor * irradiance * 0.2 * (1.0 - metallic);\n";
            exsh << "            }\n";
        exsh << "        } else {\n";
        exsh << "            ambient = vec3(0.03) * albedo * ao * (1.0 - metallic);\n";
        exsh << "            if (sm == 2 || sm == 4) {\n";
        exsh << "                ambient += mat_SubsurfaceColor * 0.02 * (1.0 - metallic);\n";
        exsh << "            }\n";
        exsh << "        }\n";
        exsh << "        vec3 finalColor = ambient + Lo + emissive;\n";
        exsh << "        finalColor = ACESFilm(finalColor);\n";
        exsh << "        finalColor = LinearToSrgb(finalColor);\n";
        exsh << "        GBufferA = vec4(finalColor, 1.0);\n";
        exsh << "        return;\n";
        exsh << "    }\n\n";
        exsh << "    if (u_Unlit == 1) {\n";
        exsh << "        emissive += albedo;\n";
        exsh << "        albedo = vec3(0.0);\n";
        exsh << "        metallic = 0.0;\n";
        exsh << "        roughness = 1.0;\n";
        exsh << "        specular = 0.0;\n";
        exsh << "    }\n\n";
        exsh << "    GBufferA = vec4(albedo, metallic);\n";
        exsh << "    GBufferB = vec4(EncodeNormalOctahedron(N), roughness, ao);\n\n";
        exsh << "    vec2 currentNDC = v_CurrentClipPos.xy / max(v_CurrentClipPos.w, 0.0001);\n";
        exsh << "    vec2 prevNDC = v_PrevClipPos.xy / max(v_PrevClipPos.w, 0.0001);\n";
        exsh << "    vec2 currentUV = currentNDC * 0.5 + 0.5;\n";
        exsh << "    vec2 prevUV = prevNDC * 0.5 + 0.5;\n";
        exsh << "    GBufferD = currentUV - prevUV;\n\n";
        exsh << "    GBufferE = vec4(emissive, specular);\n\n";
        exsh << "    vec4 customData = vec4(0.0);\n";
        exsh << "    int sm = (u_ShadingModel > 0) ? u_ShadingModel : " << (m_Material ? (int)m_Material->Properties.ShadingModel : 0) << ";\n";
        exsh << "    if (sm == 2 || sm == 4) {\n";
        exsh << "        customData = vec4(mat_SubsurfaceColor, float(sm) / 255.0);\n";
        exsh << "    } else if (sm == 3) {\n";
        exsh << "        customData = vec4(clamp(mat_ClearCoat, 0.0, 1.0), clamp(mat_ClearCoatRoughness, 0.04, 1.0), 0.0, float(sm) / 255.0);\n";
        exsh << "    } else {\n";
        exsh << "        customData = vec4(0.0, 0.0, 0.0, float(sm) / 255.0);\n";
        exsh << "    }\n";
        exsh << "    GBufferF = customData;\n";
        exsh << "}\n";
    } else {
        exsh << "#type fragment\n";
        exsh << "layout(location = 0) out vec4 FragColor;\n";
        exsh << "layout(location = 1) out int o_EntityID;\n\n";
    exsh << "in vec3 v_WorldPos;\n";
    exsh << "in vec3 v_Normal;\n";
    exsh << "in vec2 v_TexCoord;\n";
    exsh << "in mat3 v_TBN;\n";
    exsh << "in vec4 v_FragPosLightSpace;\n";
    exsh << "in float v_ViewDepth;\n";
    exsh << "flat in int v_EntityID;\n\n";
    exsh << "uniform int u_Unlit;\n";
    exsh << "uniform int u_BlendMode;\n";
    exsh << "uniform float u_OpacityMaskClipValue;\n";
    exsh << "uniform int u_TwoSided;\n";
    exsh << "uniform int u_ShadingModel;\n";
    exsh << "uniform int u_TonemapOutput;\n";
    exsh << "uniform sampler2D u_ShadowMap0;\n";
    exsh << "uniform sampler2D u_ShadowMap1;\n";
    exsh << "uniform sampler2D u_ShadowMap2;\n";
    exsh << "uniform sampler2D u_ShadowMap3;\n";
    exsh << "uniform sampler2D u_ShadowMap;\n";
    exsh << "uniform samplerCube u_PointShadowMaps[4];\n";
    exsh << "uniform samplerCube u_ReflectionProbe;\n\n";
    exsh << "float SampleCascadeDepth(int cascade, vec2 uv) {\n";
    exsh << "    if (cascade == 0) return texture(u_ShadowMap0, uv).r;\n";
    exsh << "    if (cascade == 1) return texture(u_ShadowMap1, uv).r;\n";
    exsh << "    if (cascade == 2) return texture(u_ShadowMap2, uv).r;\n";
    exsh << "    return texture(u_ShadowMap3, uv).r;\n";
    exsh << "}\n\n";
    exsh << "const float PI = 3.14159265359;\n\n";
    exsh << "#include \"AnalyticalAtmosphere.exsh\"\n\n";
    exsh << "vec2 EnvBRDFApprox(float Roughness, float NoV) {\n";
    exsh << "    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);\n";
    exsh << "    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);\n";
    exsh << "    vec4 r = Roughness * c0 + c1;\n";
    exsh << "    float a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;\n";
    exsh << "    return vec2(-1.04, 1.04) * a004 + r.zw;\n";
    exsh << "}\n\n";
    exsh << "float DistributionGGX(vec3 N, vec3 H, float a2) {\n";
    exsh << "    float NdotH = max(dot(N, H), 0.0);\n";
    exsh << "    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);\n";
    exsh << "    return a2 / max(PI * denom * denom, 1e-12);\n";
    exsh << "}\n\n";
    exsh << "// UE5 Smith Joint GGX Visibility (Exact Cook-Torrance): Vis = G / (4 * NoV * NoL)\n";
    exsh << "float Vis_SmithJointApprox(float a, float NoV, float NoL) {\n";
    exsh << "    float Vis_SmithV = NoL * (NoV * (1.0 - a) + a);\n";
    exsh << "    float Vis_SmithL = NoV * (NoL * (1.0 - a) + a);\n";
    exsh << "    return 0.5 / max(Vis_SmithV + Vis_SmithL, 1e-5);\n";
    exsh << "}\n\n";
    exsh << "vec3 fresnelSchlick(float cosTheta, vec3 F0) {\n";
    exsh << "    float clampedCos = clamp(cosTheta, 0.0, 1.0);\n";
    exsh << "    float p = 1.0 - clampedCos;\n";
    exsh << "    float p2 = p * p;\n";
    exsh << "    return F0 + (1.0 - F0) * p2 * p2 * p;\n";
    exsh << "}\n\n";
    exsh << "vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {\n";
    exsh << "    float clampedCos = clamp(cosTheta, 0.0, 1.0);\n";
    exsh << "    float p = 1.0 - clampedCos;\n";
    exsh << "    float p2 = p * p;\n";
    exsh << "    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * p2 * p2 * p;\n";
    exsh << "}\n\n";
    exsh << "float ShadowCalc(vec4 fragPosLightSpace, vec3 normal, vec3 lightDir) {\n";
    exsh << "    vec3 projCoords = fragPosLightSpace.xyz / fragPosLightSpace.w;\n";
    exsh << "    projCoords = projCoords * 0.5 + 0.5;\n";
    exsh << "    if (projCoords.z > 1.0) return 0.0;\n";
    exsh << "    float currentDepth = projCoords.z;\n";
    exsh << "    float bias = max(u_ShadowBias * (1.0 - dot(normal, lightDir)), u_ShadowBias * 0.2);\n";
    exsh << "    vec2 texelSize = 1.0 / vec2(textureSize(u_ShadowMap, 0));\n";
    exsh << "    vec2 texelPos = projCoords.xy / texelSize - 0.5;\n";
    exsh << "    vec2 fracCoord = fract(texelPos);\n";
    exsh << "    vec2 baseCorner = floor(texelPos);\n";
    exsh << "    vec4 rowWeightsX = vec4(1.0 - fracCoord.x, 1.0, 1.0, fracCoord.x);\n";
    exsh << "    vec4 rowWeightsY = vec4(1.0 - fracCoord.y, 1.0, 1.0, fracCoord.y);\n";
    exsh << "    float shadow = 0.0;\n";
    exsh << "    for (int y = 0; y < 4; y++) {\n";
    exsh << "        float rowShadow = 0.0;\n";
    exsh << "        for (int x = 0; x < 4; x++) {\n";
    exsh << "            vec2 sampleUV = (baseCorner + vec2(float(x) - 0.5, float(y) - 0.5)) * texelSize;\n";
    exsh << "            float pcfDepth = texture(u_ShadowMap, sampleUV).r;\n";
    exsh << "            rowShadow += ((currentDepth - bias) > pcfDepth ? 1.0 : 0.0) * rowWeightsX[x];\n";
    exsh << "        }\n";
    exsh << "        shadow += rowShadow * rowWeightsY[y];\n";
    exsh << "    }\n";
    exsh << "    shadow *= (1.0 / 9.0);\n";
    exsh << "    return shadow * shadow;\n";
    exsh << "}\n\n";
    exsh << "float SampleCascadeShadow(int cascade, vec3 worldPos, vec3 N, vec3 L) {\n";
    exsh << "    float NdotL = dot(N, L);\n";
    exsh << "    if (NdotL <= 0.0) return 1.0;\n";
    exsh << "    float cascadeRadius = u_CascadeRadii[cascade];\n";
    exsh << "    float cascadeZFar = max(u_CascadeZFar[cascade], 1.0);\n";
    exsh << "    vec2 shadowMapSize = vec2(textureSize(u_ShadowMap0, 0));\n";
    exsh << "    vec2 ts = 1.0 / max(shadowMapSize, vec2(1.0));\n";
    exsh << "    float worldUnitsPerTexel = (2.0 * cascadeRadius) * ts.x;\n";
    exsh << "    float sinTheta = sqrt(clamp(1.0 - NdotL * NdotL, 0.0, 1.0));\n";
    exsh << "    float tanTheta = clamp(sinTheta / max(NdotL, 0.05), 0.0, 4.0);\n";
    exsh << "    vec3 normalOffsetPos = worldPos + N * (worldUnitsPerTexel * (0.75 + 1.25 * sinTheta));\n";
    exsh << "    vec4 sampleLS = u_LightSpaceMatrices[cascade] * vec4(normalOffsetPos, 1.0);\n";
    exsh << "    vec3 projCoords = sampleLS.xyz / sampleLS.w * 0.5 + 0.5;\n";
    exsh << "    vec2 margin = ts * 2.5;\n";
    exsh << "    if (projCoords.z > 0.9999 || projCoords.z < 0.0001 ||\n";
    exsh << "        projCoords.x < margin.x || projCoords.x > (1.0 - margin.x) ||\n";
    exsh << "        projCoords.y < margin.y || projCoords.y > (1.0 - margin.y)) {\n";
    exsh << "        return -1.0;\n";
    exsh << "    }\n";
    exsh << "    float worldTexelDepth = (worldUnitsPerTexel * 2.0) / cascadeZFar;\n";
    exsh << "    float bias = max(u_ShadowBias * (1.0 + tanTheta * 0.5), worldTexelDepth * (1.25 + tanTheta));\n";
    exsh << "    vec2 texelPos = projCoords.xy * shadowMapSize - 0.5;\n";
    exsh << "    vec2 fracCoord = fract(texelPos);\n";
    exsh << "    vec2 baseCorner = floor(texelPos);\n";
    exsh << "    vec4 rowWeightsX = vec4(1.0 - fracCoord.x, 1.0, 1.0, fracCoord.x);\n";
    exsh << "    vec4 rowWeightsY = vec4(1.0 - fracCoord.y, 1.0, 1.0, fracCoord.y);\n";
    exsh << "    float shadow = 0.0;\n";
    exsh << "    for (int y = 0; y < 4; y++) {\n";
    exsh << "        float rowShadow = 0.0;\n";
    exsh << "        for (int x = 0; x < 4; x++) {\n";
    exsh << "            vec2 sampleUV = (baseCorner + vec2(float(x) - 0.5, float(y) - 0.5)) * ts;\n";
    exsh << "            float sampleDepth = SampleCascadeDepth(cascade, sampleUV);\n";
    exsh << "            bool isOccluded = (sampleDepth > 0.00001) && (sampleDepth < 0.9999) && ((projCoords.z - bias) > sampleDepth);\n";
    exsh << "            rowShadow += (isOccluded ? 1.0 : 0.0) * rowWeightsX[x];\n";
    exsh << "        }\n";
    exsh << "        shadow += rowShadow * rowWeightsY[y];\n";
    exsh << "    }\n";
    exsh << "    shadow *= (1.0 / 9.0);\n";
    exsh << "    return clamp(shadow, 0.0, 1.0);\n";
    exsh << "}\n\n";
    exsh << "float CSMShadow(vec3 worldPos, vec3 N, vec3 L, float viewDepth) {\n";
    exsh << "    int cascade = u_CascadeCount - 1;\n";
    exsh << "    for (int c = 0; c < u_CascadeCount - 1; c++) {\n";
    exsh << "        if (viewDepth <= u_CascadeSplits[c]) {\n";
    exsh << "            cascade = c;\n";
    exsh << "            break;\n";
    exsh << "        }\n";
    exsh << "    }\n";
    exsh << "    float shadow = SampleCascadeShadow(cascade, worldPos, N, L);\n";
    exsh << "    if (shadow < 0.0) {\n";
    exsh << "        for (int c = cascade + 1; c < u_CascadeCount; c++) {\n";
    exsh << "            shadow = SampleCascadeShadow(c, worldPos, N, L);\n";
    exsh << "            if (shadow >= 0.0) {\n";
    exsh << "                cascade = c;\n";
    exsh << "                break;\n";
    exsh << "            }\n";
    exsh << "        }\n";
    exsh << "    }\n";
    exsh << "    if (shadow < 0.0) return 0.0;\n";
    exsh << "    if (cascade < u_CascadeCount - 1) {\n";
    exsh << "        float split = u_CascadeSplits[cascade];\n";
    exsh << "        float prevSplit = (cascade == 0) ? 0.0 : u_CascadeSplits[cascade - 1];\n";
    exsh << "        float cascadeLength = split - prevSplit;\n";
    exsh << "        float blendBand = cascadeLength * 0.10;\n";
    exsh << "        float blendStart = split - blendBand;\n";
    exsh << "        if (viewDepth > blendStart) {\n";
    exsh << "            float nextShadow = SampleCascadeShadow(cascade + 1, worldPos, N, L);\n";
    exsh << "            if (nextShadow >= 0.0) {\n";
    exsh << "                float blendFactor = smoothstep(blendStart, split, viewDepth);\n";
    exsh << "                shadow = mix(shadow, nextShadow, blendFactor);\n";
    exsh << "            }\n";
    exsh << "        }\n";
    exsh << "    }\n";
    exsh << "    if (cascade == u_CascadeCount - 1) {\n";
    exsh << "        float farSplit = u_CascadeSplits[u_CascadeCount - 1];\n";
    exsh << "        float prevSplit = (u_CascadeCount > 1) ? u_CascadeSplits[u_CascadeCount - 2] : 0.0;\n";
    exsh << "        float cascadeLength = farSplit - prevSplit;\n";
    exsh << "        float farFadeStart = farSplit - cascadeLength * 0.10;\n";
    exsh << "        float farFade = 1.0 - smoothstep(farFadeStart, farSplit, viewDepth);\n";
    exsh << "        shadow *= farFade;\n";
    exsh << "    }\n";
    exsh << "    return clamp(shadow, 0.0, 1.0);\n";
    exsh << "}\n\n";
    exsh << "float PointShadowPCF(vec3 fragToLight, float currentDepth, float NdotL, samplerCube shadowCube, vec3 N, vec2 fragCoord) {\n";
    exsh << "    if (currentDepth > 1.0) return 0.0;\n";
    exsh << "    float bias = max(0.005 * (1.0 - NdotL), 0.001);\n";
    exsh << "    float shadow = 0.0;\n";
    exsh << "    vec3 dir = normalize(-fragToLight);\n";
    exsh << "    vec3 T = abs(dir.y) < 0.999 ? normalize(cross(dir, vec3(0,1,0))) : normalize(cross(dir, vec3(0,0,1)));\n";
    exsh << "    vec3 B = cross(dir, T);\n";
    exsh << "    float noise = PseudoRandom(fragCoord);\n";
    exsh << "    float angle = noise * PI * 2.0;\n";
    exsh << "    float cosA = cos(angle); float sinA = sin(angle);\n";
    exsh << "    float totalSamples = 0.0;\n";
    exsh << "    int h = max(u_ShadowPCFSamples / 2, 1);\n";
    exsh << "    for (int x = -h; x <= h; ++x) {\n";
    exsh << "        for (int y = -h; y <= h; ++y) {\n";
    exsh << "            vec2 off = vec2(float(x)*cosA - float(y)*sinA, float(x)*sinA + float(y)*cosA);\n";
    exsh << "            vec3 sampleDir = normalize(dir + (T*off.x + B*off.y) * 0.04);\n";
    exsh << "            float closestDepth = texture(shadowCube, sampleDir).r;\n";
    exsh << "            shadow += (currentDepth - bias) > closestDepth ? 1.0 : 0.0;\n";
    exsh << "            totalSamples += 1.0;\n";
    exsh << "        }\n";
    exsh << "    }\n";
    exsh << "    return shadow / max(totalSamples, 1.0);\n";
    exsh << "}\n\n";

    exsh << materialGLSL << "\n";

    exsh << "void main() {\n";
    exsh << "    ComputeMaterial();\n";
    exsh << "    o_EntityID = v_EntityID;\n";
    exsh << "    if (u_BlendMode == 1) {\n";
    exsh << "        float clipVal = (u_OpacityMaskClipValue > 0.0) ? u_OpacityMaskClipValue : 0.3333;\n";
    exsh << "        if (mat_Opacity < clipVal) discard;\n";
    exsh << "    }\n";
    exsh << "    if (u_Unlit == 1) {\n";
    exsh << "        vec3 unlitCol = mat_BaseColor + mat_Emissive;\n";
    exsh << "        if (u_TonemapOutput == 1) {\n";
    exsh << "            unlitCol = ACESFilm(unlitCol);\n";
    exsh << "            unlitCol = LinearToSrgb(unlitCol);\n";
    exsh << "        }\n";
    exsh << "        FragColor = vec4(unlitCol, mat_Opacity);\n";
    exsh << "        return;\n";
    exsh << "    }\n";
    exsh << "    vec3 N = normalize(v_Normal);\n";
    exsh << "    if (length(mat_Normal) > 0.01) {\n";
    exsh << "        N = normalize(v_TBN * normalize(mat_Normal));\n";
    exsh << "    }\n";
    exsh << "    if (u_TwoSided == 1 && !gl_FrontFacing) {\n";
    exsh << "        N = -N;\n";
    exsh << "    }\n";
    exsh << "    float metallic = clamp(mat_Metallic, 0.0, 1.0);\n";
    exsh << "    float roughness = clamp(max(mat_Roughness, 0.04), 0.04, 1.0);\n";
    exsh << "    float ao = clamp(mat_AO, 0.0, 1.0);\n";
    exsh << "    float specularScale = (mat_Specular > 0.0) ? mat_Specular : 0.5;\n";
    exsh << "    vec3 albedo = mat_BaseColor;\n";
    exsh << "    vec3 emissive = mat_Emissive;\n";
    exsh << "    vec3 V = normalize(u_CameraPos - v_WorldPos);\n";
    exsh << "    vec3 F0 = mix(vec3(0.08 * specularScale), albedo, metallic);\n";
    exsh << "    float a = roughness * roughness;\n";
    exsh << "    float a2 = a * a;\n";
    exsh << "    float NoV = max(dot(N, V), 0.0);\n";
    exsh << "    vec3 Lo = vec3(0.0);\n";
    exsh << "    for (int i = 0; i < u_DirLightCount; i++) {\n";
    exsh << "        vec3 lightDir = normalize(-u_DirLights[i].Direction.xyz);\n";
    exsh << "        vec3 lightColor = u_DirLights[i].Color.rgb;\n";
    exsh << "        float lightIntensity = u_DirLights[i].Direction.w;\n";
    exsh << "        float dirSpecScale = (u_DirLights[i].Color.w > 0.0) ? u_DirLights[i].Color.w : 1.0;\n";
    exsh << "        vec3 H = normalize(V + lightDir);\n";
    exsh << "        vec3 radiance = lightColor * lightIntensity;\n";
    exsh << "        float NoL = max(dot(N, lightDir), 0.0);\n";
    exsh << "        float VoH = max(dot(V, H), 0.0);\n";
    exsh << "        float NDF = DistributionGGX(N, H, a2);\n";
    exsh << "        float Vis = Vis_SmithJointApprox(a, NoV, NoL);\n";
    exsh << "        vec3 F = fresnelSchlickRoughness(VoH, F0, roughness);\n";
    exsh << "        vec3 specular = NDF * Vis * F * dirSpecScale;\n";
    exsh << "        vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);\n";
    exsh << "        float shadow = 0.0;\n";
    exsh << "        if (u_ShadowEnabled == 1 && i == 0 && NoL > 0.0) {\n";
    exsh << "            if (u_CascadeCount > 0) {\n";
    exsh << "                shadow = CSMShadow(v_WorldPos, N, lightDir, v_ViewDepth);\n";
    exsh << "            } else {\n";
    exsh << "                shadow = ShadowCalc(v_FragPosLightSpace, N, lightDir);\n";
    exsh << "            }\n";
    exsh << "        }\n";
    exsh << "        Lo += (kD * albedo / PI + specular) * radiance * NoL * (1.0 - shadow);\n";
    exsh << "    }\n";
    exsh << "    for (int i = 0; i < u_PointLightCount; i++) {\n";
    exsh << "        vec3 lightPos = u_PointLights[i].Position.xyz;\n";
    exsh << "        float lightIntensity = u_PointLights[i].Position.w;\n";
    exsh << "        vec3 lightColor = u_PointLights[i].Color.rgb;\n";
    exsh << "        float lightRadius = u_PointLights[i].Color.w;\n";
    exsh << "        float lightFalloff = u_PointLights[i].Parameters.x;\n";
    exsh << "        int castShadows = int(u_PointLights[i].Parameters.y);\n";
    exsh << "        int shadowMapIndex = int(u_PointLights[i].Parameters.z);\n";
    exsh << "        vec3 lightVec = lightPos - v_WorldPos;\n";
    exsh << "        float distance = length(lightVec);\n";
    exsh << "        vec3 L = normalize(lightVec);\n";
    exsh << "        vec3 H = normalize(V + L);\n";
    exsh << "        float d = max(distance, 0.01);\n";
    exsh << "        float attenuation = 1.0 / (d * d);\n";
    exsh << "        float attenFactor = clamp(1.0 - distance / lightRadius, 0.0, 1.0);\n";
    exsh << "        attenuation *= pow(attenFactor, lightFalloff);\n";
    exsh << "        vec3 radiance = lightColor * lightIntensity * attenuation;\n";
    exsh << "        float NoL = max(dot(N, L), 0.0);\n";
    exsh << "        float VoH = max(dot(V, H), 0.0);\n";
    exsh << "        float NDF = DistributionGGX(N, H, a2);\n";
    exsh << "        float Vis = Vis_SmithJointApprox(a, NoV, NoL);\n";
    exsh << "        vec3 F = fresnelSchlickRoughness(VoH, F0, roughness);\n";
    exsh << "        vec3 specular = NDF * Vis * F;\n";
    exsh << "        vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);\n";
    exsh << "        float shadow = 0.0;\n";
    exsh << "        if (castShadows == 1 && shadowMapIndex >= 0 && shadowMapIndex < 4 && u_ShadowPCFSamples > 0) {\n";
    exsh << "            float currentDepth = distance / lightRadius;\n";
    exsh << "            if (shadowMapIndex == 0) {\n";
    exsh << "                shadow = PointShadowPCF(lightPos - v_WorldPos, currentDepth, dot(N, L), u_PointShadowMaps[0], N, gl_FragCoord.xy);\n";
    exsh << "            } else if (shadowMapIndex == 1) {\n";
    exsh << "                shadow = PointShadowPCF(lightPos - v_WorldPos, currentDepth, dot(N, L), u_PointShadowMaps[1], N, gl_FragCoord.xy);\n";
    exsh << "            } else if (shadowMapIndex == 2) {\n";
    exsh << "                shadow = PointShadowPCF(lightPos - v_WorldPos, currentDepth, dot(N, L), u_PointShadowMaps[2], N, gl_FragCoord.xy);\n";
    exsh << "            } else if (shadowMapIndex == 3) {\n";
    exsh << "                shadow = PointShadowPCF(lightPos - v_WorldPos, currentDepth, dot(N, L), u_PointShadowMaps[3], N, gl_FragCoord.xy);\n";
    exsh << "            }\n";
    exsh << "        }\n";
    exsh << "        Lo += (kD * albedo / PI + specular) * radiance * NoL * (1.0 - shadow);\n";
    exsh << "    }\n";
    exsh << "    vec3 ambient;\n";
    exsh << "    if (u_IBLEnabled == 1) {\n";
    exsh << "        float NdotV = max(dot(N, V), 0.0);\n";
    exsh << "        vec3 kS = fresnelSchlick(NdotV, F0);\n";
    exsh << "        vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);\n";
    exsh << "        vec3 rawIrradiance;\n";
    exsh << "        if (u_UseReflectionProbe == 1) {\n";
    exsh << "            rawIrradiance = textureLod(u_ReflectionProbe, N, 4.0).rgb;\n";
    exsh << "        } else {\n";
    exsh << "            rawIrradiance = ComputeAtmosphereColor(N);\n";
    exsh << "        }\n";
    exsh << "        vec3 irradiance = rawIrradiance * u_IBLIntensity;\n";
    exsh << "        vec3 diffuseIBL = kD * irradiance * albedo;\n";
    exsh << "        vec3 R = reflect(-V, N);\n";
    exsh << "        vec3 rawPrefiltered;\n";
    exsh << "        if (u_UseReflectionProbe == 1) {\n";
    exsh << "            rawPrefiltered = textureLod(u_ReflectionProbe, R, roughness * 4.0).rgb;\n";
    exsh << "        } else {\n";
    exsh << "            vec3 skySpec = ComputeAtmosphereColor(R);\n";
    exsh << "            vec3 skyDiff = ComputeAtmosphereColor(N) * 0.75;\n";
    exsh << "            rawPrefiltered = mix(skySpec, skyDiff, roughness * roughness);\n";
    exsh << "        }\n";
    exsh << "        vec3 prefiltered = rawPrefiltered * u_IBLIntensity;\n";
    exsh << "        vec2 brdf = EnvBRDFApprox(roughness, NdotV);\n";
    exsh << "        float specOcclusion = clamp(pow(NdotV + ao, 2.0) - 1.0 + ao, 0.0, 1.0);\n";
    exsh << "        vec3 specularIBL = prefiltered * (F0 * brdf.x + brdf.y) * specOcclusion;\n";
    exsh << "        ambient = diffuseIBL * ao + specularIBL;\n";
    exsh << "    } else {\n";
    exsh << "        ambient = vec3(0.03) * albedo * ao * (1.0 - metallic);\n";
    exsh << "    }\n";
    exsh << "    vec3 color = ambient + Lo + emissive;\n";
    exsh << "    vec3 finalColor = color;\n";
    exsh << "    if (u_TonemapOutput == 1) {\n";
    exsh << "        finalColor = ACESFilm(finalColor);\n";
    exsh << "        finalColor = LinearToSrgb(finalColor);\n";
    exsh << "    }\n";
    exsh << "    FragColor = vec4(finalColor, mat_Opacity);\n";
    exsh << "}\n";
    }

    m_CachedSignatureEXSH = sig;
    m_CachedEXSH = exsh.str();
    return m_CachedEXSH;
}

std::string MaterialGraphCompiler::CompileToGLSL(Ref<Engivix::UI::Graph> graph) {
    if (!graph || !m_Material) return "";
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    std::string sig = GenerateGraphSignature(graph);
    if (sig == m_CachedSignatureGLSL) {
        return m_CachedGLSL;
    }

    Engivix::UI::GraphNode* outputNode = nullptr;
    for (auto& node : graph->getNodes()) {
        if (node->nodeType == "MaterialOutput") { outputNode = node.get(); break; }
    }
    if (!outputNode) {
        m_CachedSignatureGLSL = sig;
        m_CachedGLSL = "// Error: No MaterialOutput node\n";
        return m_CachedGLSL;
    }

    std::unordered_set<std::string> visited;
    std::vector<Engivix::UI::GraphNode*> order;
    CollectNodes(outputNode, visited, order);

    std::string validationErr = ValidateGraph(outputNode, order, this);
    if (!validationErr.empty()) {
        m_CachedSignatureGLSL = sig;
        m_CachedGLSL = validationErr;
        return m_CachedGLSL;
    }

    std::stringstream ss;
    ss << "// MaterialGraph Generated Shader\n";
    for (const auto& node : graph->getNodes()) {
        if (node && node->nodeType == "StaticSwitchParameter" && !node->title.empty()) {
            bool cond = EvaluateStaticSwitchCondition(node.get());
            std::string defName = SanitizeName(node->title);
            std::transform(defName.begin(), defName.end(), defName.begin(), ::toupper);
            ss << "#define STATIC_SWITCH_" << defName << " " << (cond ? "1" : "0") << "\n";
        }
    }
    ss << "uniform float u_Time;\n";
    ss << "uniform sampler2D u_AlbedoMap;\n";
    ss << "uniform sampler2D u_NormalMap;\n\n";

    std::unordered_set<std::string> declaredParams;
    for (auto* node : order) {
        if (node->nodeType == "ScalarParameter") {
            std::string pName = SanitizeName(node->title);
            if (declaredParams.insert("S_" + pName).second) {
                std::string defVal = GetPinDefaultValue(node->findInputPin("Default"));
                if (defVal.empty()) defVal = "0.0";
                ss << "uniform float u_" << pName << " = " << defVal << ";\n";
            }
        } else if (node->nodeType == "VectorParameter") {
            std::string pName = SanitizeName(node->title);
            if (declaredParams.insert("V_" + pName).second) {
                std::string defVal = GetPinDefaultValue(node->findInputPin("Default"));
                if (defVal.empty() || defVal == "0.0") defVal = "vec3(1.0)";
                ss << "uniform vec3 u_" << pName << " = " << defVal << ";\n";
            }
        } else if (node->nodeType == "Texture2DParameter") {
            std::string pName = SanitizeName(node->title);
            if (declaredParams.insert("T_" + pName).second) {
                ss << "uniform sampler2D u_" << pName << ";\n";
            }
        } else if (node->nodeType == "TextureObject") {
            if (declaredParams.insert("TO_" + node->id).second) {
                ss << "uniform sampler2D u_mat_" << node->id << "_Texture;\n";
            }
        } else if (node->nodeType == "TextureSample" || node->nodeType == "NormalMapSample") {
            auto texPin = node->findInputPin("Texture");
            if (!texPin || texPin->links.empty()) {
                if (texPin && !texPin->defaultValue.empty()) {
                    if (declaredParams.insert("TS_" + node->id).second) {
                        ss << "uniform sampler2D u_mat_" << node->id << "_Tex;\n";
                    }
                }
            }
        }
    }
    if (!declaredParams.empty()) ss << "\n";

    ss << "vec3 mat_BaseColor = vec3(1.0);\n";
    ss << "float mat_Metallic = 0.0;\n";
    ss << "float mat_Specular = 0.5;\n";
    ss << "float mat_Roughness = 0.5;\n";
    ss << "float mat_AO = 1.0;\n";
    ss << "vec3 mat_Emissive = vec3(0.0);\n";
    ss << "vec3 mat_Normal = vec3(0.0, 0.0, 1.0);\n";
    ss << "float mat_Opacity = 1.0;\n";
    ss << "vec3 mat_SubsurfaceColor = vec3(1.0, 0.8, 0.6);\n";
    ss << "float mat_ClearCoat = 0.0;\n";
    ss << "float mat_ClearCoatRoughness = 0.04;\n";
    ss << "float mat_Refraction = 1.0;\n";
    ss << "vec3 mat_WorldPositionOffset = vec3(0.0);\n\n";

    // UE5 Helper Functions for Shader Graph
    ss << "#ifndef SRGB_TO_LINEAR_DEFINED\n";
    ss << "#define SRGB_TO_LINEAR_DEFINED\n";
    ss << "vec3 sRGBToLinear(vec3 sRGB) {\n";
    ss << "    bvec3 cutoff = lessThan(sRGB, vec3(0.04045));\n";
    ss << "    vec3 higher = pow((sRGB + vec3(0.055)) / vec3(1.055), vec3(2.4));\n";
    ss << "    vec3 lower = sRGB / 12.92;\n";
    ss << "    return mix(higher, lower, cutoff);\n";
    ss << "}\n";
    ss << "#endif\n\n";
    ss << "vec3 BlendAngleCorrectedNormals(vec3 baseNormal, vec3 detailNormal) {\n";
    ss << "    vec3 n1 = baseNormal + vec3(0.0, 0.0, 1.0);\n";
    ss << "    vec3 n2 = detailNormal * vec3(-1.0, -1.0, 1.0);\n";
    ss << "    return normalize(n1 * dot(n1, n2) / max(n1.z, 0.0001) - n2);\n";
    ss << "}\n\n";

    ss << "vec3 BlackBody(float temp) {\n";
    ss << "    float t = clamp(temp, 1000.0, 40000.0) / 100.0;\n";
    ss << "    float r = 0.0, g = 0.0, b = 0.0;\n";
    ss << "    if (t <= 66.0) {\n";
    ss << "        r = 255.0;\n";
    ss << "        g = clamp(99.4708025861 * log(max(t, 1.0)) - 161.1195681661, 0.0, 255.0);\n";
    ss << "        if (t <= 19.0) b = 0.0;\n";
    ss << "        else b = clamp(138.5177312231 * log(max(t - 10.0, 1.0)) - 305.0447927307, 0.0, 255.0);\n";
    ss << "    } else {\n";
    ss << "        r = clamp(329.698727446 * pow(max(t - 60.0, 1.0), -0.1332047592), 0.0, 255.0);\n";
    ss << "        g = clamp(288.1221695283 * pow(max(t - 60.0, 1.0), -0.0755148492), 0.0, 255.0);\n";
    ss << "        b = 255.0;\n";
    ss << "    }\n";
    ss << "    return vec3(r, g, b) / 255.0;\n";
    ss << "}\n\n";

    ss << "float ValueNoise2D(vec2 p) {\n";
    ss << "    vec2 id = floor(p);\n";
    ss << "    vec2 f = fract(p);\n";
    ss << "    f = f * f * (3.0 - 2.0 * f);\n";
    ss << "    float bl = fract(sin(dot(id, vec2(12.9898, 78.233))) * 43758.5453123);\n";
    ss << "    float br = fract(sin(dot(id + vec2(1.0, 0.0), vec2(12.9898, 78.233))) * 43758.5453123);\n";
    ss << "    float tl = fract(sin(dot(id + vec2(0.0, 1.0), vec2(12.9898, 78.233))) * 43758.5453123);\n";
    ss << "    float tr = fract(sin(dot(id + vec2(1.0, 1.0), vec2(12.9898, 78.233))) * 43758.5453123);\n";
    ss << "    return mix(mix(bl, br, f.x), mix(tl, tr, f.x), f.y);\n";
    ss << "}\n\n";

    auto* wpoPin = outputNode ? outputNode->findInputPin("World Position Offset") : nullptr;
    std::unordered_set<std::string> visitedWPO;
    std::vector<Engivix::UI::GraphNode*> orderWPO;
    if (wpoPin && !wpoPin->links.empty()) {
        for (auto& link : wpoPin->links) {
            if (link->startPin && link->startPin->node) {
                CollectNodes(link->startPin->node, visitedWPO, orderWPO);
            }
        }
    }

    ss << GenerateVertexOffsetGLSL(wpoPin, orderWPO, this) << "\n";
    ss << "void ComputeMaterial() {\n";

    for (auto* node : order) {
        std::string typeName = node->nodeType;
        ss << "  // " << node->title << " (" << typeName << ")\n";

        if (typeName == "MaterialOutput") {
            // BaseColor is vec3, but input might be vec4 from TextureSample - use .rgb
            auto bcPin = node->findInputPin("BaseColor");
            if (bcPin && !bcPin->links.empty()) {
                // Connected - check if source is vec4 (TextureSample outputs vec4)
                auto srcPin = bcPin->links[0]->startPin;
                bool isVec4 = srcPin && (srcPin->type == PT::Vector4 || srcPin->type == PT::Color);
                if (isVec4) {
                    ss << "  mat_BaseColor = " << GetInputValue(bcPin) << ".rgb;\n";
                } else {
                    ss << "  mat_BaseColor = " << GetInputValue(bcPin) << ";\n";
                }
            } else {
                // Unconnected: default value may be a Color pin (vec4); swizzle to .rgb
                // so we never assign a vec4 literal into the vec3 mat_BaseColor variable.
                bool defaultIsVec4 = bcPin && (bcPin->type == PT::Vector4 || bcPin->type == PT::Color);
                if (defaultIsVec4) {
                    ss << "  mat_BaseColor = " << GetInputValue(bcPin) << ".rgb;\n";
                } else {
                    ss << "  mat_BaseColor = " << GetInputValue(bcPin) << ";\n";
                }
            }
            ss << "  mat_Metallic = " << GetInputValue(node->findInputPin("Metallic")) << ";\n";
            ss << "  mat_Specular = " << GetInputValue(node->findInputPin("Specular")) << ";\n";
            ss << "  mat_Roughness = " << GetInputValue(node->findInputPin("Roughness")) << ";\n";
            ss << "  mat_AO = " << GetInputValue(node->findInputPin("AmbientOcclusion")) << ";\n";
            // Emissive is also vec3 - same treatment
            auto emPin = node->findInputPin("Emissive Color");
            if (emPin && !emPin->links.empty()) {
                auto srcPin = emPin->links[0]->startPin;
                bool isVec4 = srcPin && (srcPin->type == PT::Vector4 || srcPin->type == PT::Color);
                if (isVec4) {
                    ss << "  mat_Emissive = " << GetInputValue(emPin) << ".rgb;\n";
                } else {
                    ss << "  mat_Emissive = " << GetInputValue(emPin) << ";\n";
                }
            } else {
                // Unconnected: same vec4→vec3 guard as BaseColor above.
                bool defaultIsVec4 = emPin && (emPin->type == PT::Vector4 || emPin->type == PT::Color);
                if (defaultIsVec4) {
                    ss << "  mat_Emissive = " << GetInputValue(emPin) << ".rgb;\n";
                } else {
                    ss << "  mat_Emissive = " << GetInputValue(emPin) << ";\n";
                }
            }
            
            // Note: If normal pin has no input, it defaults to vec3(0,0,1). However, GetInputValue handles null pins by returning an empty string.
            auto normalPin = node->findInputPin("Normal");
            if (normalPin && !normalPin->links.empty()) {
                auto srcPin = normalPin->links[0]->startPin;
                bool isVec4 = srcPin && (srcPin->type == PT::Vector4 || srcPin->type == PT::Color);
                if (isVec4) {
                    ss << "  mat_Normal = normalize(" << GetInputValue(normalPin) << ".xyz);\n";
                } else {
                    ss << "  mat_Normal = " << GetInputValue(normalPin) << ";\n";
                }
            } else {
                ss << "  mat_Normal = vec3(0.0, 0.0, 1.0);\n";
            }
            
            auto opacityPin = node->findInputPin("Opacity");
            if (opacityPin && (!opacityPin->links.empty() || opacityPin->defaultValue != "")) {
                ss << "  mat_Opacity = " << GetInputValue(opacityPin) << ";\n";
            } else {
                ss << "  mat_Opacity = 1.0;\n";
            }

            auto sscPin = node->findInputPin("Subsurface Color");
            if (sscPin && !sscPin->links.empty()) {
                auto srcPin = sscPin->links[0]->startPin;
                bool isVec4 = srcPin && (srcPin->type == PT::Vector4 || srcPin->type == PT::Color);
                if (isVec4) {
                    ss << "  mat_SubsurfaceColor = " << GetInputValue(sscPin) << ".rgb;\n";
                } else {
                    ss << "  mat_SubsurfaceColor = " << GetInputValue(sscPin) << ";\n";
                }
            } else if (sscPin && !sscPin->defaultValue.empty()) {
                bool defaultIsVec4 = sscPin && (sscPin->type == PT::Vector4 || sscPin->type == PT::Color);
                if (defaultIsVec4) {
                    ss << "  mat_SubsurfaceColor = " << GetInputValue(sscPin) << ".rgb;\n";
                } else {
                    ss << "  mat_SubsurfaceColor = " << GetInputValue(sscPin) << ";\n";
                }
            } else {
                ss << "  mat_SubsurfaceColor = vec3(1.0, 0.8, 0.6);\n";
            }

            auto ccPin = node->findInputPin("ClearCoat");
            if (ccPin && (!ccPin->links.empty() || !ccPin->defaultValue.empty())) {
                ss << "  mat_ClearCoat = " << GetInputValue(ccPin) << ";\n";
            } else {
                ss << "  mat_ClearCoat = 0.0;\n";
            }

            auto ccrPin = node->findInputPin("ClearCoatRoughness");
            if (ccrPin && (!ccrPin->links.empty() || !ccrPin->defaultValue.empty())) {
                ss << "  mat_ClearCoatRoughness = " << GetInputValue(ccrPin) << ";\n";
            } else {
                ss << "  mat_ClearCoatRoughness = 0.04;\n";
            }

            auto refrPin = node->findInputPin("Refraction");
            if (refrPin && (!refrPin->links.empty() || !refrPin->defaultValue.empty())) {
                ss << "  mat_Refraction = " << GetInputValue(refrPin) << ";\n";
            } else {
                ss << "  mat_Refraction = 1.0;\n";
            }

            auto wpoPin = node->findInputPin("World Position Offset");
            if (wpoPin && !wpoPin->links.empty()) {
                ss << "  mat_WorldPositionOffset = ComputeVertexOffset();\n";
            } else if (wpoPin && !wpoPin->defaultValue.empty() && wpoPin->defaultValue != "0,0,0") {
                ss << "  mat_WorldPositionOffset = ComputeVertexOffset();\n";
            }
            
            // Dynamic logic based on Material Properties
            if (m_Material) {
                if (m_Material->Properties.BlendMode == EBlendMode::Masked) {
                    auto maskPin = node->findInputPin("OpacityMask");
                    float clipVal = m_Material->Properties.OpacityMaskClipValue;
                    if (maskPin && !maskPin->links.empty()) {
                        ss << "  if (" << GetInputValue(maskPin) << " < " << clipVal << ") discard;\n";
                    } else if (maskPin && !maskPin->defaultValue.empty()) {
                        ss << "  if (" << maskPin->defaultValue << " < " << clipVal << ") discard;\n";
                    }
                }
                
                if (m_Material->Properties.ShadingModel == EShadingModel::Unlit) {
                    // For Unlit, we bypass standard lighting by mapping BaseColor to Emissive and zeroing out BaseColor
                    ss << "  mat_Emissive += mat_BaseColor;\n";
                    ss << "  mat_BaseColor = vec3(0.0);\n";
                }
            }
            continue;
        }

        EmitNodeGLSL(node, ss);
    }

    ss << "}\n";
    m_CachedSignatureGLSL = sig;
    m_CachedGLSL = ss.str();
    return m_CachedGLSL;
}

std::string MaterialGraphCompiler::GenerateGraphSignature(Ref<Engivix::UI::Graph> graph) {
    if (!graph) return "";
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    std::stringstream ss;
    if (m_Material) {
        ss << "M:" << static_cast<int>(m_Material->Properties.Domain) << ","
           << static_cast<int>(m_Material->Properties.BlendMode) << ","
           << static_cast<int>(m_Material->Properties.ShadingModel) << ","
           << m_Material->Properties.TwoSided << "\n";

        auto effective = m_Material->GetEffectiveMaterial();
        for (const auto& [paramName, param] : effective.Data.Parameters) {
            if (param.ParamType == MaterialParameter::Type::Bool) {
                ss << "SW:" << paramName << "=" << (param.Bool ? "1" : "0") << "\n";
            }
        }
    }

    for (const auto& node : graph->getNodes()) {
        if (!node) continue;
        if (node->nodeType == "StaticSwitchParameter" && !node->title.empty()) {
            bool cond = EvaluateStaticSwitchCondition(node.get());
            ss << "SW_COND:" << node->title << "=" << (cond ? "1" : "0") << "\n";
        }
        ss << "N:" << node->id << ":" << node->nodeType << ":" << node->title << "\n";
        for (const auto& pin : node->inputPins) {
            if (pin) ss << "  I:" << pin->id << ":" << pin->defaultValue << "\n";
        }
        for (const auto& pin : node->outputPins) {
            if (pin) ss << "  O:" << pin->id << ":" << pin->defaultValue << "\n";
        }
        for (const auto& [pk, pv] : node->properties) {
            ss << "  P:" << pk << "=" << pv << "\n";
        }
    }

    for (const auto& link : graph->getLinks()) {
        if (link && link->startPin && link->endPin) {
            ss << "L:" << link->id << ":" << link->startPin->id << "->" << link->endPin->id << "\n";
        }
    }

    return ss.str();
}

// ──── IGraphProcessor implementation ────

bool MaterialGraphCompiler::Process(Ref<Engivix::UI::Graph> graph) {
    std::string err;
    if (!Validate(graph, err)) {
        ENG_CORE_ERROR("MaterialGraphCompiler: Validation failed - {}", err);
        m_LastError = err;
        return false;
    }
    CompileToEXSH(graph);
    return !m_LastError.empty() ? false : true;
}

bool MaterialGraphCompiler::Validate(Ref<Engivix::UI::Graph> graph, std::string& outError) {
    if (!graph || !m_Material) {
        outError = "Null graph or material";
        return false;
    }
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    std::string sig = GenerateGraphSignature(graph);
    if (sig == m_CachedSignatureValidate) {
        outError = m_CachedValidateError;
        return m_CachedValidateSuccess;
    }

    Engivix::UI::GraphNode* outputNode = nullptr;
    for (auto& node : graph->getNodes()) {
        if (node->nodeType == "MaterialOutput") { outputNode = node.get(); break; }
    }
    if (!outputNode) {
        outError = "No MaterialOutput node found";
        
        m_CachedSignatureValidate = sig;
        m_CachedValidateError = outError;
        m_CachedValidateSuccess = false;
        return false;
    }

    std::unordered_set<std::string> visited;
    std::vector<Engivix::UI::GraphNode*> order;
    CollectNodes(outputNode, visited, order);

    std::string validationErr = ValidateGraph(outputNode, order, this);
    bool success = validationErr.empty();
    if (!success) {
        outError = validationErr;
    } else {
        outError = "";
    }

    m_CachedSignatureValidate = sig;
    m_CachedValidateError = outError;
    m_CachedValidateSuccess = success;
    return success;
}

int MaterialGraphCompiler::EstimateInstructionCount(Ref<Engivix::UI::Graph> graph, int* outTextureCount, int* outSamplerCount) {
    if (!graph) {
        if (outTextureCount) *outTextureCount = 0;
        if (outSamplerCount) *outSamplerCount = 0;
        return 0;
    }
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    Engivix::UI::GraphNode* outputNode = nullptr;
    for (auto& node : graph->getNodes()) {
        if (node && node->nodeType == "MaterialOutput") {
            outputNode = node.get();
            break;
        }
    }

    // Base cost according to Shading Model & Blend Mode
    int instructionCount = 48; // Base rasterization, vertex interpolation, PBR GGX/Smith, tonemapping
    if (m_Material) {
        if (m_Material->Properties.ShadingModel == EShadingModel::Unlit) {
            instructionCount = 16;
        } else if (m_Material->Properties.ShadingModel == EShadingModel::Subsurface) {
            instructionCount += 45;
        } else if (m_Material->Properties.ShadingModel == EShadingModel::ClearCoat) {
            instructionCount += 38;
        }

        if (m_Material->Properties.BlendMode == EBlendMode::Masked) {
            instructionCount += 15;
        } else if (m_Material->Properties.BlendMode == EBlendMode::Translucent) {
            instructionCount += 35;
        }

        if (m_Material->Properties.TwoSided) {
            instructionCount += 5;
        }
    }

    if (!outputNode) {
        if (outTextureCount) *outTextureCount = 0;
        if (outSamplerCount) *outSamplerCount = 0;
        return instructionCount;
    }

    std::unordered_set<std::string> visited;
    std::vector<Engivix::UI::GraphNode*> order;
    CollectNodes(outputNode, visited, order);

    int textureCount = 0;
    int samplerCount = 0;
    std::unordered_set<std::string> uniqueSamplers;

    for (auto* node : order) {
        if (!node || node == outputNode) continue;
        const std::string& type = node->nodeType;

        if (type == "TextureSample") {
            textureCount++;
            samplerCount++;
            int texCost = 16; // Base texture sampling & filtering
            bool isNormal = (node->properties.count("IsNormalMap") && (node->properties.at("IsNormalMap") == "true" || node->properties.at("IsNormalMap") == "1")) ||
                            (node->properties.count("SamplerType") && node->properties.at("SamplerType") == "Normal");
            if (!isNormal) {
                TextureSemantic sem = DetermineTextureSemantic(node);
                if (sem == TextureSemantic::Normal) isNormal = true;
                else if (sem == TextureSemantic::Color) texCost += 10; // sRGBToLinear conversion
            }
            if (isNormal) {
                texCost += 16; // Normal unpack (* 2 - 1), TBN mul, normalization
            }
            instructionCount += texCost;
        } else if (type == "NormalMapSample") {
            textureCount++;
            samplerCount++;
            instructionCount += 32; // Texture fetch + unpack + Tangent space transform
        } else if (type == "Texture2DParameter") {
            uniqueSamplers.insert(node->id);
        } else if (type == "TextureObject") {
            uniqueSamplers.insert(node->id);
        } else if (type == "Add" || type == "Subtract" || type == "Multiply" || type == "Divide" ||
                   type == "Saturate" || type == "OneMinus" || type == "Abs") {
            instructionCount += 1;
        } else if (type == "MultiplyAdd") {
            instructionCount += 1;
        } else if (type == "Lerp" || type == "LinearInterpolate" || type == "Clamp" ||
                   type == "Min" || type == "Max" || type == "Step") {
            instructionCount += 2;
        } else if (type == "SmoothStep") {
            instructionCount += 4;
        } else if (type == "Power" || type == "Sqrt" || type == "Exp" || type == "Log") {
            instructionCount += 4;
        } else if (type == "Sin" || type == "Cosine" || type == "Tangent" ||
                   type == "Arcsine" || type == "Arccosine" || type == "Arctangent") {
            instructionCount += 5;
        } else if (type == "Dot" || type == "DotProduct") {
            instructionCount += 3;
        } else if (type == "Cross" || type == "CrossProduct") {
            instructionCount += 4;
        } else if (type == "Normalize") {
            instructionCount += 5;
        } else if (type == "Length" || type == "Distance") {
            instructionCount += 4;
        } else if (type == "Fresnel") {
            instructionCount += 8;
        } else if (type == "Panner") {
            instructionCount += 4;
        } else if (type == "Rotator" || type == "CustomRotator") {
            instructionCount += 8;
        } else if (type == "Noise") {
            instructionCount += 28;
        } else if (type == "BlackBody") {
            instructionCount += 20;
        } else if (type == "BlendAngleCorrectedNormals") {
            instructionCount += 12;
        } else if (type == "BumpOffset") {
            instructionCount += 6;
        } else if (type == "MapRange") {
            instructionCount += 4;
        } else if (type == "Custom" || type == "CustomGLSL") {
            instructionCount += 20;
        } else if (type == "ComponentMask" || type == "AppendVector") {
            instructionCount += 1;
        } else if (type == "ConstantFloat" || type == "Constant2Vector" ||
                   type == "Constant3Vector" || type == "Constant4Vector" ||
                   type == "ScalarParameter" || type == "VectorParameter") {
            // Constant / uniform inputs
        } else {
            instructionCount += 2;
        }
    }

    samplerCount += static_cast<int>(uniqueSamplers.size());

    if (outTextureCount) *outTextureCount = textureCount;
    if (outSamplerCount) *outSamplerCount = samplerCount;
    return instructionCount;
}

// =========================================================================
// HLSL Code Generation & Modular Compilation
// =========================================================================

static std::string GetPinDefaultValueHLSL(Engivix::UI::GraphPin* pin) {
    if (!pin) return "0.0f";
    std::string hlslDv = pin->defaultValue;
    std::vector<std::string> parts;
    std::stringstream ss(hlslDv);
    std::string item;
    while (std::getline(ss, item, ',')) {
        parts.push_back(item);
    }

    auto joinParts = [](const std::vector<std::string>& p, size_t maxCount, const std::string& defVal) {
        std::string res;
        size_t count = std::min(maxCount, p.size());
        for (size_t i = 0; i < count; ++i) {
            if (i > 0) res += ", ";
            std::string it = p[i];
            it.erase(0, it.find_first_not_of(" \t\r\n"));
            it.erase(it.find_last_not_of(" \t\r\n") + 1);
            if (it.empty()) {
                it = defVal;
            } else if (it.find('.') == std::string::npos && it.find('e') == std::string::npos && it.find('E') == std::string::npos) {
                it += ".0f";
            } else if (it.back() != 'f') {
                it += "f";
            }
            res += it;
        }
        for (size_t i = count; i < maxCount; ++i) {
            if (i > 0) res += ", ";
            res += defVal;
        }
        return res;
    };

    switch (pin->type) {
        case PT::Boolean: return (hlslDv == "1" || hlslDv == "true" || hlslDv == "True") ? "true" : "false";
        case PT::Float: {
            if (parts.empty()) return "0.0f";
            std::string it = parts[0];
            it.erase(0, it.find_first_not_of(" \t\r\n"));
            it.erase(it.find_last_not_of(" \t\r\n") + 1);
            if (it.empty()) return "0.0f";
            if (it.find('.') == std::string::npos && it.find('e') == std::string::npos && it.find('E') == std::string::npos) {
                it += ".0f";
            } else if (it.back() != 'f') {
                it += "f";
            }
            return it;
        }
        case PT::Vector2: return "float2(" + joinParts(parts, 2, "0.0f") + ")";
        case PT::Vector3: return "float3(" + joinParts(parts, 3, "0.0f") + ")";
        case PT::Vector4: return "float4(" + joinParts(parts, 4, "0.0f") + ")";
        case PT::Color:   return "float4(" + joinParts(parts, 4, "0.0f") + ")";
        case PT::Integer: return hlslDv.empty() ? "0" : hlslDv;
        default: return "0.0f";
    }
}

std::string MaterialValueTypeToString(MaterialValueType type) {
    switch (type) {
        case MaterialValueType::Boolean: return "bool";
        case MaterialValueType::Float: return "float";
        case MaterialValueType::Float2: return "float2";
        case MaterialValueType::Float3: return "float3";
        case MaterialValueType::Float4: return "float4";
        case MaterialValueType::Texture2D: return "Texture2D";
        case MaterialValueType::TextureCube: return "TextureCube";
        case MaterialValueType::Void: return "void";
        default: return "unknown";
    }
}

MaterialValueType MaterialValueTypeFromPinType(Engivix::UI::PinType pt) {
    switch (pt) {
        case Engivix::UI::PinType::Boolean: return MaterialValueType::Boolean;
        case Engivix::UI::PinType::Float: return MaterialValueType::Float;
        case Engivix::UI::PinType::Integer: return MaterialValueType::Float;
        case Engivix::UI::PinType::Vector2: return MaterialValueType::Float2;
        case Engivix::UI::PinType::Vector3: return MaterialValueType::Float3;
        case Engivix::UI::PinType::Vector4: return MaterialValueType::Float4;
        case Engivix::UI::PinType::Color: return MaterialValueType::Float4;
        case Engivix::UI::PinType::Object: return MaterialValueType::Texture2D;
        default: return MaterialValueType::Float;
    }
}

int GetMaterialValueComponentCount(MaterialValueType type) {
    switch (type) {
        case MaterialValueType::Boolean:
        case MaterialValueType::Float: return 1;
        case MaterialValueType::Float2: return 2;
        case MaterialValueType::Float3: return 3;
        case MaterialValueType::Float4: return 4;
        default: return 0;
    }
}

MaterialValueType MakeMaterialValueFloatType(int count) {
    if (count <= 1) return MaterialValueType::Float;
    if (count == 2) return MaterialValueType::Float2;
    if (count == 3) return MaterialValueType::Float3;
    return MaterialValueType::Float4;
}

bool IsMaterialNumericOrVector(MaterialValueType type) {
    return type == MaterialValueType::Float ||
           type == MaterialValueType::Float2 ||
           type == MaterialValueType::Float3 ||
           type == MaterialValueType::Float4;
}

void MaterialGraphCompiler::ClearInferredTypes() {
    m_InferredPinTypes.clear();
    m_InferredPinTypesById.clear();
}

MaterialValueType MaterialGraphCompiler::GetPinInferredType(Engivix::UI::GraphPin* pin) const {
    if (!pin) return MaterialValueType::Float;
    auto it = m_InferredPinTypes.find(pin);
    if (it != m_InferredPinTypes.end() && it->second != MaterialValueType::Unknown) {
        return it->second;
    }
    if (!pin->links.empty() && pin->links.front() && pin->links.front()->startPin) {
        auto* srcPin = pin->links.front()->startPin;
        auto srcIt = m_InferredPinTypes.find(srcPin);
        if (srcIt != m_InferredPinTypes.end() && srcIt->second != MaterialValueType::Unknown) {
            return srcIt->second;
        }
        auto idIt = m_InferredPinTypesById.find(srcPin->id);
        if (idIt != m_InferredPinTypesById.end() && idIt->second != MaterialValueType::Unknown) {
            return idIt->second;
        }
        return MaterialValueTypeFromPinType(srcPin->type);
    }
    auto idIt = m_InferredPinTypesById.find(pin->id);
    if (idIt != m_InferredPinTypesById.end() && idIt->second != MaterialValueType::Unknown) {
        return idIt->second;
    }
    return MaterialValueTypeFromPinType(pin->type);
}

std::string MaterialGraphCompiler::GetPinInferredHLSLType(Engivix::UI::GraphPin* pin) const {
    return MaterialValueTypeToString(GetPinInferredType(pin));
}

MaterialValueType MaterialGraphCompiler::GetPromotedType(MaterialValueType a, MaterialValueType b) const {
    if (a == b) return a;
    if (a == MaterialValueType::Unknown) return b;
    if (b == MaterialValueType::Unknown) return a;

    if (!IsMaterialNumericOrVector(a) || !IsMaterialNumericOrVector(b)) {
        return a != MaterialValueType::Unknown ? a : b;
    }

    if (a == MaterialValueType::Float) return b;
    if (b == MaterialValueType::Float) return a;

    int dimA = GetMaterialValueComponentCount(a);
    int dimB = GetMaterialValueComponentCount(b);
    return MakeMaterialValueFloatType(std::max(dimA, dimB));
}

bool MaterialGraphCompiler::InferTypes(Ref<Engivix::UI::Graph> graph, const std::vector<Engivix::UI::GraphNode*>& order, CompileResult& outResult) {
    if (!graph) return false;
    ClearInferredTypes();

    bool hasErrors = false;

    for (auto* node : order) {
        if (!node) continue;

        // 1. Resolve and validate input pins
        for (auto& pin : node->inputPins) {
            if (!pin) continue;
            MaterialValueType incomingType = MaterialValueType::Float;

            if (!pin->links.empty() && pin->links.front() && pin->links.front()->startPin) {
                auto* srcPin = pin->links.front()->startPin;

                auto srcIt = m_InferredPinTypes.find(srcPin);
                if (srcIt != m_InferredPinTypes.end()) {
                    incomingType = srcIt->second;
                } else {
                    auto idIt = m_InferredPinTypesById.find(srcPin->id);
                    if (idIt != m_InferredPinTypesById.end()) {
                        incomingType = idIt->second;
                    } else {
                        incomingType = MaterialValueTypeFromPinType(srcPin->type);
                    }
                }

                if (pin->type != Engivix::UI::PinType::Execution && srcPin->type != Engivix::UI::PinType::Execution) {
                    bool uiCompatible = Engivix::UI::GraphPin::areTypesCompatible(srcPin->type, pin->type);

                    bool isTexToNumeric = (incomingType == MaterialValueType::Texture2D) &&
                                          (pin->type != Engivix::UI::PinType::Object && pin->name != "Tex" && pin->name != "Texture");

                    bool isNumericToTex = (incomingType != MaterialValueType::Texture2D) &&
                                          (pin->type == Engivix::UI::PinType::Object || pin->name == "Tex" || pin->name == "Texture");

                    bool isBoolToVector = (incomingType == MaterialValueType::Boolean) &&
                                          (pin->type == Engivix::UI::PinType::Vector2 ||
                                           pin->type == Engivix::UI::PinType::Vector3 ||
                                           pin->type == Engivix::UI::PinType::Vector4 ||
                                           pin->type == Engivix::UI::PinType::Color ||
                                           pin->name == "BaseColor" ||
                                           pin->name == "Normal");

                    if (!uiCompatible || isTexToNumeric || isNumericToTex || isBoolToVector) {
                        outResult.Diagnostics[node->id] = "Type mismatch: input pin '" + pin->name + "' on node '" + node->title +
                                                          "' cannot accept type from pin '" + srcPin->name + "'";
                        hasErrors = true;
                    }
                }
            } else {
                incomingType = MaterialValueTypeFromPinType(pin->type);
            }

            m_InferredPinTypes[pin.get()] = incomingType;
            m_InferredPinTypesById[pin->id] = incomingType;
        }

        // 2. Infer output pin types for this node
        const std::string& typeName = node->nodeType;

        if (typeName == "ConstantFloat" || typeName == "Time" || typeName == "PixelDepth" ||
            typeName == "Noise" || typeName == "DepthFade") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float;
            }
        }
        else if (typeName == "Constant2Vector" || typeName == "TextureCoordinate" || typeName == "TexCoord" ||
                 typeName == "Panner" || typeName == "CustomRotator" || typeName == "BumpOffset" || typeName == "Rotator") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float2;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float2;
            }
        }
        else if (typeName == "Constant3Vector" || typeName == "WorldPosition" || typeName == "VertexNormalWS" ||
                 typeName == "CameraPositionWS" || typeName == "CameraVectorWS" || typeName == "BlackBody" ||
                 typeName == "BlendAngleCorrectedNormals" || typeName == "TransformVector" || typeName == "Cross" ||
                 typeName == "CrossProduct" || typeName == "Custom") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float3;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float3;
            }
        }
        else if (typeName == "Constant4Vector" || typeName == "VectorParameter" || typeName == "VertexColor") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float4;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float4;
            }
        }
        else if (typeName == "ConstantBool") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Boolean;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Boolean;
            }
        }
        else if (typeName == "ScalarParameter") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float;
            }
        }
        else if (typeName == "Texture2DParameter" || typeName == "TextureObject") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Texture2D;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Texture2D;
            }
        }
        else if (typeName == "TextureSample" || typeName == "NormalMapSample") {
            for (auto& outPin : node->outputPins) {
                MaterialValueType vt = MaterialValueType::Float4;
                if (outPin->name == "RGB" || outPin->name == "Result" || outPin->name == "Normal") {
                    vt = MaterialValueType::Float3;
                } else if (outPin->name == "R" || outPin->name == "G" || outPin->name == "B" || outPin->name == "A") {
                    vt = MaterialValueType::Float;
                } else if (outPin->name == "RGBA") {
                    vt = MaterialValueType::Float4;
                }
                m_InferredPinTypes[outPin.get()] = vt;
                m_InferredPinTypesById[outPin->id] = vt;
            }
        }
        else if (typeName == "MakeFloat2") {
            if (auto* outPin = node->findOutputPin("Result")) {
                m_InferredPinTypes[outPin] = MaterialValueType::Float2;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float2;
            }
        }
        else if (typeName == "MakeFloat3") {
            if (auto* outPin = node->findOutputPin("Result")) {
                m_InferredPinTypes[outPin] = MaterialValueType::Float3;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float3;
            }
        }
        else if (typeName == "MakeFloat4") {
            if (auto* outPin = node->findOutputPin("Result")) {
                m_InferredPinTypes[outPin] = MaterialValueType::Float4;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float4;
            }
        }
        else if (typeName == "BreakFloat2" || typeName == "BreakFloat3" || typeName == "BreakFloat4") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float;
            }
        }
        else if (typeName == "ComponentMask") {
            int count = 0;
            auto isTrue = [](Engivix::UI::GraphPin* p) {
                return p && (p->defaultValue == "1" || p->defaultValue == "true" || p->defaultValue == "True");
            };
            if (isTrue(node->findInputPin("R"))) count++;
            if (isTrue(node->findInputPin("G"))) count++;
            if (isTrue(node->findInputPin("B"))) count++;
            if (isTrue(node->findInputPin("A"))) count++;
            if (count == 0) count = 1;
            MaterialValueType vt = MakeMaterialValueFloatType(count);
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = vt;
                m_InferredPinTypesById[outPin->id] = vt;
            }
        }
        else if (typeName == "AppendVector") {
            auto typeA = GetPinInferredType(node->findInputPin("A"));
            auto typeB = GetPinInferredType(node->findInputPin("B"));
            int sizeA = GetMaterialValueComponentCount(typeA);
            int sizeB = GetMaterialValueComponentCount(typeB);
            if (sizeA == 0) sizeA = 1;
            if (sizeB == 0) sizeB = 1;
            int total = std::min(4, sizeA + sizeB);
            MaterialValueType vt = MakeMaterialValueFloatType(total);
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = vt;
                m_InferredPinTypesById[outPin->id] = vt;
            }
        }
        else if (typeName == "Dot" || typeName == "DotProduct" || typeName == "Length" ||
                 typeName == "Distance" || typeName == "Fresnel") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Float;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Float;
            }
        }
        else if (typeName == "Normalize") {
            auto inType = GetPinInferredType(node->findInputPin("Vector"));
            if (!IsMaterialNumericOrVector(inType)) inType = MaterialValueType::Float3;
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = inType;
                m_InferredPinTypesById[outPin->id] = inType;
            }
        }
        else if (typeName == "Desaturation") {
            auto inType = GetPinInferredType(node->findInputPin("Color"));
            if (inType != MaterialValueType::Float4 && inType != MaterialValueType::Float3) {
                inType = MaterialValueType::Float3;
            }
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = inType;
                m_InferredPinTypesById[outPin->id] = inType;
            }
        }
        else if (typeName == "Add" || typeName == "Subtract" || typeName == "Multiply" || typeName == "Divide" ||
                 typeName == "Min" || typeName == "Max" || typeName == "Lerp" || typeName == "LinearInterpolate" ||
                 typeName == "MultiplyAdd") {
            auto typeA = GetPinInferredType(node->findInputPin("A"));
            auto typeB = GetPinInferredType(node->findInputPin("B"));
            auto prom = GetPromotedType(typeA, typeB);
            if (typeName == "MultiplyAdd") {
                auto typeC = GetPinInferredType(node->findInputPin("C"));
                prom = GetPromotedType(prom, typeC);
            }
            if (prom == MaterialValueType::Unknown) prom = MaterialValueType::Float;
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = prom;
                m_InferredPinTypesById[outPin->id] = prom;
            }
        }
        else if (typeName == "Power" || typeName == "Saturate" || typeName == "Clamp" || typeName == "Abs" ||
                 typeName == "OneMinus" || typeName == "Sine" || typeName == "Cosine" || typeName == "Floor" ||
                 typeName == "Ceil" || typeName == "Frac" || typeName == "SmoothStep" || typeName == "Step" ||
                 typeName == "MapRange") {
            auto inType = GetPinInferredType(node->findInputPin("Value"));
            if (inType == MaterialValueType::Unknown || inType == MaterialValueType::Float) {
                auto basePin = node->findInputPin("Base");
                if (basePin) inType = GetPinInferredType(basePin);
            }
            if (!IsMaterialNumericOrVector(inType)) inType = MaterialValueType::Float;
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = inType;
                m_InferredPinTypesById[outPin->id] = inType;
            }
        }
        else if (typeName == "StaticSwitch" ||
                 (typeName == "StaticSwitchParameter" && node->findInputPin("True") && node->findInputPin("False"))) {
            bool cond = EvaluateStaticSwitchCondition(node);
            auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
            MaterialValueType vt = activePin ? GetPinInferredType(activePin) : MaterialValueType::Float;
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = vt;
                m_InferredPinTypesById[outPin->id] = vt;
            }
        }
        else if (typeName == "StaticSwitchParameter") {
            for (auto& outPin : node->outputPins) {
                m_InferredPinTypes[outPin.get()] = MaterialValueType::Boolean;
                m_InferredPinTypesById[outPin->id] = MaterialValueType::Boolean;
            }
        }
        else {
            for (auto& outPin : node->outputPins) {
                MaterialValueType vt = MaterialValueTypeFromPinType(outPin->type);
                m_InferredPinTypes[outPin.get()] = vt;
                m_InferredPinTypesById[outPin->id] = vt;
            }
        }
    }

    return !hasErrors;
}

static std::string GetInputValueHLSL(Engivix::UI::GraphPin* pin) {
    if (!pin) return "0.0f";
    for (auto& link : pin->links) {
        if (link->startPin) return GetPinVar(link->startPin);
    }
    return GetPinDefaultValueHLSL(pin);
}

static std::string GetInputHLSLType(Engivix::UI::GraphPin* pin, std::unordered_set<std::string>& visited, const MaterialGraphCompiler* compiler = nullptr) {
    if (!pin) return "float";
    if (compiler) {
        std::string inf = compiler->GetPinInferredHLSLType(pin);
        if (!inf.empty() && inf != "unknown") {
            return inf;
        }
    }
    Engivix::UI::GraphPin* srcPin = pin;
    if (!pin->links.empty() && pin->links.front()->startPin) {
        srcPin = pin->links.front()->startPin;
    }
    
    if (!srcPin->node) {
        switch (srcPin->type) {
            case PT::Float: return "float";
            case PT::Vector2: return "float2";
            case PT::Vector3: return "float3";
            case PT::Vector4: return "float4";
            case PT::Color: return "float4";
            case PT::Boolean: return "bool";
            default: return "float";
        }
    }

    if (visited.count(srcPin->node->id)) {
        return "float";
    }

    visited.insert(srcPin->node->id);
    
    std::string result = "float";
    if (srcPin->node->nodeType == "ComponentMask") {
        int count = 0;
        auto isTrue = [](Engivix::UI::GraphPin* p) { return p && (p->defaultValue == "1" || p->defaultValue == "true" || p->defaultValue == "True"); };
        if (isTrue(srcPin->node->findInputPin("R"))) count++;
        if (isTrue(srcPin->node->findInputPin("G"))) count++;
        if (isTrue(srcPin->node->findInputPin("B"))) count++;
        if (isTrue(srcPin->node->findInputPin("A"))) count++;
        if (count <= 1) result = "float";
        else result = "float" + std::to_string(count);
    }
    else if (srcPin->node->nodeType == "AppendVector") {
        std::string typeA = GetInputHLSLType(srcPin->node->findInputPin("A"), visited, compiler);
        std::string typeB = GetInputHLSLType(srcPin->node->findInputPin("B"), visited, compiler);
        int sizeA = typeA == "float4" ? 4 : typeA == "float3" ? 3 : typeA == "float2" ? 2 : 1;
        int sizeB = typeB == "float4" ? 4 : typeB == "float3" ? 3 : typeB == "float2" ? 2 : 1;
        int total = std::min(4, sizeA + sizeB);
        result = total > 1 ? ("float" + std::to_string(total)) : "float";
    }
    else if (srcPin->node->nodeType == "StaticSwitch" ||
             (srcPin->node->nodeType == "StaticSwitchParameter" && srcPin->node->findInputPin("True") && srcPin->node->findInputPin("False"))) {
        bool cond = compiler ? compiler->EvaluateStaticSwitchCondition(srcPin->node) : false;
        auto* activePin = cond ? srcPin->node->findInputPin("True") : srcPin->node->findInputPin("False");
        if (activePin) {
            result = GetInputHLSLType(activePin, visited, compiler);
        }
    }
    else {
        switch (srcPin->type) {
            case PT::Float: result = "float"; break;
            case PT::Vector2: result = "float2"; break;
            case PT::Vector3: result = "float3"; break;
            case PT::Vector4: result = "float4"; break;
            case PT::Color: result = "float4"; break;
            case PT::Boolean: result = "bool"; break;
            default: result = "float"; break;
        }
    }

    visited.erase(srcPin->node->id);
    return result;
}

static std::string GetInputHLSLType(Engivix::UI::GraphPin* pin, const MaterialGraphCompiler* compiler = nullptr) {
    if (compiler) {
        std::string inf = compiler->GetPinInferredHLSLType(pin);
        if (!inf.empty() && inf != "unknown") {
            return inf;
        }
    }
    std::unordered_set<std::string> visited;
    return GetInputHLSLType(pin, visited, compiler);
}

static std::string ResolveHighestTypeHLSL(Engivix::UI::GraphPin* a, Engivix::UI::GraphPin* b, std::unordered_set<std::string>& visited, const MaterialGraphCompiler* compiler = nullptr) {
    if (compiler) {
        auto typeA = compiler->GetPinInferredType(a);
        auto typeB = compiler->GetPinInferredType(b);
        auto prom = compiler->GetPromotedType(typeA, typeB);
        if (prom != MaterialValueType::Unknown) {
            return MaterialValueTypeToString(prom);
        }
    }
    std::string typeA = GetInputHLSLType(a, visited, compiler);
    std::string typeB = GetInputHLSLType(b, visited, compiler);
    if (typeA == "float4" || typeB == "float4") return "float4";
    if (typeA == "float3" || typeB == "float3") return "float3";
    if (typeA == "float2" || typeB == "float2") return "float2";
    return "float";
}

static std::string ResolveHighestTypeHLSL(Engivix::UI::GraphPin* a, Engivix::UI::GraphPin* b, const MaterialGraphCompiler* compiler = nullptr) {
    if (compiler) {
        auto typeA = compiler->GetPinInferredType(a);
        auto typeB = compiler->GetPinInferredType(b);
        auto prom = compiler->GetPromotedType(typeA, typeB);
        if (prom != MaterialValueType::Unknown) {
            return MaterialValueTypeToString(prom);
        }
    }
    std::unordered_set<std::string> visited;
    return ResolveHighestTypeHLSL(a, b, visited, compiler);
}

static std::string CastToHLSL(const std::string& expr, const std::string& fromType, const std::string& toType) {
    if (fromType == toType || fromType.empty() || toType.empty()) return expr;
    if (toType == "float4") {
        if (fromType == "float3") return "float4(" + expr + ", 1.0f)";
        if (fromType == "float2") return "float4(" + expr + ", 0.0f, 1.0f)";
        if (fromType == "float") return "float4(float3(" + expr + ", " + expr + ", " + expr + "), 1.0f)";
    } else if (toType == "float3") {
        if (fromType == "float4") return "(" + expr + ").rgb";
        if (fromType == "float2") return "float3(" + expr + ", 0.0f)";
        if (fromType == "float") return "float3(" + expr + ", " + expr + ", " + expr + ")";
    } else if (toType == "float2") {
        if (fromType == "float4" || fromType == "float3") return "(" + expr + ").xy";
        if (fromType == "float") return "float2(" + expr + ", " + expr + ")";
    } else if (toType == "float") {
        if (fromType == "float4" || fromType == "float3" || fromType == "float2") return "(" + expr + ").x";
    }
    return expr;
}

MaterialNodeLibrary& MaterialNodeLibrary::Get() {
    static MaterialNodeLibrary s_Instance;
    return s_Instance;
}

MaterialNodeLibrary::MaterialNodeLibrary() {
    RegisterBuiltinNodes();
}

void MaterialNodeLibrary::Register(const std::string& typeName, NodeEmitterHLSL emitter) {
    m_Emitters[typeName] = std::move(emitter);
}

bool MaterialNodeLibrary::Emit(const std::string& typeName, Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) const {
    auto it = m_Emitters.find(typeName);
    if (it != m_Emitters.end() && it->second) {
        it->second(node, compiler, ss);
        return true;
    }
    return false;
}

bool MaterialNodeLibrary::Has(const std::string& typeName) const {
    return m_Emitters.find(typeName) != m_Emitters.end();
}

void MaterialNodeLibrary::RegisterBuiltinNodes() {
    // 1. Constants
    Register("ConstantFloat", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValueHLSL(node->findOutputPin("Value")) << ";\n";
    });
    Register("Constant2Vector", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float2 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValueHLSL(node->findOutputPin("Value")) << ";\n";
    });
    Register("Constant3Vector", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValueHLSL(node->findOutputPin("Value")) << ";\n";
    });
    Register("Constant4Vector", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float4 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValueHLSL(node->findOutputPin("Value")) << ";\n";
    });
    Register("ConstantBool", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  bool " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValueHLSL(node->findOutputPin("Value")) << ";\n";
    });

    // 2. Arithmetic
    auto emitBinaryOp = [](char op) {
        return [op](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
            std::string outType = ResolveHighestTypeHLSL(node->findInputPin("A"), node->findInputPin("B"), compiler);
            std::string typeA = GetInputHLSLType(node->findInputPin("A"), compiler);
            std::string typeB = GetInputHLSLType(node->findInputPin("B"), compiler);
            std::string valA = CastToHLSL(GetInputValueHLSL(node->findInputPin("A")), typeA, outType);
            std::string valB = CastToHLSL(GetInputValueHLSL(node->findInputPin("B")), typeB, outType);
            ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = (" << valA << " " << op << " " << valB << ");\n";
        };
    };
    Register("Add", emitBinaryOp('+'));
    Register("Multiply", emitBinaryOp('*'));
    Register("Subtract", emitBinaryOp('-'));
    Register("Divide", emitBinaryOp('/'));

    // 3. Math functions
    Register("Power", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Base"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = pow(" << GetInputValueHLSL(node->findInputPin("Base")) << ", " << GetInputValueHLSL(node->findInputPin("Exp")) << ");\n";
    });
    Register("Saturate", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = saturate(" << GetInputValueHLSL(node->findInputPin("Value")) << ");\n";
    });
    Register("Clamp", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = clamp(" << GetInputValueHLSL(node->findInputPin("Value")) << ", " << GetInputValueHLSL(node->findInputPin("Min")) << ", " << GetInputValueHLSL(node->findInputPin("Max")) << ");\n";
    });
    Register("Abs", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = abs(" << GetInputValueHLSL(node->findInputPin("Value")) << ");\n";
    });

    // 4. Interpolation & Vectors
    auto emitLerp = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = ResolveHighestTypeHLSL(node->findInputPin("A"), node->findInputPin("B"), compiler);
        std::string typeA = GetInputHLSLType(node->findInputPin("A"), compiler);
        std::string typeB = GetInputHLSLType(node->findInputPin("B"), compiler);
        std::string valA = CastToHLSL(GetInputValueHLSL(node->findInputPin("A")), typeA, outType);
        std::string valB = CastToHLSL(GetInputValueHLSL(node->findInputPin("B")), typeB, outType);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = lerp(" << valA << ", " << valB << ", " << GetInputValueHLSL(node->findInputPin("Alpha")) << ");\n";
    };
    Register("Lerp", emitLerp);
    Register("LinearInterpolate", emitLerp);

    Register("OneMinus", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = 1.0f - " << GetInputValueHLSL(node->findInputPin("Value")) << ";\n";
    });

    auto emitDot = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float " << GetPinVar(node->findOutputPin("Result")) << " = dot(" << GetInputValueHLSL(node->findInputPin("A")) << ", " << GetInputValueHLSL(node->findInputPin("B")) << ");\n";
    };
    Register("Dot", emitDot);
    Register("DotProduct", emitDot);

    Register("Normalize", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Vector"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = normalize(" << GetInputValueHLSL(node->findInputPin("Vector")) << ");\n";
    });

    auto emitCross = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Result")) << " = cross(" << GetInputValueHLSL(node->findInputPin("A")) << ", " << GetInputValueHLSL(node->findInputPin("B")) << ");\n";
    };
    Register("Cross", emitCross);
    Register("CrossProduct", emitCross);

    Register("ComponentMask", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto inVal = GetInputValueHLSL(node->findInputPin("Input"));
        std::string mask = "";
        auto isTrue = [](Engivix::UI::GraphPin* p) { return p && (p->defaultValue == "1" || p->defaultValue == "true" || p->defaultValue == "True"); };
        if (isTrue(node->findInputPin("R"))) mask += "x";
        if (isTrue(node->findInputPin("G"))) mask += "y";
        if (isTrue(node->findInputPin("B"))) mask += "z";
        if (isTrue(node->findInputPin("A"))) mask += "w";
        if (mask.empty()) mask = "x";
        std::string outType = mask.length() == 1 ? "float" : "float" + std::to_string(mask.length());
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = (" << inVal << ")." << mask << ";\n";
    });

    Register("AppendVector", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string valA = GetInputValueHLSL(node->findInputPin("A"));
        std::string valB = GetInputValueHLSL(node->findInputPin("B"));
        std::string typeA = GetInputHLSLType(node->findInputPin("A"), compiler);
        std::string typeB = GetInputHLSLType(node->findInputPin("B"), compiler);
        int sizeA = typeA == "float4" ? 4 : typeA == "float3" ? 3 : typeA == "float2" ? 2 : 1;
        int sizeB = typeB == "float4" ? 4 : typeB == "float3" ? 3 : typeB == "float2" ? 2 : 1;
        int total = std::min(4, sizeA + sizeB);
        std::string outType = total > 1 ? ("float" + std::to_string(total)) : "float";
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = " << outType << "(" << valA << ", " << valB << ");\n";
    });

    // 5. Textures
    auto emitTextureSample = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto uvPin = node->findInputPin("UVs");
        std::string uvVal = (uvPin && !uvPin->links.empty()) ? GetInputValueHLSL(uvPin) : "input.uv";
        std::string texName = "t_" + (node->title.empty() ? SanitizeName(node->id) : SanitizeName(node->title));
        auto texPin = node->findInputPin("Texture");
        if (texPin && !texPin->links.empty() && texPin->links[0]->startPin && texPin->links[0]->startPin->node) {
            auto* srcNode = texPin->links[0]->startPin->node;
            texName = "t_" + (srcNode->title.empty() ? SanitizeName(srcNode->id) : SanitizeName(srcNode->title));
        }
        TextureSemantic sem = DetermineTextureSemantic(node);
        auto* rgbaPin = node->findOutputPin("RGBA");
        std::string outVar = rgbaPin ? GetPinVar(rgbaPin) : ("mat_" + node->id + "_RGBA");
        std::string rawVar = outVar + "_raw";

        ss << "  float4 " << rawVar << " = " << texName << ".Sample(g_Sampler, " << uvVal << ");\n";
        if (sem == TextureSemantic::Normal) {
            ss << "  float4 " << outVar << " = float4(" << rawVar << ".xyz * 2.0f - 1.0f, " << rawVar << ".a);\n";
        } else if (sem == TextureSemantic::Color) {
            ss << "  float4 " << outVar << " = float4(sRGBToLinear(" << rawVar << ".rgb), " << rawVar << ".a);\n";
        } else {
            ss << "  float4 " << outVar << " = " << rawVar << ";\n";
        }

        if (auto* rgbPin = node->findOutputPin("RGB")) ss << "  float3 " << GetPinVar(rgbPin) << " = " << outVar << ".rgb;\n";
        if (auto* resPin = node->findOutputPin("Result")) ss << "  float3 " << GetPinVar(resPin) << " = " << outVar << ".rgb;\n";
        if (auto* normPin = node->findOutputPin("Normal")) ss << "  float3 " << GetPinVar(normPin) << " = " << outVar << ".rgb;\n";
        if (auto* rPin = node->findOutputPin("R")) ss << "  float " << GetPinVar(rPin) << " = " << outVar << ".r;\n";
        if (auto* gPin = node->findOutputPin("G")) ss << "  float " << GetPinVar(gPin) << " = " << outVar << ".g;\n";
        if (auto* bPin = node->findOutputPin("B")) ss << "  float " << GetPinVar(bPin) << " = " << outVar << ".b;\n";
        if (auto* aPin = node->findOutputPin("A")) ss << "  float " << GetPinVar(aPin) << " = " << outVar << ".a;\n";
    };
    Register("TextureSample", emitTextureSample);
    Register("NormalMapSample", emitTextureSample);

    // 6. Advanced shading nodes (.hlsli helper callers)
    Register("Fresnel", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto normPin = node->findInputPin("Normal");
        std::string normVal = (normPin && !normPin->links.empty()) ? GetInputValueHLSL(normPin) : "input.normal";
        auto expPin = node->findInputPin("Exponent");
        if (!expPin) expPin = node->findInputPin("Power");
        std::string expVal = (expPin && (!expPin->links.empty() || !expPin->defaultValue.empty())) ? GetInputValueHLSL(expPin) : "5.0f";
        auto f0Pin = node->findInputPin("BaseReflectFraction");
        std::string f0Val = (f0Pin && (!f0Pin->links.empty() || !f0Pin->defaultValue.empty())) ? GetInputValueHLSL(f0Pin) : "0.04f";
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  float " << outVar << " = Fresnel(input.worldPos, " << normVal << ", " << expVal << ", " << f0Val << ", g_CameraPos.xyz);\n";
    });

    Register("Desaturation", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto col = GetInputValueHLSL(node->findInputPin("Color"));
        auto frac = GetInputValueHLSL(node->findInputPin("Fraction"));
        std::string inType = GetInputHLSLType(node->findInputPin("Color"), compiler);
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        if (inType == "float4") {
            ss << "  float4 " << outVar << " = float4(Desaturation(" << col << ".rgb, " << frac << "), " << col << ".a);\n";
        } else {
            ss << "  float3 " << outVar << " = Desaturation(" << col << ", " << frac << ");\n";
        }
    });

    // 7. Inputs & Coordinates
    Register("Time", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float " << GetPinVar(node->findOutputPin("Time")) << " = g_Time;\n";
    });
    Register("WorldPosition", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Position")) << " = input.worldPos;\n";
    });
    Register("VertexNormalWS", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Normal")) << " = input.normal;\n";
    });
    Register("CameraPositionWS", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Position")) << " = g_CameraPos.xyz;\n";
    });
    Register("CameraVectorWS", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Vector")) << " = normalize(g_CameraPos.xyz - input.worldPos);\n";
    });

    // 8. Parameters
    Register("ScalarParameter", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto* defPin = node->findInputPin("Default");
        if (defPin && !defPin->links.empty()) {
            ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = " << GetInputValueHLSL(defPin) << ";\n";
        } else {
            ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = u_" << SanitizeName(node->title) << ";\n";
        }
    });
    Register("VectorParameter", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto* defPin = node->findInputPin("Default");
        if (defPin && !defPin->links.empty()) {
            ss << "  float4 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetInputValueHLSL(defPin) << ";\n";
        } else {
            ss << "  float4 " << GetPinVar(node->findOutputPin("Value")) << " = u_" << SanitizeName(node->title) << ";\n";
        }
    });
    Register("Texture2DParameter", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        // Declared as global resource in preamble
    });
    Register("TextureObject", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        // Declared as global resource in preamble
    });

    // 9. Trig & Misc Math
    auto emitMathUnary = [](const std::string& func) {
        return [func](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
            std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
            ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = " << func << "(" << GetInputValueHLSL(node->findInputPin("Value")) << ");\n";
        };
    };
    Register("Sine", emitMathUnary("sin"));
    Register("Cosine", emitMathUnary("cos"));
    Register("Floor", emitMathUnary("floor"));
    Register("Ceil", emitMathUnary("ceil"));
    Register("Frac", emitMathUnary("frac"));

    Register("SmoothStep", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = smoothstep(" << GetInputValueHLSL(node->findInputPin("Min")) << ", " << GetInputValueHLSL(node->findInputPin("Max")) << ", " << GetInputValueHLSL(node->findInputPin("Value")) << ");\n";
    });

    auto emitMinMax = [](const std::string& func) {
        return [func](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
            std::string outType = ResolveHighestTypeHLSL(node->findInputPin("A"), node->findInputPin("B"), compiler);
            std::string typeA = GetInputHLSLType(node->findInputPin("A"), compiler);
            std::string typeB = GetInputHLSLType(node->findInputPin("B"), compiler);
            std::string valA = CastToHLSL(GetInputValueHLSL(node->findInputPin("A")), typeA, outType);
            std::string valB = CastToHLSL(GetInputValueHLSL(node->findInputPin("B")), typeB, outType);
            ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = " << func << "(" << valA << ", " << valB << ");\n";
        };
    };
    Register("Min", emitMinMax("min"));
    Register("Max", emitMinMax("max"));

    Register("Panner", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto coordPin = node->findInputPin("Coordinate");
        std::string coord = (coordPin && !coordPin->links.empty()) ? GetInputValueHLSL(coordPin) : "input.uv";
        std::string timeVal = GetInputValueHLSL(node->findInputPin("Time"));
        if (timeVal == "0.0f" || timeVal == "0") timeVal = "g_Time";
        ss << "  float2 " << GetPinVar(node->findOutputPin("Result")) << " = Panner(" << coord << ", float2(" << GetInputValueHLSL(node->findInputPin("Speed X")) << ", " << GetInputValueHLSL(node->findInputPin("Speed Y")) << "), " << timeVal << ");\n";
    });

    Register("MakeFloat3", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float3 " << GetPinVar(node->findOutputPin("Result")) << " = float3(" << GetInputValueHLSL(node->findInputPin("R")) << ", " << GetInputValueHLSL(node->findInputPin("G")) << ", " << GetInputValueHLSL(node->findInputPin("B")) << ");\n";
    });
    Register("MakeFloat4", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        ss << "  float4 " << GetPinVar(node->findOutputPin("Result")) << " = float4(" << GetInputValueHLSL(node->findInputPin("R")) << ", " << GetInputValueHLSL(node->findInputPin("G")) << ", " << GetInputValueHLSL(node->findInputPin("B")) << ", " << GetInputValueHLSL(node->findInputPin("A")) << ");\n";
    });

    // 10. Static switches
    Register("StaticSwitchParameter", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        if (node->findInputPin("True") && node->findInputPin("False")) {
            bool cond = compiler ? compiler->EvaluateStaticSwitchCondition(node) : false;
            auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
            std::string outType = GetInputHLSLType(activePin, compiler);
            std::string activeVal = GetInputValueHLSL(activePin);
            if (activeVal.empty() || activeVal == "0.0f") activeVal = GetPinDefaultValueHLSL(activePin);
            auto* resPin = node->findOutputPin("Result");
            if (resPin) {
                ss << "  // StaticSwitchParameter [" << node->title << " = " << (cond ? "true" : "false") << "] (Branch Eliminated)\n";
                ss << "  " << outType << " " << GetPinVar(resPin) << " = " << activeVal << ";\n";
            }
        } else {
            bool cond = compiler ? compiler->EvaluateStaticSwitchCondition(node) : false;
            auto* valPin = node->findOutputPin("Value");
            if (valPin) ss << "  bool " << GetPinVar(valPin) << " = " << (cond ? "true" : "false") << ";\n";
        }
    });

    Register("StaticSwitch", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        bool cond = compiler ? compiler->EvaluateStaticSwitchCondition(node) : false;
        auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
        std::string outType = GetInputHLSLType(activePin, compiler);
        std::string activeVal = GetInputValueHLSL(activePin);
        if (activeVal.empty() || activeVal == "0.0f") activeVal = GetPinDefaultValueHLSL(activePin);
        auto* resPin = node->findOutputPin("Result");
        if (resPin) {
            ss << "  // StaticSwitch [" << (cond ? "true" : "false") << "] (Branch Eliminated)\n";
            ss << "  " << outType << " " << GetPinVar(resPin) << " = " << activeVal << ";\n";
        }
    });

    // 11. UV / Coordinates
    auto emitTexCoord = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto utPin = node->findInputPin("UTiling");
        auto vtPin = node->findInputPin("VTiling");
        std::string ut = (utPin && !utPin->defaultValue.empty()) ? utPin->defaultValue : "1.0f";
        std::string vt = (vtPin && !vtPin->defaultValue.empty()) ? vtPin->defaultValue : "1.0f";
        ss << "  float2 " << GetPinVar(node->findOutputPin("UV")) << " = input.uv * float2(" << ut << ", " << vt << ");\n";
    };
    Register("TextureCoordinate", emitTexCoord);
    Register("TexCoord", emitTexCoord);

    // 12. Helpers
    Register("MapRange", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = GetInputHLSLType(node->findInputPin("Value"), compiler);
        std::string val = GetInputValueHLSL(node->findInputPin("Value"));
        std::string inMin = GetInputValueHLSL(node->findInputPin("InRangeMin"));
        std::string inMax = GetInputValueHLSL(node->findInputPin("InRangeMax"));
        std::string outMin = GetInputValueHLSL(node->findInputPin("OutRangeMin"));
        std::string outMax = GetInputValueHLSL(node->findInputPin("OutRangeMax"));
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  " << outType << " " << outVar << " = MapRange(" << val << ", " << inMin << ", " << inMax << ", " << outMin << ", " << outMax << ");\n";
    });

    Register("MultiplyAdd", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string outType = ResolveHighestTypeHLSL(node->findInputPin("A"), node->findInputPin("B"), compiler);
        std::string valA = GetInputValueHLSL(node->findInputPin("A"));
        std::string valB = GetInputValueHLSL(node->findInputPin("B"));
        std::string valC = GetInputValueHLSL(node->findInputPin("C"));
        ss << "  " << outType << " " << GetPinVar(node->findOutputPin("Result")) << " = ((" << valA << ") * (" << valB << ")) + (" << valC << ");\n";
    });

    Register("BlackBody", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        std::string tempVal = GetInputValueHLSL(node->findInputPin("Temp"));
        ss << "  float3 " << GetPinVar(node->findOutputPin("Result")) << " = BlackBody(" << tempVal << ");\n";
    });

    Register("CustomRotator", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto uvPin = node->findInputPin("UVs");
        std::string uvVal = (uvPin && !uvPin->links.empty()) ? GetInputValueHLSL(uvPin) : "input.uv";
        std::string center = GetInputValueHLSL(node->findInputPin("RotationCenter"));
        std::string angle = GetInputValueHLSL(node->findInputPin("RotationAngle"));
        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  float2 " << outVar << " = CustomRotator(" << uvVal << ", " << center << ", " << angle << ");\n";
    });

    auto emitCustom = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto codePin = node->findInputPin("Code");
        std::string userCode = (codePin && !codePin->defaultValue.empty()) ? codePin->defaultValue : "return A * B;";
        std::string valA = GetInputValueHLSL(node->findInputPin("A"));
        std::string valB = GetInputValueHLSL(node->findInputPin("B"));
        if (valA.empty() || valA == "0.0f") valA = "float3(1.0f, 1.0f, 1.0f)";
        if (valB.empty() || valB == "0.0f") valB = "1.0f";

        std::string outVar = GetPinVar(node->findOutputPin("Result"));
        ss << "  // Custom HLSL Node (" << node->title << ")\n";
        ss << "  float3 " << outVar << ";\n";
        ss << "  {\n";
        ss << "    float3 A = " << valA << ";\n";
        ss << "    float B = " << valB << ";\n";
        size_t retPos = userCode.find("return ");
        if (retPos != std::string::npos) {
            std::string expr = userCode.substr(retPos + 7);
            while (!expr.empty() && (expr.back() == ';' || expr.back() == ' ' || expr.back() == '\n' || expr.back() == '\r')) {
                expr.pop_back();
            }
            ss << "    " << outVar << " = (" << expr << ");\n";
        } else {
            ss << "    " << outVar << " = (" << userCode << ");\n";
        }
        ss << "  }\n";
    };
    Register("Custom", emitCustom);
    Register("CustomHLSL", emitCustom);
    Register("CustomGLSL", emitCustom);
}

void MaterialGraphCompiler::EmitNodeHLSL(Engivix::UI::GraphNode* node, std::stringstream& ss) {
    if (!node) return;
    if (!MaterialNodeLibrary::Get().Emit(node->nodeType, node, this, ss)) {
        ENG_CORE_WARN("MaterialGraphCompiler: Unhandled node type '{}' - no HLSL emitted", node->nodeType);
    }
}


CompileResult MaterialGraphCompiler::CompileHLSL(Ref<Engivix::UI::Graph> graph) {
    CompileResult result;
    if (!graph) {
        result.Success = false;
        result.Diagnostics[""] = "Null graph provided";
        return result;
    }
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    std::string sig = GenerateGraphSignature(graph);
    if (sig == m_CachedSignatureHLSL) {
        return m_CachedResultHLSL;
    }

    Engivix::UI::GraphNode* outputNode = nullptr;
    for (const auto& node : graph->getNodes()) {
        if (node && node->nodeType == "MaterialOutput") {
            outputNode = node.get();
            break;
        }
    }
    if (!outputNode) {
        result.Success = false;
        result.Diagnostics[""] = "No MaterialOutput node found in graph";
        return result;
    }

    // --- Cycle Detection with Per-Node Attribution (Bug #2) ---
    std::unordered_set<std::string> inStack;
    std::unordered_set<std::string> done;
    std::function<bool(Engivix::UI::GraphNode*)> detectCycle;
    detectCycle = [&](Engivix::UI::GraphNode* node) -> bool {
        if (!node) return false;
        if (done.count(node->id)) return false;
        if (inStack.count(node->id)) {
            result.Diagnostics[node->id] = "Cycle detected at node: " + node->title + " (" + node->nodeType + ")";
            return true;
        }
        inStack.insert(node->id);

        bool isStaticSwitch = (node->nodeType == "StaticSwitch") ||
                              (node->nodeType == "StaticSwitchParameter" && node->findInputPin("True") && node->findInputPin("False"));
        if (isStaticSwitch) {
            bool cond = EvaluateStaticSwitchCondition(node);
            auto* activePin = cond ? node->findInputPin("True") : node->findInputPin("False");
            if (activePin) {
                for (auto& link : activePin->links) {
                    if (link->startPin && link->startPin->node) {
                        if (detectCycle(link->startPin->node)) return true;
                    }
                }
            }
        } else {
            for (auto& pin : node->inputPins) {
                for (auto& link : pin->links) {
                    if (link->startPin && link->startPin->node) {
                        if (detectCycle(link->startPin->node)) return true;
                    }
                }
            }
        }
        inStack.erase(node->id);
        done.insert(node->id);
        return false;
    };

    if (detectCycle(outputNode)) {
        result.Success = false;
        return result;
    }

    // Collect reachable nodes (with static branch pruning)
    std::unordered_set<std::string> visited;
    std::vector<Engivix::UI::GraphNode*> order;
    CollectNodes(outputNode, visited, order);

    // --- Step 8: Dedicated AST Type Inference & Validation Pass ---
    if (!InferTypes(graph, order, result)) {
        result.Success = false;
        return result;
    }

    // --- Build ParameterLayout (CBuffer) ---
    uint32_t currentOffset = 0;
    for (auto* node : order) {
        if (node->nodeType == "ScalarParameter") {
            std::string uName = "u_" + SanitizeName(node->title);
            if (!result.ParameterLayout.FindUniform(uName)) {
                MaterialParameterUniform u;
                u.Name = uName;
                u.Type = "float";
                u.Size = 4;
                currentOffset = (currentOffset + 3) & ~3;
                u.Offset = currentOffset;
                currentOffset += 4;
                float dv = 0.0f;
                auto* defPin = node->findInputPin("Default");
                if (defPin && !defPin->defaultValue.empty()) {
                    try { dv = std::stof(defPin->defaultValue); } catch(...) {}
                }
                u.DefaultValue = glm::vec4(dv, 0.0f, 0.0f, 0.0f);
                result.ParameterLayout.Uniforms.push_back(u);
            }
        } else if (node->nodeType == "VectorParameter") {
            std::string uName = "u_" + SanitizeName(node->title);
            if (!result.ParameterLayout.FindUniform(uName)) {
                MaterialParameterUniform u;
                u.Name = uName;
                u.Type = "float4";
                u.Size = 16;
                currentOffset = (currentOffset + 15) & ~15;
                u.Offset = currentOffset;
                currentOffset += 16;
                glm::vec4 dv(0.0f);
                auto* defPin = node->findInputPin("Default");
                if (defPin && !defPin->defaultValue.empty()) {
                    std::stringstream dss(defPin->defaultValue);
                    std::string item;
                    int idx = 0;
                    while (std::getline(dss, item, ',') && idx < 4) {
                        try { dv[idx++] = std::stof(item); } catch(...) {}
                    }
                }
                u.DefaultValue = dv;
                result.ParameterLayout.Uniforms.push_back(u);
            }
        }
    }
    result.ParameterLayout.TotalSize = (currentOffset + 15) & ~15;

    // --- Build TextureBindings ---
    uint32_t texSlot = 0;
    for (auto* node : order) {
        if (node->nodeType == "TextureSample" || node->nodeType == "NormalMapSample" || node->nodeType == "Texture2DParameter") {
            std::string texName = "t_" + (node->title.empty() ? SanitizeName(node->id) : SanitizeName(node->title));
            bool exists = false;
            for (const auto& tb : result.TextureBindings) {
                if (tb.Name == texName) { exists = true; break; }
            }
            if (!exists) {
                MaterialTextureBinding tb;
                tb.Name = texName;
                tb.NodeId = node->id;
                tb.Slot = texSlot;
                tb.SamplerSlot = 0;
                tb.SamplerName = "g_Sampler";
                tb.IsNormalMap = (DetermineTextureSemantic(node) == TextureSemantic::Normal);
                auto* defPin = node->findInputPin("Default");
                if (defPin) tb.DefaultPath = defPin->defaultValue;
                result.TextureBindings.push_back(tb);
                texSlot++;
            }
        }
    }

    // --- Compute StaticKey (Permutation Hash) ---
    uint64_t hash = 14695981039346656037ULL;
    auto fnv1a = [&](const void* data, size_t size) {
        const uint8_t* ptr = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) {
            hash ^= ptr[i];
            hash *= 1099511628211ULL;
        }
    };

    // Hash Graph Topology Signature (Bug #11 prevention: unique graphs produce unique keys)
    fnv1a(sig.data(), sig.size());

    int blendMode = m_Material ? static_cast<int>(m_Material->Properties.BlendMode) : 0;
    int shadingModel = m_Material ? static_cast<int>(m_Material->Properties.ShadingModel) : 0;
    int twoSided = (m_Material && m_Material->Properties.TwoSided) ? 1 : 0;
    fnv1a(&blendMode, sizeof(blendMode));
    fnv1a(&shadingModel, sizeof(shadingModel));
    fnv1a(&twoSided, sizeof(twoSided));

    std::map<std::string, bool> staticSwitches;
    for (const auto& node : graph->getNodes()) {
        if (node && node->nodeType == "StaticSwitchParameter" && !node->title.empty()) {
            bool cond = EvaluateStaticSwitchCondition(node.get());
            staticSwitches[node->title] = cond;
        }
    }
    for (const auto& [swName, val] : staticSwitches) {
        fnv1a(swName.data(), swName.size());
        int valInt = val ? 1 : 0;
        fnv1a(&valInt, sizeof(valInt));
    }
    result.StaticKey = hash;

    // --- Emit Modular HLSL (Bug #3) ---
    std::stringstream ss;
    ss << "#ifndef CUSTOM_MATERIAL_COMPUTE\n";
    ss << "#define CUSTOM_MATERIAL_COMPUTE 1\n";
    ss << "#endif\n\n";

    // Static switch defines
    for (const auto& [swName, val] : staticSwitches) {
        std::string defName = SanitizeName(swName);
        std::transform(defName.begin(), defName.end(), defName.begin(), ::toupper);
        ss << "#define STATIC_SWITCH_" << defName << " " << (val ? "1" : "0") << "\n";
    }
    if (!staticSwitches.empty()) ss << "\n";

    // Material Parameters Constant Buffer
    if (!result.ParameterLayout.Uniforms.empty()) {
        ss << "cbuffer MaterialParametersCB : register(b2)\n{\n";
        for (const auto& u : result.ParameterLayout.Uniforms) {
            ss << "    " << u.Type << " " << u.Name << ";\n";
        }
        ss << "};\n\n";
    }

    // Textures and Global Sampler (uses shared s0 sampler to match GBufferBindingLayout)
    for (const auto& tb : result.TextureBindings) {
        ss << "Texture2D " << tb.Name << " : register(t" << tb.Slot << ");\n";
    }
    if (!result.TextureBindings.empty()) {
        ss << "#ifndef G_SAMPLER_DEFINED\n";
        ss << "#define G_SAMPLER_DEFINED 1\n";
        ss << "SamplerState g_Sampler : register(s0);\n";
        ss << "#endif\n\n";
    }

    // Reset and populate ShaderSourceMap for exact error mapping (Bug #2 & #5)
    m_SourceMap.Clear();
    auto countLines = [](const std::string& str) -> int {
        int lines = 1;
        for (char c : str) {
            if (c == '\n') lines++;
        }
        return lines;
    };

    // ComputeMaterial definition
    ss << "MaterialInputs ComputeMaterial(PSInput input)\n{\n";
    ss << "    MaterialInputs mat = MakeDefaultMaterialInputs();\n\n";

    for (auto* node : order) {
        if (!node || node == outputNode) continue;
        int currentLine = countLines(ss.str());
        m_SourceMap.AddMapping(currentLine, node->id, node->title);
        ss << "  // " << node->title << " (" << node->nodeType << ")\n";
        EmitNodeHLSL(node, ss);
    }
    ss << "\n";

    int outLine = countLines(ss.str());
    m_SourceMap.AddMapping(outLine, outputNode->id, outputNode->title);

    // Assign MaterialOutput
    auto bcPin = outputNode->findInputPin("BaseColor");
    if (bcPin && !bcPin->links.empty()) {
        auto srcPin = bcPin->links[0]->startPin;
        MaterialValueType srcType = GetPinInferredType(srcPin);
        if (srcType == MaterialValueType::Float4) {
            ss << "    mat.BaseColor = (" << GetInputValueHLSL(bcPin) << ").rgb;\n";
        } else if (srcType == MaterialValueType::Float) {
            std::string val = GetInputValueHLSL(bcPin);
            ss << "    mat.BaseColor = float3(" << val << ", " << val << ", " << val << ");\n";
        } else {
            ss << "    mat.BaseColor = " << GetInputValueHLSL(bcPin) << ";\n";
        }
    } else if (bcPin && !bcPin->defaultValue.empty()) {
        bool defaultIsVec4 = (bcPin->type == PT::Vector4 || bcPin->type == PT::Color);
        if (defaultIsVec4) {
            ss << "    mat.BaseColor = " << GetInputValueHLSL(bcPin) << ".rgb;\n";
        } else {
            ss << "    mat.BaseColor = " << GetInputValueHLSL(bcPin) << ";\n";
        }
    } else {
        ss << "    mat.BaseColor = float3(1.0f, 1.0f, 1.0f);\n";
    }

    if (auto* p = outputNode->findInputPin("Metallic")) {
        ss << "    mat.Metallic = " << GetInputValueHLSL(p) << ";\n";
    }
    if (auto* p = outputNode->findInputPin("Specular")) {
        ss << "    mat.Specular = " << GetInputValueHLSL(p) << ";\n";
    }
    if (auto* p = outputNode->findInputPin("Roughness")) {
        ss << "    mat.Roughness = " << GetInputValueHLSL(p) << ";\n";
    }
    if (auto* p = outputNode->findInputPin("AmbientOcclusion")) {
        ss << "    mat.AO = " << GetInputValueHLSL(p) << ";\n";
    }

    auto emPin = outputNode->findInputPin("Emissive Color");
    if (!emPin) emPin = outputNode->findInputPin("Emissive");
    if (emPin && !emPin->links.empty()) {
        auto srcPin = emPin->links[0]->startPin;
        bool isVec4 = srcPin && (srcPin->type == PT::Vector4 || srcPin->type == PT::Color);
        if (isVec4) {
            ss << "    mat.Emissive = " << GetInputValueHLSL(emPin) << ".rgb;\n";
        } else {
            ss << "    mat.Emissive = " << GetInputValueHLSL(emPin) << ";\n";
        }
    } else if (emPin && !emPin->defaultValue.empty()) {
        bool defaultIsVec4 = (emPin->type == PT::Vector4 || emPin->type == PT::Color);
        if (defaultIsVec4) {
            ss << "    mat.Emissive = " << GetInputValueHLSL(emPin) << ".rgb;\n";
        } else {
            ss << "    mat.Emissive = " << GetInputValueHLSL(emPin) << ";\n";
        }
    }

    auto normPin = outputNode->findInputPin("Normal");
    if (normPin && !normPin->links.empty()) {
        ss << "    {\n";
        ss << "        float3 nTS = " << GetInputValueHLSL(normPin) << ";\n";
        ss << "        float3 N = normalize(input.normal);\n";
        ss << "        float3 T = normalize(input.tangent);\n";
        ss << "        float3 B = normalize(input.bitangent);\n";
        ss << "        T = normalize(T - dot(T, N) * N);\n";
        ss << "        if (length(B) < 0.001f) B = cross(N, T);\n";
        ss << "        else B = normalize(B - dot(B, N) * N - dot(B, T) * T);\n";
        ss << "        float3x3 TBN = float3x3(T, B, N);\n";
        ss << "        mat.Normal = normalize(mul(nTS, TBN));\n";
        ss << "    }\n";
    } else {
        ss << "    mat.Normal = normalize(input.normal);\n";
    }

    auto opPin = outputNode->findInputPin("Opacity");
    if (opPin && (!opPin->links.empty() || !opPin->defaultValue.empty())) {
        ss << "    mat.Opacity = " << GetInputValueHLSL(opPin) << ";\n";
    }

    auto scPin = outputNode->findInputPin("Subsurface Color");
    if (scPin && !scPin->links.empty()) {
        ss << "    mat.SubsurfaceColor = (" << GetInputValueHLSL(scPin) << ").rgb;\n";
    }

    auto ccPin = outputNode->findInputPin("ClearCoat");
    if (ccPin && (!ccPin->links.empty() || !ccPin->defaultValue.empty())) {
        ss << "    mat.ClearCoat = " << GetInputValueHLSL(ccPin) << ";\n";
    }

    auto ccrPin = outputNode->findInputPin("ClearCoatRoughness");
    if (ccrPin && (!ccrPin->links.empty() || !ccrPin->defaultValue.empty())) {
        ss << "    mat.ClearCoatRoughness = " << GetInputValueHLSL(ccrPin) << ";\n";
    }

    auto rfPin = outputNode->findInputPin("Refraction");
    if (rfPin && (!rfPin->links.empty() || !rfPin->defaultValue.empty())) {
        ss << "    mat.Refraction = " << GetInputValueHLSL(rfPin) << ";\n";
    }

    if (m_Material) {
        if (m_Material->Properties.BlendMode == EBlendMode::Masked) {
            auto maskPin = outputNode->findInputPin("OpacityMask");
            float clipVal = m_Material->Properties.OpacityMaskClipValue;
            if (maskPin && !maskPin->links.empty()) {
                ss << "    if (" << GetInputValueHLSL(maskPin) << " < " << std::to_string(clipVal) << "f) clip(-1);\n";
            } else if (maskPin && !maskPin->defaultValue.empty()) {
                ss << "    if (" << maskPin->defaultValue << " < " << std::to_string(clipVal) << "f) clip(-1);\n";
            }
        }
        if (m_Material->Properties.ShadingModel == EShadingModel::Unlit) {
            ss << "    mat.Emissive += mat.BaseColor;\n";
            ss << "    mat.BaseColor = float3(0.0f, 0.0f, 0.0f);\n";
        }
        ss << "    mat.ShadingModel = " << std::to_string(static_cast<int>(m_Material->Properties.ShadingModel)) << ".0f;\n";
    }

    ss << "    return mat;\n";
    ss << "}\n";

    result.Success = true;
    result.Source = ss.str();
    m_CachedSignatureHLSL = sig;
    m_CachedResultHLSL = result;
    return result;
}

CompileResult MaterialGraphCompiler::Compile(Ref<Engivix::UI::Graph> graph) {
    return CompileHLSL(graph);
}

std::string MaterialGraphCompiler::CompileToHLSL(Ref<Engivix::UI::Graph> graph) {
    return CompileHLSL(graph).Source;
}

}