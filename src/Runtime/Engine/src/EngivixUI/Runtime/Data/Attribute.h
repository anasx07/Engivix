#pragma once

#include <functional>
#include <variant>
#include <optional>
#include <memory>
#include <concepts>
#include <type_traits>
#include <utility>
#include <string>
#include <glm/glm.hpp>
#include "ColorUtils.h"

namespace Engivix::UI {

/**
 * @brief Base template for Named Arguments in Slate-style Declarative UI.
 * Directly mirrors Unreal Engine 5.8 Slate TSlateBaseNamedArgs.
 */
template<typename WidgetType>
struct TSlateBaseNamedArgs {
    using WidgetArgsType = TSlateBaseNamedArgs<WidgetType>;
};

/**
 * @brief Slate-style reactive property binding.
 * Reverse-engineered from Unreal Engine 5.8 Slate (UnrealEditor-SlateCore.dll).
 * 
 * TAttribute allows a widget property (e.g., Label Text, Button Enabled state, Color) 
 * to be bound to:
 * 1. A static literal value (T)
 * 2. A dynamic getter lambda or delegate (std::function<T()>)
 * 3. A member function pointer on an object (InUserObject, &Class::Method)
 * 4. A reactive signal (TReactive<T>)
 * 
 * Includes dirty checking (CheckAndResetDirty) to prune paint/layout invalidation
 * if evaluated values have not changed.
 */
template<typename T>
class TAttribute {
public:
    // Default constructor (unset)
    TAttribute() : m_value(T{}), m_isSet(false) {}
    
    // Construct from static value
    TAttribute(const T& value) : m_value(value), m_isSet(true) {}
    TAttribute(T&& value) : m_value(std::move(value)), m_isSet(true) {}

    // Special constructor for hex strings (for glm::vec4 color attributes)
    TAttribute(const char* hexStr) requires std::is_same_v<T, glm::vec4> 
        : m_value(Engivix::UI::hex(hexStr)), m_isSet(true) {}
    
    // Construct from a dynamic getter (std::function)
    TAttribute(std::function<T()> getter) : m_getter(std::move(getter)), m_isSet(true) {}

    // Construct from raw pointer + member function (const method)
    template<typename UserClass>
    TAttribute(UserClass* InUserObject, T (UserClass::*InFunc)() const)
        : m_isSet(true) {
        Bind(InUserObject, InFunc);
    }

    // Construct from raw pointer + member function (non-const method)
    template<typename UserClass>
    TAttribute(UserClass* InUserObject, T (UserClass::*InFunc)())
        : m_isSet(true) {
        Bind(InUserObject, InFunc);
    }

    // Reactive binding constructor: binds getter to read from any reactive signal with .Get()
    template<typename ReactiveT>
    requires (!std::is_base_of_v<TAttribute, std::decay_t<ReactiveT>> &&
              !std::is_same_v<std::decay_t<ReactiveT>, std::function<T()>> &&
              requires(const ReactiveT& r) { { r.Get() } -> std::convertible_to<T>; })
    TAttribute(const ReactiveT& reactive)
        : m_getter([&reactive]() -> T { return reactive.Get(); }), m_isSet(true) {}

    template<typename ReactiveT>
    requires requires(const ReactiveT* r) { { r->Get() } -> std::convertible_to<T>; }
    TAttribute(ReactiveT* reactive)
        : m_getter([reactive]() -> T { return reactive ? reactive->Get() : T{}; }), m_isSet(true) {}

    // Construct from lambdas / callables directly without explicit std::function wrapper
    template<typename Func>
    requires (!std::is_base_of_v<TAttribute, std::decay_t<Func>> &&
              !std::is_same_v<std::decay_t<Func>, std::function<T()>> &&
              !std::is_same_v<std::decay_t<Func>, T> &&
              !std::is_constructible_v<T, Func> &&
              std::is_invocable_r_v<T, Func>)
    TAttribute(Func&& func) : m_getter(std::forward<Func>(func)), m_isSet(true) {}

    // Forwarding constructor for convertible types (e.g. const char* -> std::string)
    template<typename U>
    requires (!std::is_base_of_v<TAttribute, std::decay_t<U>> &&
              !std::is_same_v<std::decay_t<U>, std::function<T()>> &&
              !std::is_invocable_r_v<T, U> &&
              !requires(const U& u) { { u.Get() } -> std::convertible_to<T>; } &&
              std::is_constructible_v<T, U>)
    TAttribute(U&& value) : m_value(std::forward<U>(value)), m_isSet(true) {}
    
    // Assignment from value
    TAttribute& operator=(const T& value) {
        m_value = value;
        m_getter = nullptr;
        m_isSet = true;
        return *this;
    }
    
    // Assignment from getter
    TAttribute& operator=(std::function<T()> getter) {
        m_getter = std::move(getter);
        m_isSet = true;
        return *this;
    }

    // Assignment from reactive signal
    template<typename ReactiveT>
    requires requires(const ReactiveT& r) { { r.Get() } -> std::convertible_to<T>; }
    TAttribute& operator=(const ReactiveT& reactive) {
        m_getter = [&reactive]() -> T { return reactive.Get(); };
        m_isSet = true;
        return *this;
    }
    
    /**
     * @brief Get the current value.
     * If bound, evaluates the getter. Otherwise returns the stored static value.
     */
    T Get() const {
        if (m_getter) {
            return m_getter();
        }
        return m_value;
    }

    T Get(const T& DefaultValue) const {
        if (m_getter) return m_getter();
        if (m_isSet) return m_value;
        return DefaultValue;
    }
    
    // Implicit conversion to T
    operator T() const {
        return Get();
    }
    
    /**
     * @brief Checks if this attribute is dynamically bound to a delegate/getter.
     */
    bool IsBound() const {
        return m_getter != nullptr;
    }

    /**
     * @brief Checks if this attribute has an explicit value or binding set.
     */
    bool IsSet() const {
        return m_getter != nullptr || m_isSet;
    }
    
    // Set a static value (removes any binding)
    void Set(const T& value) {
        m_value = value;
        m_getter = nullptr;
        m_isSet = true;
    }
    
    // Bind to a getter function
    void Bind(std::function<T()> getter) {
        m_getter = std::move(getter);
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    // Bind to member function (raw pointer)
    template<typename UserClass>
    void Bind(UserClass* InUserObject, T (UserClass::*InFunc)() const) {
        m_getter = [InUserObject, InFunc]() -> T {
            if (!InUserObject) return T{};
            return (InUserObject->*InFunc)();
        };
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    template<typename UserClass>
    void Bind(UserClass* InUserObject, T (UserClass::*InFunc)()) {
        m_getter = [InUserObject, InFunc]() -> T {
            if (!InUserObject) return T{};
            return (InUserObject->*InFunc)();
        };
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    // Bind to weak_ptr object
    template<typename ObjectType>
    void BindUObject(std::weak_ptr<ObjectType> weakPtr, T(ObjectType::*method)() const) {
        m_getter = [weakPtr, method]() -> T {
            auto obj = weakPtr.lock();
            if (!obj) return T{};
            return (obj.get()->*method)();
        };
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    template<typename ObjectType>
    void BindUObject(std::weak_ptr<ObjectType> weakPtr, T(ObjectType::*method)()) {
        m_getter = [weakPtr, method]() -> T {
            auto obj = weakPtr.lock();
            if (!obj) return T{};
            return (obj.get()->*method)();
        };
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    // Bind to shared_ptr object
    template<typename ObjectType>
    void BindUObject(std::shared_ptr<ObjectType> sharedPtr, T(ObjectType::*method)() const) {
        m_getter = [sharedPtr, method]() { return (sharedPtr.get()->*method)(); };
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    template<typename ObjectType>
    void BindUObject(std::shared_ptr<ObjectType> sharedPtr, T(ObjectType::*method)()) {
        m_getter = [sharedPtr, method]() { return (sharedPtr.get()->*method)(); };
        m_isSet = true;
        m_hasEvaluatedOnce = false;
    }

    // Bind to raw pointer (legacy name compatibility)
    template<typename ObjectType>
    void BindUObject(ObjectType* object, T(ObjectType::*method)() const) {
        Bind(object, method);
    }

    template<typename ObjectType>
    void BindUObject(ObjectType* object, T(ObjectType::*method)()) {
        Bind(object, method);
    }
    
    /**
     * @brief Checks if the evaluated value changed since last check, and updates cached value.
     * Used by widgets in onTick() or paint() to detect external state changes without manual polling.
     */
    bool CheckAndResetDirty() const {
        if (!IsBound()) return false;
        T currentVal = Get();
        if (!m_hasEvaluatedOnce) {
            m_cachedValue = currentVal;
            m_hasEvaluatedOnce = true;
            return false;
        }
        if constexpr (requires(const T& a, const T& b) { { a == b } -> std::convertible_to<bool>; }) {
            if (currentVal != m_cachedValue) {
                m_cachedValue = currentVal;
                return true;
            }
            return false;
        } else {
            return true;
        }
    }

    const T& GetCachedValue() const { return m_cachedValue; }

    bool IdenticalTo(const TAttribute<T>& other) const {
        if (IsBound() || other.IsBound()) return false;
        if (!IsSet() && !other.IsSet()) return true;
        if (IsSet() != other.IsSet()) return false;
        if constexpr (requires(const T& a, const T& b) { { a == b } -> std::convertible_to<bool>; }) {
            return m_value == other.m_value;
        }
        return false;
    }

    // --- UE5 Slate Factory Methods ---

    static TAttribute<T> Create(const T& value) {
        return TAttribute<T>(value);
    }
    
    static TAttribute<T> Create(std::function<T()> getter) {
        return TAttribute<T>(std::move(getter));
    }

    template<typename Func>
    static TAttribute<T> CreateLambda(Func&& func) {
        return TAttribute<T>(std::function<T()>(std::forward<Func>(func)));
    }

    template<typename UserClass>
    static TAttribute<T> Create(UserClass* InUserObject, T (UserClass::*InFunc)() const) {
        return TAttribute<T>(InUserObject, InFunc);
    }

    template<typename UserClass>
    static TAttribute<T> Create(UserClass* InUserObject, T (UserClass::*InFunc)()) {
        return TAttribute<T>(InUserObject, InFunc);
    }

    template<typename UserClass>
    static TAttribute<T> CreateRaw(UserClass* InUserObject, T (UserClass::*InFunc)() const) {
        return TAttribute<T>(InUserObject, InFunc);
    }

    template<typename UserClass>
    static TAttribute<T> CreateRaw(UserClass* InUserObject, T (UserClass::*InFunc)()) {
        return TAttribute<T>(InUserObject, InFunc);
    }

    template<typename UserClass>
    static TAttribute<T> CreateSP(const std::shared_ptr<UserClass>& InUserObject, T (UserClass::*InFunc)() const) {
        TAttribute<T> attr;
        attr.BindUObject(InUserObject, InFunc);
        return attr;
    }

    template<typename UserClass>
    static TAttribute<T> CreateSP(const std::shared_ptr<UserClass>& InUserObject, T (UserClass::*InFunc)()) {
        TAttribute<T> attr;
        attr.BindUObject(InUserObject, InFunc);
        return attr;
    }

private:
    T m_value{};
    std::function<T()> m_getter;
    bool m_isSet = false;
    mutable T m_cachedValue{};
    mutable bool m_hasEvaluatedOnce = false;
};

// ============================================================================
// Unreal Engine 5.8 Slate Declarative Argument Macros
// ============================================================================

#define SLATE_BEGIN_ARGS( WidgetType ) \
    public: \
    struct FArguments : public ::Engivix::UI::TSlateBaseNamedArgs<WidgetType> \
    { \
        using WidgetArgsType = FArguments; \
        FArguments()

#define SLATE_END_ARGS() \
    };

#define SLATE_ATTRIBUTE( AttrType, AttrName ) \
    WidgetArgsType& AttrName( const ::Engivix::UI::TAttribute<AttrType>& InAttribute ) \
    { \
        _##AttrName = InAttribute; \
        return *this; \
    } \
    WidgetArgsType& AttrName( AttrType InValue ) \
    { \
        _##AttrName = ::Engivix::UI::TAttribute<AttrType>(std::move(InValue)); \
        return *this; \
    } \
    template<typename UserClass> \
    WidgetArgsType& AttrName( UserClass* InUserObject, AttrType (UserClass::*InFunc)() const ) \
    { \
        _##AttrName = ::Engivix::UI::TAttribute<AttrType>::Create(InUserObject, InFunc); \
        return *this; \
    } \
    template<typename UserClass> \
    WidgetArgsType& AttrName( UserClass* InUserObject, AttrType (UserClass::*InFunc)() ) \
    { \
        _##AttrName = ::Engivix::UI::TAttribute<AttrType>::Create(InUserObject, InFunc); \
        return *this; \
    } \
    template<typename LambdaType> \
    requires std::is_invocable_r_v<AttrType, LambdaType> \
    WidgetArgsType& AttrName( LambdaType&& InLambda ) \
    { \
        _##AttrName = ::Engivix::UI::TAttribute<AttrType>::CreateLambda(std::forward<LambdaType>(InLambda)); \
        return *this; \
    } \
    ::Engivix::UI::TAttribute<AttrType> _##AttrName;

#define SLATE_ARGUMENT( ArgType, ArgName ) \
    WidgetArgsType& ArgName( ArgType InArg ) \
    { \
        _##ArgName = std::move(InArg); \
        return *this; \
    } \
    ArgType _##ArgName;

#define SLATE_EVENT( DelegateType, EventName ) \
    WidgetArgsType& EventName( DelegateType InDelegate ) \
    { \
        _##EventName = std::move(InDelegate); \
        return *this; \
    } \
    template<typename UserClass> \
    WidgetArgsType& EventName( UserClass* InUserObject, void (UserClass::*InFunc)() ) \
    { \
        _##EventName = [InUserObject, InFunc]() { (InUserObject->*InFunc)(); }; \
        return *this; \
    } \
    DelegateType _##EventName;

// Helper macros for creating attributes
#define ENG_UI_ATTR(value) ::Engivix::UI::TAttribute<decltype(value)>(value)
#define ENG_UI_BIND(getter) ::Engivix::UI::TAttribute<decltype(getter())>(getter)
#define ENG_UI_BIND_METHOD(obj, method) \
    ::Engivix::UI::TAttribute<decltype((obj)->method())>([obj]() { return (obj)->method(); })

// --- Modern Shorthands ---
template<typename T>
TAttribute<T> Attr(T&& value) { return TAttribute<T>(std::forward<T>(value)); }

template<typename Getter>
auto Bind(Getter&& getter) { return TAttribute<decltype(getter())>(std::forward<Getter>(getter)); }

// Optional attribute - for properties that may or may not be set
template<typename T>
class TOptionalAttribute {
public:
    TOptionalAttribute() = default;
    TOptionalAttribute(const T& value) : m_attr(value), m_isSet(true) {}
    TOptionalAttribute(std::function<T()> getter) : m_attr(std::move(getter)), m_isSet(true) {}
    
    bool IsSet() const { return m_isSet; }
    
    T Get(const T& defaultValue = T{}) const {
        if (m_isSet) {
            return m_attr.Get();
        }
        return defaultValue;
    }
    
    void Set(const T& value) {
        m_attr.Set(value);
        m_isSet = true;
    }
    
    void Bind(std::function<T()> getter) {
        m_attr.Bind(std::move(getter));
        m_isSet = true;
    }
    
    void Reset() {
        m_isSet = false;
    }

private:
    TAttribute<T> m_attr;
    bool m_isSet = false;
};

// Common attribute type aliases
using FTextAttribute = TAttribute<std::string>;
using FFloatAttribute = TAttribute<float>;
using FIntAttribute = TAttribute<int>;
using FBoolAttribute = TAttribute<bool>;
using FColorAttribute = TAttribute<glm::vec4>;
using FVisibilityAttribute = TAttribute<bool>;

} // namespace Engivix::UI
