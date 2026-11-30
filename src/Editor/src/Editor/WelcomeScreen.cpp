#include "WelcomeScreen.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuBar.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/ProjectTemplates.h"
#include <filesystem>
#include <cstdlib>
#include "NativeDialogs.h"

namespace Engivix {

    Ref<Engivix::UI::SWidget> WelcomeScreen::Build(
        std::function<void(const std::string& projectPath)> onProjectOpened,
        std::function<void(const std::string& parentFolder, const std::string& name, const std::string& language, const std::string& mode, const std::string& templateName)> onProjectCreated,
        const std::vector<std::string>& recentProjects,
        const std::string& defaultProjectPath)
    {
        using namespace Engivix::UI;

        // =====================================================================
        // Color Palette
        // =====================================================================
        const glm::vec4 bgDark       = {0.08f, 0.08f, 0.10f, 1.0f};
        const glm::vec4 bgPanel      = {0.12f, 0.12f, 0.14f, 1.0f};
        const glm::vec4 bgCard       = {0.16f, 0.16f, 0.18f, 1.0f};
        const glm::vec4 bgCardHover  = {0.20f, 0.20f, 0.24f, 1.0f};
        const glm::vec4 accentBlue   = {0.25f, 0.55f, 0.90f, 1.0f};
        const glm::vec4 accentGlow   = {0.30f, 0.60f, 1.00f, 0.12f};
        const glm::vec4 textPrimary  = {0.95f, 0.95f, 0.97f, 1.0f};
        const glm::vec4 textSecondary= {0.60f, 0.60f, 0.65f, 1.0f};
        const glm::vec4 textDimmed   = {0.40f, 0.40f, 0.45f, 1.0f};
        const glm::vec4 borderSubtle = {0.22f, 0.22f, 0.25f, 1.0f};

        auto makePremiumInput = [&](Ref<SWidget> input) {
            return SNew(SBorder)
                .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.6f))
                .borderColor(borderSubtle)
                .borderThickness(1.0f)
                .cornerRadius(6)
                .padding(8, 4)
                .heightOverride(32.0f)
                .content(input);
        };

        // =====================================================================
        // Header: Engine branding
        // =====================================================================
        auto header = SNew(SBorder)
            .backgroundColor(bgDark)
            .padding(32, 24)
            .content(
                SNew(SVerticalBox)
                + vSlot().autoHeight().content(
                    SNew(STextBlock)
                        .text("ENGIVIX ENGINE")
                        .fontSize(28)
                        .bold()
                        .color(textPrimary)
                )
                + vSlot().autoHeight().p(0, 4, 0, 0).content(
                    SNew(STextBlock)
                        .text("Game Development Environment")
                        .fontSize(14)
                        .color(textSecondary)
                )
            );

        // Path input field
        auto pathInput = SNew(SEditableText)
            .placeholder("Enter project path or folder...")
            .text("");

        auto browseBtn = SNew(SButton)
            .padding(10, 6)
            .heightOverride(32.0f)
            .backgroundColor(bgCard)
            .cornerRadius(6)
            .content(
                Engivix::UI::Icon("folder-close-filled").iconSize(16).WithStyle(
                    Style().Size(16).Color(textPrimary)
                )
            );
        
        // Capture pathInput as shared_ptr for the lambda
        Ref<SEditableText> pathInputPtr = pathInput;
        browseBtn->onClicked([pathInputPtr]() {
            auto folder = NativeDialogs::PickFolder();
            if (folder) {
                pathInputPtr->text(*folder);
                Engivix::UI::UILogger::info("WelcomeScreen: Selected folder: " + *folder);
            }
        });

        auto goBtn = SNew(SButton)
            .text("Open")
            .padding(16, 6)
            .heightOverride(32.0f)
            .backgroundColor(accentBlue)
            .cornerRadius(6);

        goBtn->onClicked([onProjectOpened, pathInputPtr]() {
            std::string path = pathInputPtr->getText();
            if (path.empty() || !std::filesystem::exists(path)) {
                Engivix::UI::UILogger::warn("WelcomeScreen: Path does not exist: " + path);
                return;
            }

            std::string finalPath = path;
            if (std::filesystem::is_directory(path)) {
                // Look for .exproj inside
                bool found = false;
                for (const auto& entry : std::filesystem::directory_iterator(path)) {
                    if (entry.path().extension() == ".exproj") {
                        finalPath = entry.path().string();
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    Engivix::UI::UILogger::error("WelcomeScreen: No .exproj file found in folder: " + path);
                    return;
                }
            } else if (std::filesystem::path(path).extension() != ".exproj") {
                Engivix::UI::UILogger::error("WelcomeScreen: Selected file is not a valid project (.exproj): " + path);
                return;
            }

            onProjectOpened(finalPath);
        });

        auto openSection = SNew(SVerticalBox)
            + vSlot().autoHeight().content(
                SNew(STextBlock).text("Open Project").fontSize(16).bold().color(textPrimary)
            )
            + vSlot().autoHeight().p(0, 8, 0, 0).content(
                SNew(SHorizontalBox).spacing(8)
                + hSlot().fill().content(makePremiumInput(pathInput))
                + hSlot().autoWidth().content(browseBtn)
                + hSlot().autoWidth().content(goBtn)
            );

        // --- NEW PROJECT SECTION ---
        auto newProjNameInput = SNew(SEditableText).placeholder("Project Name").text("MyNewProject");
        
        std::string initialPath = defaultProjectPath;
        if (initialPath.empty()) {
            // Use user documents folder as default project location
            initialPath = (std::filesystem::path(
                std::getenv("USERPROFILE") ? std::getenv("USERPROFILE") : 
                std::getenv("HOME") ? std::getenv("HOME") : ".")
                / "Documents" / "Engivix" / "Projects").string();
        }
        auto newProjPathInput = SNew(SEditableText).placeholder("Folder Location").text(initialPath);
        
        // --- Selection toggles setup ---
        const glm::vec4 toggleActive   = accentBlue;
        const glm::vec4 toggleInactive = bgCard;

        // --- Language toggle buttons ---
        auto selectedLang = std::make_shared<std::string>("Lua");

        auto luaBtn = SNew(SButton)
            .text("Lua")
            .padding(16, 6)
            .heightOverride(32.0f)
            .backgroundColor(toggleActive)
            .cornerRadius(6);

        auto cppBtn = SNew(SButton)
            .text("C++")
            .padding(16, 6)
            .heightOverride(32.0f)
            .backgroundColor(toggleInactive)
            .cornerRadius(6);

        Ref<SButton> luaBtnPtr = luaBtn;
        Ref<SButton> cppBtnPtr = cppBtn;

        luaBtn->onClicked([selectedLang, luaBtnPtr, cppBtnPtr, toggleActive, toggleInactive]() {
            *selectedLang = "Lua";
            luaBtnPtr->backgroundColor(toggleActive);
            cppBtnPtr->backgroundColor(toggleInactive);
        });

        cppBtn->onClicked([selectedLang, luaBtnPtr, cppBtnPtr, toggleActive, toggleInactive]() {
            *selectedLang = "C++";
            cppBtnPtr->backgroundColor(toggleActive);
            luaBtnPtr->backgroundColor(toggleInactive);
        });

        // --- Mode toggle buttons (2D/3D) ---
        auto selectedMode = std::make_shared<std::string>("3D");

        auto mode2DBtn = SNew(SButton)
            .text("2D")
            .padding(16, 6)
            .heightOverride(32.0f)
            .backgroundColor(toggleInactive)
            .cornerRadius(6);

        auto mode3DBtn = SNew(SButton)
            .text("3D")
            .padding(16, 6)
            .heightOverride(32.0f)
            .backgroundColor(toggleActive)
            .cornerRadius(6);

        Ref<SButton> mode2DBtnPtr = mode2DBtn;
        Ref<SButton> mode3DBtnPtr = mode3DBtn;

        mode2DBtn->onClicked([selectedMode, mode2DBtnPtr, mode3DBtnPtr, toggleActive, toggleInactive]() {
            *selectedMode = "2D";
            mode2DBtnPtr->backgroundColor(toggleActive);
            mode3DBtnPtr->backgroundColor(toggleInactive);
        });

        mode3DBtn->onClicked([selectedMode, mode2DBtnPtr, mode3DBtnPtr, toggleActive, toggleInactive]() {
            *selectedMode = "3D";
            mode3DBtnPtr->backgroundColor(toggleActive);
            mode2DBtnPtr->backgroundColor(toggleInactive);
        });

        auto newProjBrowseBtn = SNew(SButton)
            .padding(10, 6)
            .heightOverride(32.0f)
            .backgroundColor(bgCard)
            .cornerRadius(6)
            .content(
                Engivix::UI::Icon("folder-close-filled").iconSize(16).WithStyle(
                    Style().Size(16).Color(textPrimary)
                )
            );

        Ref<SEditableText> newProjPathInputPtr = newProjPathInput;
        Ref<SEditableText> newProjNameInputPtr = newProjNameInput;

        newProjBrowseBtn->onClicked([newProjPathInputPtr]() {
            auto folder = NativeDialogs::PickFolder();
            if (folder) {
                newProjPathInputPtr->text(*folder);
                Engivix::UI::UILogger::info("WelcomeScreen: New Project folder selected: " + *folder);
            }
        });

        auto createBtn = SNew(SButton)
            .text("Create Project")
            .padding(20, 6)
            .heightOverride(32.0f)
            .backgroundColor(accentBlue)
            .cornerRadius(6);

        auto selectedTemplate = std::make_shared<std::string>("Empty");
        auto templateCombo = SNew(SComboBox);
        templateCombo->heightOverride(32);
        templateCombo->widthOverride(150);
        
        Ref<Engivix::UI::STextBlock> templateDescText = SNew(STextBlock).text("").fontSize(12).color(textSecondary);

        for (auto& t : ProjectTemplates::GetAll()) templateCombo->addItem(t.Name);
        
        templateCombo->onSelectionChanged([selectedTemplate, templateDescText, selectedMode, mode2DBtnPtr, mode3DBtnPtr, toggleActive, toggleInactive](int, const FComboBoxItem& item) { 
            *selectedTemplate = item.label; 
            if (auto t = ProjectTemplates::Find(item.label)) {
                templateDescText->text(t->Description);
                if (t->DefaultMode == "2D") {
                    *selectedMode = "2D";
                    mode2DBtnPtr->backgroundColor(toggleActive);
                    mode3DBtnPtr->backgroundColor(toggleInactive);
                } else if (t->DefaultMode == "3D") {
                    *selectedMode = "3D";
                    mode3DBtnPtr->backgroundColor(toggleActive);
                    mode2DBtnPtr->backgroundColor(toggleInactive);
                }
            }
        });
        
        if (!ProjectTemplates::GetAll().empty()) {
            templateCombo->selectIndex(0); // This should trigger the callback
            if (auto t = ProjectTemplates::Find(ProjectTemplates::GetAll()[0].Name)) {
                templateDescText->text(t->Description);
            }
        }

        createBtn->onClicked([onProjectCreated, newProjNameInputPtr, newProjPathInputPtr, selectedLang, selectedMode, selectedTemplate]() {
            std::string name = newProjNameInputPtr->getText();
            std::string path = newProjPathInputPtr->getText();
            
            // Trim whitespace
            if (!name.empty()) {
                size_t first = name.find_first_not_of(" \t\n\r\f\v");
                if (first == std::string::npos) {
                    name.clear(); // Only whitespace
                } else {
                    size_t last = name.find_last_not_of(" \t\n\r\f\v");
                    name = name.substr(first, (last - first + 1));
                }
            }

            bool validName = !name.empty() && name.find_first_of("\\/:*?\"<>|") == std::string::npos;

            if (validName && !path.empty()) {
                onProjectCreated(path, name, *selectedLang, *selectedMode, *selectedTemplate);
            } else {
                Engivix::UI::UILogger::error("WelcomeScreen: Invalid project name. Cannot be empty or contain \\/:*?\"<>|");
            }
        });

        auto newSection = SNew(SVerticalBox)
            + vSlot().autoHeight().content(
                SNew(STextBlock).text("New Project").fontSize(16).bold().color(textPrimary)
            )
            + vSlot().autoHeight().p(0, 8, 0, 0).content(
                SNew(SHorizontalBox).spacing(8)
                + hSlot().basis(120).vCenter().content(SNew(STextBlock).text("Project Name:").fontSize(13).color(textSecondary))
                + hSlot().fill().content(makePremiumInput(newProjNameInput))
            )
            + vSlot().autoHeight().p(0, 8, 0, 0).content(
                SNew(SHorizontalBox).spacing(8)
                + hSlot().basis(120).vCenter().content(SNew(STextBlock).text("Project Location:").fontSize(13).color(textSecondary))
                + hSlot().fill().content(makePremiumInput(newProjPathInput))
                + hSlot().autoWidth().content(newProjBrowseBtn)
            )
            + vSlot().autoHeight().p(0, 8, 0, 0).content(
                SNew(SHorizontalBox).spacing(8)
                + hSlot().autoWidth().vCenter().content(
                    SNew(STextBlock).text("Scripting:").fontSize(13).color(textSecondary)
                )
                + hSlot().autoWidth().content(luaBtn)
                + hSlot().autoWidth().content(cppBtn)
                + hSlot().autoWidth().p(20, 0, 0, 0).vCenter().content(
                    SNew(STextBlock).text("Mode:").fontSize(13).color(textSecondary)
                )
                + hSlot().autoWidth().content(mode2DBtn)
                + hSlot().autoWidth().content(mode3DBtn)
                + hSlot().autoWidth().p(20, 0, 0, 0).vCenter().content(
                    SNew(STextBlock).text("Template:").fontSize(13).color(textSecondary)
                )
                + hSlot().autoWidth().content(templateCombo)
            )
            + vSlot().autoHeight().p(0, 8, 0, 0).content(
                SNew(SBorder).backgroundColor(bgCardHover).padding(12).cornerRadius(6).content(
                    SNew(SHorizontalBox).spacing(10)
                    + hSlot().autoWidth().vCenter().content(
                        Engivix::UI::Icon("info-circle").iconSize(16).WithStyle(Style().Size(16).Color(accentBlue))
                    )
                    + hSlot().fill().vCenter().content(templateDescText)
                )
            )
            + vSlot().autoHeight().p(0, 8, 0, 0).content(
                SNew(SHorizontalBox)
                + hSlot().fill().content(SNew(SBorder).backgroundColor(glm::vec4(0)))
                + hSlot().autoWidth().content(createBtn)
            );

        // =====================================================================
        // Recent Projects List
        // =====================================================================
        auto recentList = SNew(SVerticalBox).spacing(4);

        if (recentProjects.empty()) {
            recentList->addSlot(
                SNew(STextBlock)
                    .text("No recent projects")
                    .fontSize(13)
                    .color(textDimmed)
            ).autoHeight().p(0, 8);
        } else {
            for (const auto& projectPath : recentProjects) {
                // Extract folder name for display
                std::string folderName = std::filesystem::path(projectPath).filename().string();
                if (folderName.empty()) folderName = projectPath;

                auto card = SNew(SButton)
                    .padding(12, 10)
                    .backgroundColor(bgCard)
                    .cornerRadius(6);

                card->setContent(
                    SNew(SHorizontalBox).spacing(10)
                    + hSlot().autoWidth().vCenter().content(
                        Engivix::UI::Icon("folder-close-filled").iconSize(32).WithStyle(
                            Style().Size(24).Color(glm::vec4{0.70f, 0.55f, 0.25f, 1.0f})
                        )
                    )
                    + hSlot().fill().content(
                        SNew(SVerticalBox)
                        + vSlot().autoHeight().content(
                            SNew(STextBlock)
                                .text(folderName)
                                .fontSize(14)
                                .bold()
                                .color(textPrimary)
                        )
                        + vSlot().autoHeight().content(
                            SNew(STextBlock)
                                .text(projectPath)
                                .fontSize(11)
                                .color(textSecondary)
                        )
                    )
                );

                card->onClicked([onProjectOpened, projectPath]() {
                    if (std::filesystem::exists(projectPath)) {
                        // Recent projects are stored as .exproj paths, so we can open directly
                        onProjectOpened(projectPath);
                    } else {
                        Engivix::UI::UILogger::warn("WelcomeScreen: Project file no longer exists: " + projectPath);
                    }
                });

                recentList->addSlot(card).autoHeight();
            }
        }

        auto recentSection = SNew(SVerticalBox)
            + vSlot().autoHeight().content(
                SNew(STextBlock).text("Recent Projects").fontSize(16).bold().color(textPrimary)
            )
            + vSlot().autoHeight().p(0, 12, 0, 0).content(
                SNew(SScrollBox)
                + vSlot().fill().content(recentList)
            );

        // =====================================================================
        // Main Panel (centered content card)
        // =====================================================================
        auto centerPanel = SNew(SBorder)
            .backgroundColor(bgPanel)
            .cornerRadius(12)
            .padding(32)
            .content(
                SNew(SVerticalBox).spacing(20)
                + vSlot().autoHeight().content(newSection)
                + vSlot().autoHeight().content(
                    SNew(SBorder).backgroundColor(borderSubtle).padding(0).content(SNew(SSpacer).height(1))
                )
                + vSlot().autoHeight().content(openSection)
                + vSlot().autoHeight().content(
                    SNew(SBorder).backgroundColor(borderSubtle).padding(0).content(SNew(SSpacer).height(1))
                )
                + vSlot().fill().content(recentSection)
            );

        // Constrain the center panel width
        centerPanel->constraints().width(Layout::Absolute(750.0f));
        centerPanel->constraints().height(Layout::Absolute(650.0f));

        // =====================================================================
        // Full Screen Layout
        // =====================================================================
        return SNew(SBorder)
            .backgroundColor(bgDark)
            .padding(0)
            .content(
                SNew(SVerticalBox)
                + vSlot().autoHeight().content(header)
                + vSlot().fill().content(
                    SNew(SBox)
                        .hCenter()
                        .vCenter()
                        .Children(centerPanel)
                )
            );
    }

    Ref<Engivix::UI::SWidget> WelcomeScreen::BuildResume(
        const std::string& projectName,
        std::function<void()> onContinue,
        std::function<void()> onOpenWelcome)
    {
        using namespace Engivix::UI;

        // Styles
        glm::vec4 bgColor = {0.08f, 0.08f, 0.09f, 1.0f};
        glm::vec4 cardColor = {0.12f, 0.12f, 0.14f, 1.0f};
        glm::vec4 accentBlue = {0.2f, 0.5f, 0.9f, 1.0f};
        glm::vec4 textPrimary = {1.0f, 1.0f, 1.0f, 1.0f};
        glm::vec4 textSecondary = {0.6f, 0.6f, 0.6f, 1.0f};

        auto root = SNew(SBorder)
            .backgroundColor(bgColor)
            .padding(0)
            [
                SNew(SBox)
                .hCenter()
                .vCenter()
                [
                    SNew(SBorder)
                    .backgroundColor(cardColor)
                    .cornerRadius(12)
                    .padding(40)
                    [
                        SNew(SVerticalBox)
                        + vSlot().autoHeight().content(
                            SNew(STextBlock)
                            .text("Engivix Engine")
                            .fontSize(24)
                            .bold()
                            .color(accentBlue)
                        )
                        + vSlot().autoHeight().p(0, 20, 0, 0).content(
                            SNew(STextBlock)
                            .text("Welcome back!")
                            .fontSize(18)
                            .color(textPrimary)
                        )
                        + vSlot().autoHeight().p(0, 10, 0, 20).content(
                            SNew(STextBlock)
                            .text("You were opening " + projectName + " last time. Would you like to continue?")
                            .fontSize(14)
                            .color(textSecondary)
                        )
                        + vSlot().autoHeight().content(
                            SNew(SHorizontalBox).spacing(15)
                            + hSlot().fill().content(
                                SNew(SButton)
                                .text("Continue with " + projectName)
                                .padding(15, 10)
                                .backgroundColor(accentBlue)
                                .cornerRadius(6)
                                .onClicked(onContinue)
                            )
                            + hSlot().autoWidth().content(
                                SNew(SButton)
                                .text("Open Welcome Screen")
                                .padding(15, 10)
                                .backgroundColor(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f))
                                .cornerRadius(6)
                                .onClicked(onOpenWelcome)
                            )
                        )
                    ]
                ]
            ];

        return root;
    }

} // namespace Engivix
