#pragma once
#include "Engivix/Core.h"
#include "Engivix/Events.h"
#include <entt/entt.hpp>
#include <atomic>
#include <queue>
#include <mutex>
#include <memory>
#include <functional>

namespace Engivix {

    struct PrioritizedEvent {
        mutable std::unique_ptr<Event> EventPtr;
        bool HasEvent = false;
        EventPriority Priority = EventPriority::Normal;
        uint64_t Sequence = 0;
        mutable std::function<void(entt::dispatcher&, Event&)> DispatchFn = nullptr;

        PrioritizedEvent() = default;
        PrioritizedEvent(std::unique_ptr<Event> eventPtr, uint64_t sequence, std::function<void(entt::dispatcher&, Event&)> dispatchFn = nullptr)
            : EventPtr(std::move(eventPtr))
            , HasEvent(EventPtr != nullptr)
            , Priority(HasEvent ? EventPtr->GetPriority() : EventPriority::Normal)
            , Sequence(sequence)
            , DispatchFn(std::move(dispatchFn)) {}

        bool operator<(const PrioritizedEvent& other) const noexcept {
            if (!HasEvent && !other.HasEvent) return false;
            if (!HasEvent) return true;
            if (!other.HasEvent) return false;
            if (Priority != other.Priority) {
                return Priority < other.Priority; // Max-heap: higher priority processed first
            }
            return Sequence > other.Sequence; // Stable FIFO: lower sequence first
        }
    };

    class EventBus {
    public:
        EventBus() = default;
        ~EventBus() = default;

        template<typename T>
        void Publish(const T& event) {
            std::lock_guard<std::recursive_mutex> lock(m_DispatchMutex);
            m_Dispatcher.trigger(event);
        }

        template<typename T>
        void Enqueue(const T& event) {
            std::lock_guard<std::mutex> lock(m_QueueMutex);
            m_EventQueue.push(PrioritizedEvent{
                event.Clone(),
                m_SequenceCounter++,
                [](entt::dispatcher& d, Event& e) {
                    d.trigger(static_cast<T&>(e));
                }
            });
        }

        void Dispatch(Event& e) {
            EventDispatcher dispatcher(e);
            auto publishIfObserved = [this](auto& ev) {
                using EventType = std::decay_t<decltype(ev)>;
                std::lock_guard<std::recursive_mutex> lock(m_DispatchMutex);
                auto sink = m_Dispatcher.sink<EventType>();
                if (sink.empty()) return false;
                Publish(ev);
                return true;
            };
            dispatcher.Dispatch<WindowCloseEvent>(publishIfObserved);
            dispatcher.Dispatch<WindowResizeEvent>(publishIfObserved);
            dispatcher.Dispatch<WindowDropEvent>(publishIfObserved);
            dispatcher.Dispatch<KeyPressedEvent>(publishIfObserved);
            dispatcher.Dispatch<KeyReleasedEvent>(publishIfObserved);
            dispatcher.Dispatch<KeyTypedEvent>(publishIfObserved);
            dispatcher.Dispatch<MouseMovedEvent>(publishIfObserved);
            dispatcher.Dispatch<MouseButtonPressedEvent>(publishIfObserved);
            dispatcher.Dispatch<MouseButtonReleasedEvent>(publishIfObserved);
            dispatcher.Dispatch<MouseScrolledEvent>(publishIfObserved);
            dispatcher.Dispatch<UIWidgetEvent>(publishIfObserved);
            dispatcher.Dispatch<UIValueChangedEvent>(publishIfObserved);
            dispatcher.Dispatch<UISelectionChangedEvent>(publishIfObserved);
            dispatcher.Dispatch<CommandHistoryChangedEvent>(publishIfObserved);
        }

        // Dispatches all queued events in priority and stable FIFO order. Safe to call from any thread.
        // If re-entered during dispatch, signals the outer call to re-pump
        // so no events are silently dropped.
        void Update() {
            if (m_Updating.exchange(true, std::memory_order_acq_rel)) {
                m_NeedReUpdate.store(true, std::memory_order_release);
                return;
            }

            struct UpdatingGuard {
                std::atomic<bool>& flag;
                bool active = true;
                ~UpdatingGuard() {
                    if (active) {
                        flag.store(false, std::memory_order_release);
                    }
                }
            } updatingGuard{ m_Updating };

            std::lock_guard<std::recursive_mutex> dispatchLock(m_DispatchMutex);

            while (true) {
                m_NeedReUpdate.store(false, std::memory_order_release);

                std::priority_queue<PrioritizedEvent> localQueue;
                {
                    std::lock_guard<std::mutex> lock(m_QueueMutex);
                    localQueue.swap(m_EventQueue);
                }

                while (!localQueue.empty()) {
                    auto& topItem = localQueue.top();
                    auto eventPtr = std::move(topItem.EventPtr);
                    auto dispatchFn = std::move(topItem.DispatchFn);
                    localQueue.pop();
                    if (eventPtr && dispatchFn) {
                        dispatchFn(m_Dispatcher, *eventPtr);
                    }
                }

                m_Dispatcher.update();

                {
                    std::lock_guard<std::mutex> lock(m_QueueMutex);
                    if (m_EventQueue.empty() && !m_NeedReUpdate.load(std::memory_order_acquire)) {
                        m_Updating.store(false, std::memory_order_release);
                        updatingGuard.active = false;
                        // Prevent lost wakeup if an event was enqueued or update requested concurrently
                        if (m_NeedReUpdate.load(std::memory_order_acquire) || !m_EventQueue.empty()) {
                            if (!m_Updating.exchange(true, std::memory_order_acq_rel)) {
                                updatingGuard.active = true;
                                continue;
                            }
                        }
                        break;
                    }
                }
            }
        }

        template<typename T, auto Candidate, typename Type>
        void Subscribe(Type* instance) {
            std::lock_guard<std::recursive_mutex> lock(m_DispatchMutex);
            m_Dispatcher.sink<T>().template connect<Candidate>(instance);
        }

        template<typename T, auto Candidate, typename Type>
        void Unsubscribe(Type* instance) {
            std::lock_guard<std::recursive_mutex> lock(m_DispatchMutex);
            m_Dispatcher.sink<T>().template disconnect<Candidate>(instance);
        }

        entt::dispatcher& GetDispatcher() { return m_Dispatcher; }

        template<typename F>
        decltype(auto) WithDispatcher(F&& callback) {
            std::lock_guard<std::recursive_mutex> lock(m_DispatchMutex);
            return std::forward<F>(callback)(m_Dispatcher);
        }

    private:
        entt::dispatcher m_Dispatcher;
        mutable std::recursive_mutex m_DispatchMutex;
        std::atomic<bool> m_Updating{false};
        std::atomic<bool> m_NeedReUpdate{false};

        std::priority_queue<PrioritizedEvent> m_EventQueue;
        std::mutex m_QueueMutex;
        uint64_t m_SequenceCounter = 0;
    };

}
