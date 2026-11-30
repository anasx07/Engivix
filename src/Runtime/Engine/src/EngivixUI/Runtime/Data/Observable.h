#pragma once

#include <functional>
#include <variant>
#include <optional>
#include "EngivixUI/Runtime/Data/Attribute.h"

namespace Engivix::UI {

/**
 * @brief Unified container for reactive data binding (Value | Pointer | Delegate).
 * 
 * Supports:
 * - Value Mode: Stores a local copy (Read/Write local).
 * - Pointer Mode: Stores a raw pointer (Read/Write external).
 * - Delegate Mode: Stores getter/setter functions (Read/Write via API).
 * - Attribute Mode: Stores TAttribute (Read-only/One-way).
 * 
 * Usage:
 * @code
 * float myVal = 10.0f;
 * SNew(SSlider).Value(&myVal); // Pointer binding
 * SNew(SSlider).Value(20.0f);  // Value binding
 * SNew(SSlider).Value(
 *     [=]{ return getVal(); }, 
 *     [=](float v){ setVal(v); }
 * ); // Delegate binding
 * @endcode
 */
template<typename T>
class TObservable {
public:
    using Getter = std::function<T()>;
    using Setter = std::function<void(const T&)>;

    // --- Constructors ---

    // 1. Default (Value Mode)
    TObservable() : m_storage(T{}), m_mode(EMode::Value) {}

    // 2. Value Mode
    TObservable(const T& value) : m_storage(value), m_mode(EMode::Value) {}
    TObservable(T&& value) : m_storage(std::move(value)), m_mode(EMode::Value) {}

    // 3. Pointer Mode
    TObservable(T* ptr) : m_storage(ptr), m_mode(EMode::Pointer) {}

    // 3b. Weak Pointer Mode
    TObservable(std::weak_ptr<T> weak) : m_storage(weak), m_mode(EMode::WeakPointer) {}

    // 4. Delegate Mode (Getter + Optional Setter)
    TObservable(Getter getter, Setter setter = nullptr) 
        : m_storage(DelegatePair{std::move(getter), std::move(setter)}), m_mode(EMode::Delegate) {}

    // 5. Attribute Mode (One-way)
    TObservable(TAttribute<T> attr) 
        : m_storage(std::move(attr)), m_mode(EMode::Attribute) {}

    // --- Assignment ---
    
    // Assign Value (Switch to Value Mode)
    TObservable& operator=(const T& value) {
        m_storage = value;
        m_mode = EMode::Value;
        return *this;
    }

    // Assign Pointer (Switch to Pointer Mode)
    TObservable& operator=(T* ptr) {
        m_storage = ptr;
        m_mode = EMode::Pointer;
        return *this;
    }

    // --- Accessors ---

    T Get() const {
        switch (m_mode) {
            case EMode::Value:     return std::get<T>(m_storage);
            case EMode::Pointer:   {
                T* ptr = std::get<T*>(m_storage);
                return ptr ? *ptr : T{}; 
            }
            case EMode::WeakPointer: {
                auto ptr = std::get<std::weak_ptr<T>>(m_storage).lock();
                return ptr ? *ptr : T{};
            }
            case EMode::Delegate:  {
                const auto& d = std::get<DelegatePair>(m_storage);
                return d.getter ? d.getter() : T{};
            }
            case EMode::Attribute: return std::get<TAttribute<T>>(m_storage).Get();
        }
        return T{};
    }

    void Set(const T& value) {
        switch (m_mode) {
            case EMode::Value:
                std::get<T>(m_storage) = value;
                break;
            case EMode::Pointer: {
                T* ptr = std::get<T*>(m_storage);
                if (ptr) *ptr = value;
                break;
            }
            case EMode::WeakPointer: {
                auto ptr = std::get<std::weak_ptr<T>>(m_storage).lock();
                if (ptr) *ptr = value;
                break;
            }
            case EMode::Delegate: {
                const auto& d = std::get<DelegatePair>(m_storage);
                if (d.setter) d.setter(value);
                break;
            }
            case EMode::Attribute:
                break;
        }
    }

    // Helper: Is this writable? (Value=Yes, Pointer=Yes, Delegate=IfSetter, Attribute=No)
    bool IsReadOnly() const {
        if (m_mode == EMode::Attribute) return true;
        if (m_mode == EMode::Delegate) return !std::get<DelegatePair>(m_storage).setter;
        return false;
    }

    // Helper: Implicit conversion
    operator T() const { return Get(); }

private:
    enum class EMode { Value, Pointer, WeakPointer, Delegate, Attribute };
    
    struct DelegatePair {
        Getter getter;
        Setter setter;
    };

    std::variant<T, T*, std::weak_ptr<T>, DelegatePair, TAttribute<T>> m_storage;
    EMode m_mode;
};

} // namespace Engivix::UI



