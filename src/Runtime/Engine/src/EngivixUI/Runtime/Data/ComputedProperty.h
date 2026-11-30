#pragma once

#include "Reactive.h"
#include <functional>
#include <vector>
#include <memory>
#include <set>
#include <map>

namespace Engivix::UI {

/**
 * @brief Auto-tracking computed property (Derived State).
 */
template<typename T>
class TComputedProperty {
public:
    using ChangeCallback = std::function<void(const T&)>;

    /**
     * @brief Construct an auto-tracking computed property.
     */
    template<typename Func>
    TComputedProperty(Func&& compute)
        : m_compute(std::forward<Func>(compute))
        , m_dirty(true)
    {
        m_output.Set(Get()); // Force initial compute and sync output
    }

    /**
     * @brief Construct with explicit dependencies.
     */
    template<typename Func, typename... Deps>
    TComputedProperty(Func&& compute, Deps&... dependencies)
        : m_compute(std::forward<Func>(compute))
        , m_dirty(true)
    {
        m_output.Set(Get()); // Force initial compute
        (m_handles.push_back(dependencies.Subscribe([this](const auto&) { MarkDirty(); })), ...);
    }

    T Get() const {
        FReactiveBatch::RecordAccess(m_output.GetState());
        if (m_dirty) {
            Recompute();
        }
        return m_cached;
    }

    operator T() const { return Get(); }

    [[nodiscard]] FSubscription Subscribe(ChangeCallback callback, bool invokeImmediately = true) {
        return m_output.Subscribe(std::move(callback), invokeImmediately);
    }

private:
    void MarkDirty() const {
        if (!m_dirty) {
            m_dirty = true;
            m_output.Set(Get()); // Trigger notifications
        }
    }

    void Recompute() const {
        // For auto-tracking
        std::set<IReactiveState*> discoveredDeps;
        
        PushReactiveObserver([&discoveredDeps](IReactiveState* state) {
            discoveredDeps.insert(state);
        });

        m_cached = m_compute();
        m_dirty = false;

        PopReactiveObserver();

        // If we discovered new dependencies, subscribe to them
        if (!discoveredDeps.empty()) {
            // NOTE: In a real system we'd compare with old deps to avoid redundant subscriptions
            for (auto* dep : discoveredDeps) {
                // Check if already subscribed
                if (m_autoDeps.find(dep) == m_autoDeps.end()) {
                    m_autoDeps[dep] = dep->SubscribeRaw([this]() { MarkDirty(); });
                }
            }
        }
    }

    std::function<T()> m_compute;
    mutable TReactive<T> m_output;
    mutable std::vector<FSubscription> m_handles; // For explicit deps
    mutable std::map<IReactiveState*, FSubscription> m_autoDeps; // For auto-deps
    
    mutable T m_cached{};
    mutable bool m_dirty = true;
};

} // namespace Engivix::UI
