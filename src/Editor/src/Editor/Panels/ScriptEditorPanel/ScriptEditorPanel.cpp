#include "ScriptEditorPanel.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "Editor/EditorUI.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/AssetManager.h"

#include <fstream>
#include <filesystem>

namespace Engivix {

std::unordered_map<std::string, std::shared_ptr<ScriptEditorPanel::State>> ScriptEditorPanel::s_ActiveEditors;

Ref<Engivix::UI::SWidget> ScriptEditorPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
    state->Editor = editor;

    using namespace Engivix::UI;

    // 1. Initialize CodeEditor
    state->CodeEditor = SNew(SCodeEditor);
    
    // Bind default monospaced font
    auto fontRenderer = FontManager::get().getFont();
    if (fontRenderer) {
        state->CodeEditor->font(fontRenderer);
    }

    // 2. Auto-create file with boilerplate if it does not exist
    std::filesystem::path p(state->CurrentFilePath);
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) {
        std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream out(p);
        if (out.is_open()) {
            std::string filename = p.stem().string();
            if (p.extension() == ".lua") {
                out << "-- " << filename << ".lua\n\n"
                    << "function OnCreate()\n"
                    << "    -- Initialize your script here\n"
                    << "end\n\n"
                    << "function OnUpdate(dt)\n"
                    << "    -- Update logic here\n"
                    << "end\n\n"
                    << "function OnFixedUpdate(fixedDt)\n"
                    << "    -- Physics update logic here\n"
                    << "end\n";
            } else if (p.extension() == ".cpp" || p.extension() == ".h" || p.extension() == ".hpp") {
                out << "#include \"Engivix/Core.h\"\n"
                    << "#include \"Engivix/Scene/ScriptableEntity.h\"\n\n"
                    << "class " << filename << " : public Engivix::ScriptableEntity {\n"
                    << "public:\n"
                    << "    void OnCreate() override {\n"
                    << "        // Initialize your script here\n"
                    << "    }\n\n"
                    << "    void OnUpdate(float dt) override {\n"
                    << "        // Update logic here\n"
                    << "    }\n\n"
                    << "    void OnFixedUpdate(float fixedDt) override {\n"
                    << "        // Physics update logic here\n"
                    << "    }\n"
                    << "};\n";
            }
            out.close();
        }
    }

    // 3. Read file content
    std::ifstream stream(state->CurrentFilePath);
    if (stream.is_open()) {
        std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        state->CodeEditor->text(text);
        stream.close();
    } else {
        state->CodeEditor->text("-- Failed to open file:\n-- " + state->CurrentFilePath);
    }

    // 4. Highlight Lua if file extension is .lua
    if (std::filesystem::path(state->CurrentFilePath).extension() == ".lua") {
        std::vector<std::string> luaKw = {
            "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
            "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true",
            "until", "while"
        };
        for (const auto& k : luaKw) {
            state->CodeEditor->addKeyword(k);
        }
    }

    // 5. Construct beautiful VS Code-style Toolbar
    auto toolbar = SNew(SHorizontalBox).spacing(10);
    *toolbar 
        + hSlot().autoWidth().vCenter()[
            SNew(SButton).text("Save Script").onClicked([state]() {
                SaveScript(state);
            })
        ]
        + hSlot().autoWidth().vCenter()[
            SNew(SButton).text("Force Hot-Reload").onClicked([state]() {
                SaveScript(state);
                ENG_CORE_INFO("Script Editor: Forcing Hot-Reload on {}", state->CurrentFilePath);
                // File changes are automatically picked up by AssetManager's directory watcher
            })
        ]
        + hSlot().fill().vCenter().padding(10, 0, 0, 0)[
            SNew(SLabel).text("File: " + state->CurrentFilePath).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))
        ];

    // 5. Combine into final Vertical Layout
    auto mainContent = SNew(SVerticalBox).spacing(4)
        + vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(glm::vec4(0.18f, 0.18f, 0.2f, 1.0f)).padding(6)
            [ toolbar ]
        ]
        + vSlot().fill()[
            state->CodeEditor
        ];

    return mainContent;
}

void ScriptEditorPanel::ShowInTab(std::shared_ptr<State> state, EditorUI* editor) {
    using namespace Engivix::UI;
    if (!editor) return;

    auto mainNode = editor->GetState().MainDockNode.lock();
    if (!mainNode) return;

    std::string tabId = "ScriptEditorTab_" + state->CurrentFilePath;
    if (auto existing = mainNode->findTabById(tabId)) {
        mainNode->addTab(existing, true);
        return;
    }

    auto content = Build(state, editor);
    std::string tabTitle = "Script Editor";
    if (!state->CurrentFilePath.empty()) {
        tabTitle = std::filesystem::path(state->CurrentFilePath).filename().string();
    }

    auto tab = SNew(SDockTab).tabId(tabId).title(tabTitle).icon("file-code").content(content).majorTab(true).widget;
    tab->onClosed([filePath = state->CurrentFilePath](Ref<Engivix::UI::SDockTab>) {
        ScriptEditorPanel::CloseAsset(filePath);
    });
    mainNode->addTab(tab, true);
}

void ScriptEditorPanel::CloseAsset(const std::string& filePath) {
    auto it = s_ActiveEditors.find(filePath);
    if (it != s_ActiveEditors.end()) {
        if (auto& state = it->second) {
            state->Editor = nullptr;
            state->CodeEditor = nullptr;
        }
        s_ActiveEditors.erase(it);
        ENG_CORE_INFO("[ScriptEditorPanel] Closed editor and released state for: {}", filePath);
    }
}

void ScriptEditorPanel::ClearActiveEditors() {
    for (auto& [path, state] : s_ActiveEditors) {
        if (state) {
            state->Editor = nullptr;
            state->CodeEditor = nullptr;
        }
    }
    s_ActiveEditors.clear();
    ENG_CORE_INFO("[ScriptEditorPanel] Cleared all active editors");
}

void ScriptEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
    if (s_ActiveEditors.find(filePath) != s_ActiveEditors.end()) {
        ShowInTab(s_ActiveEditors[filePath], editor);
        return;
    }

    auto state = std::make_shared<State>();
    state->CurrentFilePath = filePath;
    
    s_ActiveEditors[filePath] = state;
    ShowInTab(state, editor);
}

void ScriptEditorPanel::SaveScript(std::shared_ptr<State> state) {
    if (state && !state->CurrentFilePath.empty() && state->CodeEditor) {
        std::ofstream out(state->CurrentFilePath);
        if (out.is_open()) {
            out << state->CodeEditor->getText();
            out.close();
            ENG_CORE_INFO("Script Editor: Saved file successfully: {}", state->CurrentFilePath);
        } else {
            ENG_CORE_ERROR("Script Editor: Failed to save file: {}", state->CurrentFilePath);
        }
    }
}

} // namespace Engivix
