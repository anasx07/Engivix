#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "SMenu.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <vector>
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"

namespace Engivix::UI {

// FMenuBarStyle now in Core/Styles/MenuStyles.h

// Menu bar entry (title button that opens a menu)
struct MenuBarEntry {
    std::string title;
    Ref<SMenu> menu;
    glm::vec4 bounds{0,0,0,0}; // Calculated during arrange
};

// Horizontal menu bar at top of window
class ENG_UI_CORE_API SMenuBar : public SCompoundWidget {
public:
    // Style setter - unified fluent API (no more pointer overload)
    SMenuBar& style(const FMenuBarStyle& s) {
        m_style = s;
        invalidateCache();
        return *this;
    }
    
    SMenuBar& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    SMenuBar& addMenu(const std::string& title, Ref<SMenu> menu) {
        MenuBarEntry entry;
        entry.title = title;
        entry.menu = menu;
        m_entries.push_back(entry);
        invalidateCache();
        return *this;
    }
    
    void setMenuTitle(int index, const std::string& title) {
        if (index >= 0 && index < (int)m_entries.size()) {
            m_entries[index].title = title;
            invalidateCache();
        }
    }

    std::string getMenuTitle(int index) const {
        if (index >= 0 && index < (int)m_entries.size()) {
            return m_entries[index].title;
        }
        return "";
    }
    
    virtual glm::vec2 computeContentSize() const override;
    virtual glm::vec2 computeDesiredSize() const override { return computeContentSize(); }
    virtual void syncYogaStyle() override;
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    
    virtual void onPaint(const PaintContext& context) const override;
    
    virtual void construct() override {
        SCompoundWidget::construct();
        setFocusable(true);

        // Pull style from theme if available
        if (auto s = Theme::get().getStyle<FMenuBarStyle>("MenuBar")) {
            m_style = *s;
        }
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;

    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override;

    virtual bool needsTick() const override;
    virtual void onTick(float deltaTime) override;

    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {}
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_hoveredIndex = -1; }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;

private:
    std::vector<MenuBarEntry> m_entries;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FMenuBarStyle m_style;
    int m_hoveredIndex = -1;
    int m_activeIndex = -1;
    bool m_fontInitialized = false;
    double m_lastMouseButtonDownTime = 0.0;
    
    // static inline FMenuBarStyle s_defaultStyle;
};

} // namespace Engivix::UI





