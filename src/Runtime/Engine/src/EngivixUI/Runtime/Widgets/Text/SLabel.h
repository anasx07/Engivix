#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "EngivixUI/Runtime/Data/Attribute.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "Animation/Animation.h"
#include <string>
#include <cmath>

namespace Engivix::UI {

// Simple text label - lightweight text display
class SLabel : public SLeafWidget {
public:
    SLabel() {
        m_colorAnim.setCurrent({1,1,1,1});
        m_colorAnim.setTarget({1,1,1,1});
    }
    // Accept Attribute (implicit conversion handles string)
    SLabel(const TAttribute<std::string>& t) : m_text(t) {
        m_colorAnim.setCurrent({1,1,1,1});
        m_colorAnim.setTarget({1,1,1,1});
        m_lastTextValue = m_text.Get();
    }

    SLabel& text(const TAttribute<std::string>& t) {
        m_text = t;
        m_lastTextValue = m_text.Get();
        invalidate(EInvalidateReason::All);
        return *this;
    }
    
    SLabel& color(const TAttribute<glm::vec4>& c) {
        m_colorAttr = c;
        m_colorAnim.setTarget(m_colorAttr.Get());
        invalidate(EInvalidateReason::Paint);
        return *this;
    }

    SLabel& color(const glm::vec4& c) { return color(TAttribute<glm::vec4>(c)); }
    SLabel& color(float r, float g, float b, float a = 1.0f) { return color(glm::vec4(r, g, b, a)); }
    
    // Immediate color set (for initialization)
    SLabel& colorImmediate(const glm::vec4& c) {
        m_colorAnim.setCurrent(c);
        m_colorAnim.setTarget(c);
        return *this;
    }
    SLabel& colorImmediate(float r, float g, float b, float a = 1.0f) { return colorImmediate(glm::vec4(r, g, b, a)); }
    
    // Primary fluent API
    SLabel& font(std::shared_ptr<IFontRenderer> fr) {
        // nullptr is valid -> resets to default font
        m_fontRenderer = fr;
        return *this;
    }

    // DX Friendly API - Lookup font by name (e.g. "bold", "header")
    // Falls back to default if not found (handled by FontManager)
    SLabel& font(const std::string& fontName) {
        m_fontRenderer = FontManager::get().getFont(fontName);
        return *this;
    }

    // --- Modern API Shortcuts ---
    SLabel& bold() { m_isBold = true; return *this; }
    SLabel& uppercase() { m_casing = ECasing::Uppercase; return *this; }
    SLabel& lowercase() { m_casing = ECasing::Lowercase; return *this; }
    
    // Accessor
    const std::string& getText() const { return m_lastTextValue; }

    enum class ECasing { None, Uppercase, Lowercase };
    
private:
   std::shared_ptr<IFontRenderer> getActiveFontRenderer() const {
       if (m_fontRenderer) return m_fontRenderer;
       
       // Check Context API
       if (auto* ctx = findContext<FontContext>()) {
           if (ctx->fontRenderer) return ctx->fontRenderer;
       }

       // Fallback to united FontManager
       return FontManager::get().getFont();
   }

public:
    virtual glm::vec2 computeContentSize() const override {
        // Use TextUtils for consistent measurement - use getActiveFontRenderer for fallback
        std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
        // Resolve attribute
        std::string currentText = m_text.Get();
        
        // Apply transformations
        if (m_casing == ECasing::Uppercase) {
            for (auto& c : currentText) c = (char)std::toupper((unsigned char)c);
        } else if (m_casing == ECasing::Lowercase) {
            for (auto& c : currentText) c = (char)std::tolower((unsigned char)c);
        }

        float width = TextUtils::measureTextWidth(fr, currentText);
        float height = TextUtils::getLineHeight(fr);
        
        if (width == 0 && height == 16.0f && currentText.empty() == false) {
            // Fallback if no font available
            return {100, 18};
        }
        // Add small buffer for anti-aliasing overhang and ensure integer alignment
        return {std::ceil(width + 2.0f), std::ceil(height)};
    }

    
    virtual bool needsTick() const override {
        // Must tick if text/color is dynamic or color is animating
        if (m_text.IsBound() || m_colorAttr.IsBound()) return true;
        if (m_colorAnim.isAnimating()) return true;
        return SLeafWidget::needsTick();
    }

    virtual void onTick(float deltaTime) override {
        const auto& cs = getComputedStyle();
        
        // Update color target from CSS if available
        if (auto textColor = cs.tryGetAs<glm::vec4>(StylePropertyIds::Text_Color)) {
            m_colorAnim.setTarget(*textColor);
        }

        m_colorAnim.lerpTick(4.0f, deltaTime); // Smooth 250ms fade
        
        // Reactive Polling for dynamic attributes
        if (m_colorAttr.IsBound()) {
            m_colorAnim.setTarget(m_colorAttr.Get());
        }

        if (m_text.IsBound()) {
            std::string newVal = m_text.Get();
            if (newVal != m_lastTextValue) {
                m_lastTextValue = newVal;
                // Text changed, invalidate layout (size might change) and paint
                invalidate(EInvalidateReason::All);
            }
        }
    }

    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        std::string currentText = m_text.Get();
        if (currentText.empty()) return;

        // Apply transformations
        if (m_casing == ECasing::Uppercase) {
            for (auto& c : currentText) c = (char)std::toupper((unsigned char)c);
        } else if (m_casing == ECasing::Lowercase) {
            for (auto& c : currentText) c = (char)std::tolower((unsigned char)c);
        }
        
        const auto& cs = getComputedStyle();
        float opacity = cs.tryGetAs<float>(StylePropertyIds::Opacity).value_or(1.0f);

        // Use getActiveFontRenderer for fallback to VulkanFontRenderer
        std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
        
        // Use context.parentGeometry (passed from parent) to ensure coordinates 
        // match the logical arrangement even if local m_AllottedGeometry is stale.
        float scale = context.parentGeometry.scale();
        FMargin p = getPadding() * scale;
        float x = std::round(context.parentGeometry.absolutePosition().x + p.Left);
        float y = std::round(context.parentGeometry.absolutePosition().y + p.Top + TextUtils::getAscent(fr));
        
        glm::vec4 color = m_colorAnim.current();
        color.a *= opacity;

        // Use TextUtils for text rendering
        TextUtils::drawText(context.renderer, fr, currentText, x, y, color);
    }

    // Hit testing - SLabel is non-interactive by default (pass through to parent)
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& /*point*/) override {
        return nullptr;
    }

private:
    TAttribute<std::string> m_text;
    std::string m_lastTextValue; // For change detection
    TAttribute<glm::vec4> m_colorAttr = glm::vec4(1);
    FAnimatedColor m_colorAnim;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    ECasing m_casing = ECasing::None;
    bool m_isBold = false;
};

} // namespace Engivix::UI







