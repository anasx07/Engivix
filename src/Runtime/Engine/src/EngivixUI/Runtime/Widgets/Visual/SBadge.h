#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <string>
#include <cmath>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// Badge display variants
enum class EBadgeVariant { Standard, Dot };

// Small pill-shaped indicator for tags, status, or counts
class SBadge : public SLeafWidget {
public:
    // Text content
    SBadge& text(const std::string& t) {
        m_text = t;
        m_variant = EBadgeVariant::Standard;
        return *this;
    }
    
    // Notification count
    SBadge& count(int c) {
        m_count = c;
        m_text = formatCount(c);
        m_variant = EBadgeVariant::Standard;
        return *this;
    }
    
    // Dot indicator (no text)
    SBadge& dot() {
        m_variant = EBadgeVariant::Dot;
        return *this;
    }
    
    // Max count (e.g., "99+")
    SBadge& maxCount(int max) {
        m_maxCount = max;
        if (m_count > 0) m_text = formatCount(m_count);
        return *this;
    }
    
    // Colors
    SBadge& backgroundColor(const glm::vec4& color) { m_backgroundColor = color; return *this; }
    SBadge& textColor(const glm::vec4& color) { m_textColor = color; return *this; }
    
    // Color presets
    SBadge& colorRed() { m_backgroundColor = {0.9f, 0.25f, 0.25f, 1.0f}; return *this; }
    SBadge& colorGreen() { m_backgroundColor = {0.3f, 0.75f, 0.4f, 1.0f}; return *this; }
    SBadge& colorBlue() { m_backgroundColor = {0.3f, 0.5f, 0.85f, 1.0f}; return *this; }
    SBadge& colorOrange() { m_backgroundColor = {0.95f, 0.55f, 0.2f, 1.0f}; return *this; }
    SBadge& colorGray() { m_backgroundColor = {0.5f, 0.5f, 0.5f, 1.0f}; return *this; }
    
    // Dot size
    SBadge& dotSize(float s) { m_dotSize = s; return *this; }
    
    // Font
    SBadge& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    // Getters
    int getCount() const { return m_count; }
    bool shouldShow() const { return m_count > 0 || m_showZero || !m_text.empty() || m_variant == EBadgeVariant::Dot; }
    
    SBadge& showZero(bool show) { m_showZero = show; return *this; }

    virtual glm::vec2 computeDesiredSize() const override {
        if (m_variant == EBadgeVariant::Dot) {
            return {m_dotSize, m_dotSize};
        }
        
        float textWidth = 0.0f;
        if (m_fontRenderer) {
            for (char c : m_text) {
                const auto* cd = m_fontRenderer->getCharData(c);
                if (cd) textWidth += cd->xAdvance;
            }
        } else {
            textWidth = m_text.length() * 8.0f;
        }
        
        float height = m_fontRenderer ? m_fontRenderer->getLineHeight() : 16.0f;
        return { std::max(height + 6.0f, textWidth + height), height + 6.0f };
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!shouldShow()) return;
        
        const auto& geo = m_AllottedGeometry;
        glm::vec2 size = computeDesiredSize();
        
        glm::vec4 rect = {
            geo.absolutePosition().x, geo.absolutePosition().y,
            size.x, size.y  // width, height
        };
        
        float radius = (m_variant == EBadgeVariant::Dot) ? m_dotSize / 2 : size.y / 2.0f;
        context.renderer.drawRoundedRect(rect, m_backgroundColor, radius);
        
        // Text (only for standard variant)
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (m_variant == EBadgeVariant::Standard && fr && !m_text.empty()) {
            float textWidth = TextUtils::measureTextWidth(fr, m_text);
            
            float x = geo.absolutePosition().x + (size.x - textWidth) / 2.0f;
            float y = geo.absolutePosition().y + size.y / 2.0f + 5.0f;
            
            TextUtils::drawText(context.renderer, fr, m_text, x, y, m_textColor);
        }
    }

private:
    std::string formatCount(int count) const {
        if (m_maxCount > 0 && count > m_maxCount) {
            return std::to_string(m_maxCount) + "+";
        }
        return std::to_string(count);
    }

    std::string m_text;
    int m_count = 0;
    int m_maxCount = 99;
    bool m_showZero = false;
    EBadgeVariant m_variant = EBadgeVariant::Standard;
    float m_dotSize = 10.0f;
    glm::vec4 m_backgroundColor = {0.9f, 0.25f, 0.25f, 1.0f};
    glm::vec4 m_textColor = {1.0f, 1.0f, 1.0f, 1.0f};
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
};

} // namespace Engivix::UI





