// Force Rebuild ProjectSettingsPanel
#include "EditorApp.h"
#include "ProjectSettingsPanel.h"
#include "Engivix/Application.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Renderer/OcclusionCuller.h"
#include "Engivix/Core/ScalabilityManager.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Editor/ProjectManager.h"
#include "Editor/EditorUI.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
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
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Scene/Components.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <filesystem>

namespace Engivix {

    void ProjectSettingsPanel::Show(EditorUI* editor) {
        ShowInTab(editor);
    }

    class ProjectSettingsSaveCommand : public ICommand {
    public:
        ProjectSettingsSaveCommand(const ActiveProjectSettings& oldSettings, const ActiveProjectSettings& newSettings)
            : m_OldSettings(oldSettings), m_NewSettings(newSettings) {}

        virtual void Execute() override {
            auto& p = static_cast<EditorApp&>(Application::Get()).GetProjectManager();
            p.SaveSettings(m_NewSettings);
        }

        virtual void Undo() override {
            auto& p = static_cast<EditorApp&>(Application::Get()).GetProjectManager();
            p.SaveSettings(m_OldSettings);
        }

        virtual std::string GetDescription() const override { return "Save Project Settings"; }

    private:
        ActiveProjectSettings m_OldSettings;
        ActiveProjectSettings m_NewSettings;
    };

    void ProjectSettingsPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& pm = app.GetProjectManager();
        auto settings = pm.GetSettings();

        // Tab content
        auto content = SNew(SVerticalBox).spacing(8).p(12);

        auto addRow = [&](const std::string& label, Ref<SWidget> widget, bool fill = true) {
            *content << SNew(SHorizontalBox).spacing(8)
                + hSlot().basis(200).vCenter()[SNew(SLabel).text(label).bold()]
                + (fill ? hSlot().fill()[widget] : hSlot().autoWidth()[widget]);
        };

        auto makePremiumInput = [](Ref<SWidget> input) {
            return Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(2, 0)
                .heightOverride(24.0f)[input];
        };

        auto nameInput = SNew(SEditableText).text(settings.Name);
        auto companyInput = SNew(SEditableText).text(settings.CompanyName);
        auto versionInput = SNew(SEditableText).text(settings.Version);

        auto langCombo = SNew(SComboBox);
        langCombo->heightOverride(24.0f);
        langCombo->addItem("Lua");
        langCombo->addItem("C++");
        langCombo->selectIndex(settings.Language == "C++" ? 1 : 0);
        auto selectedLang = std::make_shared<std::string>(settings.Language);
        langCombo->onSelectionChanged([selectedLang](int, const FComboBoxItem& item) { *selectedLang = item.label; });

        auto modeCombo = SNew(SComboBox);
        modeCombo->heightOverride(24.0f);
        modeCombo->addItem("2D");
        modeCombo->addItem("3D");
        modeCombo->selectIndex(settings.Mode == "3D" ? 1 : 0);
        auto selectedMode = std::make_shared<std::string>(settings.Mode);
        modeCombo->onSelectionChanged([selectedMode](int, const FComboBoxItem& item) { *selectedMode = item.label; });

        std::string projectDir = std::filesystem::path(pm.GetActiveProjectPath()).parent_path().string();
        std::vector<std::string> levels;
        levels.push_back("None");
        if (std::filesystem::exists(projectDir)) {
            try {
                for (const auto& entry : std::filesystem::recursive_directory_iterator(projectDir)) {
                    if (entry.is_regular_file() && entry.path().extension() == ".exlvl") {
                        auto relPath = entry.path().lexically_relative(projectDir).string();
                        if (relPath.find("bin/") == 0 || relPath.find("bin\\") == 0 ||
                            relPath.find("src/") == 0 || relPath.find("src\\") == 0 ||
                            relPath.find("build/") == 0 || relPath.find("build\\") == 0 ||
                            relPath.find(".git/") == 0 || relPath.find(".git\\") == 0 ||
                            relPath.find(".vs/") == 0 || relPath.find(".vs\\") == 0) {
                            continue;
                        }
                        levels.push_back(entry.path().filename().string());
                    }
                }
            } catch (...) {}
        }

        auto startupCombo = SNew(SComboBox);
        startupCombo->heightOverride(24.0f);
        for (const auto& lvl : levels) {
            startupCombo->addItem(lvl);
        }
        int startupIdx = 0;
        for (size_t i = 0; i < levels.size(); ++i) {
            if (levels[i] == settings.StartupLevel) {
                startupIdx = static_cast<int>(i);
                break;
            }
        }
        startupCombo->selectIndex(startupIdx);
        auto selectedStartup = std::make_shared<std::string>(settings.StartupLevel);
        startupCombo->onSelectionChanged([selectedStartup](int, const FComboBoxItem& item) {
            if (item.label == "None") {
                *selectedStartup = "";
            } else {
                *selectedStartup = item.label;
            }
        });

        auto phys3D = SNew(SCheckbox).isChecked(settings.EnablePhysics3D);
        auto phys2D = SNew(SCheckbox).isChecked(settings.EnablePhysics2D);

        addRow("Game Name:", makePremiumInput(nameInput));
        addRow("Company Name:", makePremiumInput(companyInput));
        addRow("Version:", makePremiumInput(versionInput));
        addRow("Scripting Language:", langCombo);
        addRow("Default Mode:", modeCombo);
        addRow("Startup Level:", startupCombo);
        addRow("3D Physics:", phys3D, false);
        addRow("2D Physics:", phys2D, false);

        // Graphics & RHI Subsystem Section
        *content << SNew(STextBlock).text("Graphics & RHI Subsystem").bold().fontSize(14).p(0, 12, 0, 4);

        auto rhiCombo = SNew(SComboBox);
        rhiCombo->heightOverride(24.0f);
        rhiCombo->addItem("Direct3D 12 (Next-Gen DirectX, Recommended)");
        rhiCombo->addItem("Vulkan (High-Performance Cross-Platform)");
        rhiCombo->addItem("Direct3D 11 (Legacy DirectX)");
        rhiCombo->addItem("OpenGL (Legacy Engine Backend)");

        int rhiIdx = 0;
        if (settings.RHIBackend == "Vulkan") rhiIdx = 1;
        else if (settings.RHIBackend == "Direct3D 11") rhiIdx = 2;
        else if (settings.RHIBackend == "OpenGL") rhiIdx = 3;
        else rhiIdx = 0;
        rhiCombo->selectIndex(rhiIdx);

        auto selectedRHI = std::make_shared<std::string>(settings.RHIBackend);
        rhiCombo->onSelectionChanged([selectedRHI](int idx, const FComboBoxItem&) {
            auto& appRef = static_cast<EditorApp&>(Application::Get());
            if (idx == 0) {
                *selectedRHI = "Direct3D 12";
                appRef.SwitchRHIBackend(NVRHIBackend::D3D12);
            } else if (idx == 1) {
                *selectedRHI = "Vulkan";
                appRef.SwitchRHIBackend(NVRHIBackend::Vulkan);
            } else if (idx == 2) {
                *selectedRHI = "Direct3D 11";
                appRef.SwitchRHIBackend(NVRHIBackend::D3D11);
            } else {
                *selectedRHI = "OpenGL";
                appRef.SwitchRHIBackend(NVRHIBackend::None);
            }
        });

        addRow("Graphics RHI Backend:", rhiCombo);

        auto hasTargetedRHI = [&](const std::string& name) -> bool {
            return std::find(settings.TargetedRHIs.begin(), settings.TargetedRHIs.end(), name) != settings.TargetedRHIs.end();
        };
        auto targetDx12 = SNew(SCheckbox).isChecked(hasTargetedRHI("Direct3D 12")).label("Direct3D 12 (SM6 / DXR)");
        auto targetVulkan = SNew(SCheckbox).isChecked(hasTargetedRHI("Vulkan")).label("Vulkan (Cross-Platform)");
        auto targetDx11 = SNew(SCheckbox).isChecked(hasTargetedRHI("Direct3D 11")).label("Direct3D 11 (Legacy)");
        auto targetedBox = SNew(SVerticalBox).spacing(4)
            + vSlot().autoHeight()[targetDx12]
            + vSlot().autoHeight()[targetVulkan]
            + vSlot().autoHeight()[targetDx11];
        addRow("Targeted RHIs (Packaged):", targetedBox.widget);

        auto nvrhiViewportToggle = SNew(SCheckbox).isChecked(editor->GetState().UseNVRHIViewport)
            .onChanged([](bool checked) {
                auto& appRef = static_cast<EditorApp&>(Application::Get());
                if (checked) {
                    appRef.SwitchRHIBackend(NVRHIBackend::D3D12);
                } else {
                    appRef.SwitchRHIBackend(NVRHIBackend::None);
                }
            });
        addRow("NVRHI Next-Gen Viewport:", nvrhiViewportToggle, false);

        auto gpuLabel = SNew(STextBlock).text(TAttribute<std::string>([editor]() {
            if (!editor->GetState().UseNVRHIViewport) return std::string("OpenGL 4.5 Core Profile");
            std::string api = NVRHIContext::GetBackendString();
            const std::string& adapter = NVRHIDeviceManager::Get().GetAdapterName();
            return adapter.empty() ? (api + " Hardware Device") : (adapter + " (" + api + ")");
        })).fontSize(11).color(glm::vec4(0.35f, 0.85f, 0.55f, 1.0f));
        addRow("Active GPU Device:", gpuLabel);

        auto saveBtn = SNew(SButton).text("Save Settings").padding(10, 6)
            .onClicked([editor, nameInput, companyInput, versionInput, selectedLang, selectedMode, phys3D, phys2D, selectedStartup, selectedRHI, targetDx12, targetVulkan, targetDx11]() {
                auto& p = static_cast<EditorApp&>(Application::Get()).GetProjectManager();
                ActiveProjectSettings oldSettings = p.GetSettings();

                ActiveProjectSettings newSettings;
                newSettings.Name = nameInput->getText();
                newSettings.CompanyName = companyInput->getText();
                newSettings.Version = versionInput->getText();
                newSettings.Language = *selectedLang;
                newSettings.Mode = *selectedMode;
                newSettings.RHIBackend = *selectedRHI;
                newSettings.TargetedRHIs.clear();
                if (targetDx12->isChecked()) newSettings.TargetedRHIs.push_back("Direct3D 12");
                if (targetVulkan->isChecked()) newSettings.TargetedRHIs.push_back("Vulkan");
                if (targetDx11->isChecked()) newSettings.TargetedRHIs.push_back("Direct3D 11");
                if (newSettings.TargetedRHIs.empty()) {
                    newSettings.TargetedRHIs.push_back(newSettings.RHIBackend);
                }
                newSettings.EnablePhysics3D = phys3D->isChecked();
                newSettings.EnablePhysics2D = phys2D->isChecked();
                newSettings.StartupLevel = *selectedStartup;

                CommandHistory::ExecuteCommand(std::make_shared<ProjectSettingsSaveCommand>(oldSettings, newSettings));
                editor->ShowNotification("Project Settings Saved", 1);
            });
        *content << SNew(SHorizontalBox) + hSlot().fill()[SNew(SBorder)] + hSlot().autoWidth()[saveBtn];

        // Add as dock tab
        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "ProjectSettings";
        auto existing = mainNode->findTabById(tabId);
        if (existing) { mainNode->setActiveTab(existing); return; }

        auto scrollContent = SNew(SScrollBox)[content];
        auto tab = SNew(SDockTab).tabId(tabId).title("Project Settings").icon("settings").content(scrollContent.widget).majorTab(true).widget;
        mainNode->addTab(tab, true);
    }

    void EditorSettingsPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        auto& app = static_cast<EditorApp&>(Application::Get());
        auto pp = app.GetRenderPipeline().GetPostProcess();

        auto content = SNew(SVerticalBox).spacing(8).p(12);

        auto addRow = [&](const std::string& label, Ref<SWidget> widget, bool fill = true) {
            *content << SNew(SHorizontalBox).spacing(8)
                + hSlot().basis(220).vCenter()[SNew(SLabel).text(label).bold()]
                + (fill ? hSlot().fill()[widget] : hSlot().autoWidth()[widget]);
        };

        auto makePremiumInput = [](Ref<SWidget> input) {
            return Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(2, 0)
                .heightOverride(24.0f)[input];
        };

        auto autoSaveToggle = SNew(SCheckbox).isChecked(app.IsAutoSaveEnabled());
        auto autoSaveField = SNew(SNumberField).value(app.GetAutoSaveInterval());
        autoSaveField->type(SNumberField::EType::Float);
        
        auto bloomToggle = SNew(SCheckbox).isChecked(pp ? pp->IsBloomEnabled() : true);
        auto bloomIntensity = SNew(SNumberField).value(pp ? pp->GetBloomIntensity() : 0.3f);
        bloomIntensity->type(SNumberField::EType::Float);

        auto exposureField = SNew(SNumberField).value(pp ? pp->GetExposure() : 1.0f);
        exposureField->type(SNumberField::EType::Float);

        auto ssaoToggle = SNew(SCheckbox).isChecked(pp ? pp->IsSSAOEnabled() : true);
        auto ssaoRadius = SNew(SNumberField).value(pp ? pp->GetSSAORadius() : 0.5f);
        ssaoRadius->type(SNumberField::EType::Float);
        auto ssaoBias = SNew(SNumberField).value(pp ? pp->GetSSAOBias() : 0.025f);
        ssaoBias->type(SNumberField::EType::Float);

        auto deferredToggle = SNew(SCheckbox).isChecked(app.GetRenderPipeline().IsDeferredEnabled());
        auto oc = app.GetRenderPipeline().GetOcclusionCuller();
        auto gpuOcclusionToggle = SNew(SCheckbox).isChecked(oc ? oc->IsEnabled() : true);
        auto taaToggle = SNew(SCheckbox).isChecked(pp ? pp->IsTAAEnabled() : true);
        auto ssgiToggle = SNew(SCheckbox).isChecked(pp ? pp->IsSSGIEnabled() : true);

        addRow("Auto-Save Enabled:", autoSaveToggle, false);
        addRow("Auto-Save Interval (sec):", makePremiumInput(autoSaveField));

        // ── Editor Viewport Lighting ──────────────────────────────────────────
        *content << SNew(STextBlock).text("Editor Viewport Lighting").bold().fontSize(14).p(0, 12, 0, 4);

        auto& edL = app.GetEditorUI().GetState().EditorLight;

        auto edLightEnabled   = SNew(SCheckbox).isChecked(edL.Enabled);
        auto edLightIntensity = SNew(SNumberField).value(edL.Intensity);
        edLightIntensity->type(SNumberField::EType::Float);

        auto edLightColorR = SNew(SNumberField).value(edL.Color.r);
        edLightColorR->type(SNumberField::EType::Float);
        auto edLightColorG = SNew(SNumberField).value(edL.Color.g);
        edLightColorG->type(SNumberField::EType::Float);
        auto edLightColorB = SNew(SNumberField).value(edL.Color.b);
        edLightColorB->type(SNumberField::EType::Float);

        auto edLightDirX = SNew(SNumberField).value(edL.Direction.x);
        edLightDirX->type(SNumberField::EType::Float);
        auto edLightDirY = SNew(SNumberField).value(edL.Direction.y);
        edLightDirY->type(SNumberField::EType::Float);
        auto edLightDirZ = SNew(SNumberField).value(edL.Direction.z);
        edLightDirZ->type(SNumberField::EType::Float);

        auto applyLiveLight = std::make_shared<std::function<void()>>([&app, edLightEnabled, edLightIntensity, edLightColorR, edLightColorG, edLightColorB, edLightDirX, edLightDirY, edLightDirZ]() {
            auto& state = app.GetEditorUI().GetState();
            auto& edL = state.EditorLight;
            edL.Enabled   = edLightEnabled->isChecked();
            edL.Intensity = edLightIntensity->getValue();
            edL.Color     = { edLightColorR->getValue(), edLightColorG->getValue(), edLightColorB->getValue() };
            glm::vec3 rawDir = { edLightDirX->getValue(), edLightDirY->getValue(), edLightDirZ->getValue() };
            float len = glm::length(rawDir);
            edL.Direction = (len > 0.0001f) ? rawDir / len : glm::vec3(0.0f, -1.0f, 0.0f);
            if (state.NvrhiSceneRenderer) {
                NVRHISceneRenderer::EditorLightParams elp;
                elp.Enabled = edL.Enabled;
                elp.Direction = edL.Direction;
                elp.Color = edL.Color;
                elp.Intensity = edL.Intensity;
                state.NvrhiSceneRenderer->SetEditorLight(elp);
            }
            if (auto activeScene = Application::Get().GetActiveScene()) {
                auto dirView = activeScene->GetRegistry().view<DirectionalLightComponent, TransformComponent>();
                for (auto e : dirView) {
                    auto& dl = dirView.get<DirectionalLightComponent>(e);
                    auto& tc = dirView.get<TransformComponent>(e);
                    dl.Color = edL.Color;
                    dl.Intensity = edL.Intensity;
                    glm::vec3 fwd = edL.Direction;
                    glm::vec3 right = glm::cross(glm::vec3(0, 1, 0), -fwd);
                    if (glm::length(right) < 0.001f) right = glm::vec3(1, 0, 0);
                    else right = glm::normalize(right);
                    glm::vec3 up = glm::cross(-fwd, right);
                    glm::mat4 rotMat(1.0f);
                    rotMat[0] = glm::vec4(right, 0.0f);
                    rotMat[1] = glm::vec4(up, 0.0f);
                    rotMat[2] = glm::vec4(-fwd, 0.0f);
                    tc.SetRotation(glm::quat_cast(rotMat));
                    break;
                }
            }
            if (auto vp = state.Viewport.lock()) {
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        });
        edLightEnabled->onCheckStateChanged([applyLiveLight](bool) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightIntensity->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightColorR->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightColorG->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightColorB->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightDirX->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightDirY->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });
        edLightDirZ->onValueChanged([applyLiveLight](float) { if (*applyLiveLight) (*applyLiveLight)(); });

        addRow("Light Enabled:", edLightEnabled, false);
        addRow("Light Intensity:", makePremiumInput(edLightIntensity));

        // Color row (R G B side by side)
        *content << SNew(SHorizontalBox).spacing(8)
            + hSlot().basis(220).vCenter()[SNew(SLabel).text("Light Color (R G B):").bold()]
            + hSlot().fill()[makePremiumInput(edLightColorR)]
            + hSlot().fill()[makePremiumInput(edLightColorG)]
            + hSlot().fill()[makePremiumInput(edLightColorB)];

        // Direction row (X Y Z side by side)
        *content << SNew(SHorizontalBox).spacing(8)
            + hSlot().basis(220).vCenter()[SNew(SLabel).text("Light Direction (X Y Z):").bold()]
            + hSlot().fill()[makePremiumInput(edLightDirX)]
            + hSlot().fill()[makePremiumInput(edLightDirY)]
            + hSlot().fill()[makePremiumInput(edLightDirZ)];

        // Viewport Overlays
        *content << SNew(STextBlock).text("Viewport Overlays").bold().fontSize(14).p(0, 12, 0, 4);
        auto showTriadToggle = SNew(SCheckbox).isChecked(app.GetEditorUI().GetState().ShowTriad);
        addRow("Show Orientation Triad:", showTriadToggle, false);

        *content << SNew(STextBlock).text("Renderer Settings").bold().fontSize(14).p(0, 12, 0, 4);

        auto rhiEditorCombo = SNew(SComboBox);
        rhiEditorCombo->heightOverride(24.0f);
        rhiEditorCombo->addItem("Direct3D 12 (Next-Gen DirectX, Recommended)");
        rhiEditorCombo->addItem("Vulkan (High-Performance Cross-Platform)");
        rhiEditorCombo->addItem("Direct3D 11 (Legacy DirectX)");
        rhiEditorCombo->addItem("OpenGL (Legacy Engine Backend)");

        int edRhiIdx = 0;
        if (!editor->GetState().UseNVRHIViewport || editor->GetState().ActiveRHIBackend == NVRHIBackend::None) {
            edRhiIdx = 3;
        } else {
            switch (editor->GetState().ActiveRHIBackend) {
                case NVRHIBackend::D3D12: edRhiIdx = 0; break;
                case NVRHIBackend::Vulkan: edRhiIdx = 1; break;
                case NVRHIBackend::D3D11: edRhiIdx = 2; break;
                default: edRhiIdx = 0; break;
            }
        }
        rhiEditorCombo->selectIndex(edRhiIdx);

        rhiEditorCombo->onSelectionChanged([](int idx, const FComboBoxItem&) {
            auto& appRef = static_cast<EditorApp&>(Application::Get());
            if (idx == 0) appRef.SwitchRHIBackend(NVRHIBackend::D3D12);
            else if (idx == 1) appRef.SwitchRHIBackend(NVRHIBackend::Vulkan);
            else if (idx == 2) appRef.SwitchRHIBackend(NVRHIBackend::D3D11);
            else appRef.SwitchRHIBackend(NVRHIBackend::None);
        });

        addRow("Graphics RHI Backend:", rhiEditorCombo);

        auto edNvrhiToggle = SNew(SCheckbox).isChecked(editor->GetState().UseNVRHIViewport)
            .onChanged([](bool checked) {
                auto& appRef = static_cast<EditorApp&>(Application::Get());
                if (checked) {
                    appRef.SwitchRHIBackend(NVRHIBackend::D3D12);
                } else {
                    appRef.SwitchRHIBackend(NVRHIBackend::None);
                }
            });
        addRow("NVRHI Viewport Active:", edNvrhiToggle, false);

        auto edGpuLabel = SNew(STextBlock).text(TAttribute<std::string>([editor]() {
            if (!editor->GetState().UseNVRHIViewport) return std::string("OpenGL 4.5 Core Profile");
            std::string api = NVRHIContext::GetBackendString();
            const std::string& adapter = NVRHIDeviceManager::Get().GetAdapterName();
            return adapter.empty() ? (api + " Hardware Device") : (adapter + " (" + api + ")");
        })).fontSize(11).color(glm::vec4(0.35f, 0.85f, 0.55f, 1.0f));
        addRow("Active GPU Device:", edGpuLabel);

        addRow("Deferred Rendering:", deferredToggle, false);
        addRow("GPU Occlusion Culling:", gpuOcclusionToggle, false);

        *content << SNew(STextBlock).text("Post Processing").bold().fontSize(14).p(0, 12, 0, 4);
        addRow("Exposure:", makePremiumInput(exposureField));
        addRow("Bloom Enabled:", bloomToggle, false);
        addRow("Bloom Intensity:", makePremiumInput(bloomIntensity));
        addRow("SSAO Enabled:", ssaoToggle, false);
        addRow("SSAO Radius:", makePremiumInput(ssaoRadius));
        addRow("SSAO Bias:", makePremiumInput(ssaoBias));
        addRow("TAA Enabled:", taaToggle, false);
        addRow("SSGI Enabled:", ssgiToggle, false);

        // ── Hardware Ray Tracing (DXR / Vulkan) ────────────────────────────────
        *content << SNew(STextBlock).text("Hardware Ray Tracing (DXR / Vulkan)").bold().fontSize(14).p(0, 16, 0, 4);

        auto rtRenderer = editor->GetState().NvrhiSceneRenderer;
        bool rtSupported = rtRenderer ? rtRenderer->GetStats().rayTracingSupported : false;

        auto rtSupportedLabel = SNew(STextBlock)
            .text(rtSupported ? "Supported (Direct3D 12 RayQuery / Vulkan KHR)" : "Not Supported (Requires D3D12/Vulkan & RTX/RDNA2 GPU)")
            .fontSize(11)
            .color(rtSupported ? glm::vec4(0.35f, 0.85f, 0.55f, 1.0f) : glm::vec4(0.85f, 0.35f, 0.35f, 1.0f));
        addRow("Hardware DXR Status:", rtSupportedLabel);

        auto rtMasterToggle = SNew(SCheckbox)
            .isChecked(rtRenderer ? rtRenderer->IsRayTracingEnabled() : false)
            .onChanged([editor](bool checked) {
                if (auto renderer = editor->GetState().NvrhiSceneRenderer) {
                    renderer->SetRayTracingEnabled(checked);
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                }
            });
        addRow("Ray Tracing Enabled:", rtMasterToggle, false);

        auto rtShadowsToggle = SNew(SCheckbox)
            .isChecked(rtRenderer ? rtRenderer->IsRayTracedShadowsEnabled() : false)
            .onChanged([editor](bool checked) {
                if (auto renderer = editor->GetState().NvrhiSceneRenderer) {
                    renderer->SetRayTracedShadowsEnabled(checked);
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                }
            });
        addRow("Ray-Traced Shadows:", rtShadowsToggle, false);

        auto rtShadowPenumbra = SNew(SNumberField)
            .value(rtRenderer ? rtRenderer->GetRayTracedShadowPenumbraAngle() : 1.5f)
            .min(0.1f).max(10.0f)
            .onValueChanged([editor](float val) {
                if (auto renderer = editor->GetState().NvrhiSceneRenderer) {
                    renderer->SetRayTracedShadowPenumbraAngle(val);
                }
            });
        rtShadowPenumbra->type(SNumberField::EType::Float);
        addRow("Shadow Penumbra Angle:", makePremiumInput(rtShadowPenumbra));

        auto rtReflectionsToggle = SNew(SCheckbox)
            .isChecked(rtRenderer ? rtRenderer->IsRayTracedReflectionsEnabled() : false)
            .onChanged([editor](bool checked) {
                if (auto renderer = editor->GetState().NvrhiSceneRenderer) {
                    renderer->SetRayTracedReflectionsEnabled(checked);
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                }
            });
        addRow("Ray-Traced Reflections:", rtReflectionsToggle, false);

        auto rtReflMaxDist = SNew(SNumberField)
            .value(rtRenderer ? rtRenderer->GetRayTracedReflectionMaxDistance() : 100.0f)
            .min(1.0f).max(1000.0f)
            .onValueChanged([editor](float val) {
                if (auto renderer = editor->GetState().NvrhiSceneRenderer) {
                    renderer->SetRayTracedReflectionMaxDistance(val);
                }
            });
        rtReflMaxDist->type(SNumberField::EType::Float);
        addRow("Reflection Max Distance:", makePremiumInput(rtReflMaxDist));

        // ── Quality Scalability & Hardware Platforms ───────────────────────────
        *content << SNew(STextBlock).text("Quality Scalability & Hardware Platforms").bold().fontSize(14).p(0, 16, 0, 4);

        auto& sm = ScalabilityManager::Get();
        auto currentSettings = sm.GetCurrentSettings();

        auto platformCombo = SNew(SComboBox);
        platformCombo->heightOverride(24.0f);
        int pIdx = 0;
        for (size_t i = 0; i < sm.GetAvailablePlatforms().size(); i++) {
            platformCombo->addItem(sm.GetAvailablePlatforms()[i]);
            if (sm.GetAvailablePlatforms()[i] == sm.GetActivePlatform()) pIdx = (int)i;
        }
        platformCombo->selectIndex(pIdx);

        auto qualityCombo = SNew(SComboBox);
        qualityCombo->heightOverride(24.0f);
        qualityCombo->addItem("Low");
        qualityCombo->addItem("Medium");
        qualityCombo->addItem("High");
        qualityCombo->addItem("Epic");
        qualityCombo->addItem("Cinematic");
        qualityCombo->selectIndex((int)sm.GetQualityLevel());

        auto shadowResCombo = SNew(SComboBox);
        shadowResCombo->heightOverride(24.0f);
        shadowResCombo->addItem("512");
        shadowResCombo->addItem("1024");
        shadowResCombo->addItem("2048");
        shadowResCombo->addItem("4096");
        int resIdx = 2;
        if (currentSettings.ShadowMapResolution <= 512) resIdx = 0;
        else if (currentSettings.ShadowMapResolution <= 1024) resIdx = 1;
        else if (currentSettings.ShadowMapResolution <= 2048) resIdx = 2;
        else resIdx = 3;
        shadowResCombo->selectIndex(resIdx);

        auto cascadeCountCombo = SNew(SComboBox);
        cascadeCountCombo->heightOverride(24.0f);
        cascadeCountCombo->addItem("1 Cascade");
        cascadeCountCombo->addItem("2 Cascades");
        cascadeCountCombo->addItem("3 Cascades");
        cascadeCountCombo->addItem("4 Cascades");
        cascadeCountCombo->selectIndex(std::clamp(currentSettings.CascadeCount - 1, 0, 3));

        auto ssgiRaysField = SNew(SNumberField).value((float)currentSettings.SSGIRays);
        ssgiRaysField->type(SNumberField::EType::Integer);
        auto ssgiStepsField = SNew(SNumberField).value((float)currentSettings.SSGISteps);
        ssgiStepsField->type(SNumberField::EType::Integer);

        auto ssrStepsField = SNew(SNumberField).value((float)currentSettings.SSRSteps);
        ssrStepsField->type(SNumberField::EType::Integer);

        auto lodBiasField = SNew(SNumberField).value(currentSettings.LODBias);
        lodBiasField->type(SNumberField::EType::Float);

        addRow("Target Platform:", platformCombo);
        addRow("Active Quality:", qualityCombo);
        addRow("Shadow Resolution:", shadowResCombo);
        addRow("Cascade Count:", cascadeCountCombo);
        addRow("SSGI Rays / Steps:", SNew(SHorizontalBox).spacing(8)
            + hSlot().fill()[makePremiumInput(ssgiRaysField)]
            + hSlot().fill()[makePremiumInput(ssgiStepsField)]);
        addRow("SSR Steps:", makePremiumInput(ssrStepsField));
        addRow("LOD Bias (Distance Scale):", makePremiumInput(lodBiasField));

        auto applyScalabilityBtn = SNew(SButton).text("Apply & Save Scalability").padding(8, 4)
            .color(glm::vec4(0.12f, 0.38f, 0.72f, 0.95f))
            .onClicked([editor, platformCombo, qualityCombo, shadowResCombo, cascadeCountCombo, ssgiRaysField, ssgiStepsField, ssrStepsField, lodBiasField]() {
                auto& sm = ScalabilityManager::Get();
                std::string plat = platformCombo->getSelectedItem().label;
                if (!plat.empty()) sm.SetActivePlatform(plat);
                
                EQualityLevel ql = (EQualityLevel)qualityCombo->getSelectedIndex();
                sm.SetQualityLevel(ql);

                ScalabilityQualitySettings s = sm.GetCurrentSettings();
                int rSel = shadowResCombo->getSelectedIndex();
                s.ShadowMapResolution = (rSel == 0) ? 512 : (rSel == 1) ? 1024 : (rSel == 2) ? 2048 : 4096;
                s.CascadeCount = cascadeCountCombo->getSelectedIndex() + 1;
                s.SSGIRays = (int)ssgiRaysField->getValue();
                s.SSGISteps = (int)ssgiStepsField->getValue();
                s.SSRSteps = (int)ssrStepsField->getValue();
                s.LODBias = lodBiasField->getValue();
                sm.SetSettings(sm.GetActivePlatform(), ql, s);

                auto& app = static_cast<EditorApp&>(Application::Get());
                sm.ApplyQualityLevel(ql, app.GetRenderPipeline(), Application::Get().GetActiveScene().get());
                sm.SaveConfig();

                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                editor->ShowNotification("Scalability Saved & Applied: " + ScalabilityManager::QualityLevelToString(ql), 1);
            });

        auto resetScalabilityBtn = SNew(SButton).text("Reset Defaults").padding(8, 4)
            .color(glm::vec4(0.25f, 0.25f, 0.28f, 0.85f))
            .onClicked([editor]() {
                auto& sm = ScalabilityManager::Get();
                sm.SetDefaults();
                sm.SaveConfig();
                auto& app = static_cast<EditorApp&>(Application::Get());
                sm.ApplyCurrentQuality(app.GetRenderPipeline(), Application::Get().GetActiveScene().get());
                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                editor->ShowNotification("Scalability Reset to Defaults", 1);
            });

        *content << SNew(SHorizontalBox).spacing(8).p(0, 4, 0, 8)
            + hSlot().fill()[SNew(SBorder)]
            + hSlot().autoWidth()[resetScalabilityBtn]
            + hSlot().autoWidth()[applyScalabilityBtn];

        // Shortcut reference
        *content << SNew(STextBlock).text("Keyboard Shortcuts").bold().fontSize(14).p(0, 12, 0, 4);

        struct ShortcutInfo { std::string key; std::string action; };
        std::vector<ShortcutInfo> shortcuts = {
            {"Ctrl+Z", "Undo"}, {"Ctrl+Y", "Redo"}, {"Ctrl+S", "Save Scene"},
            {"Ctrl+D", "Duplicate"}, {"Del", "Delete Selection"},
            {"F", "Focus on Selection"}, {"End", "Snap to Floor"}, {"Shift+End", "Snap & Align to Surface"}, {"P", "Physics Drop Selected"}, {"Ctrl+L", "Rotate Sun / Dynamic Time of Day"}, {"F5", "Play"}, {"Shift+F5", "Stop"},
            {"Ctrl+W", "Gizmo: Translate"}, {"Ctrl+E", "Gizmo: Rotate"}, {"Ctrl+R", "Gizmo: Scale"},
            {"V", "Toggle Grid Snapping"}, {"Shift (drag)", "Fine-tune Gizmo"},
            {"Ctrl+Shift+.", "Reload Shaders"},
        };
        for (auto& s : shortcuts) {
            *content << SNew(SHorizontalBox).spacing(8)
                + hSlot().basis(140)[SNew(STextBlock).text(s.action).fontSize(11)]
                + hSlot().basis(100)[SNew(STextBlock).text(s.key).fontSize(11).color(glm::vec4(0.6f, 0.6f, 0.8f, 1.0f))];
        }

        auto saveBtn = SNew(SButton).text("Apply").padding(10, 6)
            .onClicked([&app, autoSaveToggle, autoSaveField, bloomToggle, bloomIntensity, exposureField, ssaoToggle, ssaoRadius, ssaoBias, deferredToggle, taaToggle, ssgiToggle, gpuOcclusionToggle,
                        edLightEnabled, edLightIntensity,
                        edLightColorR, edLightColorG, edLightColorB,
                        edLightDirX,   edLightDirY,   edLightDirZ, showTriadToggle,
                        rtMasterToggle, rtShadowsToggle, rtShadowPenumbra, rtReflectionsToggle, rtReflMaxDist, editor]() {
                app.SetAutoSaveEnabled(autoSaveToggle->isChecked());
                app.SetAutoSaveInterval(autoSaveField->getValue());
                
                app.GetRenderPipeline().SetDeferredEnabled(deferredToggle->isChecked());
                if (auto oc = app.GetRenderPipeline().GetOcclusionCuller()) {
                    oc->SetEnabled(gpuOcclusionToggle->isChecked());
                }

                if (auto pp = app.GetRenderPipeline().GetPostProcess()) {
                    pp->SetBloomEnabled(bloomToggle->isChecked());
                    pp->SetBloomIntensity(bloomIntensity->getValue());
                    pp->SetExposure(exposureField->getValue());
                    pp->SetSSAOEnabled(ssaoToggle->isChecked());
                    pp->SetSSAORadius(ssaoRadius->getValue());
                    pp->SetSSAOBias(ssaoBias->getValue());
                    pp->SetTAAEnabled(taaToggle->isChecked());
                    pp->SetSSGIEnabled(ssgiToggle->isChecked());
                }

                // Apply hardware ray tracing settings
                if (auto renderer = editor->GetState().NvrhiSceneRenderer) {
                    renderer->SetRayTracingEnabled(rtMasterToggle->isChecked());
                    renderer->SetRayTracedShadowsEnabled(rtShadowsToggle->isChecked());
                    renderer->SetRayTracedShadowPenumbraAngle(rtShadowPenumbra->getValue());
                    renderer->SetRayTracedReflectionsEnabled(rtReflectionsToggle->isChecked());
                    renderer->SetRayTracedReflectionMaxDistance(rtReflMaxDist->getValue());
                }

                // Apply editor viewport light settings
                auto& state = static_cast<EditorApp&>(Application::Get()).GetEditorUI().GetState();
                auto& edL = state.EditorLight;
                edL.Enabled   = edLightEnabled->isChecked();
                edL.Intensity = edLightIntensity->getValue();
                edL.Color     = { edLightColorR->getValue(), edLightColorG->getValue(), edLightColorB->getValue() };
                glm::vec3 rawDir = { edLightDirX->getValue(), edLightDirY->getValue(), edLightDirZ->getValue() };
                float len = glm::length(rawDir);
                edL.Direction = (len > 0.0001f) ? rawDir / len : glm::vec3(0.0f, -1.0f, 0.0f);

                // Apply orientation triad HUD setting
                state.ShowTriad = showTriadToggle->isChecked();

                static_cast<EditorApp&>(Application::Get()).GetEditorUI().ShowNotification("Editor Settings Applied", 1);
            });
        *content << SNew(SHorizontalBox) + hSlot().fill()[SNew(SBorder)] + hSlot().autoWidth()[saveBtn];

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "EditorSettings";
        auto existing = mainNode->findTabById(tabId);
        if (existing) { mainNode->setActiveTab(existing); return; }

        auto scrollContent = SNew(SScrollBox)[content];
        auto tab = SNew(SDockTab).tabId(tabId).title("Editor Settings").icon("settings").content(scrollContent.widget).majorTab(true).widget;
        mainNode->addTab(tab, true);
    }

}
