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

std::string MaterialGraphInternal::GetPinDefaultValueHLSL(Engivix::UI::GraphPin* pin) {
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

std::string MaterialGraphInternal::GetInputValueHLSL(Engivix::UI::GraphPin* pin) {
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
    auto emitBinaryOp = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        EmitSharedArithmeticNode(ShaderBackend::HLSL, node, compiler, ss);
    };
    Register("Add", emitBinaryOp);
    Register("Multiply", emitBinaryOp);
    Register("Subtract", emitBinaryOp);
    Register("Divide", emitBinaryOp);

    // 3. Math functions
    auto emitSharedMath = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        if (!EmitSharedArithmeticNode(ShaderBackend::HLSL, node, compiler, ss)) {
            EmitSharedVectorNode(ShaderBackend::HLSL, node, compiler, ss);
        }
    };
    Register("Power", emitSharedMath);
    Register("Saturate", emitSharedMath);
    Register("Clamp", emitSharedMath);
    Register("Clamp (Vector)", emitSharedMath);
    Register("Abs", emitSharedMath);

    // 4. Interpolation & Vectors
    auto emitLerp = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        EmitSharedArithmeticNode(ShaderBackend::HLSL, node, compiler, ss);
    };
    Register("Lerp", emitLerp);
    Register("LinearInterpolate", emitLerp);

    Register("OneMinus", emitSharedMath);

    auto emitDot = emitSharedMath;
    Register("Dot", emitDot);
    Register("DotProduct", emitDot);

    Register("Normalize", emitSharedMath);

    auto emitCross = emitSharedMath;
    Register("Cross", emitCross);
    Register("CrossProduct", emitCross);

    Register("ComponentMask", emitSharedMath);
    Register("AppendVector", emitSharedMath);

    // 5. Textures
    auto emitSharedTexture = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        EmitSharedTextureNode(ShaderBackend::HLSL, node, compiler, ss);
    };
    Register("TextureSample", emitSharedTexture);
    Register("NormalMapSample", emitSharedTexture);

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
    Register("Texture2DParameter", emitSharedTexture);
    Register("TextureObject", emitSharedTexture);

    // 9. Trig & Misc Math
    Register("Sine", emitSharedMath);
    Register("Cosine", emitSharedMath);
    Register("Floor", emitSharedMath);
    Register("Ceil", emitSharedMath);
    Register("Frac", emitSharedMath);
    Register("SmoothStep", emitSharedMath);
    Register("Step", emitSharedMath);

    auto emitMinMax = [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        EmitSharedArithmeticNode(ShaderBackend::HLSL, node, compiler, ss);
    };
    Register("Min", emitMinMax);
    Register("Max", emitMinMax);

    Register("Panner", [](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
        auto coordPin = node->findInputPin("Coordinate");
        std::string coord = (coordPin && !coordPin->links.empty()) ? GetInputValueHLSL(coordPin) : "input.uv";
        std::string timeVal = GetInputValueHLSL(node->findInputPin("Time"));
        if (timeVal == "0.0f" || timeVal == "0") timeVal = "g_Time";
        ss << "  float2 " << GetPinVar(node->findOutputPin("Result")) << " = Panner(" << coord << ", float2(" << GetInputValueHLSL(node->findInputPin("Speed X")) << ", " << GetInputValueHLSL(node->findInputPin("Speed Y")) << "), " << timeVal << ");\n";
    });

    Register("MakeFloat3", emitSharedMath);
    Register("MakeFloat4", emitSharedMath);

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
    auto emitTexCoord = emitSharedTexture;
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
        m_IRNodes = m_CachedIRNodesHLSL;
        IndexIRNodes();
        return m_CachedResultHLSL;
    }

    ClearInferredTypes();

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
    m_CachedIRNodesHLSL = m_IRNodes;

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
        if (node->nodeType == "TextureSample" || node->nodeType == "NormalMapSample" ||
            node->nodeType == "Texture2DParameter" || node->nodeType == "TextureObject") {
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

    int currentLine = countLines(ss.str());
    std::stringstream nodeSS;
    for (auto* node : order) {
        if (!node || node == outputNode) continue;
        m_SourceMap.AddMapping(currentLine, node->id, node->title);
        nodeSS.str("");
        nodeSS.clear();
        nodeSS << "  // " << node->title << " (" << node->nodeType << ")\n";
        EmitNodeHLSL(node, nodeSS);
        const std::string chunk = nodeSS.str();
        currentLine += static_cast<int>(std::count(chunk.begin(), chunk.end(), '\n'));
        ss << chunk;
    }
    ss << "\n";
    currentLine += 1;

    m_SourceMap.AddMapping(currentLine, outputNode->id, outputNode->title);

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

} // namespace Engivix
