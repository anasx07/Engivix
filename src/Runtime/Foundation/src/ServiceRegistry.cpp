#include "Engivix/Core/Service.h"
#include "Engivix/Core/Log.h"
#include <unordered_map>
#include <mutex>
#include <vector>

namespace Engivix {

namespace {
    std::unordered_map<std::string, int> s_TypeNameToIdMap;
    std::vector<void*> s_Instances;
    std::recursive_mutex s_RegistryMutex;
}

int ServiceRegistry::RegisterType(const char* typeName)
{
    std::lock_guard lock(s_RegistryMutex);
    auto it = s_TypeNameToIdMap.find(typeName);
    if (it != s_TypeNameToIdMap.end()) {
        return it->second;
    }
    int newId = static_cast<int>(s_Instances.size());
    s_TypeNameToIdMap[typeName] = newId;
    s_Instances.push_back(nullptr);
    return newId;
}

void ServiceRegistry::SetInstance(int typeId, void* instance)
{
    std::lock_guard lock(s_RegistryMutex);
    if (typeId >= 0 && typeId < static_cast<int>(s_Instances.size())) {
        s_Instances[typeId] = instance;
    }
}

void* ServiceRegistry::GetInstance(int typeId)
{
    std::lock_guard lock(s_RegistryMutex);
    if (typeId >= 0 && typeId < static_cast<int>(s_Instances.size())) {
        return s_Instances[typeId];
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
