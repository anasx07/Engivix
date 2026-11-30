#include "SkyBuilderPlugin.h"
#include "Editor/Panels/SkyBuilderPanel/SkyBuilderPanel.h"

namespace Engivix {
    void SkyBuilderPlugin::OnEditorInit(class EditorUI* editor) {
        SkyBuilderPanel::ShowInTab(editor);
    }
}