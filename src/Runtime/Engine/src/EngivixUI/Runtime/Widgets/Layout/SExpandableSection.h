#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>

namespace Engivix::UI {

// Expandable section with clickable UE5 Slate category header
class SExpandableSection : public SCompoundWidget {
public:
    SExpandableSection() {
    }
    
    SExpandableSection& title(const std::string& t) {
        m_title = t;
        rebuild();
        return *this;
    }
    
    SExpandableSection& expanded(bool e) {
        m_expanded = e;
        rebuild();
        return *this;
    }
    
    SExpandableSection& headerColor(const glm::vec4& c) {
        m_headerColor = c;
        return *this;
    }
    
    SExpandableSection& contentWidget(Ref<SWidget> widget) {
        m_contentWidget = widget;
        rebuild();
        return *this;
    }
    
    SExpandableSection& headerRightContent(Ref<SWidget> widget) {
        m_headerRightContent = std::move(widget);
        rebuild();
        return *this;
    }
    
    SExpandableSection& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }
    
    bool isExpanded() const { return m_expanded; }
    
    void toggle() {
        m_expanded = !m_expanded;
        rebuild();
    }

    virtual void onPaint(const PaintContext& context) const override {
        // Draw UE5 category header background and separator lines
        float headerHeight = 26.0f;
        glm::vec4 headerRect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            headerHeight
        };
        context.renderer.drawRect(headerRect, m_headerColor);
        // Subtle 1px bottom divider
        context.renderer.drawRect({headerRect.x, headerRect.y + headerHeight - 1.0f, headerRect.z, 1.0f}, glm::vec4(0.11f, 0.11f, 0.12f, 1.0f));
        
        SCompoundWidget::onPaint(context);
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SExpandableSection*>(this)->m_constructed = true;
            const_cast<SExpandableSection*>(this)->rebuild();
        }
        return SCompoundWidget::computeDesiredSize();
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<SExpandableSection*>(this)->m_constructed = true;
            const_cast<SExpandableSection*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    void rebuild() {
        if (!m_constructed) return;

        auto col = Engivix::UI::VStack().spacing(0);
        
        // Header chevron & title (UE5 Category Style)
        std::string iconName = m_expanded ? "chevron-down" : "chevron-right";
        auto chevron = SNew(SIcon).iconName(iconName).size(12.0f).color(glm::vec4(0.70f, 0.70f, 0.72f, 1.0f));
        auto headerTxt = SNew(STextBlock).text(m_title).bold().fontSize(11).color(glm::vec4(0.88f, 0.88f, 0.90f, 1.0f));
        if (m_fontRenderer) headerTxt->font(m_fontRenderer);
        
        auto headerRow = SNew(SHorizontalBox).spacing(6);
        *headerRow
            + hSlot().autoWidth().vCenter()[chevron]
            + hSlot().autoWidth().vCenter()[headerTxt]
            + hSlot().fill().vCenter()[SNew(SSpacer)];

        if (m_headerRightContent) {
            *headerRow + hSlot().autoWidth().vCenter()[m_headerRightContent];
        }

        auto header = SNew(SButton)
            .hFill()
            .padding(8, 4)
            .content(headerRow)
            .onClicked([this]() { toggle(); });
            
        header->normal().color(glm::vec4{0,0,0,0});
        header->hovered().color(glm::vec4{1,1,1,0.06f});
        header->clicked().color(glm::vec4{1,1,1,0.12f});
        
        *col << header;
        
        // Content (only if expanded)
        if (m_expanded && m_contentWidget) {
            *col << m_contentWidget;
        }
        
        setContent(col);
    }

    std::string m_title = "Section";
    bool m_expanded = true;
    glm::vec4 m_headerColor = {0.145f, 0.145f, 0.155f, 1.0f};
    Ref<SWidget> m_contentWidget;
    Ref<SWidget> m_headerRightContent;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





