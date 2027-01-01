#include "Engivix/Core/Service.h"
#include "Engivix/Core/Log.h"
#include <unordered_map>
#include <array>
#include <mutex>
#include <vector>

namespace Engivix {

namespace {
    constexpr size_t kMaxServiceTypes = 4096;
    struct ServiceRegistryState {
        std::unordered_map<std::string, int> TypeNameToIdMap;
        std::array<std::atomic<void*>, kMaxServiceTypes> Instances{};
        std::recursive_mutex Mutex;
    };

    ServiceRegistryState& GetRegistryState() {
        // Intentionally leaked immortal singleton to avoid SIOF / static teardown UAF
        static auto* s_State = new ServiceRegistryState();
        return *s_State;
    }
}

int ServiceRegistry::RegisterType(const char* typeName)
{
    if (!typeName) return -1;
    auto& state = GetRegistryState();
    std::lock_guard lock(state.Mutex);
    auto it = state.TypeNameToIdMap.find(typeName);
    if (it != state.TypeNameToIdMap.end()) {
        return it->second;
    }
    if (state.TypeNameToIdMap.size() >= kMaxServiceTypes) {
        ENG_CORE_ERROR("ServiceRegistry: service type limit ({}) exceeded", kMaxServiceTypes);
        return -1;
    }
    int newId = static_cast<int>(state.TypeNameToIdMap.size());
    state.TypeNameToIdMap[typeName] = newId;
    return newId;
}

void ServiceRegistry::SetInstance(int typeId, void* instance)
{
    auto& state = GetRegistryState();
    std::lock_guard lock(state.Mutex);
    if (typeId >= 0 && typeId < static_cast<int>(state.Instances.size())) {
        state.Instances[static_cast<size_t>(typeId)].store(instance, std::memory_order_release);
    }
}

void* ServiceRegistry::GetInstance(int typeId)
{
    if (typeId >= 0 && typeId < static_cast<int>(kMaxServiceTypes)) {
        return GetRegistryState().Instances[static_cast<size_t>(typeId)].load(std::memory_order_acquire);
    }
    return nullptr;
}


void ServiceRegistry::Add(std::string name,
                          std::function<void()> init,
                          std::function<void()> shutdown)
{
    m_Entries.push_back({std::move(name), std::move(init), std::move(shutdown)});
}

void ServiceRegistry::InitAll()
{
    if (Log::GetCoreLogger()) {
        ENG_CORE_INFO("=== Service Init ({}) ===", m_Entries.size());
    }
    for (auto& entry : m_Entries) {
        if (Log::GetCoreLogger()) {
            ENG_CORE_TRACE("  Init: {}", entry.Name);
        }
        if (entry.Init)
            entry.Init();
    }
    m_Initialized = true;
}

void ServiceRegistry::ShutdownAll()
{
    if (m_Initialized) {
        if (Log::GetCoreLogger()) {
            ENG_CORE_INFO("=== Service Shutdown ({}) ===", m_Entries.size());
        }
        for (auto it = m_Entries.rbegin(); it != m_Entries.rend(); ++it) {
            if (Log::GetCoreLogger()) {
                ENG_CORE_TRACE("  Shutdown: {}", it->Name);
            }
            if (it->Shutdown)
                it->Shutdown();
        }
        m_Initialized = false;
    }

    for (auto& cb : m_ResetCallbacks) {
        cb();
    }
    m_ResetCallbacks.clear();

    while (!m_OwnedServices.empty()) {
        m_OwnedServices.pop_back();
    }
}

} // namespace Engivix
