#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/GraphProcessor.h"
#include "Engivix/Renderer/Material.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <mutex>
#include <glm/glm.hpp>
#include <functional>
#include <sstream>

namespace Engivix::UI {
    class GraphNode;
    class Graph;
    struct GraphPin;
}

namespace Engivix {

    struct ShaderSourceLocation {
        int LineNumber = 0;
        std::string NodeId;
        std::string NodeTitle;
        std::string PinName;
    };

    class ShaderSourceMap {
    public:
        void AddMapping(int lineNumber, const std::string& nodeId, const std::string& nodeTitle, const std::string& pinName = "") {
            m_Mappings[lineNumber] = { lineNumber, nodeId, nodeTitle, pinName };
        }

        bool GetNodeForLine(int lineNumber, ShaderSourceLocation& outLocation) const {
            auto it = m_Mappings.find(lineNumber);
            if (it != m_Mappings.end()) {
                outLocation = it->second;
                return true;
            }
            int bestLine = -1;
            for (const auto& [line, loc] : m_Mappings) {
                if (line <= lineNumber && line > bestLine) {
                    bestLine = line;
                    outLocation = loc;
                }
            }
            return bestLine != -1;
        }

        void Clear() { m_Mappings.clear(); }
        const std::unordered_map<int, ShaderSourceLocation>& GetMappings() const { return m_Mappings; }

    private:
        std::unordered_map<int, ShaderSourceLocation> m_Mappings;
    };

    struct MaterialTextureBinding {
        std::string Name;
        std::string NodeId;
        uint32_t Slot = 0;        // t-register slot
        uint32_t SamplerSlot = 0; // s-register slot
        std::string SamplerName;
        std::string DefaultPath;
        bool IsNormalMap = false;
    };

    enum class MaterialValueType {
        Unknown = 0,
        Void,
        Boolean,
        Float,
        Float2,
        Float3,
        Float4,
        Texture2D,
        TextureCube
    };

    enum class MaterialIROperation : uint8_t {
        Unknown = 0,
        Add,
        Subtract,
        Multiply,
        Divide,
        Minimum,
        Maximum,
        LinearInterpolate,
        Power,
        Saturate,
        Clamp,
        Absolute,
        OneMinus,
        Sine,
        Cosine,
        Floor,
        Ceil,
        Fraction,
        SmoothStep,
        Step,
        DotProduct,
        CrossProduct,
        Normalize,
        MakeFloat3,
        MakeFloat4,
        AppendVector,
        ComponentMask,
        TextureCoordinate,
        TextureSample,
        NormalMapSample,
        TextureParameter,
        TextureObject
    };

    struct MaterialShaderIRPin {
        std::string PinId;
        std::string PinName;
        MaterialValueType Type = MaterialValueType::Unknown;
        std::string DefaultValue;
        std::string LinkedNodeId;
        std::string LinkedPinId;
    };

    struct MaterialShaderIRNode {
        std::string NodeId;
        std::string NodeTitle;
        std::string NodeType;
        MaterialIROperation Operation = MaterialIROperation::Unknown;
        std::string OutputType;
        std::string Expression;
        std::vector<std::string> Instructions;
        std::vector<MaterialShaderIRPin> Inputs;
        std::vector<MaterialShaderIRPin> Outputs;
    };

    ENGIVIX_API std::string MaterialValueTypeToString(MaterialValueType type);
    ENGIVIX_API MaterialValueType MaterialValueTypeFromPinType(Engivix::UI::PinType pt);
    ENGIVIX_API int GetMaterialValueComponentCount(MaterialValueType type);
    ENGIVIX_API MaterialValueType MakeMaterialValueFloatType(int count);
    ENGIVIX_API bool IsMaterialNumericOrVector(MaterialValueType type);

    struct CompileResult {
        bool Success = false;
        std::string Source; // HLSL code for ComputeMaterial and parameters
        std::unordered_map<std::string, std::string> Diagnostics; // nodeId -> diagnostic error/warning message
        MaterialParameterLayout ParameterLayout;
        std::vector<MaterialTextureBinding> TextureBindings;
        uint64_t StaticKey = 0; // Permutation hash
    };

    class MaterialGraphCompiler;

    using NodeEmitterHLSL = std::function<void(Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss)>;

    class ENGIVIX_API MaterialNodeLibrary {
    public:
        static MaterialNodeLibrary& Get();
        void Register(const std::string& typeName, NodeEmitterHLSL emitter);
        bool Emit(const std::string& typeName, Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) const;
        bool Has(const std::string& typeName) const;
    private:
        MaterialNodeLibrary();
        void RegisterBuiltinNodes();
        std::unordered_map<std::string, NodeEmitterHLSL> m_Emitters;
    };

class ENGIVIX_API MaterialGraphCompiler : public IGraphProcessor {
public:
    explicit MaterialGraphCompiler(Ref<MaterialAsset> material);

    // IGraphProcessor
    bool Process(Ref<Engivix::UI::Graph> graph) override;
    bool Validate(Ref<Engivix::UI::Graph> graph, std::string& outError) override;
    const char* GetProcessorName() const override { return "MaterialGraphCompiler"; }

    // Domain-specific output
    std::string CompileToEXSH(Ref<Engivix::UI::Graph> graph);
    std::string CompileToGLSL(Ref<Engivix::UI::Graph> graph);
    CompileResult CompileHLSL(Ref<Engivix::UI::Graph> graph);
    CompileResult Compile(Ref<Engivix::UI::Graph> graph);
    std::string CompileToHLSL(Ref<Engivix::UI::Graph> graph);
    void EmitNodeHLSL(Engivix::UI::GraphNode* node, std::stringstream& ss);
    std::string PinTypeToHLSL(Engivix::UI::PinType pt) const;
    int EstimateInstructionCount(Ref<Engivix::UI::Graph> graph, int* outTextureCount = nullptr, int* outSamplerCount = nullptr);

    Ref<MaterialAsset> GetMaterial() const { return m_Material; }

    bool EvaluateStaticSwitchCondition(Engivix::UI::GraphNode* node, std::unordered_set<std::string>& evalVisited) const;
    bool EvaluateStaticSwitchCondition(Engivix::UI::GraphNode* node) const;
    void EmitNodeGLSL(Engivix::UI::GraphNode* node, std::stringstream& ss);

    void SetTime(float t) { m_Time = t; }
    std::string m_CurrentTimeVariable = "u_Time";

    const ShaderSourceMap& GetSourceMap() const { return m_SourceMap; }
    const std::vector<MaterialShaderIRNode>& GetIRNodes() const { return m_IRNodes; }
    MaterialIROperation GetIROperation(const Engivix::UI::GraphNode* node) const;

    // Step 8: Type Inference Pass
    bool InferTypes(Ref<Engivix::UI::Graph> graph, const std::vector<Engivix::UI::GraphNode*>& order, CompileResult& outResult);
    MaterialValueType GetPinInferredType(Engivix::UI::GraphPin* pin) const;
    bool HasInferredTypes() const { return !m_InferredPinTypes.empty(); }
    std::string GetPinInferredHLSLType(Engivix::UI::GraphPin* pin) const;
    MaterialValueType GetPromotedType(MaterialValueType a, MaterialValueType b) const;
    void ClearInferredTypes();
    void IndexIRNodes();

private:
    struct NodeCode {
        std::string Expression;
        std::string Type;  // "float", "vec2", "vec3", "vec4", "sampler2D"
    };

    std::string PinTypeToGLSL(Engivix::UI::PinType pt) const;
    void CollectNodes(Engivix::UI::GraphNode* node, std::unordered_set<std::string>& visited,
                      std::vector<Engivix::UI::GraphNode*>& order);
        std::string GenerateVariableName(const std::string& nodeId, const std::string& pinName) const;
    std::string CompileNode(Engivix::UI::GraphNode* node, Ref<Engivix::UI::Graph> graph,
                            std::unordered_map<std::string, NodeCode>& codeMap);

    std::string GenerateGraphSignature(Ref<Engivix::UI::Graph> graph);

    Ref<MaterialAsset> m_Material;
    float m_Time = 0.0f;
    int m_VarCounter = 0;
    std::string m_LastError;

    ShaderSourceMap m_SourceMap;
    std::vector<MaterialShaderIRNode> m_IRNodes;

    // Caching members
    std::string m_CachedSignatureGLSL;
    std::string m_CachedGLSL;
    std::vector<MaterialShaderIRNode> m_CachedIRNodesGLSL;

    std::string m_CachedSignatureEXSH;
    std::string m_CachedEXSH;

    std::string m_CachedSignatureHLSL;
    CompileResult m_CachedResultHLSL;
    std::vector<MaterialShaderIRNode> m_CachedIRNodesHLSL;

    std::string m_CachedSignatureValidate;
    std::string m_CachedValidateError;
    bool m_CachedValidateSuccess = false;

    // Type inference maps
    std::unordered_map<const Engivix::UI::GraphPin*, MaterialValueType> m_InferredPinTypes;
    std::unordered_map<std::string, MaterialValueType> m_InferredPinTypesById;
    std::unordered_map<std::string, MaterialIROperation> m_IRNodeOperations;
};

}
