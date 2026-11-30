#pragma once

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include <deque>

namespace Engivix::UI {

/**
 * @brief TPanelBase - A template-based foundation for layout panels.
 * Unifies slot management, child lifecycle, and common iteration logic.
 * @tparam TSlot The specialized slot type (must derive from Slot).
 */
template <typename TSlot>
class TPanelBase : public SPanel {
public:
    using SlotType = TSlot;

    virtual ~TPanelBase() {
        this->m_isBeingDestroyed = true;
        TPanelBase::clear();
    }

    // --- Slot Management ---

    virtual SlotType& addSlot() override {
        m_slots.emplace_back();
        SlotType& slot = m_slots.back();
        slot.Owner = this;
        return slot;
    }

    void addSlot(const SlotType& slot) {
        m_slots.push_back(slot);
        SlotType& newSlot = m_slots.back();
        newSlot.Owner = this;
        if (newSlot.widget) {
            addChild(newSlot.widget);
        }
    }

    /**
     * @brief Fluent addSlot helper.
     * Usage: MyPanel << MySlot().padding(10) [ MyWidget ]
     */
    TPanelBase& operator<<(TSlot&& slot) {
        m_slots.push_back(std::move(slot));
        SlotType& newSlot = m_slots.back();
        newSlot.Owner = this;
        if (newSlot.widget) {
            addChild(newSlot.widget);
        }
        return *this;
    }

    /**
     * @brief Direct widget addition.
     */
    TPanelBase& operator<<(Ref<SWidget> widget) {
        if (widget) {
            auto& slot = addSlot();
            slot.widget = widget;
            addChild(widget);
        }
        return *this;
    }

    virtual void removeChild(Ref<SWidget> child) override {
        if (!child) return;
        
        for (auto it = m_slots.begin(); it != m_slots.end(); ++it) {
            if (it->widget == child) {
                it->widget.reset(); // CRITICAL: Reset widget reference first to prevent re-entrant Slot::detach -> removeChild call!
                m_slots.erase(it);
                break;
            }
        }
        SPanel::removeChild(child);
    }

    virtual void clear() override {
        // First, detach all widgets from slots without triggering removeChild
        // This prevents the issue where Slot::detach() calls removeChild()
        // while we're in the middle of clearing m_slots
        for (auto& slot : m_slots) {
            if (slot.widget) {
                // Detach widget without calling back into Owner->removeChild
                if (slot.widget->getParent().get() == this) {
                    slot.widget->setParent(nullptr);
                }
                slot.widget.reset();
            }
        }
        m_slots.clear();
        SPanel::clear();
    }

    // --- Common Overrides ---

    virtual void onVisitChildren(std::function<void(Ref<SWidget>)> visitor) override {
        for (auto& slot : m_slots) {
            if (slot.widget) {
                visitor(slot.widget);
            }
        }
    }

    virtual void onTick(float deltaTime) override {
        for (auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                slot.widget->tick(deltaTime);
            }
        }
    }

    virtual void onPaint(const PaintContext& context) const override {
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                PaintContext childContext = context;
                childContext.parentGeometry = slot.widget->getAllottedGeometry();
                slot.widget->paint(childContext);
            }
        }
    }

    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        // Engivix::UI::UILogger::info("TPanelBase[{}]: hitTestChildren at ({}, {})", typeid(*this).name(), point.x, point.y);
        // Spatial index is managed by SPanel, but we can provide a default
        // linear search fallback if spatial index is not updated.
        for (auto it = m_slots.rbegin(); it != m_slots.rend(); ++it) {
            if (it->widget && it->widget->isVisible()) {
                auto result = it->widget->hitTestChildren(point);
                if (result) return result;

                EVisibility cv = it->widget->getVisibility();
                if (cv != EVisibility::SelfHitTestInvisible && cv != EVisibility::HitTestInvisible) {
                    if (it->widget->containsPoint(point)) return it->widget;
                }
            }
        }
        return nullptr;
    }

    virtual void replaceChild(Ref<SWidget> oldChild, Ref<SWidget> newChild) override {
        if (!oldChild || !newChild || oldChild == newChild) return;

        for (auto& slot : m_slots) {
            if (slot.widget == oldChild) {
                slot.widget = newChild;
                SPanel::replaceChild(oldChild, newChild);
                return;
            }
        }
    }

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;
        for (auto& slot : m_slots) {
            if (slot.widget && slot.widget->getYogaNode()) {
                slot.syncYoga(m_yogaNode, slot.widget->getYogaNode());
            }
        }
    }

    // --- Accessors ---
    
    std::deque<TSlot>& getSlots() { return m_slots; }
    const std::deque<TSlot>& getSlots() const { return m_slots; }

protected:
    std::deque<TSlot> m_slots;
};

} // namespace Engivix::UI
