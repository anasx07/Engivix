#pragma once

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Data/Attribute.h"
#include "EngivixUI/Runtime/Core/Styles/TextStyles.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// STextBlockAttr - Text block widget using TAttribute for reactive text binding
// Demonstrates TAttribute usage - text updates automatically when bound getter changes
class STextBlockAttr : public SWidget {
public:
    // Static text
    STextBlockAttr& text(const std::string& t) {
        m_text = t;
        return *this;
    }
    
    // Bound text (evaluates each frame)
    STextBlockAttr& text(std::function<std::string()> getter) {
        m_text = std::move(getter);
        return *this;
    }
    
    // Static color
    STextBlockAttr& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }
    
    // Bound color
    STextBlockAttr& color(std::function<glm::vec4()> getter) {
        m_color = std::move(getter);
        return *this;
    }
    
    // Static visibility
    STextBlockAttr& textVisibility(bool v) {
        m_visibility = v;
        return *this;
    }
    
    // Bound visibility
    STextBlockAttr& textVisibility(std::function<bool()> getter) {
        m_visibility = std::move(getter);
        return *this;
    }
    
    STextBlockAttr& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_visibility.Get()) return {0, 0};
        
        std::string currentText = m_text.Get();
        if (currentText.empty()) return {0, 0};
        
        float width = TextUtils::measureTextWidth(m_fontRenderer, currentText);
        float lineHeight = TextUtils::getLineHeight(m_fontRenderer);
        return {width, lineHeight};
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_visibility.Get()) return;
        
        std::string currentText = m_text.Get();
        glm::vec4 currentColor = m_color.Get();
        
        if (!currentText.empty()) {
            float x = context.parentGeometry.absolutePosition().x;
            float y = context.parentGeometry.absolutePosition().y + TextUtils::getAscent(m_fontRenderer);
            TextUtils::drawText(context.renderer, m_fontRenderer, currentText, x, y, currentColor);
        }
    }

private:
    TAttribute<std::string> m_text = "";
    TAttribute<glm::vec4> m_color = FTextStyle::Default().Color;  // Use standard text color
    TAttribute<bool> m_visibility = true;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
};

} // namespace Engivix::UI








