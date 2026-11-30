#include "Engivix/Core/Service.h"
#include "Engivix/Core/Log.h"
#include <unordered_map>
#include <array>
#include <mutex>
#include <vector>

namespace Engivix {

namespace {
    std::unordered_map<std::string, int> s_TypeNameToIdMap;
    constexpr size_t kMaxServiceTypes = 4096;
    std::array<std::atomic<void*>, kMaxServiceTypes> s_Instances{};
    std::recursive_mutex s_RegistryMutex;
}

int ServiceRegistry::RegisterType(const char* typeName)
{
    std::lock_guard lock(s_RegistryMutex);
    auto it = s_TypeNameToIdMap.find(typeName);
    if (it != s_TypeNameToIdMap.end()) {
        return it->second;
    }
    if (s_TypeNameToIdMap.size() >= kMaxServiceTypes) {
        ENG_CORE_ERROR("ServiceRegistry: service type limit ({}) exceeded", kMaxServiceTypes);
        return -1;
    }
    int newId = static_cast<int>(s_TypeNameToIdMap.size());
    s_TypeNameToIdMap[typeName] = newId;
    return newId;
}

void ServiceRegistry::SetInstance(int typeId, void* instance)
{
    std::lock_guard lock(s_RegistryMutex);
    if (typeId >= 0 && typeId < static_cast<int>(s_Instances.size())) {
        s_Instances[static_cast<size_t>(typeId)].store(instance, std::memory_order_release);
    }
}

void* ServiceRegistry::GetInstance(int typeId)
{
    if (typeId >= 0 && typeId < static_cast<int>(kMaxServiceTypes)) {
        return s_Instances[static_cast<size_t>(typeId)].load(std::memory_order_acquire);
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
