#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBoxPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include <string>
#include <sstream>
#include <iomanip>

namespace Engivix::UI {

class SWidgetReflector : public SCompoundWidget {
public:
    SWidgetReflector& isEnabled(bool enabled) { m_isEnabled = enabled; return *this; }
    void toggleInspector() { if (m_inspectorWrapper) { m_inspectorWrapper->setVisibility(m_inspectorWrapper->isVisible() ? EVisibility::Collapsed : EVisibility::Visible); } }

    void construct() {
        auto pickCheck = SNew(Engivix::UI::SCheckbox)
            .isChecked(&m_isPicking)
            .label("Pick Widget (Hover)");
        
        auto refreshBtn = Engivix::UI::Button("Refresh");
        refreshBtn->onClicked([this](){ refreshTree(); });
        
        m_treeContent = Engivix::UI::VStack();
        m_treeContainer = Engivix::UI::ScrollBox().content(m_treeContent);
        
        m_detailsContainer = Engivix::UI::VStack();
        m_inspectorPanel = Engivix::UI::VStack()
            << Engivix::UI::Border().color("#1A1A1AE6"_hex).p(8).glass().autoHeight().Children(
                Engivix::UI::VStack().Children(
                    Engivix::UI::Label("Widget Reflector").autoHeight().pB(5),
                    Engivix::UI::HStack().autoHeight().Children(
                        Engivix::UI::Box().autoWidth().vCenter().pR(10).Children(pickCheck),
                        Engivix::UI::Box().autoWidth().vCenter().Children(refreshBtn)
                    )
                )
            )
            << Engivix::UI::vSlot().flex(1.0f)[
                Engivix::UI::Border().color("#0D0D0DE6"_hex).glass().pT(4).Children(
                    m_treeContainer
                )
            ]
            << Engivix::UI::vSlot().autoHeight().p(8)[
                m_detailsContainer
            ];
        
        m_inspectorWrapper = Engivix::UI::Box().w(320.0f).vFill().content(m_inspectorPanel);
        m_rootOverlay = Engivix::UI::ZStack();
        *m_rootOverlay << Engivix::UI::oSlot().hRight().vFill()[m_inspectorWrapper];
        SCompoundWidget::setContent(m_rootOverlay);
    }

    SWidgetReflector& operator[](Ref<SWidget> content) {
        if (m_rootOverlay && content) {
            m_rootOverlay->clearSlots();
            m_targetContent = content;
            *m_rootOverlay << Engivix::UI::oSlot().hFill().vFill()[content];
            *m_rootOverlay << Engivix::UI::oSlot().hRight().vFill()[m_inspectorWrapper];
        }
        return *this;
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_isPicking && m_targetContent) {
            auto hit = m_targetContent->hitTestChildren(mouseEvent.position);
            if (hit && hit != m_hoveredWidget) { m_hoveredWidget = hit; updateDetails(hit); }
        }
        SCompoundWidget::onMouseMove(myGeometry, mouseEvent);
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_isPicking && m_hoveredWidget) { m_selectedWidget = m_hoveredWidget; m_isPicking = false; refreshTree(); return FReply::Handled(); }
         return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
    }

    virtual void onPaint(const PaintContext& context) const override {
        SCompoundWidget::onPaint(context);
        if (m_isEnabled && (m_hoveredWidget || m_selectedWidget)) {
            auto target = m_isPicking ? m_hoveredWidget : m_selectedWidget;
            if (target) {
                const Geometry& geo = target->getAllottedGeometry();
                context.renderer.drawRect({geo.absolutePosition().x, geo.absolutePosition().y, geo.size().x, geo.size().y}, {1.0f, 0.0f, 1.0f, 0.5f});
            }
        }
    }

private:
    void refreshTree() {
        if (!m_treeContainer || !m_targetContent) return;
        m_treeContent = Engivix::UI::VStack();
        m_treeContainer->setContent(m_treeContent);
        addNode(m_targetContent, 0);
    }
    
    void addNode(Ref<SWidget> widget, int depth) {
        if (!widget) return;
        std::string name = "Widget"; if (widget->hasWidgetId()) name += " (" + widget->getWidgetId() + ")";
        auto rowBtnBuilder = Engivix::UI::Button();
        auto rowBtn = rowBtnBuilder.widget;
        auto rowContent = Engivix::UI::HStack().Children(
            Engivix::UI::Spacer().w(depth * 10.0f),
            Engivix::UI::Label(name).color(widget == m_selectedWidget ? "#FFFF00"_hex : "#FFFFFF"_hex).fill(1.0f)
        );
        rowBtn->glass().setContent(rowContent);
        rowBtn->normal(Set::Padding(4, 2));
        rowBtn->onClicked([this, widget](){ m_selectedWidget = widget; m_hoveredWidget = widget; updateDetails(widget); refreshTree(); });
        *m_treeContent << Engivix::UI::vSlot().autoHeight()[rowBtn];
        widget->onVisitChildren([this, depth](Ref<SWidget> child){ addNode(child, depth + 1); });
    }

    void updateDetails(Ref<SWidget> w) {
        if (!m_detailsContainer || !w) return;
        m_detailsContainer->clearSlots();
        const auto& palette = Theme::get().getPalette();
        auto addHeader = [&](const std::string& text) { *m_detailsContainer << Engivix::UI::vSlot().autoHeight().pB(12).pT(16)[Engivix::UI::Label(text).color(palette.OnSurfaceVariant * 0.7f).uppercase().bold()]; };
        auto addRow = [&](const std::string& label, Ref<SWidget> content) { 
            *m_detailsContainer << Engivix::UI::vSlot().autoHeight().pH(2)[
                Engivix::UI::HStack().Children(
                    Engivix::UI::Label(label).color("#B2B2B2"_hex).w(80.0f).vCenter(),
                    Engivix::UI::Box().grow(1.0f).vCenter().content(content)
                )
            ];
        };
        
        addHeader("Core Properties");
        addRow("Type", Engivix::UI::Label(typeid(*w).name()));
        addRow("ID", Engivix::UI::Label(w->getWidgetId().empty() ? "<Anonymous>" : w->getWidgetId()));
        auto visBtn = Engivix::UI::Button(w->isVisible() ? "Visible" : "Collapsed").onClicked([w, this](){ w->setVisibility(w->isVisible() ? EVisibility::Collapsed : EVisibility::Visible); updateDetails(w); });
        addRow("Visibility", visBtn);
        auto enabledCheck = SNew(SCheckbox).isChecked(w->isEnabled()).onChanged([w](bool val) { w->setEnabled(val); });
        addRow("Enabled", enabledCheck);
        addHeader("Appearance");
        auto opacitySlider = SNew(Engivix::UI::SSlider).value(w->getOpacity()).onChanged([w](float val) { w->setOpacity(val); });
        addRow("Opacity", opacitySlider);
        auto scaleInput = SNew(Engivix::UI::SVectorInput).components(Engivix::UI::SVectorInput::EComponents::XY).value({w->getScale().x, w->getScale().y}).onChanged([w](const std::vector<float>& val) { if (val.size() >= 2) w->setScale({val[0], val[1]}); });
        addRow("Scale", scaleInput);
        addHeader("Layout & Geometry");
        auto pVal = w->getComputedStyle().tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));
        auto pField = SNew(Engivix::UI::SVectorInput).components(Engivix::UI::SVectorInput::EComponents::XYZW).value({pVal.Left, pVal.Top, pVal.Right, pVal.Bottom}).onChanged([w](const std::vector<float>& val) { if (val.size() >= 4) { w->inlineStyle().set(StylePropertyIds::Padding, FMargin(val[0], val[1], val[2], val[3])); w->invalidateStyle(); } });
        addRow("Padding", pField);
        const auto& geo = w->getGeometry();
        if (geo.isRenderValid()) { 
            addRow("Screen Pos", Engivix::UI::Label(std::to_string(geo.absolutePosition().x) + ", " + std::to_string(geo.absolutePosition().y))); 
            addRow("Actual Size", Engivix::UI::Label(std::to_string(geo.size().x) + " x " + std::to_string(geo.size().y))); 
        }
        else { addRow("Geometry", Engivix::UI::Label("<Invalid/Unlaid>")); }
        addRow("Desired", Engivix::UI::Label(std::to_string(w->getDesiredSize().x) + " x " + std::to_string(w->getDesiredSize().y)));
    }

    Ref<SOverlay> m_rootOverlay;
    Ref<SWidget> m_targetContent;
    Ref<SVerticalBox> m_inspectorPanel;
    Ref<SBox> m_inspectorWrapper;
    Ref<SScrollBox> m_treeContainer;
    Ref<SVerticalBox> m_treeContent;
    Ref<SVerticalBox> m_detailsContainer;
    Ref<SWidget> m_hoveredWidget;
    Ref<SWidget> m_selectedWidget;
    bool m_isEnabled = true;
    bool m_isPicking = false;
};

} // namespace Engivix::UI







