#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Plugin.h"

namespace Engivix {

    class ENG_EDITOR_CORE_API SkyBuilderPlugin : public IToolPlugin {
    public:
        const char* GetName() const override { return "SkyBuilderPlugin"; }
        bool Initialize() override { return true; }
        void Shutdown() override {}
        
        void OnEditorInit(class EditorUI* editor) override;
        void OnEditorShutdown() override {}
    };

}