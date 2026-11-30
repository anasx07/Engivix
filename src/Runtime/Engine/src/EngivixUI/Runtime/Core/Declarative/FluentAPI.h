#pragma once

#include <memory>
#include <type_traits>
#include <utility>
#include <functional>

namespace Engivix::UI {

//=============================================================================
// EngivixUI - Unified Fluent API Standard
//=============================================================================
//
// PROBLEM: Fragmented fluent API with 4+ competing patterns
// - Manual fluent setters returning *this
// - TDeclarativeBuilder with operator| lambda syntax
// - operator[] for child widgets (inconsistent)
// - operator+ for slots (panel syntax)
// - operator<< (missing in TDeclarativeBuilder)
// - Legacy forwarders (duplicating invoke/call)
//
// SOLUTION: Unified standard with clear patterns
//
//=============================================================================

// Forward declarations
class SWidget;
class SPanel;

//=============================================================================
// Pattern 1: Widget Fluent Setters (Manual)
//=============================================================================
//
// For widget-specific properties that return WidgetType& for chaining
//
// EXAMPLE:
//   class SButton : public SCompoundWidget {
//   public:
//       SButton& text(const std::string& t) {
//           m_text = t;
//           return *this;
//       }
//   };
//
// USAGE:
//   auto btn = SNew(SButton).text("Click");
//   btn->text("New");  // Direct access
//
// WHEN TO USE:
// - Widget-specific properties
// - Performance-critical paths (avoids builder overhead)
// - Properties that require custom logic
//
//=============================================================================

//=============================================================================
// Pattern 2: TDeclarativeBuilder (Universal)
//=============================================================================
//
// Wraps any widget and provides:
// - operator| for lambda configuration
// - operator[] for child widgets
// - operator+ for slots and widget addition
// - operator<< for widget streaming (NEW)
// - invoke()/call() for universal method forwarding
//
// EXAMPLE:
//   auto btn = SNew(SButton)
//       | [](auto& w) { w.text("Click").color(RED); }
//       | [](auto& w) { w.onClicked([]{ handleClick(); }); };
//
// USAGE:
//   auto panel = SNew(SVerticalBox)
//       << SNew(SButton).text("Button 1")
//       << SNew(SButton).text("Button 2");
//
// WHEN TO USE:
// - Complex multi-step configuration
// - When you need operator<< streaming syntax
// - Universal method forwarding via call()/invoke()
//
//=============================================================================

//=============================================================================
// Pattern 3: Slot Fluent API (CRTP Mixin)
//=============================================================================
//
// TSlotFluentAPI provides standard slot setters via CRTP
//
// EXAMPLE:
//   struct BoxSlot : public TSlotFluentAPI<BoxSlot> {
//       Ref<SWidget> widget;
//       HAlign horizontalAlignment = HAlign::Fill;
//       // ...
//   };
//
// USAGE:
//   SNew(SVerticalBox) + BoxSlot()[SNew(SButton)].padding(10).hAlign(HAlign::Center);
//
// WHEN TO USE:
// - Panel slot configuration
// - Layout properties (padding, alignment, flex)
//
//=============================================================================

//=============================================================================
// FLUENT SETTER GUIDELINES
//=============================================================================
//
// 1. NAMING CONVENTIONS
//    - Property setters: propertyName(value) → returns WidgetType&
//      Example: text("Hello"), color(RED), padding(10)
//
//    - Event handlers: onEventName(handler) → returns WidgetType&
//      Example: onClicked([]{ ... }), onHovered([]{ ... })
//
//    - Boolean properties: isPropertyName() for getter, propertyName(bool) for setter
//      Example: isEnabled(), enabled(true)
//
// 2. RETURN TYPE
//    - ALWAYS return WidgetType& (not auto, not void)
//    - Enables chaining: button.text("Hi").color(RED).onClicked(handler)
//
// 3. METHOD vs SETTER
//    - Prefer fluent setters for properties
//    - Use void methods for actions (performAction(), updateLayout())
//
// 4. OVERLOADS
//    - Support multiple overloads for convenience
//    - Example: padding(float), padding(float, float), padding(const FMargin&)
//
// 5. STYLE METHODS (No More Pointers!)
//    - OLD (deprecated): style(const Style* s) - confusing overload
//    - NEW: style(const Style& s) - single, clear overload
//    - Use std::optional or explicit resetStyle() for nullable case
//
// 6. REACTIVE ATTRIBUTES
//    - Accept TAttribute<T> for reactive properties
//    - Example: text(const TAttribute<std::string>& t)
//
//=============================================================================

//=============================================================================
// HELPER MACROS (Optional - for reducing boilerplate)
//=============================================================================

// Define a fluent setter with auto return type deduction
// Usage: ENG_UI_FLUENT_SETTER(Button, text, m_text)
#define ENG_UI_FLUENT_SETTER(WidgetType, MethodName, Member) \
    WidgetType& MethodName(decltype(Member) value) { \
        Member = std::move(value); \
        return *this; \
    }

// Define a fluent setter with a custom type
// Usage: ENG_UI_FLUENT_SETTER_TYPE(Button, text, std::string, m_text)
#define ENG_UI_FLUENT_SETTER_TYPE(WidgetType, MethodName, Type, Member) \
    WidgetType& MethodName(Type value) { \
        Member = std::move(value); \
        return *this; \
    }

// Define both fluent setter and traditional setter
// Usage: ENG_UI_SETTER_PAIR(Button, text, std::string, m_text)
#define ENG_UI_SETTER_PAIR(WidgetType, MethodName, Type, Member) \
    void set##MethodName(Type value) { Member = std::move(value); } \
    WidgetType& MethodName(Type value) { \
        Member = std::move(value); \
        return *this; \
    }

//=============================================================================
// DEPRECATION MARKERS
//=============================================================================
//
// Mark deprecated patterns for migration:
//
// [[deprecated("Use .call(&Widget::method, args) or .invoke(&Widget::method, args) instead")]]
// template<typename Arg>
// TDeclarativeBuilder<T>& legacyMethod(Arg&& arg);
//
// [[deprecated("Use style(const Style&) instead")]]
// WidgetType& style(const Style* s);
//
//=============================================================================

//=============================================================================
// MIGRATION GUIDE
//=============================================================================
//
// FROM LEGACY FORWARDERS (to be removed):
//   SNew(SButton).text("Click").color(RED)
//
// TO UNIVERSAL FORWARDING:
//   SNew(SButton).call(&SButton::setText, "Click").call(&SButton::setColor, RED)
//
// TO LAMBDA BUILDER:
//   SNew(SButton) | [](auto& b) { b.text("Click").color(RED); }
//
// TO DIRECT WIDGET ACCESS (no chaining):
//   auto btn = SNew(SButton);
//   btn->setText("Click");
//
//=============================================================================

//=============================================================================
// QUICK REFERENCE
//=============================================================================
//
// Pattern                | Syntax                          | When to Use
// -----------------------|---------------------------------|-------------------
// Manual fluent setter   | .text("Click")                  | Widget properties
// Lambda builder (|)     | | [](auto& w) { w.text("Hi"); } | Complex setup
// Method call (.call)    | .call(&SButton::setText, "Hi")  | Any method
// Method invoke          | .invoke(&SButton::setText, "Hi")| Any method
// Direct access (->)     | ->setText("Hi")                 | One-off, no chain
// Slot operator[]        | Slot()[widget]                  | Slot configuration
// Slot operator+         | Panel + Slot()[widget]          | Adding to panel
// Streaming (<<)         | Panel << SNew(Child)            | Adding children
//
//=============================================================================

} // namespace Engivix::UI
