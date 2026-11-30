#pragma once
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Renderer/FSlateDrawBatcher.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include <vector>

namespace Engivix::UI {

    class EngineUIRenderer : public IUIRenderer {
    public:
        EngineUIRenderer();
        virtual ~EngineUIRenderer();

        virtual void beginFrame(const glm::mat4& projection) override;
        virtual void endFrame() override;
        virtual void shutdown() override;
        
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

        // --- UE 5.8 Slate Draw Batcher Integration ---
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
        
        virtual void InvalidateRegion(const glm::vec4& rect) override;
        virtual void ClearDirtyRegions() override;
        
        virtual void drawRect(const glm::vec4& rect, const glm::vec4& color) override;
        virtual void drawGradientRect(const glm::vec4& rect, const glm::vec4& colorStart, const glm::vec4& colorEnd, EGradientType type, const glm::vec4& cornerRadii = glm::vec4(0.0f)) override;
        virtual void drawRotatedRect(const glm::vec2& center, const glm::vec2& size, float rotation, const glm::vec4& color, float cornerRadius = 0.0f) override;
        virtual void drawRoundedRect(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, int segments = 16) override;
        virtual void drawRoundedRectStroke(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, float lineWidth, int segments) override;
        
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
        
        virtual void beginViewportRenderPass(const glm::vec4& viewportRect) override;
        virtual void endViewportRenderPass() override;

        virtual void pushClipRect(const glm::vec4& rect) override;
        virtual void pushClipShape(const glm::vec4& rect, const CornerSpec& corners) override;
        virtual void popClipRect() override;
        virtual glm::vec4 getCurrentClipRect() const override;
        virtual void resetClipping() override;

        uint32_t GetCurrentEffectiveLayerId() const;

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

        int m_savedViewport[4] = {0, 0, 0, 0};
        bool m_savedScissorTest = false;
        int m_savedScissorBox[4] = {0, 0, 0, 0};

        glm::vec4 m_dirtyRegion = { 0.0f, 0.0f, 0.0f, 0.0f };
        bool m_hasDirtyRegion = false;

        // UE 5.8 Slate Draw Batcher state
        FSlateWindowElementList m_elementList;
        FSlateDrawBatcher m_slateBatcher;
        FSlateWindowElementList* m_activeElementList = nullptr;
        bool m_useSlateBatching = true;
        bool m_isDispatchingBatches = false;

        // Current Z based on RenderLayer to allow Renderer2D to sort
        float getCurrentZ() const;
    };

}
