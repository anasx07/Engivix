#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include <functional>

namespace Engivix::UI {

struct FBreadcrumbItem {
    std::string label;
    std::function<void()> onClick;
};

// Breadcrumb navigation widget
class ENG_UI_CORE_API SBreadcrumb : public SCompoundWidget {
public:
    SBreadcrumb() {
    }
    
    SBreadcrumb& items(const std::vector<FBreadcrumbItem>& items) {
        m_items = items;
        rebuild();
        return *this;
    }
    
    SBreadcrumb& addItem(const std::string& label, std::function<void()> onClick = nullptr) {
        m_items.push_back({label, onClick});
        rebuild();
        return *this;
    }
    
    SBreadcrumb& separator(const std::string& sep) {
        m_separator = sep;
        rebuild();
        return *this;
    }
    
    SBreadcrumb& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }

    // Style setter - unified fluent API (no more pointer overload)
    SBreadcrumb& style(const FButtonStyle& s) {
        m_buttonStyle = s;
        rebuild();
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SBreadcrumb*>(this)->m_constructed = true;
            const_cast<SBreadcrumb*>(this)->rebuild();
        }
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<SBreadcrumb*>(this)->m_constructed = true;
            const_cast<SBreadcrumb*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    void rebuild() {
        if (!m_constructed) return;
        auto row = Engivix::UI::HStack().spacing(4.0f);
        
        for (size_t i = 0; i < m_items.size(); ++i) {
            const auto& item = m_items[i];
            
            // Create clickable button for each crumb
            auto btnBuilder = Engivix::UI::Button();
            auto btn = btnBuilder.widget;
            auto label = Engivix::UI::Label(item.label);
            if (m_fontRenderer) label.font(m_fontRenderer);
            
            // Style: last item is highlighted, others are muted
            if (i == m_items.size() - 1) {
                label.color({1.0f, 1.0f, 1.0f, 1.0f});
            } else {
                label.color({0.6f, 0.6f, 0.65f, 1.0f});
            }
            
            btn->setContent(label);
            if (m_buttonStyle) btn->style(*m_buttonStyle);
            
            if (item.onClick) {
                btn->onClicked(item.onClick);
            }
            
            *row << btn;
            
            // Add separator if not last item
            if (i < m_items.size() - 1) {
                auto sep = Engivix::UI::Label(m_separator)
                    .color(0.5f, 0.5f, 0.55f, 1.0f);
                if (m_fontRenderer) sep.font(m_fontRenderer);
                *row << sep;
            }
        }
        
        setContent(row);
    }

    std::vector<FBreadcrumbItem> m_items;
    std::string m_separator = ">";
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    const FButtonStyle* m_buttonStyle = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





