#pragma once

#include "EngivixUI/Runtime/Core/Base/TPanelBase.h"
#include <map>

namespace Engivix::UI {

// Forward declaration
class SUniformGridPanel;

// GridSlot for uniform grid - defined outside class for template inheritance
struct UniformGridSlot : public Slot, public TSlotFluentAPI<UniformGridSlot> {
    USING_SLOT_FLUENT_API(UniformGridSlot)
    
    int Row = 0;
    int Col = 0;
};

class SUniformGridPanel : public TPanelBase<UniformGridSlot> {
public:
    virtual UniformGridSlot& addSlot() override {
        return TPanelBase::addSlot();
    }

    UniformGridSlot& addSlot(int row, int col) {
        UniformGridSlot& slot = addSlot();
        slot.Row = row;
        slot.Col = col;
        return slot;
    }
    
    void finishSlot(UniformGridSlot& slot) {
        if (slot.widget) addChild(slot.widget);
    }

    template<typename TArg>
    SUniformGridPanel& operator<<(TArg&& arg) {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            UniformGridSlot& slot = addSlot();
            slot.widget = std::forward<TArg>(arg);
            finishSlot(slot);
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, UniformGridSlot>) {
            UniformGridSlot slotCopy = std::forward<TArg>(arg);
            TPanelBase::operator<<(std::move(slotCopy));
        }
        return *this;
    }

    SUniformGridPanel& slotPadding(FMargin p) { m_slotPadding = p; return *this; }
    SUniformGridPanel& minDesiredSlotWidth(float w) { m_minSlotWidth = w; return *this; }
    SUniformGridPanel& minDesiredSlotHeight(float h) { m_minSlotHeight = h; return *this; }

    virtual glm::vec2 computeContentSize() const override {
        int maxRow = 0;
        int maxCol = 0;
        glm::vec2 maxCellSize = {m_minSlotWidth, m_minSlotHeight};
        
        for (const auto& slot : m_slots) {
            if (!slot.widget || !slot.widget->isVisible()) continue;
            
            maxRow = std::max(maxRow, slot.Row);
            maxCol = std::max(maxCol, slot.Col);
            
            glm::vec2 childSize = slot.widget->getDesiredSize();
            childSize.x += slot.Padding.horizontal() + m_slotPadding.horizontal();
            childSize.y += slot.Padding.vertical() + m_slotPadding.vertical();
            
            maxCellSize = glm::max(maxCellSize, childSize);
        }
        
        return {
            maxCellSize.x * (maxCol + 1),
            maxCellSize.y * (maxRow + 1)
        };
    }

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        int maxRow = 0;
        int maxCol = 0;
        glm::vec2 maxCellSize = {m_minSlotWidth, m_minSlotHeight};
        
        for (const auto& slot : m_slots) {
            if (!slot.widget || !slot.widget->isVisible()) continue;
            maxRow = std::max(maxRow, slot.Row);
            maxCol = std::max(maxCol, slot.Col);
            
            glm::vec2 childSize = slot.widget->getDesiredSize();
            childSize.x += slot.Padding.horizontal() + m_slotPadding.horizontal();
            childSize.y += slot.Padding.vertical() + m_slotPadding.vertical();
            maxCellSize = glm::max(maxCellSize, childSize);
        }

        FMargin p = getPadding();
        FMargin gridSlotPadding = m_slotPadding;

        for (const auto& slot : m_slots) {
            if (!slot.widget) continue;
            YGNodeRef childNode = slot.widget->getYogaNode();
            if (!childNode) continue;

            YGNodeStyleSetPositionType(childNode, YGPositionTypeAbsolute);

            float cellX = slot.Col * maxCellSize.x;
            float cellY = slot.Row * maxCellSize.y;

            YGNodeStyleSetPosition(childNode, YGEdgeLeft, p.Left + cellX + gridSlotPadding.Left + slot.Padding.Left);
            YGNodeStyleSetPosition(childNode, YGEdgeTop, p.Top + cellY + gridSlotPadding.Top + slot.Padding.Top);
            
            float targetW = maxCellSize.x - gridSlotPadding.horizontal() - slot.Padding.horizontal();
            float targetH = maxCellSize.y - gridSlotPadding.vertical() - slot.Padding.vertical();

            YGNodeStyleSetWidth(childNode, std::max(0.0f, targetW));
            YGNodeStyleSetHeight(childNode, std::max(0.0f, targetH));
        }

        YGNodeStyleSetPadding(m_yogaNode, YGEdgeLeft, p.Left);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeTop, p.Top);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeRight, p.Right);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeBottom, p.Bottom);
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        updateSpatialIndex();
    }

private:
    FMargin m_slotPadding;
    float m_minSlotWidth = 0.0f;
    float m_minSlotHeight = 0.0f;
};


} // namespace Engivix::UI




