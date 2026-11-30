#pragma once
#include "Engivix/Core.h"
#include "Engivix/Scripting/Abstraction/IScriptBackend.h"
#include <string>

namespace Engivix {

    class ENGIVIX_API BlueprintScriptBackend : public IScriptBackend
    {
    public:
        BlueprintScriptBackend() = default;

        const char* GetName() const override { return "BlueprintScriptBackend"; }

        bool Supports(const std::string& scriptName) override;

        ScriptableEntity* CreateInstance(const std::string& scriptName) override;

        std::vector<ReflectableVariable> GetVariables(const std::string& scriptName) override;

        void Reload() override;
    };

}
