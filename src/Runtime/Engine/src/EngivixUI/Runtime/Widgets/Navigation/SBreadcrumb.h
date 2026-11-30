#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/LayoutStyles.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// FBreadcrumbStyle now in Core/Styles/LayoutStyles.h

// ============================================================================
// FBreadcrumbItem - Single path segment
// ============================================================================
struct FBreadcrumbItem {
    std::string id;
    std::string label;
    std::string icon;  // Optional icon
    bool enabled = true;
    
    FBreadcrumbItem() = default;
    FBreadcrumbItem(const std::string& l) : id(l), label(l) {}
    FBreadcrumbItem(const std::string& i, const std::string& l) : id(i), label(l) {}
};

// ============================================================================
// SBreadcrumb - Navigation path with clickable segments
// ============================================================================
class ENG_UI_CORE_API SBreadcrumb : public SLeafWidget {
public:
    // Set path
    SBreadcrumb& setPath(const std::vector<FBreadcrumbItem>& items);
    SBreadcrumb& setPath(const std::vector<std::string>& labels);
    SBreadcrumb& path(const std::vector<std::string>& labels) { return setPath(labels); }
    
    // Build path from string with delimiter
    SBreadcrumb& setPathString(const std::string& path, char delimiter = '/');
    
    // Add item
    SBreadcrumb& push(const std::string& label);
    SBreadcrumb& push(const std::string& id, const std::string& label);
    
    // Remove last item
    SBreadcrumb& pop();
    
    // Navigate to index (removes items after)
    void navigateTo(int index);
    
    // Clear
    void clear() { m_items.clear(); updateLayout(); }
    
    // Get items
    const std::vector<FBreadcrumbItem>& getItems() const { return m_items; }
    
    // Style
    SBreadcrumb& style(const FBreadcrumbStyle& s);
    SBreadcrumb& style(const FBreadcrumbStyle* s);
    SBreadcrumb& separator(const std::string& sep);
    
    // Callback
    SBreadcrumb& onNavigate(std::function<void(int, const FBreadcrumbItem&)> callback);
    
    // Font
    SBreadcrumb& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        updateLayout();
        return *this;
    }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override;
    
    // --- Mouse Input ---
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;

private:
    void updateLayout();
    int getItemAtPosition(const glm::vec2& pos) const;
    bool containsPoint(const glm::vec2& point) const;

    std::vector<FBreadcrumbItem> m_items;
    std::vector<float> m_itemWidths;
    float m_totalWidth = 0;
    
    int m_hoveredIndex = -1;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    FBreadcrumbStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    std::function<void(int, const FBreadcrumbItem&)> m_onNavigate;
    
    static inline FBreadcrumbStyle s_defaultStyle;
};

} // namespace Engivix::UI





