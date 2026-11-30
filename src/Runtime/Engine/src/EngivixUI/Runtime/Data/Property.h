#pragma once

#include "Reactive.h"
#include <functional>
#include <vector>
#include <algorithm>
#include <memory>

namespace Engivix::UI {

// Forward declarations
template<typename T> class TProperty;

using FPropertyHandle = FSubscription;

// ============================================================================
// TProperty<T> - Reactive property with change notifications
// ============================================================================
template<typename T>
class TProperty {
public:
    struct State : public IReactiveState, public std::enable_shared_from_this<State> {
        T value;
        struct Subscriber {
            size_t id;
            std::function<void(const T&)> callback;
        };
        std::vector<Subscriber> subscribers;
        size_t nextId = 0;

        void Notify() {
            auto currentSubscribers = subscribers;
            for (const auto& sub : currentSubscribers) {
                sub.callback(value);
            }
        }

        virtual FSubscription SubscribeRaw(std::function<void()> callback) override {
            size_t id = nextId++;
            subscribers.push_back({id, [cb = std::move(callback)](const T&) { cb(); }});
            
            return FSubscription([weakState = std::weak_ptr<State>(this->shared_from_this()), id]() {
                if (auto state = weakState.lock()) {
                    auto it = std::remove_if(state->subscribers.begin(), state->subscribers.end(),
                        [id](const typename State::Subscriber& s) { return s.id == id; });
                    state->subscribers.erase(it, state->subscribers.end());
                }
            });
        }
    };

public:
    using ChangeCallback = std::function<void(const T&)>;
    
    // Get state
    std::shared_ptr<State> GetState() const { return m_state; }
    
    // Constructors
    TProperty() : m_state(std::make_shared<State>()) {}
    TProperty(const T& value) : m_state(std::make_shared<State>()) { m_state->value = value; }
    TProperty(T&& value) : m_state(std::make_shared<State>()) { m_state->value = std::move(value); }
    
    // Get value
    const T& Get() const { 
        FReactiveBatch::RecordAccess(m_state.get());
        return m_state->value; 
    }
    
    // Set value (notifies if changed)
    void Set(const T& value) {
        if (m_state->value != value) {
            m_state->value = value;
            NotifySubscribers();
        }
    }
    
    void Set(T&& value) {
        if (m_state->value != value) {
            m_state->value = std::move(value);
            NotifySubscribers();
        }
    }
    
    // Force notify without value check
    void ForceNotify() {
        NotifySubscribers();
    }
    
    // Modify value in-place and notify
    template<typename Func>
    void Modify(Func&& modifier) {
        modifier(m_state->value);
        NotifySubscribers();
    }
    
    // Operators
    operator const T&() const { return Get(); }
    
    TProperty& operator=(const T& value) {
        Set(value);
        return *this;
    }
    
    TProperty& operator=(T&& value) {
        Set(std::move(value));
        return *this;
    }
    
    // Comparison
    bool operator==(const T& other) const { return m_state->value == other; }
    bool operator!=(const T& other) const { return m_state->value != other; }
    
    // Subscribe to changes - returns RAII handle
    [[nodiscard]] FPropertyHandle Subscribe(ChangeCallback callback) {
        size_t id = m_state->nextId++;
        m_state->subscribers.push_back({id, std::move(callback)});
        
        return FPropertyHandle([weakState = std::weak_ptr<State>(m_state), id]() {
            if (auto state = weakState.lock()) {
                state->subscribers.erase(
                    std::remove_if(state->subscribers.begin(), state->subscribers.end(),
                        [id](const typename State::Subscriber& s) { return s.id == id; }),
                    state->subscribers.end()
                );
            }
        });
    }
    
    // Subscribe and immediately call with current value
    [[nodiscard]] FPropertyHandle SubscribeAndCall(ChangeCallback callback) {
        callback(m_state->value);
        return Subscribe(std::move(callback));
    }
    
    // Get subscriber count (for debugging)
    size_t GetSubscriberCount() const { return m_state->subscribers.size(); }

private:
    void NotifySubscribers() {
        if (FReactiveBatch::IsBatching()) {
            FReactiveBatch::Defer(m_state.get(), [state = m_state]() { state->Notify(); });
        } else {
            m_state->Notify();
        }
    }
    
    std::shared_ptr<State> m_state;
};

// ============================================================================
// Common property type aliases
// ============================================================================
using FStringProperty = TProperty<std::string>;
using FFloatProperty = TProperty<float>;
using FIntProperty = TProperty<int>;
using FBoolProperty = TProperty<bool>;

} // namespace Engivix::UI
