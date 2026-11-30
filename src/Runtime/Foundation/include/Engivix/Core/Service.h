#pragma once
#include "Engivix/Core.h"
#include <string>
#include <string_view>
#include <functional>
#include <vector>
#include <memory>
#include <typeinfo>
#include <cassert>

#ifdef CreateService
#undef CreateService
#endif

namespace Engivix {

class ServiceRegistry;

template<typename T>
struct ServiceId {
    static int Get();
};

template<typename T>
class Service {
    friend class ServiceRegistry;
public:
    static T& Get();
    static bool IsRegistered();
private:
    static void Set(T* ptr);
};

// Owns all engine services, manages explicit init order and reverse-order shutdown.
// Each service is registered with an init callback and optional shutdown callback.
// Instance-based services (WindowManager, EventBus, etc.) use SetInstance() for
// Service<T>::Get() access without transferring ownership.
class ENG_FOUNDATION_API ServiceRegistry {
public:
    static int RegisterType(const char* typeName);
    static void SetInstance(int typeId, void* instance);
    static void* GetInstance(int typeId);

    ServiceRegistry() = default;
    ~ServiceRegistry() { ShutdownAll(); }

    // Register a service with explicit init/shutdown lambdas.
    // Ownership stays with the caller; registry stores a copy of the callbacks.
    void Add(std::string name,
             std::function<void()> init,
             std::function<void()> shutdown = nullptr);

    // Register an existing instance for Service<T>::Get() access.
    template<typename T>
    void SetInstance(T& instance) {
        Service<T>::Set(&instance);
        m_ResetCallbacks.push_back([]() { Service<T>::Set(nullptr); });
    }

    // Reset a registered instance to nullptr to prevent dangling pointers.
    template<typename T>
    void ResetInstance() {
        Service<T>::Set(nullptr);
    }

    // Instantiates, registers, and transfers ownership of a service to the registry.
    template<typename T, typename... Args>
    std::shared_ptr<T> CreateService(Args&&... args) {
        auto service = std::make_shared<T>(std::forward<Args>(args)...);
        m_OwnedServices.push_back(service);
        Service<T>::Set(service.get());
        m_ResetCallbacks.push_back([]() { Service<T>::Set(nullptr); });
        return service;
    }

    // Init all services in registration order.
    void InitAll();

    // Shutdown all services in reverse registration order.
    void ShutdownAll();

    size_t Count() const { return m_Entries.size(); }
    bool IsInitialized() const { return m_Initialized; }

private:
    struct Entry {
        std::string Name;
        std::function<void()> Init;
        std::function<void()> Shutdown;
    };
    std::vector<Entry> m_Entries;
    std::vector<std::function<void()>> m_ResetCallbacks;
    std::vector<std::shared_ptr<void>> m_OwnedServices;
    bool m_Initialized = false;
};

template<typename T>
inline int ServiceId<T>::Get() {
    static int id = ServiceRegistry::RegisterType(typeid(T).name());
    return id;
}

template<typename T>
inline T& Service<T>::Get() {
    T* ptr = static_cast<T*>(ServiceRegistry::GetInstance(ServiceId<T>::Get()));
    assert(ptr != nullptr && "Service requested but not registered!");
    return *ptr;
}

template<typename T>
inline bool Service<T>::IsRegistered() {
    return ServiceRegistry::GetInstance(ServiceId<T>::Get()) != nullptr;
}

template<typename T>
inline void Service<T>::Set(T* ptr) {
    ServiceRegistry::SetInstance(ServiceId<T>::Get(), ptr);
}

} // namespace Engivix
