#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/IGraphicsAPI.h"
#include <glm/glm.hpp>

namespace Engivix {

    enum class ECompareFunction : uint32_t {
        Never,
        Less,
        Equal,
        LessEqual,
        Greater,
        NotEqual,
        GreaterEqual,
        Always
    };

    enum class ECullMode : uint32_t {
        Front,
        Back,
        FrontAndBack
    };

    enum class EBlendFactor : uint32_t {
        Zero,
        One,
        SrcColor,
        OneMinusSrcColor,
        DstColor,
        OneMinusDstColor,
        SrcAlpha,
        OneMinusSrcAlpha,
        DstAlpha,
        OneMinusDstAlpha,
        ConstantColor,
        OneMinusConstantColor,
        ConstantAlpha,
        OneMinusConstantAlpha
    };

    enum class EPolygonFace : uint32_t {
        Front,
        Back,
        FrontAndBack
    };

    enum class EPolygonMode : uint32_t {
        Point,
        Line,
        Fill
    };

    struct ENGIVIX_API PipelineState {
        bool DepthTestEnabled = false;
        bool DepthMaskEnabled = true;
        ECompareFunction DepthFunc = ECompareFunction::Less;

        bool BlendEnabled = false;
        EBlendFactor BlendSrcFactor = EBlendFactor::One;
        EBlendFactor BlendDstFactor = EBlendFactor::Zero;

        bool CullFaceEnabled = false;
        ECullMode CullFaceMode = ECullMode::Back;

        bool ScissorTestEnabled = false;
        EPolygonFace PolygonFace = EPolygonFace::FrontAndBack;
        EPolygonMode PolygonMode = EPolygonMode::Fill;
        float LineWidth = 1.0f;
    };

    class ENGIVIX_API CommandList {
    public:
        enum class CommandType : uint32_t {
            SetPipelineState,
            SetViewport,
            SetClearColor,
            Clear,
            BindVertexArray,
            DrawElements
        };

        struct DrawElementsInfo {
            uint32_t mode;
            int32_t count;
            uint32_t type;
            const void* indices;
        };

        struct ViewportInfo {
            uint32_t x, y, width, height;
        };

        struct ClearColorInfo {
            float r, g, b, a;
        };

        struct Command {
            CommandType Type;
            union DataUnion {
                PipelineState Pipeline;
                ViewportInfo Viewport;
                ClearColorInfo ClearColor;
                uint32_t VAO;
                DrawElementsInfo DrawElements;

                DataUnion() {}
                ~DataUnion() {}
            } Data;

            Command() : Type(CommandType::Clear) {}
        };

        CommandList() = default;
        ~CommandList() = default;

        void SetPipelineState(const PipelineState& pso) {
            Command cmd;
            cmd.Type = CommandType::SetPipelineState;
            cmd.Data.Pipeline = pso;
            m_Commands.push_back(std::move(cmd));
        }

        void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
            Command cmd;
            cmd.Type = CommandType::SetViewport;
            cmd.Data.Viewport = { x, y, width, height };
            m_Commands.push_back(std::move(cmd));
        }

        void SetClearColor(const glm::vec4& color) {
            Command cmd;
            cmd.Type = CommandType::SetClearColor;
            cmd.Data.ClearColor = { color.r, color.g, color.b, color.a };
            m_Commands.push_back(std::move(cmd));
        }

        void Clear() {
            Command cmd;
            cmd.Type = CommandType::Clear;
            m_Commands.push_back(std::move(cmd));
        }

        void BindVertexArray(uint32_t vao) {
            Command cmd;
            cmd.Type = CommandType::BindVertexArray;
            cmd.Data.VAO = vao;
            m_Commands.push_back(std::move(cmd));
        }

        void DrawElements(uint32_t mode, int32_t count, uint32_t type, const void* indices) {
            Command cmd;
            cmd.Type = CommandType::DrawElements;
            cmd.Data.DrawElements = { mode, count, type, indices };
            m_Commands.push_back(std::move(cmd));
        }

        void Reset() {
            m_Commands.clear();
        }

        const std::vector<Command>& GetCommands() const { return m_Commands; }

    private:
        std::vector<Command> m_Commands;
    };

    class ENGIVIX_API RenderCommand
    {
    public:
        static void Init(IGraphicsAPI* api);
        static void SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height);
        static void SetClearColor(const glm::vec4& color);
        static void Clear();
        static void ClearDepth();
        
        static void SetDepthTest(bool enable);
        static void SetDepthMask(bool enable);
        static void SetDepthFunc(ECompareFunction func);
        
        static void SetBlend(bool enable);
        static void SetBlendFunc(EBlendFactor sfactor, EBlendFactor dfactor);
        
        static void SetCullFace(bool enable);
        static void SetCullFaceMode(ECullMode mode);
        
        static void SetPolygonMode(EPolygonFace face, EPolygonMode mode);
        static void SetLineWidth(float width);

        static void SetScissorTest(bool enable);
        static void SetScissor(int32_t x, int32_t y, int32_t width, int32_t height);
        static void SetPolygonOffset(bool enable, float factor = 0.0f, float units = 0.0f);

        // VAO binding with state caching
        static void BindVertexArray(uint32_t vao);

        // Stateless execution of a deferred command list
        static void ExecuteCommandList(const CommandList& cmdList);
    };

}