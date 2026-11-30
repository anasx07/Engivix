#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/GraphicsAPI.h"

namespace Engivix {

    static IGraphicsAPI* s_API = nullptr;

    struct RenderStateCache {
        bool DepthTestEnabled = false;
        bool DepthMaskEnabled = true;
        uint32_t DepthFunc = GL_LESS;

        bool BlendEnabled = false;
        uint32_t BlendSrcFactor = GL_ONE;
        uint32_t BlendDstFactor = GL_ZERO;

        bool CullFaceEnabled = false;
        uint32_t CullFaceMode = GL_BACK;

        bool ScissorTestEnabled = false;

        uint32_t BoundVAO = 0;
    };

    static RenderStateCache s_StateCache;

    static uint32_t MapCompareFunction(ECompareFunction func) {
        switch (func) {
            case ECompareFunction::Never:        return GL_NEVER;
            case ECompareFunction::Less:         return GL_LESS;
            case ECompareFunction::Equal:        return GL_EQUAL;
            case ECompareFunction::LessEqual:    return GL_LEQUAL;
            case ECompareFunction::Greater:      return GL_GREATER;
            case ECompareFunction::NotEqual:     return GL_NOTEQUAL;
            case ECompareFunction::GreaterEqual: return GL_GEQUAL;
            case ECompareFunction::Always:       return GL_ALWAYS;
        }
        return GL_LESS;
    }

    static uint32_t MapCullMode(ECullMode mode) {
        switch (mode) {
            case ECullMode::Front:        return GL_FRONT;
            case ECullMode::Back:         return GL_BACK;
            case ECullMode::FrontAndBack: return GL_FRONT_AND_BACK;
        }
        return GL_BACK;
    }

    static uint32_t MapBlendFactor(EBlendFactor factor) {
        switch (factor) {
            case EBlendFactor::Zero:                     return GL_ZERO;
            case EBlendFactor::One:                      return GL_ONE;
            case EBlendFactor::SrcColor:                 return GL_SRC_COLOR;
            case EBlendFactor::OneMinusSrcColor:         return GL_ONE_MINUS_SRC_COLOR;
            case EBlendFactor::DstColor:                 return GL_DST_COLOR;
            case EBlendFactor::OneMinusDstColor:         return GL_ONE_MINUS_DST_COLOR;
            case EBlendFactor::SrcAlpha:                 return GL_SRC_ALPHA;
            case EBlendFactor::OneMinusSrcAlpha:         return GL_ONE_MINUS_SRC_ALPHA;
            case EBlendFactor::DstAlpha:                 return GL_DST_ALPHA;
            case EBlendFactor::OneMinusDstAlpha:         return GL_ONE_MINUS_DST_ALPHA;
            case EBlendFactor::ConstantColor:            return GL_CONSTANT_COLOR;
            case EBlendFactor::OneMinusConstantColor:    return GL_ONE_MINUS_CONSTANT_COLOR;
            case EBlendFactor::ConstantAlpha:            return GL_CONSTANT_ALPHA;
            case EBlendFactor::OneMinusConstantAlpha:    return GL_ONE_MINUS_CONSTANT_ALPHA;
        }
        return GL_ONE;
    }

    static uint32_t MapPolygonMode(EPolygonMode mode) {
        switch (mode) {
            case EPolygonMode::Point: return GL_POINT;
            case EPolygonMode::Line:  return GL_LINE;
            case EPolygonMode::Fill:  return GL_FILL;
        }
        return GL_FILL;
    }

    static uint32_t MapPolygonFace(EPolygonFace face) {
        switch (face) {
            case EPolygonFace::Front:        return GL_FRONT;
            case EPolygonFace::Back:         return GL_BACK;
            case EPolygonFace::FrontAndBack: return GL_FRONT_AND_BACK;
        }
        return GL_FRONT_AND_BACK;
    }

    void RenderCommand::Init(IGraphicsAPI* api)
    {
        s_API = api;
        if (!s_API) return;
        SetBlend(true);
        SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::OneMinusSrcAlpha);
        SetDepthTest(true);
        SetCullFace(true);
        SetCullFaceMode(ECullMode::Back);
    }

    void RenderCommand::SetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
    {
        if (!s_API) return;
        s_API->Viewport(static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(width), static_cast<int32_t>(height));
    }

    void RenderCommand::SetClearColor(const glm::vec4& color)
    {
        if (!s_API) return;
        s_API->ClearColor(color.r, color.g, color.b, color.a);
    }

    void RenderCommand::Clear()
    {
        if (!s_API) return;
        SetDepthMask(true);
        s_API->Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    }

    void RenderCommand::ClearDepth()
    {
        if (!s_API) return;
        SetDepthMask(true);
        s_API->Clear(GL_DEPTH_BUFFER_BIT);
    }

    void RenderCommand::SetDepthTest(bool enable)
    {
        if (!s_API) return;
        if (enable) s_API->Enable(GL_DEPTH_TEST);
        else s_API->Disable(GL_DEPTH_TEST);
        s_StateCache.DepthTestEnabled = enable;
    }

    void RenderCommand::SetDepthMask(bool enable)
    {
        if (!s_API) return;
        s_API->DepthMask(enable ? GL_TRUE : GL_FALSE);
        s_StateCache.DepthMaskEnabled = enable;
    }

    void RenderCommand::SetDepthFunc(ECompareFunction func)
    {
        if (!s_API) return;
        uint32_t mapped = MapCompareFunction(func);
        s_API->DepthFunc(mapped);
        s_StateCache.DepthFunc = mapped;
    }

    void RenderCommand::SetBlend(bool enable)
    {
        if (!s_API) return;
        if (enable) s_API->Enable(GL_BLEND);
        else s_API->Disable(GL_BLEND);
        s_StateCache.BlendEnabled = enable;
    }

    void RenderCommand::SetBlendFunc(EBlendFactor sfactor, EBlendFactor dfactor)
    {
        if (!s_API) return;
        uint32_t mappedS = MapBlendFactor(sfactor);
        uint32_t mappedD = MapBlendFactor(dfactor);
        s_API->BlendFunc(mappedS, mappedD);
        s_StateCache.BlendSrcFactor = mappedS;
        s_StateCache.BlendDstFactor = mappedD;
    }

    void RenderCommand::SetCullFace(bool enable)
    {
        if (!s_API) return;
        if (enable) s_API->Enable(GL_CULL_FACE);
        else s_API->Disable(GL_CULL_FACE);
        s_StateCache.CullFaceEnabled = enable;
    }

    void RenderCommand::SetCullFaceMode(ECullMode mode)
    {
        if (!s_API) return;
        uint32_t mapped = MapCullMode(mode);
        s_API->CullFace(mapped);
        s_StateCache.CullFaceMode = mapped;
    }

    void RenderCommand::SetPolygonMode(EPolygonFace face, EPolygonMode mode)
    {
        if (!s_API) return;
        s_API->PolygonMode(MapPolygonFace(face), MapPolygonMode(mode));
    }

    void RenderCommand::SetLineWidth(float width)
    {
        if (!s_API) return;
        s_API->LineWidth(width);
    }

    void RenderCommand::SetScissorTest(bool enable)
    {
        if (!s_API) return;
        if (enable) s_API->Enable(GL_SCISSOR_TEST);
        else s_API->Disable(GL_SCISSOR_TEST);
        s_StateCache.ScissorTestEnabled = enable;
    }

    void RenderCommand::SetScissor(int32_t x, int32_t y, int32_t width, int32_t height)
    {
        if (s_API) s_API->Scissor(x, y, width, height);
    }

    void RenderCommand::SetPolygonOffset(bool enable, float factor, float units)
    {
        if (!s_API) return;
        if (enable) {
            s_API->Enable(GL_POLYGON_OFFSET_FILL);
            s_API->PolygonOffset(factor, units);
        } else {
            s_API->Disable(GL_POLYGON_OFFSET_FILL);
            s_API->PolygonOffset(0.0f, 0.0f);
        }
    }

    void RenderCommand::BindVertexArray(uint32_t vao)
    {
        if (!s_API) return;
        s_API->BindVertexArray(vao);
        s_StateCache.BoundVAO = vao;
    }

    void RenderCommand::ExecuteCommandList(const CommandList& cmdList)
    {
        if (!s_API) return;
        for (const auto& cmd : cmdList.GetCommands()) {
            switch (cmd.Type) {
                case CommandList::CommandType::SetPipelineState: {
                    const auto& pso = cmd.Data.Pipeline;
                    SetDepthTest(pso.DepthTestEnabled);
                    SetDepthMask(pso.DepthMaskEnabled);
                    SetDepthFunc(pso.DepthFunc);
                    SetBlend(pso.BlendEnabled);
                    SetBlendFunc(pso.BlendSrcFactor, pso.BlendDstFactor);
                    SetCullFace(pso.CullFaceEnabled);
                    SetCullFaceMode(pso.CullFaceMode);
                    SetPolygonMode(pso.PolygonFace, pso.PolygonMode);
                    SetLineWidth(pso.LineWidth);
                    SetScissorTest(pso.ScissorTestEnabled);
                    break;
                }
                case CommandList::CommandType::SetViewport: {
                    const auto& vp = cmd.Data.Viewport;
                    SetViewport(vp.x, vp.y, vp.width, vp.height);
                    break;
                }
                case CommandList::CommandType::SetClearColor: {
                    const auto& cc = cmd.Data.ClearColor;
                    SetClearColor(glm::vec4(cc.r, cc.g, cc.b, cc.a));
                    break;
                }
                case CommandList::CommandType::Clear: {
                    Clear();
                    break;
                }
                case CommandList::CommandType::BindVertexArray: {
                    BindVertexArray(cmd.Data.VAO);
                    break;
                }
                case CommandList::CommandType::DrawElements: {
                    const auto& draw = cmd.Data.DrawElements;
                    s_API->DrawElements(draw.mode, draw.count, draw.type, draw.indices);
                    break;
                }
            }
        }
    }

}