#include "MaterialGraphCompilerInternal.h"

#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include <algorithm>

namespace Engivix::MaterialGraphInternal {

namespace {

std::string GetShaderType(MaterialValueType type, ShaderBackend backend) {
    switch (type) {
        case MaterialValueType::Float2: return backend == ShaderBackend::GLSL ? "vec2" : "float2";
        case MaterialValueType::Float3: return backend == ShaderBackend::GLSL ? "vec3" : "float3";
        case MaterialValueType::Float4: return backend == ShaderBackend::GLSL ? "vec4" : "float4";
        case MaterialValueType::Boolean: return "bool";
        default: return "float";
    }
}

std::string CastValue(const std::string& expression, const std::string& from, const std::string& to,
                      ShaderBackend backend) {
    if (from == to) return expression;
    const bool glsl = backend == ShaderBackend::GLSL;
    const std::string v2 = glsl ? "vec2" : "float2";
    const std::string v3 = glsl ? "vec3" : "float3";
    const std::string v4 = glsl ? "vec4" : "float4";
    const std::string one = glsl ? "1.0" : "1.0f";
    const std::string zero = glsl ? "0.0" : "0.0f";

    if (to == v4) {
        if (from == v3) return v4 + "(" + expression + ", " + one + ")";
        if (from == v2) return v4 + "(" + expression + ", " + zero + ", " + one + ")";
        if (from == "float") {
            if (glsl) return "vec4(vec3(" + expression + "), " + one + ")";
            return "float4(float3(" + expression + ", " + expression + ", " + expression + "), " + one + ")";
        }
    } else if (to == v3) {
        if (from == v4) return "(" + expression + ").rgb";
        if (from == v2) return v3 + "(" + expression + ", " + zero + ")";
        if (from == "float") {
            if (glsl) return "vec3(" + expression + ")";
            return "float3(" + expression + ", " + expression + ", " + expression + ")";
        }
    } else if (to == v2) {
        if (from == v4 || from == v3) return "(" + expression + ").xy";
        if (from == "float") {
            if (glsl) return "vec2(" + expression + ")";
            return "float2(" + expression + ", " + expression + ")";
        }
    } else if (to == "float" && (from == v2 || from == v3 || from == v4)) {
        return glsl ? "(" + expression + ").r" : "(" + expression + ").x";
    }
    return expression;
}

} // namespace

bool EmitSharedArithmeticNode(ShaderBackend backend, Engivix::UI::GraphNode* node,
                              MaterialGraphCompiler* compiler, std::stringstream& output) {
    if (!node || !compiler) return false;

    const auto operation = compiler->GetIROperation(node);
    if (operation == MaterialIROperation::Unknown) return false;

    auto* valuePin = node->findInputPin("Value");
    if (operation == MaterialIROperation::Power) valuePin = node->findInputPin("Base");
    auto* pinA = node->findInputPin("A");
    auto* pinB = node->findInputPin("B");
    const auto typeA = compiler->GetPinInferredType(pinA);
    const auto typeB = compiler->GetPinInferredType(pinB);
    auto resultType = compiler->GetPinInferredType(valuePin);
    if (operation == MaterialIROperation::Add || operation == MaterialIROperation::Subtract ||
        operation == MaterialIROperation::Multiply || operation == MaterialIROperation::Divide ||
        operation == MaterialIROperation::Minimum || operation == MaterialIROperation::Maximum ||
        operation == MaterialIROperation::LinearInterpolate) {
        resultType = compiler->GetPromotedType(typeA, typeB);
    }
    if (resultType == MaterialValueType::Unknown) resultType = MaterialValueType::Float;
    const auto shaderResultType = GetShaderType(resultType, backend);
    const auto shaderTypeA = GetShaderType(typeA, backend);
    const auto shaderTypeB = GetShaderType(typeB, backend);
    const auto getValue = backend == ShaderBackend::GLSL ? GetInputValue : GetInputValueHLSL;
    const auto valueA = CastValue(getValue(pinA), shaderTypeA, shaderResultType, backend);
    const auto valueB = CastValue(getValue(pinB), shaderTypeB, shaderResultType, backend);
    const auto result = GetPinVar(node->findOutputPin("Result"));
    const auto value = getValue(valuePin);
    const auto type = shaderResultType;
    const auto zero = backend == ShaderBackend::GLSL ? "0.0" : "0.0f";
    const auto one = backend == ShaderBackend::GLSL ? "1.0" : "1.0f";

    switch (operation) {
        case MaterialIROperation::Add:
            output << "  " << shaderResultType << " " << result << " = (" << valueA << " + " << valueB << ");\n";
            break;
        case MaterialIROperation::Subtract:
            output << "  " << shaderResultType << " " << result << " = (" << valueA << " - " << valueB << ");\n";
            break;
        case MaterialIROperation::Multiply:
            output << "  " << shaderResultType << " " << result << " = (" << valueA << " * " << valueB << ");\n";
            break;
        case MaterialIROperation::Divide:
            output << "  " << shaderResultType << " " << result << " = (" << valueA << " / " << valueB << ");\n";
            break;
        case MaterialIROperation::Minimum:
            output << "  " << shaderResultType << " " << result << " = min(" << valueA << ", " << valueB << ");\n";
            break;
        case MaterialIROperation::Maximum:
            output << "  " << shaderResultType << " " << result << " = max(" << valueA << ", " << valueB << ");\n";
            break;
        case MaterialIROperation::LinearInterpolate:
            output << "  " << shaderResultType << " " << result << " = "
                   << (backend == ShaderBackend::GLSL ? "mix" : "lerp") << "(" << valueA << ", " << valueB << ", "
                   << getValue(node->findInputPin("Alpha")) << ");\n";
            break;
        case MaterialIROperation::Power:
            output << "  " << type << " " << result << " = pow(" << value << ", "
                   << getValue(node->findInputPin("Exp")) << ");\n";
            break;
        case MaterialIROperation::Saturate:
            if (backend == ShaderBackend::GLSL) {
                output << "  " << type << " " << result << " = clamp(" << value << ", " << zero << ", " << one << ");\n";
            } else {
                output << "  " << type << " " << result << " = saturate(" << value << ");\n";
            }
            break;
        case MaterialIROperation::Clamp:
            output << "  " << type << " " << result << " = clamp(" << value << ", "
                   << getValue(node->findInputPin("Min")) << ", " << getValue(node->findInputPin("Max")) << ");\n";
            break;
        case MaterialIROperation::Absolute:
            output << "  " << type << " " << result << " = abs(" << value << ");\n";
            break;
        case MaterialIROperation::OneMinus:
            output << "  " << type << " " << result << " = " << one << " - " << value << ";\n";
            break;
        case MaterialIROperation::Sine:
            output << "  " << type << " " << result << " = sin(" << value << ");\n";
            break;
        case MaterialIROperation::Cosine:
            output << "  " << type << " " << result << " = cos(" << value << ");\n";
            break;
        case MaterialIROperation::Floor:
            output << "  " << type << " " << result << " = floor(" << value << ");\n";
            break;
        case MaterialIROperation::Ceil:
            output << "  " << type << " " << result << " = ceil(" << value << ");\n";
            break;
        case MaterialIROperation::Fraction:
            output << "  " << type << " " << result << " = " << (backend == ShaderBackend::GLSL ? "fract" : "frac")
                   << "(" << value << ");\n";
            break;
        case MaterialIROperation::SmoothStep:
            output << "  " << type << " " << result << " = smoothstep(" << getValue(node->findInputPin("Min")) << ", "
                   << getValue(node->findInputPin("Max")) << ", " << value << ");\n";
            break;
        case MaterialIROperation::Step:
            output << "  " << type << " " << result << " = step(" << getValue(node->findInputPin("Edge")) << ", "
                   << value << ");\n";
            break;
        default:
            return false;
    }
    return true;
}

bool EmitSharedVectorNode(ShaderBackend backend, Engivix::UI::GraphNode* node,
                          MaterialGraphCompiler* compiler, std::stringstream& output) {
    if (!node || !compiler) return false;
    const auto operation = compiler->GetIROperation(node);
    if (operation != MaterialIROperation::DotProduct && operation != MaterialIROperation::CrossProduct &&
        operation != MaterialIROperation::Normalize && operation != MaterialIROperation::MakeFloat3 &&
        operation != MaterialIROperation::MakeFloat4 && operation != MaterialIROperation::AppendVector &&
        operation != MaterialIROperation::ComponentMask) {
        return false;
    }

    const std::string scalarType = "float";
    const std::string vec3Type = backend == ShaderBackend::GLSL ? "vec3" : "float3";
    const std::string vec4Type = backend == ShaderBackend::GLSL ? "vec4" : "float4";
    const auto getValue = backend == ShaderBackend::GLSL ? GetInputValue : GetInputValueHLSL;
    auto* resultPin = node->findOutputPin("Result");
    if (!resultPin) return false;
    const std::string result = GetPinVar(resultPin);

    switch (operation) {
        case MaterialIROperation::DotProduct:
            output << "  float " << result << " = dot(" << getValue(node->findInputPin("A")) << ", "
                   << getValue(node->findInputPin("B")) << ");\n";
            break;
        case MaterialIROperation::CrossProduct:
            output << "  " << vec3Type << " " << result << " = cross(" << getValue(node->findInputPin("A")) << ", "
                   << getValue(node->findInputPin("B")) << ");\n";
            break;
        case MaterialIROperation::Normalize: {
            auto* vectorPin = node->findInputPin("Vector");
            auto vectorType = compiler->GetPinInferredType(vectorPin);
            if (!IsMaterialNumericOrVector(vectorType)) vectorType = MaterialValueType::Float3;
            output << "  " << GetShaderType(vectorType, backend) << " " << result << " = normalize("
                   << getValue(vectorPin) << ");\n";
            break;
        }
        case MaterialIROperation::MakeFloat3:
        case MaterialIROperation::MakeFloat4: {
            const bool four = operation == MaterialIROperation::MakeFloat4;
            output << "  " << (four ? vec4Type : vec3Type) << " " << result << " = "
                   << (four ? vec4Type : vec3Type) << "(" << getValue(node->findInputPin("R")) << ", "
                   << getValue(node->findInputPin("G")) << ", " << getValue(node->findInputPin("B"));
            if (four) output << ", " << getValue(node->findInputPin("A"));
            output << ");\n";
            break;
        }
        case MaterialIROperation::AppendVector: {
            auto* pinA = node->findInputPin("A");
            auto* pinB = node->findInputPin("B");
            int sizeA = GetMaterialValueComponentCount(compiler->GetPinInferredType(pinA));
            int sizeB = GetMaterialValueComponentCount(compiler->GetPinInferredType(pinB));
            if (sizeA == 0) sizeA = 1;
            if (sizeB == 0) sizeB = 1;
            const int total = std::min(4, sizeA + sizeB);
            const std::string outType = total == 1 ? scalarType : GetShaderType(MakeMaterialValueFloatType(total), backend);
            const int takeA = std::min(sizeA, total);
            const int takeB = std::min(sizeB, total - takeA);
            auto appendPart = [&](Engivix::UI::GraphPin* pin, int componentCount, int take) {
                if (take <= 0) return;
                std::string part = getValue(pin);
                if (componentCount > 1 && take < componentCount) {
                    part = "(" + part + ")." + std::string("xyzw", 0, static_cast<std::string::size_type>(take));
                }
                if (takeA > 0 && pin == pinB) output << ", ";
                output << part;
            };
            output << "  " << outType << " " << result << " = ";
            if (total > 1) output << outType << "(";
            appendPart(pinA, sizeA, takeA);
            appendPart(pinB, sizeB, takeB);
            if (total > 1) output << ")";
            output << ";\n";
            break;
        }
        case MaterialIROperation::ComponentMask: {
            std::string mask;
            const char* channels = "xyzw";
            const char* names[] = {"R", "G", "B", "A"};
            for (int index = 0; index < 4; ++index) {
                auto* pin = node->findInputPin(names[index]);
                if (pin && (pin->defaultValue == "1" || pin->defaultValue == "true" || pin->defaultValue == "True")) {
                    mask += channels[index];
                }
            }
            if (mask.empty()) mask = "x";
            const auto outType = GetShaderType(MakeMaterialValueFloatType(static_cast<int>(mask.size())), backend);
            output << "  " << outType << " " << result << " = (" << getValue(node->findInputPin("Input")) << ")."
                   << mask << ";\n";
            break;
        }
        default:
            return false;
    }
    return true;
}

bool EmitSharedTextureNode(ShaderBackend backend, Engivix::UI::GraphNode* node,
                           MaterialGraphCompiler* compiler, std::stringstream& output) {
    if (!node || !compiler) return false;
    const auto operation = compiler->GetIROperation(node);
    const bool glsl = backend == ShaderBackend::GLSL;
    const std::string vec2Type = glsl ? "vec2" : "float2";
    const std::string vec3Type = glsl ? "vec3" : "float3";
    const std::string vec4Type = glsl ? "vec4" : "float4";
    const auto getValue = glsl ? GetInputValue : GetInputValueHLSL;

    switch (operation) {
        case MaterialIROperation::TextureParameter:
        case MaterialIROperation::TextureObject:
            // Resource declarations and binding metadata are generated by the backend preamble.
            return true;
        case MaterialIROperation::TextureCoordinate: {
            auto* outputPin = node->findOutputPin("UV");
            if (!outputPin) return true;
            auto* uTilingPin = node->findInputPin("UTiling");
            auto* vTilingPin = node->findInputPin("VTiling");
            const std::string uTiling = uTilingPin ? getValue(uTilingPin) : (glsl ? "1.0" : "1.0f");
            const std::string vTiling = vTilingPin ? getValue(vTilingPin) : (glsl ? "1.0" : "1.0f");
            output << "  " << vec2Type << " " << GetPinVar(outputPin) << " = "
                   << (glsl ? "v_TexCoord * vec2(" : "input.uv * float2(") << uTiling << ", " << vTiling << ");\n";
            return true;
        }
        case MaterialIROperation::TextureSample:
        case MaterialIROperation::NormalMapSample: {
            auto* uvPin = node->findInputPin("UVs");
            const std::string uvValue = (uvPin && !uvPin->links.empty())
                ? getValue(uvPin)
                : (glsl ? "v_TexCoord" : "input.uv");

            auto* texturePin = node->findInputPin("Texture");
            std::string textureName;
            if (glsl) {
                textureName = "u_AlbedoMap";
                if (texturePin && !texturePin->links.empty()) {
                    textureName = getValue(texturePin);
                } else if (texturePin && !texturePin->defaultValue.empty()) {
                    textureName = "u_mat_" + node->id + "_Tex";
                }
            } else {
                auto* textureSource = (!texturePin || texturePin->links.empty() || !texturePin->links.front())
                    ? nullptr
                    : texturePin->links.front()->startPin;
                if (textureSource && textureSource->node) {
                    auto* sourceNode = textureSource->node;
                    textureName = "t_" + (sourceNode->title.empty() ? SanitizeName(sourceNode->id) : SanitizeName(sourceNode->title));
                } else {
                    textureName = "t_" + (node->title.empty() ? SanitizeName(node->id) : SanitizeName(node->title));
                }
            }

            const auto semantic = DetermineTextureSemantic(node);
            auto* rgbaPin = node->findOutputPin("RGBA");
            const std::string rgbaValue = rgbaPin ? GetPinVar(rgbaPin) : ("mat_" + node->id + "_RGBA");
            const std::string rawValue = rgbaValue + "_raw";

            if (glsl) {
                output << "  vec4 " << rawValue << " = texture(" << textureName << ", " << uvValue << ");\n";
                if (semantic == TextureSemantic::Normal) {
                    output << "  vec4 " << rgbaValue << " = vec4(" << rawValue << ".xyz * 2.0 - 1.0, " << rawValue << ".a);\n";
                } else if (semantic == TextureSemantic::Color) {
                    output << "  vec4 " << rgbaValue << " = vec4(sRGBToLinear(" << rawValue << ".rgb), " << rawValue << ".a);\n";
                } else {
                    output << "  vec4 " << rgbaValue << " = " << rawValue << ";\n";
                }
            } else {
                output << "  float4 " << rawValue << " = " << textureName << ".Sample(g_Sampler, " << uvValue << ");\n";
                if (semantic == TextureSemantic::Normal) {
                    output << "  float4 " << rgbaValue << " = float4(" << rawValue << ".xyz * 2.0f - 1.0f, " << rawValue << ".a);\n";
                } else if (semantic == TextureSemantic::Color) {
                    output << "  float4 " << rgbaValue << " = float4(sRGBToLinear(" << rawValue << ".rgb), " << rawValue << ".a);\n";
                } else {
                    output << "  float4 " << rgbaValue << " = " << rawValue << ";\n";
                }
            }

            auto emitVectorOutput = [&](const char* pinName, const std::string& swizzle) {
                if (auto* pin = node->findOutputPin(pinName)) {
                    output << "  " << vec3Type << " " << GetPinVar(pin) << " = " << rgbaValue << "." << swizzle << ";\n";
                }
            };
            auto emitScalarOutput = [&](const char* pinName, const char* swizzle) {
                if (auto* pin = node->findOutputPin(pinName)) {
                    output << "  float " << GetPinVar(pin) << " = " << rgbaValue << "." << swizzle << ";\n";
                }
            };
            emitVectorOutput("RGB", "rgb");
            emitVectorOutput("Result", "rgb");
            emitVectorOutput("Normal", "rgb");
            emitScalarOutput("R", "r");
            emitScalarOutput("G", "g");
            emitScalarOutput("B", "b");
            emitScalarOutput("A", "a");
            return true;
        }
        default:
            return false;
    }
}

} // namespace Engivix::MaterialGraphInternal
