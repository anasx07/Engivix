#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <vector>
#include <unordered_map>
#include "EngivixUI/Runtime/Core/Geometry/LayoutConstraints.h"

namespace Engivix::UI {

// Anchor definitions for layout
struct FAnchor {
    glm::vec2 min{0,0};
    glm::vec2 max{0,0};
    
    FAnchor() = default;
    FAnchor(float minX, float minY, float maxX, float maxY) : min(minX, minY), max(maxX, maxY) {}
    FAnchor(const glm::vec2& min_, const glm::vec2& max_) : min(min_), max(max_) {}
    
    static FAnchor TopLeft() { return {{0,0}, {0,0}}; }
    static FAnchor TopRight() { return {{1,0}, {1,0}}; }
    static FAnchor BottomLeft() { return {{0,1}, {0,1}}; }
    static FAnchor BottomRight() { return {{1,1}, {1,1}}; }
    static FAnchor Center() { return {{0.5f,0.5f}, {0.5f,0.5f}}; }
    static FAnchor Fill() { return {{0,0}, {1,1}}; }
    
    // Check if this is a "stretching" anchor (min != max)
    bool isStretchingX() const { return min.x != max.x; }
    bool isStretchingY() const { return min.y != max.y; }
};

class ENG_UI_CORE_API SConstraintCanvas : public SPanel {
public:
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    virtual glm::vec2 computeContentSize() const override;
    virtual void onPaint(const PaintContext& context) const override;
    virtual bool shouldYogaRecurseChildren() const override { return false; }

    // Required by SPanel
    virtual Slot& addSlot() override {
        static Slot dummy;
        return dummy;
    }
    
    // Generic add child override
    virtual void addChild(Ref<SWidget> child) override {
        SPanel::addChild(child); // SPanel handles reparenting and invalidation
    }

    // Modern Operator << for shorthand additions
    SConstraintCanvas& addWidget(Ref<SWidget> widget) {
        this->addChild(widget);
        return *this;
    }

    SConstraintCanvas& operator<<(Ref<SWidget> widget) {
        this->addChild(widget);
        return *this;
    }

    virtual void replaceChild(Ref<SWidget> oldChild, Ref<SWidget> newChild) override {
        if (!oldChild || !newChild || oldChild == newChild) return;

        bool found = false;
        for (auto& child : m_children) {
            if (child == oldChild) {
                if (oldChild->getParent().get() == this) {
                    oldChild->setParent(nullptr);
                }

                child = newChild;

                newChild->setParent(this);

                found = true;
                break;
            }
        }

        if (found) {
            invalidateLayout();
        }
    }
    
    // Anchor-based add slot (Compatibility API)
    SConstraintCanvas& addSlot(Ref<SWidget> child, const FAnchor& anchor, const glm::vec2& offset, const glm::vec2& size = {0,0}, const glm::vec2& pivot = {0.0f, 0.0f}) {
        if (!child) return *this;
        
        addChild(child);
        if (pivot.x != 0.0f || pivot.y != 0.0f) {
            m_childPivots[child.get()] = pivot;
        }
        
        // Convert Anchor+Offset+Size to Constraints
        auto& c = child->constraints();
        
        // X Axis
        if (anchor.isStretchingX()) {
            c.left(Layout::Relative(anchor.min.x, offset.x));
            c.right(Layout::Relative(1.0f - anchor.max.x, size.x));
        } else {
            // Point Anchor
            c.left(Layout::Relative(anchor.min.x, offset.x));
            
            // Width = constant (size.x)
            if (size.x > 0) {
                c.width(Layout::Absolute(size.x));
            }
        }
        
        // Y Axis
        if (anchor.isStretchingY()) {
            c.top(Layout::Relative(anchor.min.y, offset.y));
            c.bottom(Layout::Relative(1.0f - anchor.max.y, size.y));
        } else {
            c.top(Layout::Relative(anchor.min.y, offset.y));
            if (size.y > 0) {
                c.height(Layout::Absolute(size.y));
            }
        }
        
        return *this;
    }
    
    virtual void onVisitChildren(std::function<void(Ref<SWidget>)> visitor) override {
        for (auto& child : m_children) {
            visitor(child);
        }
    }

private:
    // m_children inherited from SPanel
    Geometry m_canvasGeometry; // Stored from onArrangeChildren for reliable paint access
    std::unordered_map<const SWidget*, glm::vec2> m_childPivots;
};

} // namespace Engivix::UI
