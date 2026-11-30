#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include <vector>
#include <functional>
#include <deque>
#include <cmath>
#include <concepts>
#include <ranges>

namespace Engivix::UI {

// Concept to ensure ItemData is copyable/movable (basic requirement)
template<typename T>
concept ListableItem = std::movable<T> || std::copyable<T>;

/**
 * @brief Virtualized List for rendering large datasets efficiently.
 * Only creates widgets for visible items.
 */
template<ListableItem T>
class SVirtualList : public SCompoundWidget {
public:
    using ItemBuilder = std::move_only_function<Ref<SWidget>(const T&)>;
    using ItemRecycler = std::move_only_function<void(Ref<SWidget>, const T&)>;

    SVirtualList() {
        m_scrollBox = CreateRef<SScrollBox>();
        m_scrollBox->orientation(SScrollBox::EOrientation::Vertical);
        
        // The inner container that holds the virtual items (SVirtualContent equivalent)

        // We handle layout manually in onArrangeChildren of the container? 
        // Or we can just use SVirtualList as the orchestrator.
        
        // Actually, SScrollBox needs a single child content. 
        // We'll use a custom internal widget to act as that content and handle the virtual layout.
        m_virtualContent = CreateRef<SVirtualContent>(this);
        m_scrollBox->setContent(m_virtualContent);
        
        // Forward scroll box to main composition
        setContent(m_scrollBox);
        
        // Hook scroll event to refresh virtualization
        m_scrollBox->onUserScrolled([this](float offset) {
            // Virtual content needs to know offset changed? 
            // Invalidate layout of content to trigger onArrangeChildren
            m_virtualContent->invalidateLayout();
        });
    }

    template<typename TDerived>
    TDerived& data(this TDerived& self, const std::vector<T>& list) {
        self.m_items = list;
        self.refresh();
        return self;
    }
    
    template<typename TDerived>
    TDerived& data(this TDerived& self, std::vector<T>&& list) {
        self.m_items = std::move(list);
        self.refresh();
        return self;
    }

    template<typename TDerived>
    TDerived& itemHeight(this TDerived& self, float h) { 
        self.m_itemHeight = h; 
        self.refresh(); 
        return self; 
    }
    
    template<typename TDerived>
    TDerived& onItemBuild(this TDerived& self, ItemBuilder builder) { 
        self.m_builder = std::move(builder); 
        return self; 
    }
    
    template<typename TDerived>
    TDerived& onItemRecycle(this TDerived& self, ItemRecycler recycler) { 
        self.m_recycler = std::move(recycler); 
        return self; 
    }

    void refresh() {
        m_virtualContent->invalidateLayout();
    }

private:
    // ==============================================================================
    // Internal Virtual Content Widget
    // ==============================================================================
    // Internal Virtual Content Widget
    // ==============================================================================
    class SVirtualContent : public SPanel {  // Changed to SPanel for addChild capability
    public:
        SVirtualContent(SVirtualList* owner) : m_owner(owner) {
            m_dummySlot.Owner = this;
        }

        virtual Slot& addSlot() override { return m_dummySlot; }
    


        virtual glm::vec2 computeDesiredSize() const override {
            // Total height = numItems * itemHeight
            float h = m_owner->m_items.size() * m_owner->m_itemHeight;
            // Width is flexible (0 or passed down?)
            // SScrollBox asks for desired size to determine scrollable area.
            return {100.0f, h}; 
        }

        virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
            // This is where magic happens
            // 1. Determine Visible Range based on ScrollBox offset
            float scrollOffset = m_owner->m_scrollBox->getScrollOffset();
            float viewportHeight = m_owner->m_scrollBox->getViewportSize(); // Helper we added or need to access? 
            // SScrollBox::getViewportSize() is private? Check SScrollBox.h. 
            // Actually SScrollBox might not expose it publicly easily. 
            // Workaround: allottedGeometry IS the "content" geometry. 
            // In SScrollBox::onArrangeChildren, it positions content at -scrollOffset.
            // So allottedGeometry.absolutePosition.y is shifted.
            
            // Wait, allottedGeometry passed to Content in SScrollBox is:
            // Pos = 0 - scrollOffset (relative to scrollbox)
            // Size = ContentSize (huge)
            
            // We need the Viewport Size (the visible window). 
            // We can get it from the ScrollBox logic, but it's tricky if private.
            // Let's assume standard behavior: Viewport Height is what the ScrollBox allotted to itself (mostly).
            
            // For now, let's look at what we are given.
            // allocatedGeometry.size.y is the Total Content Height (huge).
            
            // We need to know "where is the window".
            // Since we are inside SScrollBox, our Y position relative to Parent (ScrollBox) is -scrollOffset.
            // But onArrangeChildren gives us local geometry usually? No, allotted is valid for us.
            
            // Let's use the m_scrollBox->getScrollOffset() which is public.
            // And we need the Viewport Height. 
            // The ScrollBox geometry itself has the Viewport Size.
            const auto& sbGeo = m_owner->m_scrollBox->getAllottedGeometry();
            viewportHeight = sbGeo.size.y; 
            
            // Calculate indices
            float itemH = m_owner->m_itemHeight;
            if (itemH <= 0.1f) return; // Safety

            int startIdx = static_cast<int>(floor(scrollOffset / itemH));
            int endIdx = static_cast<int>(ceil((scrollOffset + viewportHeight) / itemH));
            
            // Clamp
            startIdx = std::max(0, startIdx);
            endIdx = std::min(static_cast<int>(m_owner->m_items.size()), endIdx); // Exclusive
            
            // 1. Identify currently active widgets that are outside the new range (to move to pool)
            // Implementation detail: We simply clear active list and treat ALL previous active widgets as "potentially reusable".
            // Then we pick from this list or the pool.
            
            // Move all current active widgets to the pool (or a temp list)
            std::vector<Ref<SWidget>> usable = std::move(m_activeWidgets);
            // Also include existing pool
            usable.insert(usable.end(), m_pool.begin(), m_pool.end());
            
            m_activeWidgets.clear();
            m_children.clear();
            m_pool.clear(); // We cleared it into 'usable'
            
            // 2. Build/Recycle widgets for the new range
            for (auto i : std::views::iota(startIdx, endIdx)) {
                Ref<SWidget> widget;
                
                if (!usable.empty()) {
                    widget = usable.back();
                    usable.pop_back();
                    
                    // Recycle callback
                    if (m_owner->m_recycler) {
                        m_owner->m_recycler(widget, m_owner->m_items[i]);
                    }
                } else {
                    // Create new
                    if (m_owner->m_builder) {
                        widget = m_owner->m_builder(m_owner->m_items[i]);
                    }
                }
                
                if (widget) {
                    m_activeWidgets.push_back(widget);
                    addChild(widget);
                    
                    // Arrange
                    Geometry childGeo;
                    childGeo.size = {allottedGeometry.size.x, itemH};
                    childGeo.scale = allottedGeometry.scale;
                    childGeo.absolutePosition.x = allottedGeometry.absolutePosition.x;
                    childGeo.absolutePosition.y = allottedGeometry.absolutePosition.y + (i * itemH);
                    
                    widget->arrangeChildren(childGeo);
                }
            }
            
            // 3. Return remaining unused widgets to pool
            m_pool = std::move(usable);
            
            // Cap pool size to avoid infinite growth? (e.g. 20 extra items)
            if (m_pool.size() > 50) {
                 m_pool.resize(50);
            } 
        }

    private:
        SVirtualList* m_owner;
        std::vector<Ref<SWidget>> m_activeWidgets;
        std::vector<Ref<SWidget>> m_pool; 
        
        Slot m_dummySlot;
    };

    Ref<SScrollBox> m_scrollBox;
    Ref<SVirtualContent> m_virtualContent;
    
    std::vector<T> m_items;
    float m_itemHeight = 24.0f;
    
    ItemBuilder m_builder;
    ItemRecycler m_recycler;
};

} // namespace Engivix::UI




