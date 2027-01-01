#pragma once

#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Renderer/FSlateDrawBatcher.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include "EngivixUI/Runtime/Renderer/DynamicUIAtlas.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <vector>
#include <unordered_map>
#include <memory>

namespace Engivix::UI {

    /**
     * @brief Quad Vertex for static unit geometry (Position + UV)
     */
    struct NVRHIUIQuadVertex {
        glm::vec3 Position;
        glm::vec2 TexCoord;
    };

    /**
     * @brief Quad Instance matching Renderer2D_UI.hlsl VSInput layout
     */
    struct NVRHIUIQuadInstance {
        glm::vec3 Position;
        glm::vec4 Color;
        glm::vec4 PackedData; // x = TexIndex, y = EffectType, z = BorderWidth, w = Rotation

        // UI Shader Effects
        glm::vec2 Dimensions;
        glm::vec4 CornerRadii;
        glm::vec4 BorderColor;
        float ShadowBlur;
        glm::vec2 ShadowOffset;
        glm::vec4 ShadowColor;
        glm::vec4 ClipRect;
        glm::vec4 ClipCornerRadii;
        glm::vec4 UVRect;
        glm::vec4 ColorEnd;
        glm::vec2 GradientParams; // x = GradientType (-1.0: None, 0: Vert, 1: Horiz, 2: Diag)
    };

    /**
     * @brief Industry-standard NVRHI Direct3D 11/12 & Vulkan UI Renderer.
     * Replaces OpenGL Renderer2D for EngivixUI and Slate widgets.
     */
    class NVRHIUIRenderer : public IUIRenderer {
    public:
        NVRHIUIRenderer();
        virtual ~NVRHIUIRenderer();

        bool Init();
        virtual void shutdown() override;

        virtual void beginFrame(const glm::mat4& projection) override;
        virtual void endFrame() override;

        virtual void setGlobalAlpha(float alpha) override;
        virtual void setRenderLayer(RenderLayer layer) override;
        virtual void setViewport(float width, float height) override;
        virtual void setClearColor(const glm::vec4& color) override;
        virtual int getDrawCallCount() const override;
        virtual RenderLayer getRenderLayer() const override;
        virtual void setDPIScale(float scale) override;
        virtual float getDPIScale() const override { return m_dpiScale; }
        virtual void clearTextureCache() override;

        virtual void DrawTree(const Ref<SWidget>& root, const Geometry& rootGeometry) override;

        // UE 5.8 Slate Draw Batcher Integration
        FSlateDrawBatcher& GetSlateBatcher() { return m_slateBatcher; }
        const FSlateDrawBatcher& GetSlateBatcher() const { return m_slateBatcher; }
        FSlateWindowElementList& GetElementList() { return m_elementList; }
        const FSlateWindowElementList& GetElementList() const { return m_elementList; }

        virtual void SetActiveElementList(FSlateWindowElementList* list) override { m_activeElementList = list; }
        virtual FSlateWindowElementList* GetActiveElementList() override { return m_activeElementList ? m_activeElementList : &m_elementList; }
        FSlateWindowElementList& GetActiveElementListRef() { return m_activeElementList ? *m_activeElementList : m_elementList; }

        void SetUseSlateBatching(bool use) { m_useSlateBatching = use; }
        bool GetUseSlateBatching() const { return m_useSlateBatching; }

        void BatchAndRender(const FSlateWindowElementList& elementList);

        // Dynamic UI Texture Atlas (4096x4096 RGBA)
        virtual DynamicUIAtlas* GetDynamicAtlas() override { return &m_DynamicAtlas; }
        DynamicUIAtlas& GetDynamicAtlasRef() { return m_DynamicAtlas; }
        const DynamicUIAtlas& GetDynamicAtlasRef() const { return m_DynamicAtlas; }
        void EnsureFontAtlasTexture();
        void EnsureIconAtlasTexture(int size = 32);

        virtual void InvalidateRegion(const glm::vec4& rect) override;
        virtual void ClearDirtyRegions() override;

        // Viewport and render target overrides
        void SetTargetFramebuffer(nvrhi::IFramebuffer* fb) { m_CustomFramebuffer = fb; }
        nvrhi::IFramebuffer* GetTargetFramebuffer() const;

        virtual void beginViewportRenderPass(const glm::vec4& viewportRect) override;
        virtual void endViewportRenderPass() override;

        virtual void pushClipRect(const glm::vec4& rect) override;
        virtual void pushClipShape(const glm::vec4& rect, const CornerSpec& corners) override;
        virtual void popClipRect() override;
        virtual glm::vec4 getCurrentClipRect() const override;
        virtual void resetClipping() override;

        // Drawing primitives
        virtual void drawRect(const glm::vec4& rect, const glm::vec4& color) override;
        virtual void drawGradientRect(const glm::vec4& rect, const glm::vec4& colorStart, const glm::vec4& colorEnd, EGradientType type, const glm::vec4& cornerRadii = glm::vec4(0.0f)) override;
        virtual void drawRotatedRect(const glm::vec2& center, const glm::vec2& size, float rotation, const glm::vec4& color, float cornerRadius = 0.0f) override;
        virtual void drawRoundedRect(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, int segments = 16) override;
        virtual void drawRoundedRectStroke(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, float lineWidth, int segments = 16) override;

        virtual void drawTexturedRoundedRect(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, float cornerRadius, int segments = 32) override;
        virtual void drawTexturedRect(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, bool useSDF = false) override;
        virtual void drawSDFText(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, const FTextEffectsBase& effects) override;

        virtual void drawAnnulusSector(const glm::vec2& center, float innerRadius, float outerRadius, float startAngle, float endAngle, const glm::vec4& color, int segments = 32) override;
        virtual void drawTriangle(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec4& color) override;
        virtual void drawIcon(const glm::vec4& rect, const std::string& iconName, const glm::vec4& color) override;
        virtual void drawBlurredRect(const glm::vec4& rect, const glm::vec4& blurColor, float blurStrength = 0.5f, float cornerRadius = 0.0f) override;

        virtual void drawShape(const glm::vec4& rect, const CornerSpec& corners, const glm::vec4& color) override;
        virtual void drawTexturedShape(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const CornerSpec& corners, const glm::vec4& color) override;
        virtual void drawShapeOutline(const glm::vec4& rect, const CornerSpec& corners, const glm::vec4& color, float lineWidth = 1.0f, int segments = 32) override;
        virtual void drawAdvancedRect(const glm::vec4& rect, const FAdvancedRectEffects& effects) override;

        uint32_t GetCurrentEffectiveLayerId() const;
        float getCurrentZ() const;

    private:
        nvrhi::ITexture* ResolveTexture(TextureHandle handle);
        nvrhi::IBindingSet* GetOrCreateBindingSet(nvrhi::ITexture* texture);
        void EmitInstance(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, const NVRHIUIQuadInstance& params, TextureHandle texture);
        void FlushBatch(nvrhi::ICommandList* cl, nvrhi::ITexture* texture, uint32_t instanceOffset, uint32_t instanceCount);

    private:
        RenderLayer m_currentLayer = RenderLayer::Content;
        float m_globalAlpha = 1.0f;
        float m_dpiScale = 1.0f;
        int m_drawCallCount = 0;
        glm::vec2 m_viewportSize = {0,0};

        std::vector<glm::vec4> m_clipStack;
        glm::vec4 m_currentClipRect = {-1.0f, -1.0f, -1.0f, -1.0f};
        std::vector<glm::vec4> m_clipCornerRadiiStack;
        glm::vec4 m_currentClipCornerRadii = {0.0f, 0.0f, 0.0f, 0.0f};

        glm::vec4 m_dirtyRegion = { 0.0f, 0.0f, 0.0f, 0.0f };
        bool m_hasDirtyRegion = false;

        // Slate batcher state
        FSlateWindowElementList m_elementList;
        FSlateDrawBatcher m_slateBatcher;
        FSlateWindowElementList* m_activeElementList = nullptr;
        bool m_useSlateBatching = true;
        bool m_isDispatchingBatches = false;

        // Target Framebuffer override (if null, uses swapchain current backbuffer)
        nvrhi::IFramebuffer* m_CustomFramebuffer = nullptr;

        // NVRHI GPU Pipeline Resources
        bool m_Initialized = false;
        nvrhi::ShaderHandle m_VertexShader;
        nvrhi::ShaderHandle m_PixelShader;
        nvrhi::InputLayoutHandle m_InputLayout;
        nvrhi::BindingLayoutHandle m_BindingLayout;
        nvrhi::GraphicsPipelineHandle m_Pipeline;
        nvrhi::SamplerHandle m_Sampler;
        nvrhi::TextureHandle m_DefaultWhiteTexture;
        nvrhi::TextureHandle m_FontAtlasTexture;
        std::unordered_map<int, nvrhi::TextureHandle> m_IconAtlasTextures;
        DynamicUIAtlas m_DynamicAtlas;

        nvrhi::BufferHandle m_StaticQuadVB;
        nvrhi::BufferHandle m_StaticQuadIB;
        nvrhi::BufferHandle m_InstanceBuffer;
        nvrhi::BufferHandle m_ViewProjectionCB;

        static constexpr uint32_t MAX_UI_INSTANCES = 16384;
        std::vector<NVRHIUIQuadInstance> m_InstanceData;

        struct BatchDispatchInfo {
            nvrhi::ITexture* Texture = nullptr;
            uint32_t InstanceStart = 0;
            uint32_t InstanceCount = 0;
        };
        std::vector<BatchDispatchInfo> m_DispatchList;

        // Cached binding sets per texture
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> m_BindingSets;

        glm::mat4 m_CurrentProjection = glm::mat4(1.0f);
    };

} // namespace Engivix::UI
