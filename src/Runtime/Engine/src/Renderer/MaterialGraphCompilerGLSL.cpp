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
#include <map>
#include <mutex>
#include <unordered_set>

namespace Engivix {

using PT = Engivix::UI::PinType;
using namespace MaterialGraphInternal;

static std::string MaterialValueTypeToGLSL(MaterialValueType type) {
    switch (type) {
        case MaterialValueType::Boolean: return "bool";
        case MaterialValueType::Float: return "float";
        case MaterialValueType::Float2: return "vec2";
        case MaterialValueType::Float3: return "vec3";
        case MaterialValueType::Float4: return "vec4";
        default: return {};
    }
}

static std::string GetInputGLSLType(Engivix::UI::GraphPin* pin, std::unordered_set<std::string>& visited, const MaterialGraphCompiler* compiler = nullptr) {
    if (!pin) return "float";
    if (compiler && compiler->HasInferredTypes()) {
        std::string inferred = MaterialValueTypeToGLSL(compiler->GetPinInferredType(pin));
        if (!inferred.empty()) return inferred;
    }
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
    if (compiler && compiler->HasInferredTypes()) {
        MaterialValueType promoted = compiler->GetPromotedType(
            compiler->GetPinInferredType(a), compiler->GetPinInferredType(b));
        std::string inferred = MaterialValueTypeToGLSL(promoted);
        if (!inferred.empty()) return inferred;
    }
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

void MaterialGraphCompiler::EmitNodeGLSL(Engivix::UI::GraphNode* node, std::stringstream& ss) {
    if (!node) return;
    if (EmitSharedTextureNode(ShaderBackend::GLSL, node, this, ss)) return;
    if (EmitSharedArithmeticNode(ShaderBackend::GLSL, node, this, ss)) return;
    if (EmitSharedVectorNode(ShaderBackend::GLSL, node, this, ss)) return;
    std::string typeName = node->nodeType;

    if (typeName == "ConstantFloat") {
        ss << "  float " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Constant2Vector") {
        ss << "  vec2 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Constant3Vector") {
        ss << "  vec3 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
    } else if (typeName == "Constant4Vector") {
        ss << "  vec4 " << GetPinVar(node->findOutputPin("Value")) << " = " << GetPinDefaultValue(node->findOutputPin("Value")) << ";\n";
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
    } else if (typeName == "Panner") {
        auto coordPin = node->findInputPin("Coordinate");
        std::string coord = (coordPin && !coordPin->links.empty()) ? GetInputValue(coordPin) : "v_TexCoord";
        std::string timeVal = GetInputValue(node->findInputPin("Time"));
        if (timeVal == "0.0" || timeVal == "0") timeVal = m_CurrentTimeVariable;
        ss << "  vec2 " << GetPinVar(node->findOutputPin("Result")) << " = " << coord << " + vec2(" << GetInputValue(node->findInputPin("Speed X")) << ", " << GetInputValue(node->findInputPin("Speed Y")) << ") * " << timeVal << ";\n";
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

std::string MaterialGraphCompiler::CompileToGLSL(Ref<Engivix::UI::Graph> graph) {
    if (!graph || !m_Material) return "";
    std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

    std::string sig = GenerateGraphSignature(graph);
    if (sig == m_CachedSignatureGLSL) {
        m_IRNodes = m_CachedIRNodesGLSL;
        IndexIRNodes();
        return m_CachedGLSL;
    }

    ClearInferredTypes();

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

    // GLSL and HLSL now share the same graph type-inference frontend.
    // Preserve GLSL's existing diagnostics and source behavior if inference reports a mismatch.
    CompileResult inferredGraph;
    InferTypes(graph, order, inferredGraph);
    m_CachedIRNodesGLSL = m_IRNodes;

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

} // namespace Engivix
