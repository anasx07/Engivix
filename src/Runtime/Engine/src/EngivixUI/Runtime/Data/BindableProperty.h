#pragma once

#include "Property.h"
#include "Binding.h"
#include <functional>
#include <memory>
#include <type_traits>

namespace Engivix::UI {

/**
 * @brief A property wrapper that provides automatic UI binding with invalidation.
 * 
 * TBindableProperty extends TProperty with:
 * - Automatic widget invalidation on change
 * - Two-way binding helpers
 * - Integration with IPropertyVisitor for inspector panels
 * 
 * Usage:
 * @code
 * // In your class
 * TBindableProperty<float> opacity{1.0f, "opacity"};
 * TBindableProperty<glm::vec3> position{glm::vec3(0.0f), "position"};
 * 
 * // Bind to widget (automatic two-way sync)
 * opacity.BindToWidget(mySlider, &SSlider::value, &SSlider::onValueChanged);
 * 
 * // Or use with inspector
 * void inspect(IPropertyVisitor& v) override {
 *     v.property("Opacity", opacity);
 * }
 * @endcode
 */
template<typename T>
class TBindableProperty : public TProperty<T> {
public:
    using ValueType = T;
    using OnChangeCallback = std::function<void(const T&)>;
    
    // Default constructor
    TBindableProperty() : TProperty<T>() {}
    
    // Constructor with initial value
    explicit TBindableProperty(const T& initialValue, std::string name = "")
        : TProperty<T>(initialValue)
        , m_name(std::move(name))
    {}
    
    // Constructor with initial value and on-change callback
    TBindableProperty(const T& initialValue, std::string name, OnChangeCallback onChange)
        : TProperty<T>(initialValue)
        , m_name(std::move(name))
        , m_onChange(std::move(onChange))
    {}
    
    // Set value and trigger callbacks
    void Set(const T& value) {
        if (this->Get() != value) {
            TProperty<T>::Set(value);
            triggerOnChange(value);
        }
    }
    
    void Set(T&& value) {
        if (this->Get() != value) {
            TProperty<T>::Set(std::move(value));
            triggerOnChange(this->Get());
        }
    }
    
    // Assignment operators
    TBindableProperty& operator=(const T& value) {
        Set(value);
        return *this;
    }
    
    TBindableProperty& operator=(T&& value) {
        Set(std::move(value));
        return *this;
    }
    
    // Property name (for inspector display)
    const std::string& getName() const { return m_name; }
    void setName(const std::string& name) { m_name = name; }
    
    // Set external on-change callback
    void setOnChange(OnChangeCallback callback) {
        m_onChange = std::move(callback);
    }
    
    // Bind to a widget (two-way binding)
    // WidgetType must have: a getter method, and an onChanged signal
    template<typename WidgetType, typename GetterFunc, typename SetterFunc>
    [[nodiscard]] FPropertyHandle BindToWidget(WidgetType* widget, GetterFunc getter, SetterFunc setter) {
        static_assert(std::is_invocable_v<GetterFunc, WidgetType>, "Getter must be invocable on WidgetType");
        
        // Set initial value to widget
        (widget->*getter)(this->Get());
        
        // Subscribe to property changes -> update widget
        auto handle = this->Subscribe([widget, getter](const T& value) {
            (widget->*getter)(value);
        });
        
        // Connect widget's onValueChanged -> update property
        (widget->*setter)([this](const T& value) {
            Set(value);
        });
        
        return handle;
    }
    
    // One-way binding (property -> widget only)
    template<typename WidgetType, typename SetterFunc>
    [[nodiscard]] FPropertyHandle BindToOneWay(WidgetType* widget, SetterFunc setter) {
        // Set initial value
        (widget->*setter)(this->Get());
        
        // Subscribe to property changes -> update widget
        return this->Subscribe([widget, setter](const T& value) {
            (widget->*setter)(value);
        });
    }
    
    // Create a two-way binding with custom functions
    [[nodiscard]] FPropertyHandle Bind(
        std::function<void(const T&)> updateWidget,
        std::function<void(std::function<void(const T&)>)> connectWidgetSignal
    ) {
        // Set initial value
        updateWidget(this->Get());
        
        // Property -> Widget
        auto handle = this->Subscribe([updateWidget](const T& value) {
            updateWidget(value);
        });
        
        // Widget -> Property
        connectWidgetSignal([this](const T& value) {
            Set(value);
        });
        
        return handle;
    }

private:
    std::string m_name;
    OnChangeCallback m_onChange;
    
    void triggerOnChange(const T& value) {
        if (m_onChange) {
            m_onChange(value);
        }
    }
};

// ============================================================================
// Common bindable property type aliases
// ============================================================================
using FBindableFloat = TBindableProperty<float>;
using FBindableInt = TBindableProperty<int>;
using FBindableBool = TBindableProperty<bool>;
using FBindableString = TBindableProperty<std::string>;
using FBindableVec3 = TBindableProperty<glm::vec3>;
using FBindableVec2 = TBindableProperty<glm::vec2>;
using FBindableColor = TBindableProperty<glm::vec4>;

// ============================================================================
// Helper macros for property declaration
// ============================================================================
#define BINDABLE_PROPERTY(Type, Name, DefaultValue) \
    TBindableProperty<Type> Name{DefaultValue, #Name}

#define BINDABLE_PROPERTY_WITH_CALLBACK(Type, Name, DefaultValue, Callback) \
    TBindableProperty<Type> Name{DefaultValue, #Name, [this](const Type& v) Callback}

} // namespace Engivix::UI
