#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include <vector>
#include <deque>
#include <functional>
#include <unordered_map>

namespace Engivix::UI {

// Helper class to act as the massive content pane
class SVirtualContent : public SCompoundWidget {
public:
    void setTotalSize(float w, float h) {
        m_totalWidth = w;
        m_totalHeight = h;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        return {m_totalWidth, m_totalHeight};
    }
    
    // We override onArrangeChildren to position active items explicitly
    // The items are added as children of this widget
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        // We do typically let CompoundWidget arrange, but we manually control children positions
        // in the VirtualList logic. 
        // However, standard SCompoundWidget/SPanel arrange logic might try to stack them.
        // We probably want manual control.
        // Actually, if we use a custom slot or just absolute offsets...
        // Let's rely on the VirtualList to SetPadding or SetRenderTransform on children? 
        // Or simpler: This widget acts as a Canvas.
        
        m_AllottedGeometry = allottedGeometry;
        
        for (size_t i = 0; i < m_children.size(); ++i) {
            auto& child = m_children[i];
            if (child->getVisibility() == EVisibility::Collapsed) continue;
            
            // We expect the child to have been positioned logic-side, 
            // but effectively we need to know WHERE to put it.
            // Let's assume the mapped widgets map stores the Desired Y position via a helper?
            // Or we store a map of Child -> Rect.
            // Simple approach: The SVirtualList manages the children list AND their 'slots'.
            // SCompoundWidget doesn't really have "Slots" with absolute coords unless we use SCanvas (not standard here).
            // Let's assume we can set a "RenderOffset" or "Padding" on the child instance wrapper?
            
            // BETTER IDEA: SVirtualContent just arranges children based on their Tag/MetaData?
            // Or we just calculate it here. But we don't know the index here easily.
            
            // ALTERNATIVE: SVirtualList *IS* the arranger.
            // But SVirtualList wraps SScrollBox. SScrollBox wraps SVirtualContent.
            // SScrollBox calls arrange on SVirtualContent.
            
            // So we need SVirtualContent to delegate back to VirtualList?
            if (m_arrangeCallback) m_arrangeCallback(allottedGeometry, child);
        }
    }
    
    std::function<void(const Geometry&, Ref<SWidget>)> m_arrangeCallback;

private:
    float m_totalWidth = 100.0f;
    float m_totalHeight = 100.0f;
};

// ============================================================================
// SVirtualList - Efficiently renders large lists by recycling widgets
// ============================================================================
template<typename ItemType>
class SVirtualList : public SCompoundWidget {
public:
    using FOnItemBuild = std::function<Ref<SWidget>(const ItemType&)>;
    using FOnItemRecycle = std::function<void(Ref<SWidget>, const ItemType&)>;

    SVirtualList() {
        m_scrollBox = CreateRef<SScrollBox>();
        m_content = CreateRef<SVirtualContent>();
        
        // Setup specialized arrangement
        m_content->m_arrangeCallback = [this](const Geometry& allGeo, Ref<SWidget> child) {
            int index = -1;
            auto it = m_widgetToIndex.find(child.get());
            if (it != m_widgetToIndex.end()) {
                index = it->second;
            }
            
            if (index != -1) {
                glm::vec2 desired = child->computeDesiredSize();
                Geometry childGeo = allGeo;
                childGeo.absolutePosition.y = allGeo.absolutePosition.y + (index * m_itemHeight);
                childGeo.size.y = m_itemHeight;
                // childGeo.size.x = allGeo.size.x; // Full width
                
                child->arrangeChildren(childGeo);
            }
        };

        m_scrollBox->setContent(m_content);
        
        // Hook scroll
        m_scrollBox->onUserScrolled([this](float offset) {
            updateVisibleItems();
        });
        
        setContent(m_scrollBox);
    }
    
    SVirtualList& itemHeight(float h) {
        m_itemHeight = h;
        refreshSize();
        return *this;
    }
    
    SVirtualList& data(const std::vector<ItemType>& items) {
        m_items = &items; // Reference
        refreshSize();
        return *this;
    }
    
    // Own copy of data
    SVirtualList& dataCopy(const std::vector<ItemType>& items) {
        m_ownedItems = items;
        m_items = &m_ownedItems;
        refreshSize();
        return *this;
    }

    SVirtualList& onItemBuild(FOnItemBuild builder) {
        m_onItemBuild = builder;
        return *this;
    }
    
    SVirtualList& onItemRecycle(FOnItemRecycle recycler) {
        m_onItemRecycle = recycler;
        return *this;
    }
    
    // Force refresh
    void refresh() {
        // Clear all active -> recycle
        for (auto& pair : m_activeWidgets) {
            m_content->removeChild(pair.second);
            // Don't necessarily recycle if data changed drastically, but let's be safe
            // Actually probably safer to just clear purely
        }
        m_activeWidgets.clear();
        m_widgetToIndex.clear();
        m_recycledWidgets.clear(); // Clear pool too if refreshing structure
        
        refreshSize();
        updateVisibleItems();
    }
    
    // --- Lifecycle ---
    virtual void onTick(float deltaTime) override {
        SCompoundWidget::onTick(deltaTime);
        // Also check if size changed / scroll changed implicitly
        // SScrollBox updates physics in Tick, so we should update visible items there too
        updateVisibleItems();
    }
    
     virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        SCompoundWidget::onArrangeChildren(allottedGeometry);
        // Important: First arrange might set the viewport size for ScrollBox
        // which determines visibility
        updateVisibleItems();
    }

private:
    void refreshSize() {
        if (m_items) {
            float totalH = m_items->size() * m_itemHeight;
            m_content->setTotalSize(100.0f, totalH); // Width expanded by parent
        }
    }

    void updateVisibleItems() {
        if (!m_items || !m_onItemBuild) return;

        float scrollOffset = m_scrollBox->getScrollOffset();
        const Geometry& scrollGeo = m_scrollBox->getAllottedGeometry();
        float viewportHeight = scrollGeo.size.y;
        
        if (viewportHeight <= 0) return; // Not visible yet

        int count = static_cast<int>(m_items->size());
        
        // Calculate visible range
        int startIndex = static_cast<int>(scrollOffset / m_itemHeight);
        int endIndex = static_cast<int>((scrollOffset + viewportHeight) / m_itemHeight) + 1;
        
        startIndex = std::max(0, startIndex);
        endIndex = std::min(count - 1, endIndex);
        
        // 1. Identify items going out of view
        std::vector<int> toRemove;
        for (auto& pair : m_activeWidgets) {
            int idx = pair.first;
            if (idx < startIndex || idx > endIndex) {
                toRemove.push_back(idx);
            }
        }
        
        // 2. Recycle them
        for (int idx : toRemove) {
            auto w = m_activeWidgets[idx];
            m_widgetToIndex.erase(w.get());
            m_content->removeChild(w); // Remove from visual tree
            m_activeWidgets.erase(idx);
            m_recycledWidgets.push_back(w);
        }
        
        // 3. Create/Reuse items coming into view
        for (int i = startIndex; i <= endIndex; ++i) {
            if (m_activeWidgets.find(i) == m_activeWidgets.end()) {
                // Not active, need widget
                Ref<SWidget> widget;
                
                if (!m_recycledWidgets.empty()) {
                    widget = m_recycledWidgets.back();
                    m_recycledWidgets.pop_back();
                    
                    // Recycle callback
                    if (m_onItemRecycle) {
                        m_onItemRecycle(widget, (*m_items)[i]);
                    }
                } else {
                    // Build new
                    widget = m_onItemBuild((*m_items)[i]);
                }
                
                if (widget) {
                    m_activeWidgets[i] = widget;
                    m_widgetToIndex[widget.get()] = i;
                    m_content->addChild(widget);
                }
            }
        }
    }

    Ref<SScrollBox> m_scrollBox;
    Ref<SVirtualContent> m_content;
    
    // Data
    const std::vector<ItemType>* m_items = nullptr;
    std::vector<ItemType> m_ownedItems;
    
    float m_itemHeight = 30.0f;
    
    // Callbacks
    FOnItemBuild m_onItemBuild;
    FOnItemRecycle m_onItemRecycle;
    
    // State
    std::unordered_map<int, Ref<SWidget>> m_activeWidgets;
    std::unordered_map<SWidget*, int> m_widgetToIndex;
    std::vector<Ref<SWidget>> m_recycledWidgets;
};

} // namespace Engivix::UI





