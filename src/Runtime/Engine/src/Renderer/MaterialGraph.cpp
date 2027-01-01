#include "Engivix/Renderer/MaterialGraph.h"
#include "MaterialGraphCompilerInternal.h"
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
using namespace MaterialGraphInternal;

MaterialIROperation MaterialGraphInternal::ResolveMaterialIROperation(const std::string& nodeType) {
    if (nodeType == "Add") return MaterialIROperation::Add;
    if (nodeType == "Subtract") return MaterialIROperation::Subtract;
    if (nodeType == "Multiply") return MaterialIROperation::Multiply;
    if (nodeType == "Divide") return MaterialIROperation::Divide;
    if (nodeType == "Min") return MaterialIROperation::Minimum;
    if (nodeType == "Max") return MaterialIROperation::Maximum;
    if (nodeType == "Lerp" || nodeType == "LinearInterpolate") return MaterialIROperation::LinearInterpolate;
    if (nodeType == "Power") return MaterialIROperation::Power;
    if (nodeType == "Saturate") return MaterialIROperation::Saturate;
    if (nodeType == "Clamp" || nodeType == "Clamp (Vector)") return MaterialIROperation::Clamp;
    if (nodeType == "Abs") return MaterialIROperation::Absolute;
    if (nodeType == "OneMinus") return MaterialIROperation::OneMinus;
    if (nodeType == "Sine") return MaterialIROperation::Sine;
    if (nodeType == "Cosine") return MaterialIROperation::Cosine;
    if (nodeType == "Floor") return MaterialIROperation::Floor;
    if (nodeType == "Ceil") return MaterialIROperation::Ceil;
    if (nodeType == "Frac") return MaterialIROperation::Fraction;
    if (nodeType == "SmoothStep") return MaterialIROperation::SmoothStep;
    if (nodeType == "Step") return MaterialIROperation::Step;
    if (nodeType == "Dot" || nodeType == "DotProduct") return MaterialIROperation::DotProduct;
    if (nodeType == "Cross" || nodeType == "CrossProduct") return MaterialIROperation::CrossProduct;
    if (nodeType == "Normalize") return MaterialIROperation::Normalize;
    if (nodeType == "MakeFloat3") return MaterialIROperation::MakeFloat3;
    if (nodeType == "MakeFloat4") return MaterialIROperation::MakeFloat4;
    if (nodeType == "AppendVector") return MaterialIROperation::AppendVector;
    if (nodeType == "ComponentMask") return MaterialIROperation::ComponentMask;
    if (nodeType == "TextureCoordinate" || nodeType == "TexCoord") return MaterialIROperation::TextureCoordinate;
    if (nodeType == "TextureSample") return MaterialIROperation::TextureSample;
    if (nodeType == "NormalMapSample") return MaterialIROperation::NormalMapSample;
    if (nodeType == "Texture2DParameter") return MaterialIROperation::TextureParameter;
    if (nodeType == "TextureObject") return MaterialIROperation::TextureObject;
    return MaterialIROperation::Unknown;
}

std::string MaterialGraphInternal::SanitizeName(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    for (unsigned char c : s) {
        r.push_back((std::isalnum(c) || c == '_') ? static_cast<char>(c) : '_');
    }
    return r;
}

std::string MaterialGraphInternal::GetPinVar(Engivix::UI::GraphPin* pin) {
    if (!pin || !pin->node) return "mat_invalid_pin";
    const std::string safeId = SanitizeName(pin->node->id);
    if (pin->node->nodeType == "Texture2DParameter") {
        return "u_" + SanitizeName(pin->node->title);
    }
    if (pin->node->nodeType == "TextureObject") {
        return "u_mat_" + safeId + "_" + SanitizeName(pin->name);
    }
    return "mat_" + safeId + "_" + SanitizeName(pin->name);
}

TextureSemantic MaterialGraphInternal::DetermineTextureSemantic(Engivix::UI::GraphNode* node) {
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

std::string MaterialGraphInternal::GetPinDefaultValue(Engivix::UI::GraphPin* pin) {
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

std::string MaterialGraphInternal::GetInputValue(Engivix::UI::GraphPin* pin) {
    if (!pin) return "0.0";
    for (auto& link : pin->links) {
        if (link->startPin) return GetPinVar(link->startPin);
    }
    return GetPinDefaultValue(pin);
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

std::string MaterialGraphInternal::ValidateGraph(Engivix::UI::GraphNode* outputNode, const std::vector<Engivix::UI::GraphNode*>& nodes, const MaterialGraphCompiler* compiler) {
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


std::string MaterialGraphInternal::GenerateVertexOffsetGLSL(Engivix::UI::GraphPin* wpoPin, const std::vector<Engivix::UI::GraphNode*>& orderWPO, MaterialGraphCompiler* compiler) {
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
    m_IRNodes.clear();
    m_IRNodeOperations.clear();
}

void MaterialGraphCompiler::IndexIRNodes() {
    m_IRNodeOperations.clear();
    for (const auto& node : m_IRNodes) {
        if (node.Operation != MaterialIROperation::Unknown) {
            m_IRNodeOperations[node.NodeId] = node.Operation;
        }
    }
}

MaterialIROperation MaterialGraphCompiler::GetIROperation(const Engivix::UI::GraphNode* node) const {
    if (!node) return MaterialIROperation::Unknown;
    const auto it = m_IRNodeOperations.find(node->id);
    return it != m_IRNodeOperations.end() ? it->second : ResolveMaterialIROperation(node->nodeType);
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
        else if (typeName == "Power" || typeName == "Saturate" || typeName == "Clamp" || typeName == "Clamp (Vector)" || typeName == "Abs" ||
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

    m_IRNodes.reserve(order.size());
    for (auto* node : order) {
        if (!node) continue;

        MaterialShaderIRNode irNode;
        irNode.NodeId = node->id;
        irNode.NodeTitle = node->title;
        irNode.NodeType = node->nodeType;
        irNode.Operation = ResolveMaterialIROperation(node->nodeType);
        irNode.Inputs.reserve(node->inputPins.size());
        irNode.Outputs.reserve(node->outputPins.size());

        auto snapshotPin = [this](const std::shared_ptr<Engivix::UI::GraphPin>& pin) {
            MaterialShaderIRPin irPin;
            if (!pin) return irPin;
            irPin.PinId = pin->id;
            irPin.PinName = pin->name;
            irPin.Type = GetPinInferredType(pin.get());
            irPin.DefaultValue = pin->defaultValue;
            if (!pin->links.empty() && pin->links.front() && pin->links.front()->startPin) {
                const auto* source = pin->links.front()->startPin;
                irPin.LinkedNodeId = source->node ? source->node->id : std::string{};
                irPin.LinkedPinId = source->id;
            }
            return irPin;
        };

        for (const auto& pin : node->inputPins) {
            irNode.Inputs.push_back(snapshotPin(pin));
        }
        for (const auto& pin : node->outputPins) {
            irNode.Outputs.push_back(snapshotPin(pin));
        }
        if (!irNode.Outputs.empty()) {
            irNode.OutputType = MaterialValueTypeToString(irNode.Outputs.front().Type);
        }
        m_IRNodes.push_back(std::move(irNode));
    }
    IndexIRNodes();

    return !hasErrors;
}


}
