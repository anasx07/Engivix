#pragma once
#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "Animation/Animation.h"
#include "Text/TextLayoutEngine.h"
#include "Text/FontCascade.h"
#include "Text/TextLayoutTypes.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <string>
#include <string_view>
#include <cstdarg>
#include <cstdio>
#include <cmath>
#include <memory>
#include "EngivixUI/Runtime/Data/Reactive.h"

namespace Engivix::UI {

class STextBlock : public SLeafWidget {
public:
    STextBlock() {
        m_colorAnim.setCurrent({1,1,1,1});
        m_colorAnim.setTarget({1,1,1,1});
    }

    STextBlock(const TAttribute<std::string>& t) : m_text(t) {
        m_colorAnim.setCurrent({1,1,1,1});
        m_colorAnim.setTarget({1,1,1,1});
        m_lastTextValue = m_text.Get();
    }

    STextBlock(TReactive<std::string>& r) {
        m_colorAnim.setCurrent({1,1,1,1});
        m_colorAnim.setTarget({1,1,1,1});
        text(r);
    }

    SLATE_BEGIN_ARGS(STextBlock)
        : _Text("")
        , _ColorAndOpacity(glm::vec4(1.0f))
        , _FontSize(14.0f)
        , _AutoWrap(false)
        , _WrapWidth(0.0f)
    {}
        SLATE_ATTRIBUTE(std::string, Text)
        SLATE_ATTRIBUTE(glm::vec4, ColorAndOpacity)
        SLATE_ARGUMENT(float, FontSize)
        SLATE_ARGUMENT(bool, AutoWrap)
        SLATE_ARGUMENT(float, WrapWidth)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs) {
        if (InArgs._Text.IsSet()) Text(InArgs._Text);
        if (InArgs._ColorAndOpacity.IsSet()) ColorAndOpacity(InArgs._ColorAndOpacity);
        if (InArgs._FontSize > 0.0f) fontSize(InArgs._FontSize);
        if (InArgs._AutoWrap) autoWrap(InArgs._AutoWrap);
        if (InArgs._WrapWidth > 0.0f) wrapWidth(InArgs._WrapWidth);
    }

    STextBlock& Text(const TAttribute<std::string>& t) { return text(t); }
    STextBlock& Text(TReactive<std::string>& r) { return text(r); }
    STextBlock& ColorAndOpacity(const TAttribute<glm::vec4>& c) { return color(c); }

    STextBlock& text(const TAttribute<std::string>& t) {
        const bool wasBound = m_text.IsBound();
        const bool isBound = t.IsBound();
        if (!wasBound && !isBound) {
            const std::string& nextVal = t.Get();
            if (nextVal == m_lastTextValue && m_shapedTextCache) {
                return *this;
            }
            const bool lenChanged = (nextVal.length() != m_lastTextValue.length());
            m_text = t;
            m_lastTextValue = nextVal;
            invalidateCache(lenChanged);
            return *this;
        }
        m_text = t;
        m_lastTextValue = m_text.Get();
        invalidateCache();
        return *this;
    }

    // Reactive Overload (Push Model)
    STextBlock& text(TReactive<std::string>& reactiveVal) {
        // Set initial value as static attribute
        m_text = reactiveVal.Get();
        m_lastTextValue = m_text.Get();
        
        // Subscribe for updates
        addSubscription(reactiveVal.Subscribe([this](const std::string& newVal) {
            m_text = newVal; // Updates the static value in TAttribute
            m_lastTextValue = newVal;
            invalidateCache();
            invalidate(EInvalidateReason::Paint); 
        }, false)); // false = don't invoke immediately since we just set it

        invalidateCache();
        return *this;
    }
    
    // Zero-allocation update helpers for high-frequency HUD / Profiler / Details labels.
    STextBlock& setTextView(std::string_view nextVal) {
        if (!m_text.IsBound() && nextVal == m_lastTextValue && m_shapedTextCache) {
            return *this;
        }
        const bool lenChanged = (nextVal.size() != m_lastTextValue.size());
        m_lastTextValue.assign(nextVal.data(), nextVal.size());
        m_text = m_lastTextValue;
        invalidateCache(lenChanged);
        return *this;
    }

    STextBlock& setFormattedText(const char* fmt, ...) {
        if (!fmt) return *this;
        char stackBuf[256];
        va_list args;
        va_start(args, fmt);
        const int written = std::vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
        va_end(args);
        if (written <= 0) return setTextView("");
        const size_t len = (static_cast<size_t>(written) < sizeof(stackBuf))
            ? static_cast<size_t>(written)
            : (sizeof(stackBuf) - 1);
        return setTextView(std::string_view(stackBuf, len));
    }

    const std::string& getText() const { return m_lastTextValue; }
    glm::vec4 getColor() const { return m_colorAttr.Get(); }
    
    STextBlock& color(const TAttribute<glm::vec4>& c) {
        if (!m_colorAttr.IsBound() && !c.IsBound() && c.Get() == m_colorAttr.Get()) {
            return *this;
        }
        m_colorAttr = c;
        m_colorAnim.setTarget(m_colorAttr.Get());
        invalidate(EInvalidateReason::Paint);
        return *this;
    }

    STextBlock& color(const glm::vec4& c) { return color(TAttribute<glm::vec4>(c)); }
    STextBlock& color(float r, float g, float b, float a = 1.0f) { return color(glm::vec4(r, g, b, a)); }

    STextBlock& font(std::shared_ptr<IFontRenderer> fr) {
        if (!fr) {
             ENG_UI_ASSET_INVALID(EAssetType::Font, "STextBlock::font(nullptr)");
        }
        m_fontRenderer = std::move(fr);
        invalidateCache();
        return *this;
    }

    STextBlock& font(const std::string& fontName) {
        m_fontRenderer = FontManager::get().getFont(fontName);
        invalidateCache();
        return *this;
    }

    STextBlock& autoWrap(bool wrap) {
        m_autoWrap = wrap;
        invalidateCache();
        return *this;
    }

    STextBlock& wrapWidth(float width) {
        m_wrapWidth = width;
        invalidateCache();
        return *this;
    }

    void invalidateCache(bool triggerLayout = true) {
        m_shapedTextCache.reset();
        if (triggerLayout) {
            invalidate(EInvalidateReason::Layout, true);
        } else {
            invalidate(EInvalidateReason::Paint, false);
        }
    }

    // --- Semantic Shortcuts ---
    
    STextBlock& uppercase() { m_casing = ECasing::Uppercase; invalidateCache(); return *this; }
    STextBlock& lowercase() { m_casing = ECasing::Lowercase; invalidateCache(); return *this; }

    STextBlock& h1() { return fontSize(FontSize::H1).bold(); }
    STextBlock& h2() { return fontSize(FontSize::H2).bold(); }
    STextBlock& h3() { return fontSize(FontSize::H3).bold(); }
    STextBlock& h4() { return fontSize(FontSize::H4).bold(); }
    STextBlock& subheading() { return fontSize(FontSize::LG).color(GlobalTheme::OnSurfaceVariant()); }
    STextBlock& caption() { return fontSize(FontSize::SM).color(GlobalTheme::OnSurfaceVariant() * 0.8f); }

    // Required for headers
    STextBlock& fontSize(float s) { m_fontSize = s; invalidateCache(); return *this; }
    STextBlock& size(float s) { return fontSize(s); } // Alias
    STextBlock& bold(bool b = true) { m_isBold = b; invalidateCache(); return *this; }
    STextBlock& italic(bool b = true) { m_isItalic = b; invalidateCache(); return *this; }

    // Color semantic shortcuts
    STextBlock& white()   { return color(glm::vec4(1)); }
    STextBlock& black()   { return color(glm::vec4(0,0,0,1)); }
    STextBlock& gray()    { return color(glm::vec4(0.5f,0.5f,0.5f,1)); }
    STextBlock& primary() { return color(GlobalTheme::Primary()); }
    STextBlock& success() { return color(GlobalTheme::Success()); }
    STextBlock& warning() { return color(GlobalTheme::Warning()); }
    STextBlock& error()   { return color(GlobalTheme::Error()); }

    virtual glm::vec2 computeContentSize() const override {
        // Use getActiveFontRenderer for fallback
        std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
        
        // Ensure cache is valid
        updateShapedText();

        float fontSizeScale = m_fontSize / (fr ? fr->getFontSize() : 14.0f);

        if (m_autoWrap && m_wrapWidth > 0) {
            // Use the robust font-size-aware measurement function
            return TextUtils::measureWrappedTextSizeAtFontSize(fr, m_text, m_wrapWidth, m_fontSize);
        }

        if (m_shapedTextCache) {
            glm::vec2 size = m_shapedTextCache->totalBounds * fontSizeScale;
            // Force vertical size to match font LineHeight for consistent alignment
            if (fr) {
                size.y = std::max(size.y, fr->getLineHeight() * fontSizeScale);
            }
            return size;
        }

        return {0, 0};
    }

    virtual bool needsTick() const override {
        return m_text.IsBound() || m_colorAttr.IsBound() || m_colorAnim.isAnimating() || SLeafWidget::needsTick();
    }

    virtual void onTick(float deltaTime) override {
        const auto& cs = getComputedStyle();
        
        // Update color target from CSS if available
        if (auto textColor = cs.tryGetAs<glm::vec4>(StylePropertyIds::Text_Color)) {
            m_colorAnim.setTarget(*textColor);
        }

        const bool wasAnimating = m_colorAnim.isAnimating();
        m_colorAnim.lerpTick(4.0f, deltaTime);
        if (wasAnimating || m_colorAnim.isAnimating()) {
            invalidate(EInvalidateReason::Paint, false);
        }

        // Reactive Polling with intelligent dirty checking
        if (m_colorAttr.CheckAndResetDirty()) {
            m_colorAnim.setTarget(m_colorAttr.Get());
            invalidate(EInvalidateReason::Paint, false);
        }

        if (m_text.CheckAndResetDirty()) {
            std::string newText = m_text.Get();
            if (newText != m_lastTextValue) {
                size_t oldLen = m_lastTextValue.length();
                m_lastTextValue = std::move(newText);
                // Do not thrash the widget hierarchy with Layout invalidation unless string length actually changed.
                const bool lenChanged = (m_lastTextValue.length() != oldLen);
                invalidateCache(lenChanged);
            }
        }
    }
    
    STextBlock& smoothing(float s) {
        m_effects.smoothing = s;
        return *this;
    }
    
    STextBlock& shadow(bool enabled, const glm::vec2& offset, float softness = 0.1f, const glm::vec4& color = {0,0,0,0.5f}) {
        m_effects.shadowEnabled = enabled;
        m_effects.shadowOffset = offset;
        m_effects.shadowSoftness = softness;
        m_effects.shadowColor = color;
        return *this;
    }
    
    STextBlock& outline(float width, const glm::vec4& color) {
        m_effects.outlineWidth = width;
        m_effects.outlineColor = color;
        return *this;
    }
    
    STextBlock& glow(float width, const glm::vec4& color) {
        m_effects.glowWidth = width;
        m_effects.glowColor = color;
        return *this;
    }

    enum class ECasing { None, Uppercase, Lowercase };

    virtual void onPaint(const PaintContext& context) const override {
        // Use cached m_lastTextValue instead of re-polling m_text.Get() every paint pass.
        if (m_lastTextValue.empty()) {
            if (!m_text.IsBound()) return;
            const_cast<STextBlock*>(this)->m_lastTextValue = m_text.Get();
            if (m_lastTextValue.empty()) return;
        }

        // Ensure cache is valid
        updateShapedText();
        if (!m_shapedTextCache) return;
        
        const auto& cs = getComputedStyle();
        float opacity = cs.tryGetAs<float>(StylePropertyIds::Opacity).value_or(1.0f);

        glm::vec2 basePos = (m_geometry.isRenderValid() && m_geometry.render.size.x > 0.0f)
            ? m_geometry.render.absolutePosition
            : context.parentGeometry.absolutePosition();
        
        glm::vec4 color = m_colorAnim.current();
        color.a *= opacity;

        std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
        float fontSizeScale = m_fontSize / (fr ? fr->getFontSize() : 14.0f);

        // Auto-fit single-line text vertically so explicit boxes slightly smaller than FontSize*1.25 never clip silently
        if (!m_autoWrap && m_geometry.isRenderValid() && m_geometry.render.size.y > 4.0f) {
            const float naturalLineH = (fr ? fr->getLineHeight() : 18.0f) * fontSizeScale;
            if (naturalLineH > m_geometry.render.size.y) {
                fontSizeScale *= (m_geometry.render.size.y / naturalLineH) * 0.96f;
            }
        }

        if (m_autoWrap) {
            float width = m_wrapWidth > 0 ? m_wrapWidth : context.parentGeometry.size().x;
            // Use the robust font-size-aware drawing function for consistent layout
            float ascent = fr ? fr->getAscent() * fontSizeScale : 12.0f * fontSizeScale;
            TextUtils::drawTextWrappedAtFontSize(context.renderer, fr, m_text, basePos.x, basePos.y + ascent, color, width, m_fontSize);
        } else {
            float penX = basePos.x;
            // Fix: Use raw ascent scaled by fontSizeScale, instead of TextUtils::getAscent which pre-scales to 14px
            float penY = basePos.y + (fr ? fr->getAscent() * fontSizeScale : 12.0f * fontSizeScale);

            uint32_t glyphIndex = 0;
            size_t breakIdx = 0;
            float lineHeight = (fr ? fr->getLineHeight() : 20.0f) * fontSizeScale;

            for (const auto& run : m_shapedTextCache->runs) {
                std::shared_ptr<IFontRenderer> font = run.font ? run.font : fr;
                if (!font) continue;

                TextureHandle atlas = font->getAtlasTexture();
                bool isSDF = font->isSDF();

                for (const auto& glyph : run.glyphs) {
                    // Check for line break before this glyph
                    if (breakIdx < m_shapedTextCache->lineBreakGlyphIndices.size() &&
                        glyphIndex == m_shapedTextCache->lineBreakGlyphIndices[breakIdx]) {
                        penX = basePos.x;
                        penY += lineHeight;
                        ++breakIdx;
                    }
                    ++glyphIndex;

                    if (!glyph.isVisible) {
                        penX += glyph.advance.x * fontSizeScale;
                        continue;
                    }

                    const CharData* cd = font->getCharData(glyph.codepoint);
                    if (!cd) {
                        penX += glyph.advance.x * fontSizeScale;
                        continue;
                    }

                    // Glyph position is pen + glyph offset, scaled by fontSize
                    glm::vec4 charRect = {
                        penX + (glyph.position.x + cd->x0) * fontSizeScale,
                        penY + (glyph.position.y + cd->y0) * fontSizeScale,
                        (cd->x1 - cd->x0) * fontSizeScale,
                        (cd->y1 - cd->y0) * fontSizeScale
                    };

                    glm::vec4 uvRect = { cd->u0, cd->v0, cd->u1 - cd->u0, cd->v1 - cd->v0 };

                    context.renderer.drawTexturedRect(charRect, uvRect, atlas, color, isSDF);

                    penX += glyph.advance.x * fontSizeScale;
                }
            }
        }
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& /*point*/) override {
        return nullptr;
    }

private:
    std::shared_ptr<IFontRenderer> getActiveFontRenderer() const {
        if (m_fontRenderer) return m_fontRenderer;
        
        // Check Context API
        if (auto* ctx = findContext<FontContext>()) {
            if (ctx->fontRenderer) return ctx->fontRenderer;
        }

        // Fallback to default
        return FontManager::get().getFont();
    }

    void updateShapedText() const {
        if (!m_shapedTextCache) {
            // Read cached string directly (avoids invoking bound TAttribute lambda + heap copy inside onPaint)
            if (m_casing == ECasing::None) {
                std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
                if (!m_fontCascade && fr) {
                    m_fontCascade = std::make_unique<FontCascade>(fr);
                }
                m_shapedTextCache = std::make_shared<FShapedText>(
                    TextLayoutEngine::get().ShapeText(m_lastTextValue, m_fontCascade.get())
                );
                return;
            }
            // Apply casing transformation only when requested
            std::string processedText = m_lastTextValue;
            if (m_casing == ECasing::Uppercase) {
                for (auto& c : processedText) c = (char)std::toupper((unsigned char)c);
            } else if (m_casing == ECasing::Lowercase) {
                for (auto& c : processedText) c = (char)std::tolower((unsigned char)c);
            }

            // Lazy-init font cascade if needed
            std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
            if (!m_fontCascade && fr) {
                m_fontCascade = std::make_unique<FontCascade>(fr);
            }
            
            m_shapedTextCache = std::make_shared<FShapedText>(
                TextLayoutEngine::get().ShapeText(processedText, m_fontCascade.get())
            );
        }
    }

    TAttribute<std::string> m_text;
    std::string m_lastTextValue;
    TAttribute<glm::vec4> m_colorAttr = glm::vec4(1);
    FAnimatedColor m_colorAnim;
    FTextEffects m_effects;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    
    // Formatting
    float m_fontSize = 14.0f;
    bool m_isBold = false;
    bool m_isItalic = false;
    ECasing m_casing = ECasing::None;

    bool m_autoWrap = false;
    float m_wrapWidth = 0.0f;

    mutable std::shared_ptr<FShapedText> m_shapedTextCache;
    mutable std::unique_ptr<FontCascade> m_fontCascade;
};

} // namespace Engivix::UI




