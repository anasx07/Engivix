#pragma once

#include <memory>
#include <vector>
#include <functional>

namespace Engivix::UI {

// ============================================================================
// TWidgetPool - Object pool for widget recycling
// Optimizes performance for lists with thousands of items by reusing widgets
// ============================================================================
template<typename T>
class TWidgetPool {
public:
    using WidgetPtr = std::shared_ptr<T>;
    using FactoryFunc = std::function<WidgetPtr()>;
    using ResetFunc = std::function<void(WidgetPtr&)>;
    
    // Constructor with factory function
    TWidgetPool(FactoryFunc factory = nullptr, ResetFunc reset = nullptr)
        : m_factory(factory), m_resetFunc(reset) {}
    
    // Set factory function for creating new widgets
    void setFactory(FactoryFunc factory) {
        m_factory = factory;
    }
    
    // Set reset function called when widget is released back to pool
    void setResetFunc(ResetFunc reset) {
        m_resetFunc = reset;
    }
    
    // Acquire a widget from the pool (creates new if none available)
    WidgetPtr acquire() {
        if (!m_available.empty()) {
            WidgetPtr widget = m_available.back();
            m_available.pop_back();
            m_inUse.push_back(widget);
            return widget;
        }
        
        // Create new widget
        WidgetPtr widget;
        if (m_factory) {
            widget = m_factory();
        } else {
            widget = std::make_shared<T>();
        }
        
        m_inUse.push_back(widget);
        m_totalCreated++;
        return widget;
    }
    
    // Release a widget back to the pool
    void release(WidgetPtr widget) {
        if (!widget) return;
        
        // Remove from in-use list
        auto it = std::find(m_inUse.begin(), m_inUse.end(), widget);
        if (it != m_inUse.end()) {
            m_inUse.erase(it);
        }
        
        // Reset widget state if reset function provided
        if (m_resetFunc) {
            m_resetFunc(widget);
        }
        
        // Add to available pool
        m_available.push_back(widget);
    }
    
    // Release all widgets back to the pool
    void releaseAll() {
        for (auto& widget : m_inUse) {
            if (m_resetFunc) {
                m_resetFunc(widget);
            }
            m_available.push_back(widget);
        }
        m_inUse.clear();
    }
    
    // Clear the pool (destroys all pooled widgets)
    void clear() {
        m_available.clear();
        m_inUse.clear();
    }
    
    // Pre-allocate widgets
    void reserve(size_t count) {
        while (m_available.size() + m_inUse.size() < count) {
            WidgetPtr widget;
            if (m_factory) {
                widget = m_factory();
            } else {
                widget = std::make_shared<T>();
            }
            m_available.push_back(widget);
            m_totalCreated++;
        }
    }
    
    // Pool statistics
    size_t availableCount() const { return m_available.size(); }
    size_t inUseCount() const { return m_inUse.size(); }
    size_t totalCount() const { return m_available.size() + m_inUse.size(); }
    size_t totalCreated() const { return m_totalCreated; }
    
    // Access all in-use widgets (for iteration/update)
    const std::vector<WidgetPtr>& getInUse() const { return m_inUse; }
    std::vector<WidgetPtr>& getInUse() { return m_inUse; }

private:
    std::vector<WidgetPtr> m_available;  // Widgets ready to be reused
    std::vector<WidgetPtr> m_inUse;      // Currently active widgets
    FactoryFunc m_factory;
    ResetFunc m_resetFunc;
    size_t m_totalCreated = 0;
};

} // namespace Engivix::UI
