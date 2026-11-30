#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "SToolButton.h"
#include "SToolSeparator.h"

namespace Engivix::UI {

// FToolbarStyle now in Core/Styles/MenuStyles.h

// Horizontal toolbar containing tool buttons
class SToolbar : public SCompoundWidget {
public:
    // Style setter - unified fluent API (no more pointer overload)
    SToolbar& style(const FToolbarStyle& s) {
        m_style = s;
        return *this;
    }
    
    void addButton(Ref<SToolButton> button) {
        if (m_layout) {
            *m_layout << button;
        }
        m_buttons.push_back(button);
    }
    
    void addSeparator() {
        auto sep = CreateRef<SToolSeparator>();
        if (m_layout) {
            *m_layout << sep;
        }
    }
    
    void construct() {
        m_layout = Engivix::UI::HStack();
        const FToolbarStyle& s = m_style;
        m_layout->spacing(s.Spacing);
        
        for (auto& btn : m_buttons) {
            *m_layout << btn;
        }
        
        setContent(m_layout);
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        const FToolbarStyle& s = m_style;
        glm::vec2 contentSize = SCompoundWidget::computeDesiredSize();
        return {contentSize.x + s.Padding * 2, s.Height};
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        const FToolbarStyle& s = m_style;
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition.x,
            m_AllottedGeometry.absolutePosition.y,
            m_AllottedGeometry.size.x,
            m_AllottedGeometry.size.y
        };
        
        context.renderer.drawRect(rect, s.Background);
        
        SCompoundWidget::onPaint(context);
    }

private:
    Ref<SHorizontalBox> m_layout;
    std::vector<Ref<SToolButton>> m_buttons;
    FToolbarStyle m_style;
    
    // static inline FToolbarStyle s_defaultStyle;
};

} // namespace Engivix::UI





