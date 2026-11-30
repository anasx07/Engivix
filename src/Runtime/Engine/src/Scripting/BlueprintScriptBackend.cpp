#include "Engivix/Scripting/BlueprintScriptBackend.h"
#include "Engivix/Scripting/BlueprintScriptInstance.h"

namespace Engivix {

    bool BlueprintScriptBackend::Supports(const std::string& scriptName)
    {
        return scriptName.find("Blueprint:") == 0;
    }

    ScriptableEntity* BlueprintScriptBackend::CreateInstance(const std::string& scriptName)
    {
        if (scriptName.find("Blueprint:") != 0) return nullptr;
        
        std::string handleStr = scriptName.substr(10);
        uint64_t handle = std::stoull(handleStr);
        
        auto* instance = new BlueprintScriptInstance(handle);
        if (m_OnScriptCreated) m_OnScriptCreated(scriptName);
        return instance;
    }

    std::vector<ReflectableVariable> BlueprintScriptBackend::GetVariables(const std::string& scriptName)
    {
        // Reflection data for blueprints is accessed dynamically via BlueprintComponent::PropertyOverrides
        return {};
    }

    void BlueprintScriptBackend::Reload()
    {
        ENG_CORE_INFO("BlueprintScriptBackend: Reload requested");
    }

}
