#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <vector>
#include <algorithm> 
#include <ranges>
#include <cfloat>
#include "EngivixUI/Runtime/Core/Utilities/UIAssert.h"
#include "EngivixUI/Runtime/Core/Base/Slot.h"
#include "EngivixUI/Runtime/Core/Base/FSpatialIndex.h"

namespace Engivix::UI {

// forward decl
class SWidget;
class SPanel;

// ============================================================================
// SPanel - Base Layout Widget
// ============================================================================
class ENG_UI_CORE_API SPanel : public SWidget {
public:
    virtual ~SPanel() {
        m_isBeingDestroyed = true;
        clear();
    }

    // Generic AddSlot Interface
    // Supports: auto& s = panel->addSlot(); s.padding(5);
    virtual Slot& addSlot() = 0;

    /**
     * @brief Enable spatial indexing for this panel. 
     * Recommended for panels with > 50 children to accelerate hit-testing.
     */
    void enableSpatialIndex(bool enable) {
        if (enable && !m_spatialIndex) {
            m_spatialIndex = std::make_unique<FSpatialIndex>();
            invalidateLayout();
        } else if (!enable) {
            m_spatialIndex.reset();
        }
    }

    bool IsSpatialIndexEnabled() const { return m_spatialIndex != nullptr; }

    virtual void onDestruction() {}
    
    // Propagate tick to children
    virtual void onTick(float deltaTime) override {
        for (const auto& child : m_children) {
            if (child && child->isVisible() && child->needsTick()) {
                child->tick(deltaTime);
            }
        }
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override = 0;

    virtual void clear() {
        if (GetRefCount() > 0) {
            // Standard cleanup
            // Copy list to avoid iterator invalidation if removeChild modifies it
            auto childrenCopy = m_children;
            for (auto& child : childrenCopy) {
                if (child && child->getParent().get() == this) {
                    child->setParent(nullptr);
                }
            }
        } else {
            // Destruction mode - RefCount to self is dead/0
            for (auto& child : m_children) {
                // Ensure the child knows it's being detached
                child->onDetached();
                // Manually clear the parent pointer since we can't do normal setParent(nullptr)
                child->clearParentDirectly();
            }
        }

        m_children.clear();
        
        // Only invalidate layout if we're not currently being destroyed.
        if (GetRefCount() > 0 && !m_isBeingDestroyed) {
             invalidateLayout();
        }
    }
    
    // Called by Slot::attach
    virtual void addChild(Ref<SWidget> child) {
        if (!child) return;

        // 1. Prevent duplicates
        for (const auto& existing : m_children) {
            if (existing == child) return;
        }

        // 2. Cycle Detection
        if (hasAncestor(child.get())) {
            UILogger::error("CRITICAL: Widget hierarchy cycle detected during SPanel::addChild! Rejecting child to prevent stack overflow.");
            return;
        }

        // 3. Reparenting
        if (auto oldParent = child->getParent()) {
            if (oldParent.get() != this) {
                child->removeFromParent();
            }
        }

        // 4. Set new parent
        child->setParent(this);

        m_children.push_back(child);
        invalidateLayout();
    }
    
    // Called by Slot::detach
    virtual void removeChild(Ref<SWidget> child) {
        if (!child) return;
        auto it = std::remove(m_children.begin(), m_children.end(), child);
        if (it != m_children.end()) {
            if (child->getParent().get() == this) {
                child->setParent(nullptr);
            }
            m_children.erase(it, m_children.end());
            invalidateLayout();
        }
    }

    virtual void onRemoveChild(Ref<SWidget> child) override {
        removeChild(child);
    }

    virtual void replaceChild(Ref<SWidget> oldChild, Ref<SWidget> newChild) {
        if (!oldChild || !newChild || oldChild == newChild) return;
        
        // Base implementation just removes and adds, but derived classes should swap in-slot
        removeChild(oldChild);
        addChild(newChild);
    }

    virtual glm::vec2 computeContentSize() const override {
        return {0, 0};
    }

    //=========================================================================
    // Subtree Tick Propagation - Ensures child animations aren't skipped
    //=========================================================================
    virtual bool needsTick() const override {
        if (SWidget::needsTick()) return true;

        for (const auto& child : m_children) {
            if (child && child->isVisible() && child->needsTick()) {
                return true;
            }
        }

        return false;
    }

    //=========================================================================
    // hitTestChildren - FRAMEWORK FIX: Children-first hit-testing
    //=========================================================================
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        EVisibility v = getVisibility();
        if (v == EVisibility::Collapsed || v == EVisibility::Hidden || v == EVisibility::HitTestInvisible) {
            return nullptr;
        }

        if (isClippedToBounds() && !containsPoint(point)) {
            return nullptr;
        }

        // Use Spatial Index if enabled and valid
        if (m_spatialIndex) {
            Ref<SWidget> found = nullptr;
            m_spatialIndex->queryPoint(point, [&](Ref<SWidget> child) {
                if (child && child->isVisible()) {
                    auto result = child->hitTestChildren(point);
                    if (result) {
                        found = result;
                        return false; // Stop search
                    }
                    EVisibility cv = child->getVisibility();
                    if (cv != EVisibility::SelfHitTestInvisible && cv != EVisibility::HitTestInvisible) {
                        if (child->containsPoint(point)) {
                            found = child;
                            return false; // Stop search
                        }
                    }
                }
                return true; // Continue search
            });
            if (found) return found;
        } else {
            // C++23: Use std::ranges for declarative hit testing
            // Search in reverse order (topmost first) for first child that hits
            auto reverseView = m_children | std::views::reverse;
            auto hitIt = std::ranges::find_if(reverseView,
                [&point](const Ref<SWidget>& child) {
                    if (!child || !child->isVisible()) return false;
                    
                    // Check descendants first (children of children)
                    auto result = child->hitTestChildren(point);
                    if (result) return true;
                    
                    // Do not let a SelfHitTestInvisible child intercept hits if none of its descendants matched
                    EVisibility cv = child->getVisibility();
                    if (cv == EVisibility::SelfHitTestInvisible || cv == EVisibility::HitTestInvisible) {
                        return false;
                    }
                    
                    // Then check the child itself
                    return child->containsPoint(point);
                });
            
            if (hitIt != std::ranges::end(reverseView)) {
                auto& child = *hitIt;
                auto result = child->hitTestChildren(point);
                return result ? result : child;
            }
        }

        if (v == EVisibility::SelfHitTestInvisible) {
            return nullptr;
        }

        if (containsPoint(point)) {
            return AsShared();
        }

        return nullptr;
    }


    virtual void onVisitChildren(std::function<void(Ref<SWidget>)> visitor) override {
        for (const auto& child : m_children) {
            if (child) visitor(child);
        }
    }

    const std::vector<Ref<SWidget>>& getChildren() const { return m_children; }
    std::vector<Ref<SWidget>>& getChildren() { return m_children; }

protected:
    void updateSpatialIndex() {
        if (m_spatialIndex) {
            m_spatialIndex->clear();
            for (const auto& child : m_children) {
                if (child && child->isVisible()) {
                    const auto& geo = child->getGeometry();
                    m_spatialIndex->insert(child, FRect(geo.absolutePosition(), geo.size()));
                }
            }
        }
    }

protected:
    void fixChildParenting() {
        if (m_children.empty()) return;
        
        for (auto& child : m_children) {
            if (child && !child->getParent()) {
                child->setParent(this);
            }
        }
    }

protected:
    std::vector<Ref<SWidget>> m_children;
    std::unique_ptr<FSpatialIndex> m_spatialIndex;
    bool m_isBeingDestroyed = false;
};

// Implement Slot methods here to avoid circular dependency in Slot.h
inline void Slot::attach(Ref<SWidget> inWidget) {
    if (widget == inWidget) return;
    
    // Detach old
    detach();

    widget = inWidget;
    if (widget && Owner) {
        Owner->addChild(widget);
    }
}

inline void Slot::detach() {
    if (widget && Owner) {
        // Warning: This calling back into Owner might be risky during destruction
        // if Owner is partially destroyed. 
        // Ideally, Owner interacts with Slot, not Slot with Owner during destruction.
        // But for runtime replacement, this is needed.
        // For destruction, Owner clears slots/children itself.
        
        // We only remove if the widget's parent is actually the Owner
        // (Double check to be safe)
        if (widget->getParent().get() == Owner) {
             Owner->removeChild(widget);
        } else {
             // Fallback cleanup if parent pointers are messy
             widget->onDetached();
             widget->clearParentDirectly();
        }
    }
    widget.reset();
}

} // namespace Engivix::UI
