#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Data/Attribute.h"
#include <vector>
#include <functional>
#include <string>

namespace Engivix::UI {

/**
 * @brief UE5 Slate SSegmentedControl-inspired Segmented Pill Widget.
 *
 * Provides a unified continuous container with selectable segments (e.g., Static | Stationary | Movable,
 * Lit | Unlit | Wireframe, World | Local).
 */
template<typename OptionType>
class SSegmentedBox : public SCompoundWidget {
public:
    struct FSegment {
        OptionType value{};
        std::string label;
        std::string icon;
        std::string tooltip;
        Ref<SButton> button;
        Ref<STextBlock> textBlock;
        Ref<SIcon> iconWidget;
    };

    SSegmentedBox() = default;

    SSegmentedBox& item(const OptionType& val, const std::string& label, const std::string& icon = "", const std::string& tooltip = "") {
        FSegment seg;
        seg.value = val;
        seg.label = label;
        seg.icon = icon;
        seg.tooltip = tooltip;
        m_segments.push_back(std::move(seg));
        m_needsRebuild = true;
        return *this;
    }

    SSegmentedBox& selected(const OptionType& val) {
        m_selectedValue = val;
        updateSegmentVisuals();
        return *this;
    }

    SSegmentedBox& onSelectionChanged(std::function<void(const OptionType&)> callback) {
        m_onSelectionChanged = std::move(callback);
        return *this;
    }

    OptionType getSelectedValue() const { return m_selectedValue; }

    SSegmentedBox& cornerRadius(float r) {
        m_cornerRadius = r;
        if (m_containerBorder) m_containerBorder->cornerRadius(r);
        return *this;
    }

    SSegmentedBox& padding(float h, float v) {
        m_padding = FMargin(h, v);
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        const_cast<SSegmentedBox*>(this)->ensureBuilt();
        return SCompoundWidget::computeDesiredSize();
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        const_cast<SSegmentedBox*>(this)->ensureBuilt();
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    void ensureBuilt() {
        if (!m_needsRebuild && m_constructed) return;
        m_constructed = true;
        m_needsRebuild = false;
        buildLayout();
    }

    void buildLayout() {
        auto hBox = SNew(SHorizontalBox).spacing(1.0f);

        for (size_t i = 0; i < m_segments.size(); ++i) {
            auto& seg = m_segments[i];
            OptionType val = seg.value;

            auto segRow = SNew(SHorizontalBox).spacing(4.0f);
            if (!seg.icon.empty()) {
                seg.iconWidget = SNew(SIcon).iconName(seg.icon).size(12.0f).color(glm::vec4(0.85f, 0.85f, 0.88f, 1.0f)).widget;
                *segRow + hSlot().autoWidth().vCenter()[seg.iconWidget];
            }
            if (!seg.label.empty()) {
                seg.textBlock = SNew(STextBlock).text(seg.label).fontSize(10).color(glm::vec4(0.80f, 0.80f, 0.82f, 1.0f)).widget;
                *segRow + hSlot().autoWidth().vCenter()[seg.textBlock];
            }

            auto btn = SNew(SButton)
                .content(segRow)
                .padding(m_padding.Left, m_padding.Top)
                .onClicked([this, val]() {
                    m_selectedValue = val;
                    updateSegmentVisuals();
                    if (m_onSelectionChanged) {
                        m_onSelectionChanged(val);
                    }
                });

            if (!seg.tooltip.empty()) {
                btn->tooltip(seg.tooltip);
            }

            seg.button = btn.widget;
            *hBox + hSlot().fill(1.0f).vCenter()[btn];
        }

        auto border = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
            .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(m_cornerRadius)
            .padding(1.0f, 1.0f)
            [hBox];

        m_containerBorder = border.widget;
        setContent(border);
        updateSegmentVisuals();
    }

    void updateSegmentVisuals() {
        for (auto& seg : m_segments) {
            if (!seg.button) continue;
            bool isSelected = (seg.value == m_selectedValue);

            if (isSelected) {
                // Signature UE5 illuminated Slate Blue pill
                seg.button->color(glm::vec4(0.0f, 0.44f, 0.88f, 1.0f));
                seg.button->normal().color(glm::vec4(0.0f, 0.44f, 0.88f, 1.0f));
                seg.button->hovered().color(glm::vec4(0.08f, 0.52f, 0.96f, 1.0f));
                seg.button->clicked().color(glm::vec4(0.0f, 0.38f, 0.78f, 1.0f));
                seg.button->cornerRadius(m_cornerRadius - 1.0f);
                if (seg.textBlock) {
                    seg.textBlock->color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
                    seg.textBlock->bold(true);
                }
                if (seg.iconWidget) {
                    seg.iconWidget->color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
                }
            } else {
                // Unselected: transparent background, muted gray text, subtle hover
                seg.button->color(glm::vec4(0.0f));
                seg.button->normal().color(glm::vec4(0.0f));
                seg.button->hovered().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.06f));
                seg.button->clicked().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.12f));
                seg.button->cornerRadius(m_cornerRadius - 1.0f);
                if (seg.textBlock) {
                    seg.textBlock->color(glm::vec4(0.72f, 0.72f, 0.75f, 1.0f));
                    seg.textBlock->bold(false);
                }
                if (seg.iconWidget) {
                    seg.iconWidget->color(glm::vec4(0.72f, 0.72f, 0.75f, 1.0f));
                }
            }
        }
    }

    std::vector<FSegment> m_segments;
    OptionType m_selectedValue{};
    std::function<void(const OptionType&)> m_onSelectionChanged;
    float m_cornerRadius = 4.0f;
    FMargin m_padding = FMargin(8.0f, 3.0f);
    Ref<SBorder> m_containerBorder;
    bool m_constructed = false;
    bool m_needsRebuild = true;
};

} // namespace Engivix::UI
