#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "HotReload/WidgetPool.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "Core/Declarative/Declarative.h"
#include <vector>
#include <functional>

namespace Engivix::UI {

// ============================================================================
// SListView<T> - Generic Virtualized List
// ============================================================================
template <typename T>
class SListView : public SCompoundWidget {
public:
    using RowGenerator = std::function<Ref<SWidget>(const T&)>;
    
    // --- Public API ---
    template<typename TDerived>
    TDerived& setItems(this TDerived& self, const std::vector<T>& items) {
        self.m_items = items;
        if (self.m_virtualBody) self.m_virtualBody->invalidateLayout();
        self.refresh();
        return self;
    }
    template<typename TDerived>
    TDerived& items(this TDerived& self, const std::vector<T>& items) { return self.setItems(items); }
    
    template<typename TDerived>
    TDerived& onGenerateRow(this TDerived& self, RowGenerator gen) {
        self.m_rowGenerator = gen;
        return self;
    }
    template<typename TDerived>
    TDerived& onGenerate(this TDerived& self, RowGenerator gen) { return self.onGenerateRow(gen); }

    // Callback to update a recycled widget with new data (REQUIRED for pooling)
    template<typename TDerived>
    TDerived& onUpdateRow(this TDerived& self, std::function<void(Ref<SWidget>, const T&)> callback) {
        self.m_onUpdateRow = callback;
        return self;
    }
    template<typename TDerived>
    TDerived& onUpdate(this TDerived& self, std::function<void(Ref<SWidget>, const T&)> callback) { return self.onUpdateRow(callback); }
    
    template<typename TDerived>
    TDerived& rowHeight(this TDerived& self, float h) {
        self.m_rowHeight = h;
        return self;
    }

    template<typename TDerived>
    TDerived& onSelectionChanged(this TDerived& self, std::function<void(int, const T*)> callback) {
        self.m_onSelectionChanged = callback;
        return self;
    }
    template<typename TDerived>
    TDerived& onChanged(this TDerived& self, std::function<void(int, const T*)> callback) { return self.onSelectionChanged(callback); }
    template<typename TDerived>
    TDerived& onChanged(this TDerived& self, std::function<void(int)> callback) {
        self.m_onSelectionChanged = [callback](int idx, const T*) { callback(idx); };
        return self;
    }

    // --- Lifecycle ---
    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        
        auto scrollBox = SNew(SScrollBox);
        m_virtualBody = SNew(SVirtualListBody, this);
        
        scrollBox->setContent(m_virtualBody);
        
        scrollBox->onUserScrolled([this](float offset){
            m_viewOffset = offset;
            m_virtualBody->invalidateLayout(); 
        });
        
        setContent(scrollBox);
    }
    
    virtual glm::vec2 computeContentSize() const override {
        const_cast<SListView*>(this)->construct();
        return {200.0f, 300.0f}; // Default
    }
    
    virtual void onArrangeChildren(const Geometry& geo) override {
        const_cast<SListView*>(this)->construct();
        SCompoundWidget::onArrangeChildren(geo);
    }

private:
    void refresh() {
        // Trigger generic refresh?
        // SScrollBox handles layout, virtual body handles content.
    }

    // Inner class for the virtual scroll area
    class SVirtualListBody : public SPanel {
    public:
        SVirtualListBody(SListView* owner) : m_owner(owner) {
            m_dummySlot.Owner = this;
        }
        
        virtual Slot& addSlot() override { return m_dummySlot; }
        
        // ...
        

        
        virtual glm::vec2 computeContentSize() const override {
            return {10.0f, m_owner->m_items.size() * m_owner->m_rowHeight};
        }
        
        virtual void onArrangeChildren(const Geometry& geo) override {
            m_geometry = geo;

            geo.assertRenderValid();
            const auto& render = geo.getRender();

            // Calculate Visible Range
            float rowH = m_owner->m_rowHeight;
            float viewportH = render.size.y; // Use allotted geometry from parent
            float offset = m_owner->m_viewOffset;

            int firstIdx = (int)(offset / rowH);
            int visibleCount = (int)(viewportH / rowH) + 2; // + buffer

            if (firstIdx < 0) firstIdx = 0;
            int lastIdx = std::min((int)m_owner->m_items.size(), firstIdx + visibleCount);

            // 2. Recycle / Create Widgets
            // Release all active children back to the pool
            for (auto& child : m_children) {
                if (child) m_owner->m_widgetPool.release(child);
            }
            m_children.clear();

            for (int i = firstIdx; i < lastIdx; ++i) {
                const T& item = m_owner->m_items[i];

                // Try to acquire from pool
                Ref<SWidget> rowWidget = m_owner->m_widgetPool.acquire();

                // If we have an update callback and a recycled widget, update it
                if (m_owner->m_onUpdateRow && rowWidget) {
                    m_owner->m_onUpdateRow(rowWidget, item);
                } else if (m_owner->m_rowGenerator && !rowWidget) {
                    // Pool returned nullptr (first time), create new
                    rowWidget = m_owner->m_rowGenerator(item);
                } else if (m_owner->m_rowGenerator) {
                    // Pool gave us a widget but no update callback, we must still update it
                    // This is a fallback - ideally onUpdateRow should be set
                    rowWidget = m_owner->m_rowGenerator(item);
                }

                if (rowWidget) {
                    // Position manually - subtract scroll offset for correct viewport position
                    Geometry childGeo;
                    // Phase 1: Local geometry
                    childGeo.local.localPosition = {0, i * rowH};
                    childGeo.local.size = {render.size.x, rowH};
                    childGeo.local.scale = render.scale;

                    // Phase 2: Compute render geometry (absolute coordinates)
                    childGeo.render.absolutePosition = render.absolutePosition;
                    childGeo.render.absolutePosition.y += (i * rowH);  // SScrollBox handles the scroll offset transformation
                    childGeo.render.size = {render.size.x, rowH};
                    childGeo.render.scale = render.scale;
                    childGeo.render.isValid = true;
                    childGeo.lifecycle = WidgetLifecycle::LayoutValid;

                    rowWidget->arrangeChildren(childGeo);
                    m_children.push_back(rowWidget);
                    rowWidget->setParent(this);
                }
            }
        }
        
        // Override onPaint not needed for clipping as SScrollBox handles it.
        // But we need to ensure child render order? SCompoundWidget handles that.
        virtual void onPaint(const PaintContext& context) const override {
            SPanel::onPaint(context);
        }
        
    private:
        SListView* m_owner;
        Slot m_dummySlot;
    };

    std::vector<T> m_items;
    RowGenerator m_rowGenerator;
    std::function<void(Ref<SWidget>, const T&)> m_onUpdateRow;
    std::function<void(int, const T*)> m_onSelectionChanged;
    TWidgetPool<SWidget> m_widgetPool;
    
    float m_rowHeight = 30.0f;
    float m_viewOffset = 0.0f;
    
    Ref<SVirtualListBody> m_virtualBody;
    bool m_constructed = false;
    
    friend class SVirtualListBody;
};

} // namespace Engivix::UI





