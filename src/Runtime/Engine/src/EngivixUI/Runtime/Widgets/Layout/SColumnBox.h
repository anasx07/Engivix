//=============================================================================
// SColumnBox.h - Automatic Column Layout and Grid Wrapping Panel
//=============================================================================

#pragma once

#include "EngivixUI/Runtime/Core/Base/TPanelBase.h"

namespace Engivix::UI {

//=============================================================================
// ColumnBoxSlot - Fluent slot API for SColumnBox children
//=============================================================================
struct ColumnBoxSlot : public Slot, public TSlotFluentAPI<ColumnBoxSlot> {
    USING_SLOT_FLUENT_API(ColumnBoxSlot)
};

//=============================================================================
// SColumnBox - Dynamic grid layout that automatically wraps columns
//=============================================================================
class SColumnBox : public TPanelBase<ColumnBoxSlot> {
public:
    virtual ColumnBoxSlot& addSlot() override {
        return TPanelBase::addSlot();
    }

    void finishSlot(ColumnBoxSlot& slot) {
        if (slot.widget) addChild(slot.widget);
    }

    template<typename TArg>
    SColumnBox& operator<<(TArg&& arg) {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            ColumnBoxSlot& slot = addSlot();
            slot.widget = std::forward<TArg>(arg);
            finishSlot(slot);
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, ColumnBoxSlot>) {
            ColumnBoxSlot slotCopy = std::forward<TArg>(arg);
            TPanelBase::operator<<(std::move(slotCopy));
        }
        return *this;
    }

    SColumnBox& numColumns(int cols) { m_numColumns = cols; invalidateCache(); return *this; }
    SColumnBox& spacing(float s) { m_spacing = s; invalidateCache(); return *this; }
    SColumnBox& rowSpacing(float s) { m_rowSpacing = s; invalidateCache(); return *this; }

    virtual glm::vec2 computeContentSize() const override {
        if (m_slots.empty()) return { 0.0f, 0.0f };

        int totalItems = 0;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                totalItems++;
            }
        }

        if (totalItems == 0) return { 0.0f, 0.0f };

        int rows = (totalItems + m_numColumns - 1) / m_numColumns;
        float maxRowHeight = 0.0f;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                maxRowHeight = std::max(maxRowHeight, slot.widget->getDesiredSize().y);
            }
        }

        float totalHeight = rows * maxRowHeight + std::max(0, rows - 1) * m_rowSpacing;
        return { 100.0f, totalHeight };
    }

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        int visibleCount = 0;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                visibleCount++;
            }
        }

        if (visibleCount == 0) return;

        FMargin p = getPadding();
        float allottedWidth = m_geometry.size().x - p.horizontal();
        if (allottedWidth <= 0.0f) {
            allottedWidth = getDesiredSize().x - p.horizontal();
            if (allottedWidth <= 0.0f) allottedWidth = 400.0f; // Safe fallback
        }

        float cellWidth = (allottedWidth - std::max(0, m_numColumns - 1) * m_spacing) / m_numColumns;
        
        float maxCellHeight = 0.0f;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                maxCellHeight = std::max(maxCellHeight, slot.widget->getDesiredSize().y);
            }
        }

        int currentIdx = 0;
        for (const auto& slot : m_slots) {
            if (!slot.widget) continue;
            YGNodeRef childNode = slot.widget->getYogaNode();
            if (!childNode) continue;

            if (!slot.widget->isVisible()) {
                YGNodeStyleSetDisplay(childNode, YGDisplayNone);
                continue;
            }

            YGNodeStyleSetDisplay(childNode, YGDisplayFlex);
            YGNodeStyleSetPositionType(childNode, YGPositionTypeAbsolute);

            int row = currentIdx / m_numColumns;
            int col = currentIdx % m_numColumns;

            float posX = p.Left + col * (cellWidth + m_spacing);
            float posY = p.Top + row * (maxCellHeight + m_rowSpacing);

            YGNodeStyleSetPosition(childNode, YGEdgeLeft, posX);
            YGNodeStyleSetPosition(childNode, YGEdgeTop, posY);
            YGNodeStyleSetWidth(childNode, cellWidth);
            YGNodeStyleSetHeight(childNode, maxCellHeight);

            currentIdx++;
        }
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        updateSpatialIndex();
    }

private:
    int m_numColumns = 2;
    float m_spacing = 8.0f;
    float m_rowSpacing = 8.0f;
};

} // namespace Engivix::UI