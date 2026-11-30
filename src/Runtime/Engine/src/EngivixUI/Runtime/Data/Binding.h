#pragma once

#include "Property.h"
#include <functional>

namespace Engivix::UI {

// ============================================================================
// TBinding<T> - Two-way binding between a property and a widget/component
// ============================================================================
template<typename T>
class TBinding {
public:
    using ToWidgetFunc = std::function<void(const T&)>;
    using FromWidgetFunc = std::function<T()>;
    
    TBinding() = default;
    
    // Create binding between property and widget
    TBinding(TProperty<T>& property, ToWidgetFunc toWidget, FromWidgetFunc fromWidget)
        : m_property(&property)
        , m_toWidget(std::move(toWidget))
        , m_fromWidget(std::move(fromWidget))
    {
        // Subscribe to property changes (Property -> Widget)
        m_handle = m_property->SubscribeAndCall([this](const T& value) {
            if (m_toWidget && !m_isPushing) {
                m_toWidget(value);
            }
        });
    }
    
    // Move only
    TBinding(TBinding&& other) noexcept = default;
    TBinding& operator=(TBinding&& other) noexcept = default;
    
    // No copy
    TBinding(const TBinding&) = delete;
    TBinding& operator=(const TBinding&) = delete;
    
    // Push current widget value to property (Widget -> Property)
    void PullFromWidget() {
        if (m_property && m_fromWidget) {
            m_isPushing = true;
            m_property->Set(m_fromWidget());
            m_isPushing = false;
        }
    }
    
    // Force push property value to widget (Property -> Widget)
    void PushToWidget() {
        if (m_property && m_toWidget) {
            m_toWidget(m_property->Get());
        }
    }
    
    // Unbind
    void Unbind() {
        m_handle.Unbind();
        m_property = nullptr;
    }
    
    bool IsBound() const { return m_property != nullptr && m_handle.IsValid(); }

private:
    TProperty<T>* m_property = nullptr;
    ToWidgetFunc m_toWidget;
    FromWidgetFunc m_fromWidget;
    FPropertyHandle m_handle;
    bool m_isPushing = false;  // Prevent re-entrancy
};

// ============================================================================
// Helper function to create bindings
// ============================================================================
template<typename T>
TBinding<T> MakeBinding(TProperty<T>& property,
                        typename TBinding<T>::ToWidgetFunc toWidget,
                        typename TBinding<T>::FromWidgetFunc fromWidget) {
    return TBinding<T>(property, std::move(toWidget), std::move(fromWidget));
}

// ============================================================================
// FBindingContext - Holds multiple bindings with shared lifetime
// ============================================================================
class FBindingContext {
public:
    template<typename T>
    void Add(TBinding<T>&& binding) {
        m_bindings.push_back(std::make_unique<BindingHolder<T>>(std::move(binding)));
    }
    
    void Clear() {
        m_bindings.clear();
    }
    
    size_t Count() const { return m_bindings.size(); }

private:
    struct IBindingHolder {
        virtual ~IBindingHolder() = default;
    };
    
    template<typename T>
    struct BindingHolder : IBindingHolder {
        TBinding<T> binding;
        BindingHolder(TBinding<T>&& b) : binding(std::move(b)) {}
    };
    
    std::vector<std::unique_ptr<IBindingHolder>> m_bindings;
};

} // namespace Engivix::UI
