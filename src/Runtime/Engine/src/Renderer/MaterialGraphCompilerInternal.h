#pragma once

#include "Engivix/Renderer/MaterialGraph.h"

namespace Engivix::MaterialGraphInternal {

    enum class ShaderBackend : uint8_t { GLSL, HLSL };

    enum class TextureSemantic {
        Color,
        Normal,
        Data
    };

    std::string SanitizeName(const std::string& value);
    std::string GetPinVar(Engivix::UI::GraphPin* pin);
    TextureSemantic DetermineTextureSemantic(Engivix::UI::GraphNode* node);
    std::string GetPinDefaultValue(Engivix::UI::GraphPin* pin);
    std::string GetInputValue(Engivix::UI::GraphPin* pin);
    std::string GetPinDefaultValueHLSL(Engivix::UI::GraphPin* pin);
    std::string GetInputValueHLSL(Engivix::UI::GraphPin* pin);
    MaterialIROperation ResolveMaterialIROperation(const std::string& nodeType);
    bool EmitSharedArithmeticNode(
        ShaderBackend backend,
        Engivix::UI::GraphNode* node,
        MaterialGraphCompiler* compiler,
        std::stringstream& output);
    bool EmitSharedVectorNode(
        ShaderBackend backend,
        Engivix::UI::GraphNode* node,
        MaterialGraphCompiler* compiler,
        std::stringstream& output);
    bool EmitSharedTextureNode(
        ShaderBackend backend,
        Engivix::UI::GraphNode* node,
        MaterialGraphCompiler* compiler,
        std::stringstream& output);
    std::string ValidateGraph(
        Engivix::UI::GraphNode* outputNode,
        const std::vector<Engivix::UI::GraphNode*>& nodes,
        const MaterialGraphCompiler* compiler = nullptr);
    std::string GenerateVertexOffsetGLSL(
        Engivix::UI::GraphPin* wpoPin,
        const std::vector<Engivix::UI::GraphNode*>& orderWPO,
        MaterialGraphCompiler* compiler = nullptr);

} // namespace Engivix::MaterialGraphInternal
