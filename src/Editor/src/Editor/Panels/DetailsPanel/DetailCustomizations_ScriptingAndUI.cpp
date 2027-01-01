#include "DetailCustomizations_Internal.h"
#include "Editor/NativeDialogs.h"
#include "Editor/Panels/UIEditorPanel/UIEditorPanel.h"
#include "EditorApp.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Input/SSpinBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SExpandableSection.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include <filesystem>

namespace Engivix {
    void NativeScriptCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<NativeScriptComponent>()) {
                    auto& nsc = entity.GetComponent<NativeScriptComponent>();
                    auto scriptCombo = SNew(SComboBox);
                    scriptCombo->addItem("(None)");
                    auto available = ScriptEngine::GetAvailableScripts();
                    int selectedIdx = 0; // 0 = "(None)"
                    for (int i = 0; i < (int)available.size(); i++) {
                        scriptCombo->addItem(available[i]);
                        if (available[i] == nsc.ScriptName) selectedIdx = i + 1;
                    }
                    // Ensure an attached Lua/C++ script is always visibly selected even if not in the default list
                    if (!nsc.ScriptName.empty() && selectedIdx == 0) {
                        scriptCombo->addItem(nsc.ScriptName);
                        selectedIdx = static_cast<int>(available.size()) + 1;
                    }
                    if (selectedIdx >= 0) scriptCombo->selectIndex(selectedIdx);
                    scriptCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem& item) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                            comp.ScriptName = (index == 0) ? "" : item.label;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });

                    // "New Script" button — opens dialog to create Lua or C++ script
                    auto newScriptBtn = SNew(SButton).text("+ New Script").onClicked([editor, entID, scriptCombo]() {
                        auto namePtr = std::make_shared<std::string>("NewScript");
                        auto typePtr = std::make_shared<std::string>("Lua");
                        Ref<Engivix::UI::SFormDialog> dialog;
                        SAssignNew(dialog, Engivix::UI::SFormDialog);
                        dialog->construct();
                        dialog->title("Create Script");
                        dialog->size({350, 200});
                        auto nameInput = SNew(SEditableText).text("NewScript")
                            .onTextChanged([namePtr](const std::string& v) { *namePtr = v; });
                        dialog->addInputSection("Script Name:", nameInput);
                        auto typeCombo = SNew(SComboBox);
                        typeCombo->addItem("Lua"); typeCombo->addItem("C++");
                        typeCombo->selectIndex(0);
                        typeCombo->onSelectionChanged([typePtr](int, const FComboBoxItem& item) { *typePtr = item.label; });
                        dialog->addInputSection("Language:", typeCombo);
                        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
                        dialog->addAction("Create", [dialog, namePtr, typePtr, editor, entID]() mutable {
                            std::string name = namePtr->empty() ? "NewScript" : *namePtr;
                            std::string ext = (*typePtr == "Lua") ? ".lua" : ".cpp";
                            auto& app = static_cast<EditorApp&>(Application::Get());
                            auto projectDir = std::filesystem::path(app.GetProjectManager().GetActiveProjectPath()).parent_path();
                            auto scriptDir = projectDir / "src";
                            std::filesystem::create_directories(scriptDir);
                            auto filepath = scriptDir / (name + ext);
                            std::ofstream file(filepath);
                            if (*typePtr == "Lua") {
                                file << "-- " << name << ".lua\nfunction OnCreate()\n    \nend\n\nfunction OnUpdate(dt)\n    \nend\n";
                            } else {
                                file << "#include \"Engivix/Core.h\"\n#include \"Engivix/Scene/ScriptableEntity.h\"\n\nclass " << name << " : public Engivix::ScriptableEntity {\npublic:\n    void OnCreate() override {}\n    void OnUpdate(float dt) override {}\n};\n";
                            }
                            file.close();
                            DetailsPanel::Refresh(editor);
                            dialog->close(true);
                        });
                        dialog->show();
                    });

                    auto varContainer = SNew(SVerticalBox).spacing(6);
                    auto vars = ScriptEngine::GetScriptVariables(nsc.ScriptName);
                    for (auto& var : vars) {
                        Ref<Engivix::UI::SWidget> varWidget;
                        std::string varName = var.Name;

                        // Parse attributes
                        bool hasRange = false;
                        float minVal = 0.0f;
                        float maxVal = 100.0f;
                        std::string tooltipText;
                        std::string headerText;

                        for (auto& attr : var.Attributes) {
                            if (attr.Type == Engivix::Attribute::AttrType::Range) {
                                hasRange = true;
                                minVal = attr.Min;
                                maxVal = attr.Max;
                            } else if (attr.Type == Engivix::Attribute::AttrType::Tooltip) {
                                tooltipText = attr.Text;
                            } else if (attr.Type == Engivix::Attribute::AttrType::Header) {
                                headerText = attr.Text;
                            }
                        }

                        // Add Header if defined
                        if (!headerText.empty()) {
                            *varContainer << SNew(SHorizontalBox) 
                                + hSlot().autoWidth().vCenter().padding(0, 8, 0, 4)[
                                    SNew(SLabel).text("== " + headerText + " ==")
                                ];
                        }

                        if (var.Type == Engivix::ReflectableType::Float) {
                            float currentVal = 0.0f;
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(float*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(float)) currentVal = std::any_cast<float>(stored);
                            }
                            if (hasRange) {
                                varWidget = SNew(SSlider).min(minVal).max(maxVal).value(currentVal).onChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        comp.StoredVariables[varName] = v;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(float*)liveVar.Data = v; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            } else {
                                varWidget = SNew(SNumberField).value(currentVal).onValueChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        comp.StoredVariables[varName] = v;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(float*)liveVar.Data = v; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            }
                        }
                        else if (var.Type == Engivix::ReflectableType::Int) {
                            int currentVal = 0;
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(int*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(int)) currentVal = std::any_cast<int>(stored);
                            }
                            if (hasRange) {
                                varWidget = SNew(SSlider).min(minVal).max(maxVal).value((float)currentVal).onChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        int iv = (int)v; comp.StoredVariables[varName] = iv;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(int*)liveVar.Data = iv; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            } else {
                                varWidget = SNew(SNumberField).value((float)currentVal).onValueChanged([entID, varName](float v) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                        int iv = (int)v; comp.StoredVariables[varName] = iv;
                                        if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(int*)liveVar.Data = iv; break; } } }
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                    }
                                });
                            }
                        }
                        else if (var.Type == Engivix::ReflectableType::Bool) {
                            bool currentVal = false;
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(bool*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(bool)) currentVal = std::any_cast<bool>(stored);
                            }
                            varWidget = SNew(SCheckbox).isChecked(currentVal).onChanged([entID, varName](bool v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(bool*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (var.Type == Engivix::ReflectableType::String) {
                            std::string currentVal = "";
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(std::string*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(std::string)) currentVal = std::any_cast<std::string>(stored);
                            }
                            varWidget = SNew(SEditableText).text(currentVal).onTextCommitted([entID, varName](const std::string& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(std::string*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (var.Type == Engivix::ReflectableType::Vec3) {
                            glm::vec3 currentVal{0.0f};
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(glm::vec3*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(glm::vec3)) currentVal = std::any_cast<glm::vec3>(stored);
                            }
                            varWidget = SNew(SVectorInput).value(currentVal).onValueChanged([entID, varName](const glm::vec3& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(glm::vec3*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (var.Type == Engivix::ReflectableType::Vec4) {
                            glm::vec4 currentVal{1.0f};
                            if (nsc.Instance) {
                                for (auto& liveVar : nsc.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { currentVal = *(glm::vec4*)liveVar.Data; break; } }
                            } else if (nsc.StoredVariables.count(varName)) {
                                auto& stored = nsc.StoredVariables.at(varName); if (stored.type() == typeid(glm::vec4)) currentVal = std::any_cast<glm::vec4>(stored);
                            }
                            varWidget = SNew(SColorPicker).color(currentVal).onColorChanged([entID, varName](const glm::vec4& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<NativeScriptComponent>(entID);
                                    comp.StoredVariables[varName] = v;
                                    if (comp.Instance) { for (auto& liveVar : comp.Instance->GetReflectedVariables()) { if (liveVar.Name == varName) { *(glm::vec4*)liveVar.Data = v; break; } } }
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<NativeScriptComponent>>(scene, entID, comp));
                                }
                            });
                        }

                        // Apply tooltip if defined
                        if (varWidget && !tooltipText.empty()) {
                            varWidget->tooltip(tooltipText);
                        }

                        if (varWidget) *varContainer << SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[SNew(SLabel).text(varName)] + hSlot().fill()[varWidget].autoHeight();
                    }
                    auto scriptBar = SNew(SHorizontalBox).spacing(4);
                    scriptBar->addSlot().fill()[ scriptCombo ];
                    if (!nsc.ScriptName.empty()) {
                        std::string scriptPath = nsc.ScriptName;
                        scriptBar->addSlot().autoWidth()[
                            SNew(SButton)
                                .text("Edit")
                                .tooltip("Open script in external IDE / editor")
                                .onClicked([editor, scriptPath]() {
                                    std::string resolved = VFS::Resolve(scriptPath);
                                    std::error_code ec;
                                    if (resolved.empty() || !std::filesystem::exists(resolved, ec)) {
                                        resolved = scriptPath;
                                    }
                                    if (!std::filesystem::exists(resolved, ec)) {
                                        if (editor) editor->ShowNotification("Script file not found: " + scriptPath, 2);
                                        return;
                                    }
#ifdef _WIN32
                                    ShellExecuteA(nullptr, "open", resolved.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
                                    if (editor) editor->ShowNotification("Opened script: " + VFS::ToVirtualPath(resolved), 1);
                                })
                        ];
                    }
                    scriptBar->addSlot().autoWidth()[ newScriptBtn ];

                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Script").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ scriptBar ]
                            + vSlot().autoHeight()[ SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(1)[SNew(SSpacer).height(1)] ]
                            + vSlot().autoHeight()[ varContainer ]
                        ]
                    ;
                }
    }

    void UICustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (!entity.HasComponent<UIComponent>()) return;

        auto& ui = entity.GetComponent<UIComponent>();
        auto container = SNew(SVerticalBox).spacing(8);

        // 1. Header: Component Title + "Open in UI Designer"
        auto headerRow = SNew(SHorizontalBox).spacing(8).vCenter()
            + hSlot().fill().vCenter()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("layout").iconSize(14).color(glm::vec4(0.3f, 0.7f, 1.0f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text("UI Component").bold().fontSize(13)
                ]
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).padding(8, 4).cornerRadius(4.0f)
                    .color(glm::vec4(0.12f, 0.42f, 0.78f, 0.95f))
                    [
                        SNew(SHorizontalBox).spacing(4).vCenter()
                        + hSlot().autoWidth().vCenter()[ Engivix::UI::Icon("edit-3").iconSize(11) ]
                        + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Open Designer").fontSize(10).bold() ]
                    ]
                    .onClicked([editor]() {
                        UIEditorPanel::ShowInTab(editor);
                    })
            ];
        *container << vSlot().autoHeight()[headerRow];

        // Asset / Entity storage status
        std::string assetStatus = ui.AssetPath.empty() ? "Embedded UI (Stored in Entity)" : ("Asset: " + ui.AssetPath);
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text(assetStatus).fontSize(10).color(editor::EditorColors::TextSecondary)
        ];

        *container << vSlot().autoHeight()[
            SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.2f, 0.2f, 0.22f, 0.8f))
        ];

        // 2. UI Space (ScreenSpace HUD vs WorldSpace 3D)
        auto spaceCombo = SNew(SComboBox);
        spaceCombo->addItem("Screen Space (Game HUD Overlay)");
        spaceCombo->addItem("World Space (3D In-World Billboard)");
        spaceCombo->selectIndex(ui.Space == EUISpace::ScreenSpace ? 0 : 1);
        spaceCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
            if (auto s = Application::Get().GetActiveScene()) {
                auto comp = s->GetRegistry().get<UIComponent>(entID);
                comp.Space = (idx == 0) ? EUISpace::ScreenSpace : EUISpace::WorldSpace;
                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                DetailsPanel::Refresh(editor);
            }
        });

        *container << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6).vCenter()
            + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Render Space").fontSize(11).color(editor::EditorColors::TextSecondary) ]
            + hSlot().fill().vCenter()[ spaceCombo ]
        ];

        if (ui.Space == EUISpace::ScreenSpace) {
            // --- ScreenSpace: Canvas Scaler Options ---
            auto scaleModeCombo = SNew(SComboBox);
            scaleModeCombo->addItem("Scale With Screen Size");
            scaleModeCombo->addItem("Constant Pixel Size");
            scaleModeCombo->selectIndex(ui.ScaleMode == EUICanvasScaleMode::ScaleWithScreenSize ? 0 : 1);
            scaleModeCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
                if (auto s = Application::Get().GetActiveScene()) {
                    auto comp = s->GetRegistry().get<UIComponent>(entID);
                    comp.ScaleMode = (idx == 0) ? EUICanvasScaleMode::ScaleWithScreenSize : EUICanvasScaleMode::ConstantPixelSize;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Scale Mode").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[ scaleModeCombo ]
            ];

            if (ui.ScaleMode == EUICanvasScaleMode::ScaleWithScreenSize) {
                // Reference Resolution (X, Y)
                auto refResX = SNew(SSpinBox<float>).value((double)ui.ReferenceResolution.x).min(320.0).max(7680.0).step(10.0)
                    .onValueChanged([entID](double val) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            s->GetRegistry().get<UIComponent>(entID).ReferenceResolution.x = (float)val;
                        }
                    });
                auto refResY = SNew(SSpinBox<float>).value((double)ui.ReferenceResolution.y).min(240.0).max(4320.0).step(10.0)
                    .onValueChanged([entID](double val) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            s->GetRegistry().get<UIComponent>(entID).ReferenceResolution.y = (float)val;
                        }
                    });

                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Reference Res").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[
                        SNew(SHorizontalBox).spacing(4).vCenter()
                        + hSlot().fill().vCenter()[ refResX ]
                        + hSlot().fill().vCenter()[ refResY ]
                    ]
                ];

                // Screen Match Mode
                auto matchModeCombo = SNew(SComboBox);
                matchModeCombo->addItem("Match Width Or Height");
                matchModeCombo->addItem("Expand");
                matchModeCombo->addItem("Shrink");
                matchModeCombo->selectIndex((int)ui.ScreenMatchMode);
                matchModeCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        auto comp = s->GetRegistry().get<UIComponent>(entID);
                        comp.ScreenMatchMode = (EUIScreenMatchMode)idx;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });

                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Match Mode").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[ matchModeCombo ]
                ];

                if (ui.ScreenMatchMode == EUIScreenMatchMode::MatchWidthOrHeight) {
                    auto matchSlider = SNew(SSlider).value(ui.MatchWidthOrHeight).min(0.0f).max(1.0f)
                        .onValueChanged([entID](float val) {
                            if (auto s = Application::Get().GetActiveScene()) {
                                s->GetRegistry().get<UIComponent>(entID).MatchWidthOrHeight = val;
                            }
                        });

                    *container << vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(6).vCenter()
                        + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Match (W .. H)").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                        + hSlot().fill().vCenter()[ matchSlider ]
                    ];
                }
            }
        } else {
            // --- WorldSpace: 3D Billboard & Size Options ---
            auto worldSizeX = SNew(SSpinBox<float>).value((double)ui.WorldSize.x).min(0.05).max(100.0).step(0.1)
                .onValueChanged([entID](double val) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        s->GetRegistry().get<UIComponent>(entID).WorldSize.x = (float)val;
                    }
                });
            auto worldSizeY = SNew(SSpinBox<float>).value((double)ui.WorldSize.y).min(0.05).max(100.0).step(0.1)
                .onValueChanged([entID](double val) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        s->GetRegistry().get<UIComponent>(entID).WorldSize.y = (float)val;
                    }
                });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("World Size (m)").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().fill().vCenter()[ worldSizeX ]
                    + hSlot().fill().vCenter()[ worldSizeY ]
                ]
            ];

            // World Offset (X, Y, Z)
            auto offX = SNew(SSpinBox<float>).value((double)ui.WorldOffset.x).step(0.1).onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).WorldOffset.x = (float)v; });
            auto offY = SNew(SSpinBox<float>).value((double)ui.WorldOffset.y).step(0.1).onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).WorldOffset.y = (float)v; });
            auto offZ = SNew(SSpinBox<float>).value((double)ui.WorldOffset.z).step(0.1).onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).WorldOffset.z = (float)v; });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Offset (XYZ)").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().fill().vCenter()[ offX ]
                    + hSlot().fill().vCenter()[ offY ]
                    + hSlot().fill().vCenter()[ offZ ]
                ]
            ];

            // Render Target Resolution (FBO size)
            auto rtX = SNew(SSpinBox<float>).value((double)ui.RenderTargetResolution.x).min(64.0).max(2048.0).step(64.0)
                .onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).RenderTargetResolution.x = (float)v; });
            auto rtY = SNew(SSpinBox<float>).value((double)ui.RenderTargetResolution.y).min(64.0).max(2048.0).step(64.0)
                .onValueChanged([entID](double v){ if (auto s = Application::Get().GetActiveScene()) s->GetRegistry().get<UIComponent>(entID).RenderTargetResolution.y = (float)v; });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("FBO Resolution").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().fill().vCenter()[ rtX ]
                    + hSlot().fill().vCenter()[ rtY ]
                ]
            ];

            // Billboard toggle button
            auto billboardBtn = SNew(SButton).padding(10, 4).cornerRadius(4.0f)
                .color(ui.Billboard ? glm::vec4(0.15f, 0.55f, 0.22f, 0.95f) : glm::vec4(0.2f, 0.2f, 0.24f, 0.85f))
                .text(ui.Billboard ? "Billboard: ON (Camera Facing)" : "Billboard: OFF (Oriented in 3D)")
                .onClicked([entID, editor]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        auto comp = s->GetRegistry().get<UIComponent>(entID);
                        comp.Billboard = !comp.Billboard;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<UIComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(110.0f).vCenter()[ SNew(STextBlock).text("Camera Align").fontSize(11).color(editor::EditorColors::TextSecondary) ]
                + hSlot().fill().vCenter()[ billboardBtn ]
            ];
        }

        *detailsContent << 
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [container];
    }

    void BlueprintCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<BlueprintComponent>()) {
            auto& bc = entity.GetComponent<BlueprintComponent>();
            auto bpCombo = SNew(SComboBox);
            bpCombo->addItem("(None)");
            int selectedIdx = 0;
            // Retrieve all indexed Blueprints project-wide via AssetRegistry
            std::vector<AssetMetadata> bpAssets = AssetRegistry::GetAssetsOfType(AssetType::Blueprint);
            for (size_t i = 0; i < bpAssets.size(); ++i) {
                const auto& meta = bpAssets[i];
                std::string stem = std::filesystem::path(meta.FilePath).stem().string();
                bpCombo->addItem(stem.empty() ? meta.FilePath : stem);
                if (bc.BlueprintAsset != 0) {
                    if (meta.Handle == bc.BlueprintAsset) {
                        selectedIdx = static_cast<int>(i + 1);
                    }
                } else if (!bc.BlueprintName.empty() && stem == bc.BlueprintName) {
                    selectedIdx = static_cast<int>(i + 1);
                }
            }
            bpCombo->selectIndex(selectedIdx);
            bpCombo->onSelectionChanged([entID, bpAssets, editor](int index, const FComboBoxItem&) {
                if (auto scene = Application::Get().GetActiveScene()) {
                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                    if (index > 0 && index <= (int)bpAssets.size()) {
                        const auto& meta = bpAssets[index - 1];
                        comp.BlueprintName = std::filesystem::path(meta.FilePath).stem().string();
                        comp.BlueprintAsset = meta.Handle ? meta.Handle : AssetManager::ImportAsset(meta.FilePath);
                        AssetManager::ImportAsset(meta.FilePath);
                    } else {
                        comp.BlueprintName.clear();
                        comp.BlueprintAsset = 0;
                    }
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            });
            auto bpSection = SNew(SVerticalBox).spacing(8);
            *bpSection << SNew(SHorizontalBox) + hSlot().fill()[bpCombo].autoHeight();

            if (bc.BlueprintAsset) {
                auto bpAsset = AssetManager::GetAsset<AssetType::Blueprint>(bc.BlueprintAsset);
                if (bpAsset) {
                    auto varContainer = SNew(SVerticalBox).spacing(6);
                    int editableVarCount = 0;
                    for (auto& var : bpAsset->Variables) {
                        if (!var.IsInstanceEditable) continue;

                        Ref<Engivix::UI::SWidget> varWidget;
                        std::string varName = var.Name;
                        
                        // Check if overridden
                        bool isOverridden = bc.PropertyOverrides.find(varName) != bc.PropertyOverrides.end();
                        BPVariant currentVal;
                        if (isOverridden) {
                            currentVal = bc.PropertyOverrides.at(varName);
                        } else {
                            // Parse DefaultValue string to BPVariant based on var.Type
                            switch (var.Type) {
                                case BlueprintVariableType::Float: {
                                    float val = 0.0f;
                                    if (!var.DefaultValue.empty()) {
                                        try { val = std::stof(var.DefaultValue); } catch (...) {}
                                    }
                                    currentVal = val;
                                    break;
                                }
                                case BlueprintVariableType::Int: {
                                    int val = 0;
                                    if (!var.DefaultValue.empty()) {
                                        try { val = std::stoi(var.DefaultValue); } catch (...) {}
                                    }
                                    currentVal = val;
                                    break;
                                }
                                case BlueprintVariableType::Bool: {
                                    currentVal = (var.DefaultValue == "true" || var.DefaultValue == "1");
                                    break;
                                }
                                case BlueprintVariableType::Vector3: {
                                    float x = 0.0f, y = 0.0f, z = 0.0f;
                                    if (!var.DefaultValue.empty()) {
                                        sscanf(var.DefaultValue.c_str(), "%f,%f,%f", &x, &y, &z);
                                    }
                                    currentVal = glm::vec3(x, y, z);
                                    break;
                                }
                                case BlueprintVariableType::String:
                                default: {
                                    currentVal = var.DefaultValue;
                                    break;
                                }
                            }
                        }

                        if (std::holds_alternative<float>(currentVal)) {
                            varWidget = SNew(SNumberField).value(std::get<float>(currentVal)).onValueChanged([entID, varName](float v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<int>(currentVal)) {
                            varWidget = SNew(SNumberField).value((float)std::get<int>(currentVal)).onValueChanged([entID, varName](float v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = (int)v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<bool>(currentVal)) {
                            varWidget = SNew(SCheckbox).isChecked(std::get<bool>(currentVal)).onChanged([entID, varName](bool v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<glm::vec3>(currentVal)) {
                            varWidget = SNew(SVectorInput).value(std::get<glm::vec3>(currentVal)).onValueChanged([entID, varName](const glm::vec3& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }
                        else if (std::holds_alternative<glm::vec4>(currentVal)) {
                            varWidget = SNew(SColorPicker).color(std::get<glm::vec4>(currentVal)).onColorChanged([entID, varName](const glm::vec4& v) {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    auto comp = scene->GetRegistry().get<BlueprintComponent>(entID);
                                    comp.PropertyOverrides[varName] = v;
                                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<BlueprintComponent>>(scene, entID, comp));
                                }
                            });
                        }

                        if (varWidget) {
                            *varContainer << SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[SNew(SLabel).text(varName)] + hSlot().fill()[varWidget].autoHeight();
                            editableVarCount++;
                        }
                    }
                    if (editableVarCount > 0) {
                        *bpSection << SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(1)[SNew(SSpacer).height(1)].autoHeight();
                        *bpSection << vSlot().autoHeight()[varContainer];
                    }
                }
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[SNew(STextBlock).text("Blueprint").bold().fontSize(13)]
                    + vSlot().autoHeight()[bpSection]
                ]
            ;
        }
    }

    void BlueprintCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        std::weak_ptr<Scene> weakScene = scene;
        auto activeScene = DetailEditUtils::ResolveScene(weakScene);
        if (!activeScene || entities.empty()) return;

        auto& reg = activeScene->GetRegistry();
        std::vector<entt::entity> validEntities;
        for (entt::entity e : entities) {
            if (reg.valid(e) && reg.all_of<BlueprintComponent>(e)) validEntities.push_back(e);
        }
        if (validEntities.empty()) return;

        const auto& firstBc = reg.get<BlueprintComponent>(validEntities.front());
        bool sameAsset = true;
        for (size_t i = 1; i < validEntities.size(); ++i) {
            const auto& otherBc = reg.get<BlueprintComponent>(validEntities[i]);
            if (otherBc.BlueprintAsset != firstBc.BlueprintAsset || otherBc.BlueprintName != firstBc.BlueprintName) {
                sameAsset = false;
                break;
            }
        }

        auto bpCombo = SNew(SComboBox);
        bpCombo->addItem("(None)");
        int selectedIdx = 0;
        std::vector<AssetMetadata> bpAssets = AssetRegistry::GetAssetsOfType(AssetType::Blueprint);
        if (sameAsset) {
            for (size_t i = 0; i < bpAssets.size(); ++i) {
                const auto& meta = bpAssets[i];
                std::string stem = std::filesystem::path(meta.FilePath).stem().string();
                bpCombo->addItem(stem.empty() ? meta.FilePath : stem);
                if (firstBc.BlueprintAsset != 0 && meta.Handle == firstBc.BlueprintAsset) {
                    selectedIdx = static_cast<int>(i + 1);
                } else if (firstBc.BlueprintAsset == 0 && !firstBc.BlueprintName.empty() && stem == firstBc.BlueprintName) {
                    selectedIdx = static_cast<int>(i + 1);
                }
            }
            bpCombo->selectIndex(selectedIdx);
        } else {
            bpCombo->addItem("<Multiple Blueprints>");
            for (const auto& meta : bpAssets) {
                std::string stem = std::filesystem::path(meta.FilePath).stem().string();
                bpCombo->addItem(stem.empty() ? meta.FilePath : stem);
            }
            bpCombo->selectIndex(1);
        }

        bpCombo->onSelectionChanged([weakScene, validEntities, bpAssets, sameAsset, editor](int index, const FComboBoxItem& item) {
            if (!sameAsset && index == 1) return; // <Multiple Blueprints> sentinel
            int assetIdx = sameAsset ? (index - 1) : (index - 2);
            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                session.CaptureIfIdle(s, validEntities);
                auto& r = s->GetRegistry();
                for (entt::entity e : validEntities) {
                    if (!r.valid(e) || !r.all_of<BlueprintComponent>(e)) continue;
                    auto& comp = r.get<BlueprintComponent>(e);
                    if (index == 0) {
                        comp.BlueprintName.clear();
                        comp.BlueprintAsset = 0;
                    } else if (assetIdx >= 0 && assetIdx < static_cast<int>(bpAssets.size())) {
                        const auto& meta = bpAssets[assetIdx];
                        comp.BlueprintName = std::filesystem::path(meta.FilePath).stem().string();
                        comp.BlueprintAsset = meta.Handle ? meta.Handle : AssetManager::ImportAsset(meta.FilePath);
                    }
                    r.patch<BlueprintComponent>(e);
                }
                session.CommitAndReset(s, "Multi-Edit Blueprint Asset");
                DetailsPanel::Refresh(editor);
            }
        });

        auto bpSection = SNew(SVerticalBox).spacing(8);
        *bpSection << SNew(SHorizontalBox) + hSlot().fill()[bpCombo].autoHeight();

        auto resolveVarValue = [](const BlueprintComponent& bc, const BlueprintVariable& var) -> BPVariant {
            auto it = bc.PropertyOverrides.find(var.Name);
            if (it != bc.PropertyOverrides.end()) {
                return it->second;
            }
            switch (var.Type) {
                case BlueprintVariableType::Float: {
                    float val = 0.0f;
                    if (!var.DefaultValue.empty()) { try { val = std::stof(var.DefaultValue); } catch (...) {} }
                    return val;
                }
                case BlueprintVariableType::Int: {
                    int val = 0;
                    if (!var.DefaultValue.empty()) { try { val = std::stoi(var.DefaultValue); } catch (...) {} }
                    return val;
                }
                case BlueprintVariableType::Bool:
                    return (var.DefaultValue == "true" || var.DefaultValue == "1");
                case BlueprintVariableType::Vector3: {
                    float x = 0.0f, y = 0.0f, z = 0.0f;
                    if (!var.DefaultValue.empty()) sscanf(var.DefaultValue.c_str(), "%f,%f,%f", &x, &y, &z);
                    return glm::vec3(x, y, z);
                }
                case BlueprintVariableType::String:
                default:
                    return var.DefaultValue;
            }
        };

        auto variantsEqual = [](const BPVariant& a, const BPVariant& b) -> bool {
            if (a.index() != b.index()) return false;
            if (std::holds_alternative<float>(a)) return std::abs(std::get<float>(a) - std::get<float>(b)) <= 1e-4f;
            if (std::holds_alternative<int>(a)) return std::get<int>(a) == std::get<int>(b);
            if (std::holds_alternative<bool>(a)) return std::get<bool>(a) == std::get<bool>(b);
            if (std::holds_alternative<glm::vec3>(a)) return glm::length(std::get<glm::vec3>(a) - std::get<glm::vec3>(b)) <= 1e-4f;
            if (std::holds_alternative<glm::vec4>(a)) return glm::length(std::get<glm::vec4>(a) - std::get<glm::vec4>(b)) <= 1e-4f;
            if (std::holds_alternative<std::string>(a)) return std::get<std::string>(a) == std::get<std::string>(b);
            return a == b;
        };

        if (sameAsset && firstBc.BlueprintAsset) {
            auto bpAsset = AssetManager::GetAsset<AssetType::Blueprint>(firstBc.BlueprintAsset);
            if (bpAsset) {
                auto varContainer = SNew(SVerticalBox).spacing(6);
                int editableVarCount = 0;
                for (const auto& var : bpAsset->Variables) {
                    if (!var.IsInstanceEditable) continue;
                    std::string varName = var.Name;
                    BPVariant firstVal = resolveVarValue(firstBc, var);
                    bool isMixed = false;
                    for (size_t i = 1; i < validEntities.size(); ++i) {
                        BPVariant otherVal = resolveVarValue(reg.get<BlueprintComponent>(validEntities[i]), var);
                        if (!variantsEqual(firstVal, otherVal)) {
                            isMixed = true;
                            break;
                        }
                    }

                    auto applyOverrideLive = [varName](const std::shared_ptr<Scene>& s, const std::vector<entt::entity>& ids, const BPVariant& val) {
                        auto& r = s->GetRegistry();
                        for (entt::entity e : ids) {
                            if (r.valid(e) && r.all_of<BlueprintComponent>(e)) {
                                r.get<BlueprintComponent>(e).PropertyOverrides[varName] = val;
                                r.patch<BlueprintComponent>(e);
                            }
                        }
                    };

                    Ref<Engivix::UI::SWidget> varWidget;
                    if (std::holds_alternative<float>(firstVal)) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<BlueprintComponent>>();
                        varWidget = SNew(SNumberField).value(std::get<float>(firstVal))
                            .onValueChanged([weakScene, validEntities, applyOverrideLive, session](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyOverrideLive, session, varName](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session->CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<int>(firstVal)) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<BlueprintComponent>>();
                        auto intField = SNew(SNumberField).value((float)std::get<int>(firstVal))
                            .onValueChanged([weakScene, validEntities, applyOverrideLive, session](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, static_cast<int>(std::round(v)));
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyOverrideLive, session, varName](float v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, static_cast<int>(std::round(v)));
                                    session->CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            }).widget;
                        intField->type(SNumberField::EType::Integer);
                        varWidget = intField;
                    } else if (std::holds_alternative<bool>(firstVal)) {
                        varWidget = SNew(SCheckbox).isChecked(std::get<bool>(firstVal))
                            .onChanged([weakScene, validEntities, applyOverrideLive, varName](bool v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                                    session.CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session.CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<glm::vec3>(firstVal)) {
                        auto session = std::make_shared<DetailEditUtils::MultiEditSession<BlueprintComponent>>();
                        varWidget = SNew(SVectorInput).value(std::get<glm::vec3>(firstVal))
                            .onValueChanged([weakScene, validEntities, applyOverrideLive, session](const glm::vec3& v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                }
                            })
                            .onValueCommitted([weakScene, validEntities, applyOverrideLive, session, varName](const glm::vec3& v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    session->CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session->CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<glm::vec4>(firstVal)) {
                        varWidget = SNew(SColorPicker).color(std::get<glm::vec4>(firstVal))
                            .onColorChanged([weakScene, validEntities, applyOverrideLive, varName](const glm::vec4& v) {
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                                    session.CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, v);
                                    session.CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    } else if (std::holds_alternative<std::string>(firstVal)) {
                        varWidget = SNew(SEditableText).text(isMixed ? std::string("<Multiple Values>") : std::get<std::string>(firstVal))
                            .onTextCommitted([weakScene, validEntities, applyOverrideLive, varName](const std::string& txt) {
                                if (txt == "<Multiple Values>") return;
                                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                                    DetailEditUtils::MultiEditSession<BlueprintComponent> session;
                                    session.CaptureIfIdle(s, validEntities);
                                    applyOverrideLive(s, validEntities, txt);
                                    session.CommitAndReset(s, "Multi-Edit Blueprint " + varName);
                                }
                            });
                    }

                    if (varWidget) {
                        auto lbl = SNew(SLabel)
                            .text(isMixed ? (varName + " *") : varName)
                            .color(isMixed ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f) : editor::EditorColors::TextSecondary);
                        *varContainer << SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[lbl] + hSlot().fill()[varWidget].autoHeight();
                        editableVarCount++;
                    }
                }
                if (editableVarCount > 0) {
                    *bpSection << SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(1)[SNew(SSpacer).height(1)].autoHeight();
                    *bpSection << vSlot().autoHeight()[varContainer];
                }
            }
        }

        *detailsContent <<
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [
                SNew(SVerticalBox).spacing(8)
                + vSlot().autoHeight()[SNew(STextBlock).text("Blueprint (" + std::to_string(validEntities.size()) + " selected)").bold().fontSize(13)]
                + vSlot().autoHeight()[bpSection]
            ];
    }
}
