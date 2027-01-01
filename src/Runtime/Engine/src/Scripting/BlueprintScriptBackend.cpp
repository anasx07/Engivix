#include "Engivix/Scripting/BlueprintScriptBackend.h"
#include "Engivix/Scripting/BlueprintScriptInstance.h"
#include "Engivix/Core/Log.h"
#include <charconv>
#include <string_view>

namespace Engivix {

    bool BlueprintScriptBackend::Supports(const std::string& scriptName)
    {
        return scriptName.starts_with("Blueprint:");
    }

    ScriptableEntity* BlueprintScriptBackend::CreateInstance(const std::string& scriptName)
    {
        constexpr std::string_view kPrefix = "Blueprint:";
        if (!scriptName.starts_with(kPrefix)) return nullptr;

        std::string_view handleView(scriptName);
        handleView.remove_prefix(kPrefix.size());
        uint64_t handle = 0;
        const auto [ptr, ec] = std::from_chars(handleView.data(), handleView.data() + handleView.size(), handle);
        if (ec != std::errc{} || ptr != handleView.data() + handleView.size()) {
            ENG_CORE_ERROR("BlueprintScriptBackend: Invalid blueprint handle in '{0}'", scriptName);
            return nullptr;
        }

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
