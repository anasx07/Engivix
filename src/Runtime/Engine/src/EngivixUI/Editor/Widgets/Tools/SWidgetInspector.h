#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include <sstream>
#include <iomanip>
#include <typeinfo>
#include <format>

namespace Engivix::UI {

class SWidgetInspector : public SCompoundWidget {
public:
    void setTargetRoot(Ref<SWidget> root) {
        m_targetRoot = root;
        rebuild();
    }
    
    // Toggle overlay visibility
    SWidgetInspector& showOverlay(bool show) {
        m_showOverlay = show;
        return *this;
    }
    
    // Customize overlay color
    SWidgetInspector& overlayColor(const glm::vec4& color) {
        m_overlayColor = color;
        return *this;
    }
    
    // Auto-refresh periodically to show updated values
    static constexpr float RefreshInterval = 0.5f;

    virtual void onTick(float deltaTime) override {
        SCompoundWidget::onTick(deltaTime);
        m_refreshTimer += deltaTime;
        if (m_refreshTimer > RefreshInterval) { // Update stats
            m_refreshTimer = 0.0f;
            updatePropertiesPanel();
        }
    }

    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        rebuild();
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        const_cast<SWidgetInspector*>(this)->construct();
        return {400.0f, 600.0f}; // Default inspector size
    }
    
    virtual void onArrangeChildren(const Geometry& geo) override {
        const_cast<SWidgetInspector*>(this)->construct();
        SCompoundWidget::onArrangeChildren(geo);
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        // Draw background
        glm::vec4 bg = {0.1f, 0.1f, 0.1f, 0.95f};
        context.renderer.drawRect({
            m_AllottedGeometry.absolutePosition().x, m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.absolutePosition().x + m_AllottedGeometry.size().x,
            m_AllottedGeometry.absolutePosition().y + m_AllottedGeometry.size().y
        }, bg);
        
        SCompoundWidget::onPaint(context);
        
        // Draw visual overlay directly (debug tool overlay, not a true popup)
        if (m_showOverlay) {
            if (auto sel = m_selectedWidget.lock()) {
                const Geometry& selGeo = sel->getAllottedGeometry();
                glm::vec4 color = m_overlayColor;
                
                // Draw selection outline
                float x = selGeo.absolutePosition().x;
                float y = selGeo.absolutePosition().y;
                float w = selGeo.size().x;
                float h = selGeo.size().y;
                float thickness = 2.0f;
                
                // Draw outline (4 rectangles for border effect)
                // Top
                context.renderer.drawRect({x - thickness, y - thickness, w + 2*thickness, thickness}, color);
                // Bottom
                context.renderer.drawRect({x - thickness, y + h, w + 2*thickness, thickness}, color);
                // Left
                context.renderer.drawRect({x - thickness, y, thickness, h}, color);
                // Right
                context.renderer.drawRect({x + w, y, thickness, h}, color);
                
                // Draw corner markers for visibility
                float cornerSize = 8.0f;
                glm::vec4 cornerColor = {color.r, color.g, color.b, 1.0f}; // Full opacity corners
                
                // Top-left corner
                context.renderer.drawRect({x - thickness, y - thickness, cornerSize + thickness, thickness}, cornerColor);
                context.renderer.drawRect({x - thickness, y - thickness, thickness, cornerSize + thickness}, cornerColor);
                
                // Top-right corner
                context.renderer.drawRect({x + w - cornerSize, y - thickness, cornerSize + thickness, thickness}, cornerColor);
                context.renderer.drawRect({x + w, y - thickness, thickness, cornerSize + thickness}, cornerColor);
                
                // Bottom-left corner
                context.renderer.drawRect({x - thickness, y + h, cornerSize + thickness, thickness}, cornerColor);
                context.renderer.drawRect({x - thickness, y + h - cornerSize, thickness, cornerSize + thickness}, cornerColor);
                
                // Bottom-right corner
                context.renderer.drawRect({x + w - cornerSize, y + h, cornerSize + thickness, thickness}, cornerColor);
                context.renderer.drawRect({x + w, y + h - cornerSize, thickness, cornerSize + thickness}, cornerColor);
                
                // Draw semi-transparent fill for better visibility
                glm::vec4 fillColor = {color.r, color.g, color.b, 0.1f};
                context.renderer.drawRect({x, y, w, h}, fillColor);
            }
        }
    }

private:
    void rebuild() {
        auto mainRow = Engivix::UI::HStack();
        
        // LEFT: Tree View
        auto leftPane = Engivix::UI::VStack();
        
        // Toolbar with overlay toggle
        auto toolbar = Engivix::UI::HStack().spacing(5.0f);
        
        auto overlayLabel = Engivix::UI::Label("Overlay:").color(0.7f, 0.7f, 0.7f, 1.0f);
        *toolbar << overlayLabel;
        
        auto overlayCheckbox = SNew(Engivix::UI::SCheckbox)
            .isChecked(m_showOverlay)
            .onChanged([this](bool checked) {
                m_showOverlay = checked;
            });
        *toolbar << overlayCheckbox;
        
        *leftPane << toolbar;
        
        // Tree scroll area
        auto leftScroll = Engivix::UI::ScrollBox();
        m_treeContainer = Engivix::UI::VStack().spacing(2.0f);
        
        if (auto root = m_targetRoot.lock()) {
            // C++23 Deducing This for recursive lambda
            auto buildTree = [this](this auto&& self, Ref<SWidget> widget, int depth) -> void {
                if (!widget) return;
                
                // Row for this widget
                auto row = Engivix::UI::HStack();
                
                // Indent
                if (depth > 0) {
                    *row << Engivix::UI::Box().w(depth * 10.0f);
                }
                
                auto btnBuilder = Engivix::UI::Button();
                auto btn = btnBuilder.widget;
                
                // Type Name using RTTI
                std::string typeName = getWidgetTypeName(widget);
                std::string label = typeName;
                if (widget->hasWidgetId()) label += " #" + widget->getWidgetId();
                
                btn->setContent(Engivix::UI::Label(label));
                btn->style().Normal.TintColor = {0,0,0,0}; // Transparent
                btn->style().Hovered.TintColor = {0.2f, 0.2f, 0.4f, 0.5f};
                
                // Capture weak ptr
                WeakRef<SWidget> weakW = widget;
                btn->onClicked([this, weakW](){
                    m_selectedWidget = weakW;
                    updatePropertiesPanel();
                });
                
                // If selected, highlight button
                // Need state binding... reusing button style for now
                
                *row << Engivix::UI::Box().h(20.0f).content(btn);
                *m_treeContainer << row;
                
                // Children - Recursive call using 'self'
                widget->onVisitChildren([&self, depth](Ref<SWidget> child){
                    self(child, depth + 1);
                });
            };

            buildTree(root, 0);
        }
        
        leftScroll->setContent(m_treeContainer);
        auto leftBox = Engivix::UI::Box().w(250.0f).content(leftScroll);
        
        *leftPane << leftBox;
        
        // RIGHT: Properties
        auto rightPane = Engivix::UI::VStack().p(10);
        
        auto title = Engivix::UI::Label("Inspector").color(1,1,1,1);
        *rightPane << title;
        
        m_propsContainer = Engivix::UI::VStack();
        *rightPane << m_propsContainer;
        
        *mainRow << leftPane;
        
        // Separator
        *mainRow << Engivix::UI::Box().w(2.0f).content(Engivix::UI::Border().color(0.3f, 0.3f, 0.3f, 1.0f));
        
        *mainRow << rightPane;
        
        setContent(mainRow);
    }
    

    
    void updatePropertiesPanel() {
        // Since we don't have a robust property binding system yet, 
        // we'll just rebuild the property list text.
        
        if (m_propsContainer) {
            m_propsContainer->clearSlots();
        
            auto sel = m_selectedWidget.lock();
            if (!sel) {
                *m_propsContainer << Engivix::UI::Label("None Selected");
            } else {
                // General - with RTTI type name
                addProp(m_propsContainer, "Type", getWidgetTypeName(sel));
                addProp(m_propsContainer, "ID", sel->getWidgetId().empty() ? "(none)" : sel->getWidgetId());
                
                // Geometry
                const auto& geo = sel->getAllottedGeometry();
                addProp(m_propsContainer, "Pos", vec2Str(geo.absolutePosition()));
                addProp(m_propsContainer, "Size", vec2Str(geo.size()));
                addProp(m_propsContainer, "Scale", floatStr(geo.scale()));
                
                // State
                addProp(m_propsContainer, "Visible", sel->isVisible() ? "true" : "false");
                addProp(m_propsContainer, "Enabled", sel->isEnabled() ? "true" : "false");
                addProp(m_propsContainer, "Focused", sel->isFocused() ? "true" : "false");
                addProp(m_propsContainer, "Focusable", sel->isFocusable() ? "true" : "false");
                addProp(m_propsContainer, "ZOrder", std::to_string(sel->getZOrder()));
                addProp(m_propsContainer, "TabIndex", std::to_string(sel->getTabIndex()));
                
                // Tooltip
                if (sel->hasTooltip()) {
                    addProp(m_propsContainer, "Tooltip", sel->getTooltip());
                }
            }
        }
    }
    
    // Extract widget type name using RTTI
    std::string getWidgetTypeName(Ref<SWidget> widget) const {
        if (!widget) return "null";
        
        // Get demangled type name
        std::string name = typeid(*widget).name();
        
        // MSVC mangles with "class Engivix::UI::" prefix, clean it up
        size_t pos = name.find("class ");
        if (pos != std::string::npos) {
            name = name.substr(pos + 6);
        }
        pos = name.find("Engivix::UI::");
        if (pos != std::string::npos) {
            name = name.substr(pos + 5);
        }
        
        // Remove template arguments for cleaner display (keep base type)
        pos = name.find('<');
        if (pos != std::string::npos) {
            name = name.substr(0, pos);
        }
        
        return name;
    }
    
    void addProp(Ref<SVerticalBox> container, const std::string& name, const std::string& val) {
        auto row = Engivix::UI::HStack();
        auto lName = Engivix::UI::Label(name + ":").color(0.7f, 0.7f, 0.7f, 1.0f);
        auto lVal = Engivix::UI::Label(val);
        
        *row << Engivix::UI::Box().w(80.0f).content(lName);
        *row << lVal;
        
        *container << row;
    }
    
    std::string vec2Str(const glm::vec2& v) {
        return std::format("({:.1f}, {:.1f})", v.x, v.y);
    }
    
    std::string floatStr(float f) {
        return std::format("{:.2f}", f);
    }

    WeakRef<SWidget> m_targetRoot;
    WeakRef<SWidget> m_selectedWidget;
    Ref<SVerticalBox> m_treeContainer;
    Ref<SVerticalBox> m_propsContainer;
    
    float m_refreshTimer = 0.0f;
    bool m_constructed = false;
    
    // Overlay settings
    bool m_showOverlay = true;
    glm::vec4 m_overlayColor = {0.2f, 0.6f, 1.0f, 0.8f}; // Light blue default
};

} // namespace Engivix::UI






