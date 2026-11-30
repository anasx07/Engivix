#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include "Core/Declarative/Declarative.h"

namespace Engivix::UI {

// Status bar with left, center, and right sections
class SStatusBar : public SCompoundWidget {
public:
    SStatusBar() {
    }
    
    SStatusBar& leftText(const std::string& t) {
        m_leftText = t;
        rebuild();
        return *this;
    }
    
    SStatusBar& centerText(const std::string& t) {
        m_centerText = t;
        rebuild();
        return *this;
    }
    
    SStatusBar& rightText(const std::string& t) {
        m_rightText = t;
        rebuild();
        return *this;
    }
    
    SStatusBar& backgroundColor(const glm::vec4& c) {
        m_bgColor = c;
        return *this;
    }
    
    SStatusBar& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SStatusBar*>(this)->m_constructed = true;
            const_cast<SStatusBar*>(this)->rebuild();
        }
        return {0.0f, m_height}; // Fill width, fixed height
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
             const_cast<SStatusBar*>(this)->m_constructed = true;
             const_cast<SStatusBar*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

    virtual void onPaint(const PaintContext& context) const override {
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        context.renderer.drawRect(rect, m_bgColor);
        SCompoundWidget::onPaint(context);
    }

private:
    void rebuild() {
        if (!m_constructed) return;
        
        auto lblLeft = Engivix::UI::Label(m_leftText).font(m_fontRenderer ? m_fontRenderer : nullptr);
        auto lblCenter = Engivix::UI::Label(m_centerText).font(m_fontRenderer ? m_fontRenderer : nullptr);
        auto lblRight = Engivix::UI::Label(m_rightText).font(m_fontRenderer ? m_fontRenderer : nullptr);

        setContent(
            Engivix::UI::HStack().spacing(10.0f).Children(
                Engivix::UI::Box().autoWidth().Children(lblLeft),
                Engivix::UI::Box().fill(1.0f).Children(SNew(SSpacer)),
                Engivix::UI::Box().autoWidth().Children(lblCenter),
                Engivix::UI::Box().fill(1.0f).Children(SNew(SSpacer)),
                Engivix::UI::Box().autoWidth().Children(lblRight)
            )
        );
    }

    std::string m_leftText;
    std::string m_centerText;
    std::string m_rightText;
    glm::vec4 m_bgColor = {0.15f, 0.15f, 0.18f, 1.0f};
    float m_height = 24.0f;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





