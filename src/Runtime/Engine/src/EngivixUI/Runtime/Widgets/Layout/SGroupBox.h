#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>

namespace Engivix::UI {

// GroupBox - titled container with border
class SGroupBox : public SCompoundWidget {
public:
    SGroupBox() {
    }
    
    SGroupBox& title(const std::string& t) {
        m_title = t;
        rebuild();
        return *this;
    }
    
    SGroupBox& borderColor(const glm::vec4& c) {
        m_borderColor = c;
        return *this;
    }
    
    SGroupBox& backgroundColor(const glm::vec4& c) {
        m_backgroundColor = c;
        return *this;
    }
    
    SGroupBox& contentWidget(Ref<SWidget> widget) {
        m_contentWidget = widget;
        rebuild();
        return *this;
    }
    
    SGroupBox& padding(const FMargin& p) {
        m_padding = p;
        rebuild();
        return *this;
    }
    
    SGroupBox& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }

    virtual void onPaint(const PaintContext& context) const override {
        float x = context.parentGeometry.absolutePosition.x;
        float y = context.parentGeometry.absolutePosition.y;
        float w = m_AllottedGeometry.size.x;
        float h = m_AllottedGeometry.size.y;
        
        float titleHeight = 20.0f;
        float titleOffset = 10.0f;
        float borderOffset = titleHeight / 2.0f;
        
        // Draw border (shifted down to accommodate title)
        glm::vec4 borderRect = {
            x, y + borderOffset,
            x + w, y + h
        };
        
        // Draw border lines (top, left, right, bottom)
        float t = 1.0f;
        // Left
        context.renderer.drawRect({x, y + borderOffset, x + t, y + h}, m_borderColor);
        // Right
        context.renderer.drawRect({x + w - t, y + borderOffset, x + w, y + h}, m_borderColor);
        // Bottom
        context.renderer.drawRect({x, y + h - t, x + w, y + h}, m_borderColor);
        // Top (with gap for title)
        context.renderer.drawRect({x, y + borderOffset, x + titleOffset, y + borderOffset + t}, m_borderColor);
        
        // Measure title width (approximate)
        float titleWidth = m_title.length() * 8.0f + 10.0f;
        context.renderer.drawRect({x + titleOffset + titleWidth, y + borderOffset, 
                                   x + w, y + borderOffset + t}, m_borderColor);
        
        // Draw background
        if (m_backgroundColor.a > 0) {
            glm::vec4 bgRect = {x + t, y + borderOffset + t, x + w - t, y + h - t};
            context.renderer.drawRect(bgRect, m_backgroundColor);
        }
        
        SCompoundWidget::onPaint(context);
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SGroupBox*>(this)->m_constructed = true;
            const_cast<SGroupBox*>(this)->rebuild();
        }
        return SCompoundWidget::computeDesiredSize();
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<SGroupBox*>(this)->m_constructed = true;
            const_cast<SGroupBox*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    void rebuild() {
        if (!m_constructed) return;

        auto col = Engivix::UI::VStack().spacing(0);
        
        // Title label
        auto titleLabel = Engivix::UI::Label(m_title);
        if (m_fontRenderer) titleLabel.font(m_fontRenderer);
        *col << titleLabel;
        
        // Content with padding
        if (m_contentWidget) {
            auto padded = Engivix::UI::Box()
                .p(m_padding)
                .content(m_contentWidget);
            *col << padded;
        }
        
        setContent(col);
    }

    std::string m_title = "Group";
    glm::vec4 m_borderColor = {0.4f, 0.4f, 0.45f, 1.0f};
    glm::vec4 m_backgroundColor = {0.0f, 0.0f, 0.0f, 0.0f};
    FMargin m_padding = FMargin(10);
    Ref<SWidget> m_contentWidget;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





