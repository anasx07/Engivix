#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/VisualStyles.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"

namespace Engivix::UI {

// FCardStyle now in Core/Styles/VisualStyles.h

// Styled container with optional header, content, and footer
class SCard : public SCompoundWidget {
public:
    SCard() {
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SCard& style(const FCardStyle& s) {
        m_style = s;
        return *this;
    }
    
    SCard& header(Ref<SWidget> widget) {
        if (m_header) {
            // Remove existing header (not implemented - just replace)
        }
        m_header = widget;
        rebuildLayout();
        return *this;
    }
    
    SCard& body(Ref<SWidget> widget) {
        m_body = widget;
        rebuildLayout();
        return *this;
    }
    
    SCard& footer(Ref<SWidget> widget) {
        m_footer = widget;
        rebuildLayout();
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SCard*>(this)->m_constructed = true;
            const_cast<SCard*>(this)->rebuildLayout();
        }
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<SCard*>(this)->m_constructed = true;
            const_cast<SCard*>(this)->rebuildLayout();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_constructed) {
            const_cast<SCard*>(this)->m_constructed = true;
            const_cast<SCard*>(this)->rebuildLayout();
        }
        const FCardStyle& style = m_style;
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        // Draw background
        if (style.CornerRadius > 0) {
            context.renderer.drawRoundedRect(rect, style.BackgroundColor, style.CornerRadius);
        } else {
            context.renderer.drawRect(rect, style.BackgroundColor);
        }
        
        // Draw border
        if (style.BorderThickness > 0) {
            // Simplified border: draw a slightly larger rect behind
            glm::vec4 borderRect = {
                rect.x - style.BorderThickness,
                rect.y - style.BorderThickness,
                rect.z + style.BorderThickness,
                rect.w + style.BorderThickness
            };
            // Note: true border requires outline shader; this is a workaround
        }
        
        // Draw content
        SCompoundWidget::onPaint(context);
    }

private:
    void rebuildLayout() {
        if (!m_constructed) return;
        m_layout = Engivix::UI::VStack().spacing(0);
        
        if (m_header) {
            *m_layout << Engivix::UI::vSlot().autoHeight()[m_header];
        }
        
        if (m_body) {
            *m_layout << Engivix::UI::vSlot().fill(1.0f)[m_body];
        }
        
        if (m_footer) {
            *m_layout << Engivix::UI::vSlot().autoHeight()[m_footer];
        }
        
        setContent(m_layout);
    }

    Ref<SVerticalBox> m_layout;
    Ref<SWidget> m_header;
    Ref<SWidget> m_body;
    Ref<SWidget> m_footer;
    FCardStyle m_style;
    
    // static inline FCardStyle s_defaultStyle;
    bool m_constructed = false;
};

} // namespace Engivix::UI






