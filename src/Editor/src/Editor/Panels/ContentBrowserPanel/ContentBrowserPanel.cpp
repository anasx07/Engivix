#include "ContentBrowserPanel.h"
#include "EditorApp.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Engivix/Core/VFS.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"

namespace Engivix {

    Ref<Engivix::UI::SWidget> ContentBrowserPanel::Build(EditorUI* editor, const std::string& projectPath) {
        using namespace Engivix::UI;
        auto contentBrowser = SNew(SContentBrowser);
        editor->GetState().ContentBrowser = contentBrowser.widget;

        if (!projectPath.empty()) {
            std::filesystem::path rootDir = std::filesystem::path(projectPath).parent_path() / "Content";
            contentBrowser->addRoot("Content", rootDir, "home");
        }
        
        std::filesystem::path engineContentDir = VFS::Resolve("EngineContent");
        if (std::filesystem::exists(engineContentDir)) {
            contentBrowser->addRoot("Engine", engineContentDir, "database");
        }

        contentBrowser->thumbnailProvider([](const Engivix::UI::FFileEntry& entry) -> std::string {
            if (entry.Type == Engivix::UI::EFileType::Texture) {
                return entry.Path;
            }
            return "";
        });

        contentBrowser->onAssetDoubleClicked([](const std::string& path) {
            if (path.find(".exlvl") != std::string::npos || path.find(".escene") != std::string::npos || path.find(".scene") != std::string::npos) {
                auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                app.PromptSaveDirtyContent([path]() {
                    Application::Get().SubmitPostFrameTask([path]() {
                    Application::Get().LoadScene(path);
                    });
                });
            }
        });
        contentBrowser->onCreateLevelRequested([editor, projectPath](const std::string& path) {
            editor->ShowCreateLevelModal(projectPath, path);
        });

        return SNew(SVerticalBox)
            + vSlot().autoHeight()[
                SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8)[
                    SNew(SHorizontalBox) + hSlot().fill()[ SNew(STextBlock).text("CONTENT BROWSER").fontSize(11).bold().color(editor::EditorColors::TextSecondary) ]
                ]
            ]
            + vSlot().fill()[contentBrowser];
    }

    void ContentBrowserPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "ContentBrowserTab";
        auto existing = mainNode->findTabById(tabId);
        if (existing) {
            mainNode->addTab(existing);
            return;
        }

        auto content = ContentBrowserPanel::Build(editor, editor->GetState().ProjectPath);
        auto tab = SNew(SDockTab).tabId(tabId).title("Asset Browser").icon("folder").content(content).widget;
        mainNode->addTab(tab);
    }
}

