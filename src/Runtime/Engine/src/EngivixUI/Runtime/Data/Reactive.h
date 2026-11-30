#pragma once

#include "Engivix/Core.h"

#include <functional>
#include <vector>
#include <memory>
#include <algorithm>

namespace Engivix::UI {

/**
 * @brief Handle for a reactive subscription.
 *
 * RAII-style: When this object is destroyed, the subscription is automatically removed.
 */
class FSubscription {
public:
    FSubscription() = default;
    FSubscription(std::function<void()> unsubscribe) : m_unsubscribe(std::move(unsubscribe)) {}
    
    ~FSubscription() {
        Unsubscribe();
    }

    // Move-only semantics
    FSubscription(FSubscription&& other) noexcept : m_unsubscribe(std::move(other.m_unsubscribe)) {
        other.m_unsubscribe = nullptr;
    }
    
    FSubscription& operator=(FSubscription&& other) noexcept {
        if (this != &other) {
            Unsubscribe();
            m_unsubscribe = std::move(other.m_unsubscribe);
            other.m_unsubscribe = nullptr;
        }
        return *this;
    }

    FSubscription(const FSubscription&) = delete;
    FSubscription& operator=(const FSubscription&) = delete;

    void Unsubscribe() {
        if (m_unsubscribe) {
            m_unsubscribe();
            m_unsubscribe = nullptr;
        }
    }

    void Unbind() { Unsubscribe(); }

    bool IsValid() const { return m_unsubscribe != nullptr; }

private:
    std::function<void()> m_unsubscribe;
};

class IReactiveState {
public:
    virtual ~IReactiveState() = default;
    virtual FSubscription SubscribeRaw(std::function<void()> callback) = 0;
};

/**
 * @brief Internal manager for batching reactive notifications.
 */
class ENG_UI_CORE_API FReactiveBatch {
public:
    static void Begin();
    static void End();
    static bool IsBatching();
    static void Defer(void* key, std::function<void()> notifyFunc);
    static void RecordAccess(IReactiveState* state);

    struct Scope {
        Scope() { Begin(); }
        ~Scope() { End(); }
    };
};

// Internal helpers for dependency tracking
void PushReactiveObserver(std::function<void(IReactiveState*)> observer);
void PopReactiveObserver();

/**
 * @brief A reactive value wrapper that notifies subscribers on change.
 */
template<typename T>
class TReactive {
    struct State : public IReactiveState, public std::enable_shared_from_this<State> {
        T value;
        struct Subscriber {
            size_t id;
            std::function<void(const T&)> callback;
        };
        std::vector<Subscriber> subscribers;
        size_t nextId = 1;
        bool isNotifying = false;

        void Notify() {
            if (subscribers.empty() || isNotifying) return;
            isNotifying = true;
            auto currentSubscribers = subscribers;
            for (const auto& sub : currentSubscribers) {
                sub.callback(value);
            }
            isNotifying = false;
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
    using Callback = std::function<void(const T&)>;

    TReactive() : m_state(std::make_shared<State>()) {}
    TReactive(const T& initialValue) : m_state(std::make_shared<State>()) { m_state->value = initialValue; }
    TReactive(T&& initialValue) : m_state(std::make_shared<State>()) { m_state->value = std::move(initialValue); }

    const T& Get() const { 
        OnAccess();
        return m_state->value; 
    }
    
    explicit operator const T&() const { return Get(); }

    void Set(const T& newValue) {
        if (m_state->value != newValue) {
            m_state->value = newValue;
            Notify();
        }
    }

    void Set(T&& newValue) {
        if (m_state->value != newValue) {
            m_state->value = std::move(newValue);
            Notify();
        }
    }

    TReactive& operator=(const T& val) {
        Set(val);
        return *this;
    }

    [[nodiscard]] FSubscription Subscribe(Callback callback, bool invokeImmediately = true) {
        size_t id = m_state->nextId++;
        m_state->subscribers.push_back({id, std::move(callback)});

        if (invokeImmediately) {
             m_state->subscribers.back().callback(m_state->value);
        }

        return FSubscription([weakState = std::weak_ptr<State>(m_state), id]() {
            if (auto state = weakState.lock()) {
                auto it = std::remove_if(state->subscribers.begin(), state->subscribers.end(),
                    [id](const typename State::Subscriber& s) { return s.id == id; });
                state->subscribers.erase(it, state->subscribers.end());
            }
        });
    }

    IReactiveState* GetState() const { return m_state.get(); }

private:
    void Notify() {
        if (FReactiveBatch::IsBatching()) {
            FReactiveBatch::Defer(m_state.get(), [state = m_state]() { state->Notify(); });
        } else {
            m_state->Notify();
        }
    }

    void OnAccess() const {
        FReactiveBatch::RecordAccess(m_state.get());
    }

    std::shared_ptr<State> m_state;
};

} // namespace Engivix::UI
