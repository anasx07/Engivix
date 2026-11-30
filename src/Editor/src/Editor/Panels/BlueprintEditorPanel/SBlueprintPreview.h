#pragma once

#include "Engivix/Core.h"
#include "Editor/UI/Widgets/SAssetPreview.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"

namespace Engivix::UI { struct FDragDropEvent; }

namespace Engivix {

    class BlueprintViewportClient;

    class ENG_EDITOR_CORE_API SBlueprintPreview : public SAssetPreview {
    public:
        std::weak_ptr<BlueprintEditorPanel::State> m_State;

        SBlueprintPreview();

        std::shared_ptr<BlueprintViewportClient> GetBlueprintClient() const;

        virtual void onTick(float deltaTime) override;
        virtual bool canAcceptDrop(const Engivix::UI::FDragDropEvent& event) const override;
        virtual bool onDrop(const Engivix::UI::FDragDropEvent& event) override;

        AssetHandle GetCachedAssetHandle() const { return m_CachedAssetHandle; }
        const std::string& GetCachedFilePath() const { return m_CachedFilePath; }

    private:
        AssetHandle m_CachedAssetHandle = 0;
        std::string m_CachedFilePath;
    };

}
