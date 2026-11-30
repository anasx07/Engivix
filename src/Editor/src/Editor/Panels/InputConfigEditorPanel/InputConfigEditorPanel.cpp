#include "InputConfigEditorPanel.h"
#include "EditorApp.h"
#include "Editor/EditorUI.h"
#include "Editor/ProjectManager.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Engivix/Application.h"
#include "Engivix/Input.h"
#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Runtime/Widgets/Visual/SToast.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <vector>
#include <cctype>

namespace Engivix {

    static KeyCode ParseKeyCode(const std::string& str) {
        if (str.length() == 1) {
            char c = static_cast<char>(std::toupper(static_cast<unsigned char>(str[0])));
            if (c >= 'A' && c <= 'Z') return static_cast<KeyCode>(c);
            if (c >= '0' && c <= '9') return static_cast<KeyCode>(c);
        }
        std::string upper = str;
        for (auto& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (upper == "SPACE") return KeyCode::Space;
        if (upper == "LEFTSHIFT" || upper == "SHIFT") return KeyCode::LeftShift;
        if (upper == "RIGHTSHIFT") return KeyCode::RightShift;
        if (upper == "LEFTCTRL" || upper == "CONTROL" || upper == "CTRL") return KeyCode::LeftControl;
        if (upper == "RIGHTCTRL") return KeyCode::RightControl;
        if (upper == "LEFTALT" || upper == "ALT") return KeyCode::LeftAlt;
        if (upper == "RIGHTALT") return KeyCode::RightAlt;
        if (upper == "ESCAPE" || upper == "ESC") return KeyCode::Escape;
        if (upper == "ENTER" || upper == "RETURN") return KeyCode::Enter;
        if (upper == "TAB") return KeyCode::Tab;
        if (upper == "UP") return KeyCode::Up;
        if (upper == "DOWN") return KeyCode::Down;
        if (upper == "LEFT") return KeyCode::Left;
        if (upper == "RIGHT") return KeyCode::Right;
        return KeyCode::Unknown;
    }

    static GamepadButton ParseGamepadButton(const std::string& str) {
        if (str == "GamepadButtonA") return GamepadButton::A;
        if (str == "GamepadButtonB") return GamepadButton::B;
        if (str == "GamepadButtonX") return GamepadButton::X;
        if (str == "GamepadButtonY") return GamepadButton::Y;
        if (str == "GamepadLeftBumper") return GamepadButton::LeftBumper;
        if (str == "GamepadRightBumper") return GamepadButton::RightBumper;
        if (str == "GamepadStart") return GamepadButton::Start;
        if (str == "GamepadBack") return GamepadButton::Back;
        return GamepadButton::A;
    }

    static GamepadAxis ParseGamepadAxis(const std::string& str) {
        if (str == "LeftX") return GamepadAxis::LeftX;
        if (str == "LeftY") return GamepadAxis::LeftY;
        if (str == "RightX") return GamepadAxis::RightX;
        if (str == "RightY") return GamepadAxis::RightY;
        if (str == "LeftTrigger") return GamepadAxis::LeftTrigger;
        if (str == "RightTrigger") return GamepadAxis::RightTrigger;
        return GamepadAxis::LeftX;
    }

    struct FActionMappingData {
        std::string Name;
        std::vector<std::string> Keys;
    };

    struct FAxisMappingData {
        std::string Name;
        std::string Positive;
        std::string Negative;
        std::string GamepadAxis;
        float Scale = 1.0f;
    };

    class InputConfigSaveCommand : public ICommand {
    public:
        InputConfigSaveCommand(const std::string& filePath, const std::string& oldContent, const std::string& newContent)
            : m_FilePath(filePath), m_OldContent(oldContent), m_NewContent(newContent) {}

        virtual void Execute() override {
            std::ofstream out(m_FilePath);
            if (out.is_open()) {
                out << m_NewContent;
            }
            InputConfigEditorPanel::LoadConfigIntoInput(m_FilePath);
        }

        virtual void Undo() override {
            std::ofstream out(m_FilePath);
            if (out.is_open()) {
                out << m_OldContent;
            }
            InputConfigEditorPanel::LoadConfigIntoInput(m_FilePath);
        }

        virtual std::string GetDescription() const override { return "Save Input Config"; }

    private:
        std::string m_FilePath;
        std::string m_OldContent;
        std::string m_NewContent;
    };

    // Custom Slate widget to manage the input config visual editor safely with deferred frame rebuilding
    class SInputConfigEditor : public Engivix::UI::SCompoundWidget {
    public:
        void construct(const std::string& filePath, EditorUI* editor) {
            m_FilePath = filePath;
            m_Editor = editor;
            m_bNeedsRebuild = false;

            // Load and parse JSON or INI
            nlohmann::json j;
            if (std::filesystem::exists(m_FilePath)) {
                std::ifstream file(m_FilePath);
                if (file.is_open()) {
                    if (m_FilePath.size() >= 4 && m_FilePath.substr(m_FilePath.size() - 4) == ".ini") {
                        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                        j = ProjectManager::ParseInputIniToJson(content);
                    } else {
                        try { file >> j; } catch (...) {}
                    }
                    file.close();
                }
            }

            bool hasActions = j.contains("actions") && j["actions"].is_array() && !j["actions"].empty();
            bool hasAxes = j.contains("axes") && j["axes"].is_array() && !j["axes"].empty();
            if (!hasActions && !hasAxes) {
                j = ProjectManager::GetDefaultInputConfigJson();
                std::ofstream out(m_FilePath);
                if (out.is_open()) {
                    if (m_FilePath.size() >= 4 && m_FilePath.substr(m_FilePath.size() - 4) == ".ini") {
                        out << ProjectManager::ConvertInputJsonToIni(j);
                    } else {
                        out << j.dump(4);
                    }
                    out.close();
                }
            }

            if (j.contains("actions") && j["actions"].is_array()) {
                for (const auto& act : j["actions"]) {
                    FActionMappingData data;
                    data.Name = act.value("name", "NewAction");
                    if (act.contains("keys") && act["keys"].is_array()) {
                        for (const auto& k : act["keys"]) {
                            data.Keys.push_back(k);
                        }
                    }
                    m_Actions.push_back(data);
                }
            }

            if (j.contains("axes") && j["axes"].is_array()) {
                for (const auto& axis : j["axes"]) {
                    FAxisMappingData data;
                    data.Name = axis.value("name", "NewAxis");
                    data.Positive = axis.value("positive", "W");
                    data.Negative = axis.value("negative", "S");
                    data.GamepadAxis = axis.value("gamepad_axis", "LeftY");
                    data.Scale = axis.value("scale", 1.0f);
                    m_Axes.push_back(data);
                }
            }

            m_ContentBox = SNew(Engivix::UI::SVerticalBox).spacing(12).p(16).widget;
            
            auto scrollBox = SNew(Engivix::UI::SScrollBox)[m_ContentBox];
            setContent(scrollBox.widget);

            rebuildUI();
        }

        virtual void onTick(float deltaTime) override {
            SCompoundWidget::onTick(deltaTime);
            if (m_bNeedsRebuild) {
                m_bNeedsRebuild = false;
                rebuildUI();
            }
        }

        virtual bool needsTick() const override {
            return m_bNeedsRebuild || SCompoundWidget::needsTick();
        }

    private:
        void rebuildUI() {
            using namespace Engivix::UI;
            m_ContentBox->clearSlots();

            // ────── TITLE & TOP BAR ──────
            auto topBar = SNew(SHorizontalBox).spacing(8);
            *topBar << hSlot().fill().vCenter()[
                SNew(STextBlock).text("Input Action Mapping Configuration").bold().fontSize(16).color(editor::EditorColors::TextPrimary)
            ];

            auto resetBtn = SNew(SButton).text("Reset Defaults").padding(12, 6)
                .onClicked([this]() {
                    auto defJson = ProjectManager::GetDefaultInputConfigJson();
                    m_Actions.clear();
                    m_Axes.clear();
                    for (const auto& act : defJson["actions"]) {
                        FActionMappingData data;
                        data.Name = act.value("name", "NewAction");
                        for (const auto& k : act["keys"]) data.Keys.push_back(k);
                        m_Actions.push_back(data);
                    }
                    for (const auto& axis : defJson["axes"]) {
                        FAxisMappingData data;
                        data.Name = axis.value("name", "NewAxis");
                        data.Positive = axis.value("positive", "W");
                        data.Negative = axis.value("negative", "S");
                        data.GamepadAxis = axis.value("gamepad_axis", "LeftY");
                        data.Scale = axis.value("scale", 1.0f);
                        m_Axes.push_back(data);
                    }
                    m_bNeedsRebuild = true;
                });
            *topBar << hSlot().autoWidth()[resetBtn];

            auto saveBtn = SNew(SButton).text("Save Settings").padding(12, 6)
                .onClicked([this]() {
                    nlohmann::json saveJson;
                    saveJson["actions"] = nlohmann::json::array();
                    for (const auto& act : m_Actions) {
                        nlohmann::json actJson;
                        actJson["name"] = act.Name;
                        actJson["keys"] = act.Keys;
                        saveJson["actions"].push_back(actJson);
                    }

                    saveJson["axes"] = nlohmann::json::array();
                    for (const auto& axis : m_Axes) {
                        nlohmann::json axisJson;
                        axisJson["name"] = axis.Name;
                        axisJson["positive"] = axis.Positive;
                        axisJson["negative"] = axis.Negative;
                        axisJson["gamepad_axis"] = axis.GamepadAxis;
                        axisJson["scale"] = axis.Scale;
                        saveJson["axes"].push_back(axisJson);
                    }

                    std::string oldContent;
                    {
                        std::ifstream in(m_FilePath);
                        if (in.is_open()) {
                            oldContent.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                        }
                    }

                    std::string newContent;
                    if (m_FilePath.size() >= 4 && m_FilePath.substr(m_FilePath.size() - 4) == ".ini") {
                        newContent = ProjectManager::ConvertInputJsonToIni(saveJson);
                    } else {
                        newContent = saveJson.dump(4);
                    }

                    CommandHistory::ExecuteCommand(std::make_shared<InputConfigSaveCommand>(m_FilePath, oldContent, newContent));

                    // Synchronize across Config/DefaultInput.ini, Config/InputMappings.json, and Content/ProjectInput.input
                    std::filesystem::path p(m_FilePath);
                    std::filesystem::path projectDir = p.parent_path();
                    if (projectDir.filename() == "Content" || projectDir.filename() == "Config") {
                        projectDir = projectDir.parent_path();
                    }
                    if (std::filesystem::exists(projectDir / "Config")) {
                        std::ofstream iniOut(projectDir / "Config" / "DefaultInput.ini");
                        if (iniOut.is_open()) iniOut << ProjectManager::ConvertInputJsonToIni(saveJson);
                        std::ofstream jsonOut(projectDir / "Config" / "InputMappings.json");
                        if (jsonOut.is_open()) jsonOut << saveJson.dump(4);
                    }
                    if (std::filesystem::exists(projectDir / "Content")) {
                        std::ofstream inputOut(projectDir / "Content" / "ProjectInput.input");
                        if (inputOut.is_open()) inputOut << saveJson.dump(4);
                    }

                    InputConfigEditorPanel::LoadConfigIntoInput(m_FilePath);
                    ShowNotification("Input Config Saved successfully!", 1);
                });
            *topBar << hSlot().autoWidth()[saveBtn];
            *m_ContentBox << vSlot().autoHeight()[topBar];

            *m_ContentBox << vSlot().autoHeight()[SNew(SBorder).color(glm::vec4(0.2f, 0.2f, 0.2f, 0.5f)).heightOverride(1.0f)];

            // ────── ACTION MAPPINGS SECTION ──────
            auto actionHeader = SNew(SHorizontalBox).spacing(8);
            *actionHeader << hSlot().fill().vCenter()[
                SNew(STextBlock).text("Action Mappings (Button triggers)").bold().fontSize(13).color(editor::EditorColors::TextSecondary)
            ];

            auto addActionBtn = SNew(SButton).text("+ Add Action Mapping").padding(6, 4)
                .onClicked([this]() {
                    FActionMappingData data;
                    data.Name = "NewAction";
                    data.Keys = {"Space"};
                    m_Actions.push_back(data);
                    m_bNeedsRebuild = true;
                });
            *actionHeader << hSlot().autoWidth()[addActionBtn];
            *m_ContentBox << vSlot().autoHeight()[actionHeader];

            // List Action Mappings
            for (size_t i = 0; i < m_Actions.size(); ++i) {
                auto& act = m_Actions[i];
                auto actBox = SNew(SVerticalBox).spacing(6);

                auto actRow = SNew(SHorizontalBox).spacing(8);
                auto nameInput = SNew(SEditableText).text(act.Name);
                nameInput->onTextChanged([this, i](const std::string& text) {
                    m_Actions[i].Name = text;
                });
                
                auto premiumInput = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).padding(6, 4)
                    .heightOverride(24.0f)[nameInput];

                *actRow << hSlot().basis(150)[premiumInput];

                // Keys list
                auto keyBar = SNew(SHorizontalBox).spacing(4);
                for (size_t kIdx = 0; kIdx < act.Keys.size(); ++kIdx) {
                    auto& keyName = act.Keys[kIdx];
                    auto keyPill = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.15f, 0.15f, 0.15f, 1.0f))
                        .borderColor(glm::vec4(0.3f, 0.3f, 0.3f, 0.8f)).borderThickness(1.0f)
                        .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(4, 2)
                        [
                            SNew(SHorizontalBox).spacing(6)
                            + hSlot().autoWidth().vCenter()[SNew(STextBlock).text(keyName).fontSize(10)]
                            + hSlot().autoWidth().vCenter()[
                                SNew(SButton).text("x").padding(2, 0)
                                .onClicked([this, i, kIdx]() {
                                    auto& keys = m_Actions[i].Keys;
                                    keys.erase(keys.begin() + kIdx);
                                    m_bNeedsRebuild = true;
                                })
                            ]
                        ];
                    *keyBar << hSlot().autoWidth()[keyPill];
                }

                // Add Key Selector
                auto addKeyCombo = SNew(SComboBox);
                addKeyCombo->heightOverride(24.0f);
                addKeyCombo->constraints().width(Layout::Absolute(110.0f));
                addKeyCombo->addItem("+ Add Key");
                static const std::vector<std::string> keysPool = {
                    "W", "A", "S", "D", "E", "Q", "F", "C", "R", "Tab",
                    "Space", "Enter", "LeftShift", "LeftCtrl", "Escape", 
                    "GamepadButtonA", "GamepadButtonB", "GamepadButtonX", "GamepadButtonY"
                };
                for (const auto& k : keysPool) addKeyCombo->addItem(k);
                addKeyCombo->selectIndex(0);
                addKeyCombo->onSelectionChanged([this, i](int index, const FComboBoxItem& item) {
                    if (index > 0) {
                        m_Actions[i].Keys.push_back(item.label);
                        m_bNeedsRebuild = true;
                    }
                });
                *keyBar << hSlot().autoWidth()[addKeyCombo];

                *actRow << hSlot().fill()[keyBar];

                auto delActBtn = SNew(SButton).text("Delete").padding(6, 2)
                    .onClicked([this, i]() {
                        m_Actions.erase(m_Actions.begin() + i);
                        m_bNeedsRebuild = true;
                    });
                *actRow << hSlot().autoWidth().vCenter()[delActBtn];

                *actBox << vSlot().autoHeight()[actRow];

                auto actBorder = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.12f, 0.12f, 0.12f, 0.6f))
                    .borderColor(glm::vec4(0.2f, 0.2f, 0.2f, 0.8f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(4.0f, 4.0f, 4.0f, 4.0f)).p(8)
                    [actBox];

                *m_ContentBox << vSlot().autoHeight()[actBorder];
            }

            *m_ContentBox << vSlot().autoHeight()[SNew(SBorder).color(glm::vec4(0.2f, 0.2f, 0.2f, 0.5f)).heightOverride(1.0f)];

            // ────── AXIS MAPPINGS SECTION ──────
            auto axisHeader = SNew(SHorizontalBox).spacing(8);
            *axisHeader << hSlot().fill().vCenter()[
                SNew(STextBlock).text("Axis Mappings (Scaled range movements)").bold().fontSize(13).color(editor::EditorColors::TextSecondary)
            ];

            auto addAxisBtn = SNew(SButton).text("+ Add Axis Mapping").padding(6, 4)
                .onClicked([this]() {
                    FAxisMappingData data;
                    data.Name = "NewAxis";
                    data.Positive = "W";
                    data.Negative = "S";
                    data.GamepadAxis = "LeftY";
                    data.Scale = 1.0f;
                    m_Axes.push_back(data);
                    m_bNeedsRebuild = true;
                });
            *axisHeader << hSlot().autoWidth()[addAxisBtn];
            *m_ContentBox << vSlot().autoHeight()[axisHeader];

            // List Axis Mappings
            for (size_t i = 0; i < m_Axes.size(); ++i) {
                auto& axis = m_Axes[i];
                auto axisBox = SNew(SVerticalBox).spacing(6);

                auto axisRow = SNew(SHorizontalBox).spacing(8);
                auto nameInput = SNew(SEditableText).text(axis.Name);
                nameInput->onTextChanged([this, i](const std::string& text) {
                    m_Axes[i].Name = text;
                });
                
                auto premiumInput = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).padding(6, 4)
                    .heightOverride(24.0f)[nameInput];

                *axisRow << hSlot().basis(150)[premiumInput];

                // Positive Key
                auto posCombo = SNew(SComboBox);
                posCombo->heightOverride(24.0f);
                posCombo->constraints().width(Layout::Absolute(80.0f));
                static const std::vector<std::string> keysPool = {"W", "A", "S", "D", "Up", "Down", "Left", "Right", "Space"};
                int posIdx = 0;
                for (size_t k = 0; k < keysPool.size(); ++k) {
                    posCombo->addItem(keysPool[k]);
                    if (keysPool[k] == axis.Positive) posIdx = static_cast<int>(k);
                }
                posCombo->selectIndex(posIdx);
                posCombo->onSelectionChanged([this, i](int, const FComboBoxItem& item) {
                    m_Axes[i].Positive = item.label;
                });
                *axisRow << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Pos:").fontSize(10)]
                         << hSlot().autoWidth()[posCombo];

                // Negative Key
                auto negCombo = SNew(SComboBox);
                negCombo->heightOverride(24.0f);
                negCombo->constraints().width(Layout::Absolute(80.0f));
                int negIdx = 0;
                for (size_t k = 0; k < keysPool.size(); ++k) {
                    negCombo->addItem(keysPool[k]);
                    if (keysPool[k] == axis.Negative) negIdx = static_cast<int>(k);
                }
                negCombo->selectIndex(negIdx);
                negCombo->onSelectionChanged([this, i](int, const FComboBoxItem& item) {
                    m_Axes[i].Negative = item.label;
                });
                *axisRow << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Neg:").fontSize(10)]
                         << hSlot().autoWidth()[negCombo];

                // Gamepad Axis
                auto gpCombo = SNew(SComboBox);
                gpCombo->heightOverride(24.0f);
                gpCombo->constraints().width(Layout::Absolute(100.0f));
                static const std::vector<std::string> gpAxes = {"None", "LeftX", "LeftY", "RightX", "RightY"};
                int gpIdx = 0;
                for (size_t k = 0; k < gpAxes.size(); ++k) {
                    gpCombo->addItem(gpAxes[k]);
                    if (gpAxes[k] == axis.GamepadAxis) gpIdx = static_cast<int>(k);
                }
                gpCombo->selectIndex(gpIdx);
                gpCombo->onSelectionChanged([this, i](int, const FComboBoxItem& item) {
                    m_Axes[i].GamepadAxis = item.label;
                });
                *axisRow << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("GP Axis:").fontSize(10)]
                         << hSlot().autoWidth()[gpCombo];

                // Scale multiplier
                auto scaleField = SNew(SNumberField).value(axis.Scale);
                scaleField->type(SNumberField::EType::Float).heightOverride(24.0f);
                scaleField->constraints().width(Layout::Absolute(60.0f));
                scaleField->onValueChanged([this, i](float val) {
                    m_Axes[i].Scale = val;
                });
                *axisRow << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Scale:").fontSize(10)]
                         << hSlot().autoWidth()[scaleField];

                // Delete Axis
                auto delAxisBtn = SNew(SButton).text("Delete").padding(6, 2)
                    .onClicked([this, i]() {
                        m_Axes.erase(m_Axes.begin() + i);
                        m_bNeedsRebuild = true;
                    });
                *axisRow << hSlot().fill()[SNew(SBorder)]
                         << hSlot().autoWidth().vCenter()[delAxisBtn];

                *axisBox << vSlot().autoHeight()[axisRow];

                auto axisBorder = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.12f, 0.12f, 0.12f, 0.6f))
                    .borderColor(glm::vec4(0.2f, 0.2f, 0.2f, 0.8f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(4.0f, 4.0f, 4.0f, 4.0f)).p(8)
                    [axisBox];

                *m_ContentBox << vSlot().autoHeight()[axisBorder];
            }
        }

        void ShowNotification(const std::string& message, int type) {
            auto toast = CreateRef<Engivix::UI::SToast>();
            toast->message(message).type((Engivix::UI::EToastType)type);
            float width = (float)Application::Get().GetWindow().GetWidth();
            float height = (float)Application::Get().GetWindow().GetHeight();
            Engivix::UI::PopupManager::get().addPopup(toast).anchorPoint({width / 2.0f, height - 100.0f}).orientation(Engivix::UI::EPopupOrientation::Above).autoFlip(false);
        }

        std::string m_FilePath;
        EditorUI* m_Editor = nullptr;
        bool m_bNeedsRebuild = false;

        Ref<Engivix::UI::SVerticalBox> m_ContentBox;
        std::vector<FActionMappingData> m_Actions;
        std::vector<FAxisMappingData> m_Axes;
    };

    void InputConfigEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
        using namespace Engivix::UI;
        
        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "InputEditor_" + std::filesystem::path(filePath).stem().string();
        auto existing = mainNode->findTabById(tabId);
        if (existing) {
            mainNode->addTab(existing);
            return;
        }

        // Safely instantiate SInputConfigEditor on the Slate heap
        auto configEditor = SNew(SInputConfigEditor);
        configEditor->construct(filePath, editor);

        auto tab = SNew(SDockTab).tabId(tabId).title("Input Config Editor").icon("gamepad-2").content(configEditor.widget).widget;
        mainNode->addTab(tab);
    }

    nlohmann::json InputConfigEditorPanel::GetDefaultConfigJson() {
        return ProjectManager::GetDefaultInputConfigJson();
    }

    void InputConfigEditorPanel::LoadConfigIntoInput(const std::string& filePath) {
        std::filesystem::path p(filePath);
        std::filesystem::path projectDir = p.parent_path();
        if (projectDir.filename() == "Content" || projectDir.filename() == "Config") {
            projectDir = projectDir.parent_path();
        }
        ProjectManager::LoadInputProfile(projectDir.string());
    }

}
