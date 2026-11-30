#pragma once
#include <vector>
#include <functional>
#include <algorithm>
#include <memory>
#include <cstdint>
#include <utility>
#include "Ref.h"

namespace Engivix {

    // ── Unique Delegate Handle (UE-style FDelegateHandle) ──
    struct DelegateHandle {
        uint64_t Id = 0;

        constexpr DelegateHandle() = default;
        constexpr explicit DelegateHandle(uint64_t id) : Id(id) {}

        [[nodiscard]] constexpr bool IsValid() const { return Id != 0; }
        constexpr explicit operator bool() const { return IsValid(); }
        constexpr bool operator==(const DelegateHandle& o) const { return Id == o.Id; }
        constexpr bool operator!=(const DelegateHandle& o) const { return Id != o.Id; }
        constexpr bool operator<(const DelegateHandle& o) const { return Id < o.Id; }
    };

    // Alias for backwards compatibility
    using EventHandle = DelegateHandle;

    // =========================================================================
    // Single-Cast Delegate: TDelegate<RetVal(Args...)>
    // =========================================================================
    template<typename Signature>
    class TDelegate;

    template<typename RetVal, typename... Args>
    class TDelegate<RetVal(Args...)> {
    public:
        TDelegate() = default;
        ~TDelegate() = default;

        // Move only, non-copyable (similar to UE)
        TDelegate(const TDelegate&) = delete;
        TDelegate& operator=(const TDelegate&) = delete;
        TDelegate(TDelegate&&) noexcept = default;
        TDelegate& operator=(TDelegate&&) noexcept = default;

        [[nodiscard]] bool IsBound() const {
            if (m_WeakCheck && !m_WeakCheck()) return false;
            return static_cast<bool>(m_Callback);
        }

        void Unbind() {
            m_Callback = nullptr;
            m_WeakCheck = nullptr;
            m_ReceiverPtr = nullptr;
        }

        // 1. Static Function
        void BindStatic(RetVal(*func)(Args...)) {
            m_ReceiverPtr = nullptr;
            m_WeakCheck = nullptr;
            m_Callback = [func](Args... args) -> RetVal {
                return func(std::forward<Args>(args)...);
            };
        }

        // 2. Raw Object Pointer
        template<typename UserClass>
        void BindRaw(UserClass* object, RetVal(UserClass::*func)(Args...)) {
            m_ReceiverPtr = static_cast<const void*>(object);
            m_WeakCheck = nullptr;
            m_Callback = [object, func](Args... args) -> RetVal {
                return (object->*func)(std::forward<Args>(args)...);
            };
        }

        template<typename UserClass>
        void BindRaw(const UserClass* object, RetVal(UserClass::*func)(Args...) const) {
            m_ReceiverPtr = static_cast<const void*>(object);
            m_WeakCheck = nullptr;
            m_Callback = [object, func](Args... args) -> RetVal {
                return (object->*func)(std::forward<Args>(args)...);
            };
        }

        // 3. Shared Pointer (Safe Weak-Reference execution)
        template<typename UserClass>
        void BindSP(const std::shared_ptr<UserClass>& object, RetVal(UserClass::*func)(Args...)) {
            std::weak_ptr<UserClass> weakObj = object;
            m_ReceiverPtr = static_cast<const void*>(object.get());
            m_WeakCheck = [weakObj]() { return !weakObj.expired(); };
            m_Callback = [weakObj, func](Args... args) -> RetVal {
                if (auto locked = weakObj.lock()) {
                    return (locked.get()->*func)(std::forward<Args>(args)...);
                }
                if constexpr (!std::is_void_v<RetVal>) {
                    return RetVal();
                }
            };
        }

        // 4. Lambda / Functor
        template<typename Lambda>
        void BindLambda(Lambda&& lambda) {
            m_ReceiverPtr = nullptr;
            m_WeakCheck = nullptr;
            m_Callback = std::forward<Lambda>(lambda);
        }

        // Execute directly (asserts or throws if unbound)
        RetVal Execute(Args... args) const {
            if (m_WeakCheck && !m_WeakCheck()) {
                if constexpr (!std::is_void_v<RetVal>) return RetVal();
                else return;
            }
            if (m_Callback) {
                return m_Callback(std::forward<Args>(args)...);
            }
            if constexpr (!std::is_void_v<RetVal>) return RetVal();
        }

        // Execute only if bound, returns bool if executed (void return) or optional
        bool ExecuteIfBound(Args... args) const {
            if (IsBound()) {
                m_Callback(std::forward<Args>(args)...);
                return true;
            }
            return false;
        }

    private:
        std::function<RetVal(Args...)> m_Callback;
        std::function<bool()> m_WeakCheck;
        const void* m_ReceiverPtr = nullptr;
    };


    // =========================================================================
    // Multi-Cast Delegate: TMulticastDelegate<Args...>
    // =========================================================================
    template<typename... Args>
    class TMulticastDelegate {
    public:
        TMulticastDelegate() = default;
        ~TMulticastDelegate() = default;

        TMulticastDelegate(const TMulticastDelegate&) = delete;
        TMulticastDelegate& operator=(const TMulticastDelegate&) = delete;
        TMulticastDelegate(TMulticastDelegate&&) noexcept = default;
        TMulticastDelegate& operator=(TMulticastDelegate&&) noexcept = default;

        [[nodiscard]] bool IsBound() const { return !m_Bindings.empty(); }
        [[nodiscard]] size_t Num() const { return m_Bindings.size(); }
        [[nodiscard]] size_t Size() const { return m_Bindings.size(); }

        void Clear() {
            if (m_BroadcastDepth != 0) {
                for (auto& binding : m_Bindings) binding.Active = false;
                m_PendingCompact = true;
            } else {
                m_Bindings.clear();
            }
        }

        // 1. Static Function
        DelegateHandle AddStatic(void(*func)(Args...)) {
            DelegateHandle handle{ m_NextId++ };
            m_Bindings.push_back({
                handle.Id,
                nullptr,
                nullptr,
                [func](Args... args) { func(std::forward<Args>(args)...); }
            });
            return handle;
        }

        // 2. Raw Object Pointer
        template<typename UserClass>
        DelegateHandle AddRaw(UserClass* object, void(UserClass::*func)(Args...)) {
            DelegateHandle handle{ m_NextId++ };
            m_Bindings.push_back({
                handle.Id,
                static_cast<const void*>(object),
                nullptr,
                [object, func](Args... args) { (object->*func)(std::forward<Args>(args)...); }
            });
            return handle;
        }

        template<typename UserClass>
        DelegateHandle AddRaw(const UserClass* object, void(UserClass::*func)(Args...) const) {
            DelegateHandle handle{ m_NextId++ };
            m_Bindings.push_back({
                handle.Id,
                static_cast<const void*>(object),
                nullptr,
                [object, func](Args... args) { (object->*func)(std::forward<Args>(args)...); }
            });
            return handle;
        }

        // 3. Shared Pointer with automatic Weak-Reference expiration check
        template<typename UserClass>
        DelegateHandle AddSP(const std::shared_ptr<UserClass>& object, void(UserClass::*func)(Args...)) {
            DelegateHandle handle{ m_NextId++ };
            std::weak_ptr<UserClass> weakObj = object;
            m_Bindings.push_back({
                handle.Id,
                static_cast<const void*>(object.get()),
                [weakObj]() { return !weakObj.expired(); },
                [weakObj, func](Args... args) {
                    if (auto locked = weakObj.lock()) {
                        (locked.get()->*func)(std::forward<Args>(args)...);
                    }
                }
            });
            return handle;
        }

        template<typename UserClass>
        DelegateHandle AddSP(const std::shared_ptr<UserClass>& object, void(UserClass::*func)(Args...) const) {
            DelegateHandle handle{ m_NextId++ };
            std::weak_ptr<UserClass> weakObj = object;
            m_Bindings.push_back({
                handle.Id,
                static_cast<const void*>(object.get()),
                [weakObj]() { return !weakObj.expired(); },
                [weakObj, func](Args... args) {
                    if (auto locked = weakObj.lock()) {
                        (locked.get()->*func)(std::forward<Args>(args)...);
                    }
                }
            });
            return handle;
        }

        template<typename UserClass>
        DelegateHandle AddRef(const Ref<UserClass>& object, void(UserClass::*func)(Args...)) {
            DelegateHandle handle{ m_NextId++ };
            m_Bindings.push_back({handle.Id, object.GetPtr(), nullptr,
                [object, func](Args... args) { (object.GetPtr()->*func)(std::forward<Args>(args)...); }, true});
            return handle;
        }

        template<typename UserClass>
        DelegateHandle AddWeak(const WeakRef<UserClass>& object, void(UserClass::*func)(Args...)) {
            DelegateHandle handle{ m_NextId++ };
            m_Bindings.push_back({handle.Id, nullptr,
                [object]() { return !object.IsExpired(); },
                [object, func](Args... args) {
                    if (auto locked = object.Lock()) (locked.GetPtr()->*func)(std::forward<Args>(args)...);
                }, true});
            return handle;
        }

        // 4. Lambda / Functor
        template<typename Lambda>
        DelegateHandle AddLambda(Lambda&& lambda) {
            DelegateHandle handle{ m_NextId++ };
            m_Bindings.push_back({
                handle.Id,
                nullptr,
                nullptr,
                std::forward<Lambda>(lambda)
            });
            return handle;
        }

        // Backwards compatibility Add
        DelegateHandle Add(std::function<void(Args...)> callback) {
            return AddLambda(std::move(callback));
        }

        DelegateHandle operator+=(std::function<void(Args...)> callback) {
            return Add(std::move(callback));
        }

        // Removal
        bool Remove(DelegateHandle handle) {
            if (!handle) return false;
            if (m_BroadcastDepth != 0) {
                for (auto& binding : m_Bindings) {
                    if (binding.Id == handle.Id && binding.Active) {
                        binding.Active = false;
                        m_PendingCompact = true;
                        return true;
                    }
                }
                return false;
            }
            auto it = std::remove_if(m_Bindings.begin(), m_Bindings.end(), [handle](const Binding& b) {
                return b.Id == handle.Id;
            });
            if (it != m_Bindings.end()) {
                m_Bindings.erase(it, m_Bindings.end());
                return true;
            }
            return false;
        }

        void operator-=(DelegateHandle handle) {
            Remove(handle);
        }

        // Remove all listeners bound to a specific receiver object
        void RemoveAll(const void* objectPtr) {
            if (!objectPtr) return;
            if (m_BroadcastDepth != 0) {
                for (auto& binding : m_Bindings) {
                    if (binding.ReceiverPtr == objectPtr) binding.Active = false;
                }
                m_PendingCompact = true;
                return;
            }
            m_Bindings.erase(std::remove_if(m_Bindings.begin(), m_Bindings.end(), [objectPtr](const Binding& b) {
                return b.ReceiverPtr == objectPtr;
            }), m_Bindings.end());
        }

        // Invocation (Safe snapshot copy prevents re-entrancy iterator corruption)
        void Broadcast(Args... args) {
            ++m_BroadcastDepth;
            const size_t invocationCount = m_Bindings.size();
            for (size_t i = 0; i < invocationCount; ++i) {
                if (!m_Bindings[i].Active) continue;
                if (m_Bindings[i].IsAliveCheck && !m_Bindings[i].IsAliveCheck()) {
                    m_Bindings[i].Active = false;
                    m_PendingCompact = true;
                    continue;
                }
                auto callback = m_Bindings[i].Callback;
                if (callback) callback(args...);
            }
            if (--m_BroadcastDepth == 0 && m_PendingCompact) {
                m_Bindings.erase(std::remove_if(m_Bindings.begin(), m_Bindings.end(),
                    [](const Binding& binding) { return !binding.Active; }), m_Bindings.end());
                m_PendingCompact = false;
            }
        }

    private:
        struct Binding {
            uint64_t Id = 0;
            const void* ReceiverPtr = nullptr;
            std::function<bool()> IsAliveCheck;
            std::function<void(Args...)> Callback;
            bool Active = true;
        };

        std::vector<Binding> m_Bindings;
        uint64_t m_NextId = 1;
        size_t m_BroadcastDepth = 0;
        bool m_PendingCompact = false;
    };

    // Backwards compatibility alias
    template<typename... Args>
    using MulticastDelegate = TMulticastDelegate<Args...>;

} // namespace Engivix

// =============================================================================
// Unreal-Style Delegate Declaration Macros
// =============================================================================

// Single-cast Delegate Macros
#define DECLARE_DELEGATE(DelegateName) \
    using DelegateName = Engivix::TDelegate<void()>;

#define DECLARE_DELEGATE_OneParam(DelegateName, Param1Type) \
    using DelegateName = Engivix::TDelegate<void(Param1Type)>;

#define DECLARE_DELEGATE_TwoParams(DelegateName, Param1Type, Param2Type) \
    using DelegateName = Engivix::TDelegate<void(Param1Type, Param2Type)>;

#define DECLARE_DELEGATE_ThreeParams(DelegateName, Param1Type, Param2Type, Param3Type) \
    using DelegateName = Engivix::TDelegate<void(Param1Type, Param2Type, Param3Type)>;

#define DECLARE_DELEGATE_RetVal(RetValType, DelegateName) \
    using DelegateName = Engivix::TDelegate<RetValType()>;

#define DECLARE_DELEGATE_RetVal_OneParam(RetValType, DelegateName, Param1Type) \
    using DelegateName = Engivix::TDelegate<RetValType(Param1Type)>;

#define DECLARE_DELEGATE_RetVal_TwoParams(RetValType, DelegateName, Param1Type, Param2Type) \
    using DelegateName = Engivix::TDelegate<RetValType(Param1Type, Param2Type)>;

// Multi-cast Delegate Macros
#define DECLARE_MULTICAST_DELEGATE(DelegateName) \
    using DelegateName = Engivix::TMulticastDelegate<>;

#define DECLARE_MULTICAST_DELEGATE_OneParam(DelegateName, Param1Type) \
    using DelegateName = Engivix::TMulticastDelegate<Param1Type>;

#define DECLARE_MULTICAST_DELEGATE_TwoParams(DelegateName, Param1Type, Param2Type) \
    using DelegateName = Engivix::TMulticastDelegate<Param1Type, Param2Type>;

#define DECLARE_MULTICAST_DELEGATE_ThreeParams(DelegateName, Param1Type, Param2Type, Param3Type) \
    using DelegateName = Engivix::TMulticastDelegate<Param1Type, Param2Type, Param3Type>;

#define DECLARE_MULTICAST_DELEGATE_FourParams(DelegateName, Param1Type, Param2Type, Param3Type, Param4Type) \
    using DelegateName = Engivix::TMulticastDelegate<Param1Type, Param2Type, Param3Type, Param4Type>;
