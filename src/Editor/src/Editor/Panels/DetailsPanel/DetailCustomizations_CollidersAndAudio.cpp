#include "DetailCustomizations_Internal.h"
#include "Engivix/Renderer/Renderer3D.h"

namespace Engivix {

    void CapsuleColliderCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<CapsuleColliderComponent>()) {
            auto& cc = entity.GetComponent<CapsuleColliderComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Capsule Collider").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Radius") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Radius)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Height") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Height)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Friction") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Friction)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Restitution") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::Restitution)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Is Trigger") ] + hSlot().fill()[
                        BindProperty<CapsuleColliderComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &CapsuleColliderComponent::IsTrigger)
                    ]]
                ]
            ;
        }
    }

    void BoxColliderCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<BoxColliderComponent>()) {
            auto& bc = entity.GetComponent<BoxColliderComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Box Collider").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Offset") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SVectorInput).components(SVectorInput::EComponents::XYZ), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Offset)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Size") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SVectorInput).components(SVectorInput::EComponents::XYZ), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Size)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Friction") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Friction)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Restitution") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::Restitution)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Is Trigger") ] + hSlot().fill()[
                        BindProperty<BoxColliderComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &BoxColliderComponent::IsTrigger)
                    ]]
                ]
            ;
        }
    }

    void SphereColliderCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<SphereColliderComponent>()) {
            auto& sc = entity.GetComponent<SphereColliderComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Sphere Collider").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Offset") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SVectorInput).components(SVectorInput::EComponents::XYZ), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Offset)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Radius") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Radius)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Friction") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Friction)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Restitution") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::Restitution)
                    ]]
                    + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Is Trigger") ] + hSlot().fill()[
                        BindProperty<SphereColliderComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &SphereColliderComponent::IsTrigger)
                    ]]
                ]
            ;
        }
    }

    void ReflectionProbeCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<ReflectionProbeComponent>()) {
            auto& rpc = entity.GetComponent<ReflectionProbeComponent>();
            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [
                    SNew(SVerticalBox).spacing(8)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("Reflection Probe").bold().fontSize(13) ]
                    + vSlot().autoHeight()[ 
                        SNew(SHorizontalBox)
                        + hSlot().basis(100).vCenter()[SNew(SLabel).text("Resolution")]
                        + hSlot().fill()[SNew(SNumberField).value(rpc.Resolution).onValueChanged([entID, editor](float v){ if(auto s = Application::Get().GetActiveScene()) { auto comp = s->GetRegistry().get<ReflectionProbeComponent>(entID); comp.Resolution = v; CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<ReflectionProbeComponent>>(s, entID, comp)); } })]
                    ]
                    + vSlot().autoHeight()[
                        SNew(SButton).padding(4)[SNew(STextBlock).text("Bake / Capture").fontSize(11)]
                        .onClicked([entID, editor]() {
                            if (auto s = Application::Get().GetActiveScene()) {
                                auto& comp = s->GetRegistry().get<ReflectionProbeComponent>(entID);
                                if (!comp.CapturedProbe || comp.CapturedProbe->GetWidth() != (uint32_t)comp.Resolution) {
                                    comp.CapturedProbe = CreateRef<TextureCube>((uint32_t)comp.Resolution);
                                }
                                glm::vec3 pos(0.0f);
                                if (s->GetRegistry().all_of<TransformComponent>(entID)) {
                                    pos = s->GetRegistry().get<TransformComponent>(entID).Translation;
                                }
                                Renderer3D::CaptureReflectionProbe(pos, s.get(), comp.CapturedProbe);
                            }
                        })
                    ]
                ]
            ;
        }
    }

    void AttributeSetCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        
        if (entity.HasComponent<AttributeSetComponent>()) {
            auto& asc = entity.GetComponent<AttributeSetComponent>();
            auto container = SNew(SVerticalBox).spacing(8);

            *container << vSlot().autoHeight()[ SNew(STextBlock).text("Gameplay Attribute Set").bold().fontSize(13) ];

            // Render each attribute row
            for (auto& [type, val] : asc.Attributes) {
                auto row = SNew(SHorizontalBox).spacing(8);
                
                // Attribute Name Label
                *row << hSlot().basis(100).vCenter()[SNew(SLabel).text(type).bold()];
                
                // Base Value Editor
                auto baseField = SNew(SNumberField).value(val.BaseValue)
                    .onValueChanged([entID, type, editor](float v) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<AttributeSetComponent>(entID);
                            comp.SetBaseValue(type, v);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor); // Recalculate and refresh instantly!
                        }
                    });
                baseField->widthOverride(60.0f);
                *row << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Base:").fontSize(10).color(editor::EditorColors::TextSecondary)]
                     << hSlot().autoWidth().vCenter()[baseField];

                // Current Value Display (Read-Only)
                *row << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Current:").fontSize(10).color(editor::EditorColors::TextSecondary)]
                     << hSlot().autoWidth().vCenter()[
                         SNew(STextBlock).text(std::to_string((int)val.CurrentValue)).bold().color(glm::vec4(0.2f, 0.8f, 0.2f, 1.0f)).fontSize(11)
                     ];

                // Delete Attribute Button
                auto deleteBtn = SNew(SButton).text("X").padding(6, 2)
                    .onClicked([entID, type, editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<AttributeSetComponent>(entID);
                            comp.Attributes.erase(type);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });
                *row << hSlot().fill() // Spacer
                     << hSlot().autoWidth().vCenter()[deleteBtn];

                *container << vSlot().autoHeight()[row];
            }

            // "Add Attribute" Button Row
            auto addRow = SNew(SHorizontalBox).spacing(8);
            auto addBtn = SNew(SButton).padding(8, 4)[SNew(STextBlock).text("+ Add Attribute").fontSize(11)]
                .onClicked([entID, editor]() {
                    auto namePtr = std::make_shared<std::string>("NewAttribute");
                    auto basePtr = std::make_shared<float>(100.0f);
                    
                    Ref<SFormDialog> dialog;
                    SAssignNew(dialog, SFormDialog);
                    dialog->construct();
                    dialog->title("Add Custom Attribute").size({340, 230});

                    auto nameEdit = SNew(SEditableText).text("NewAttribute").onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
                    auto baseField = SNew(SNumberField).value(100.0f).onValueChanged([basePtr](float v){ *basePtr = v; });

                    dialog->addInputSection("Name:", nameEdit);
                    dialog->addInputSection("Initial Base:", baseField);
                    dialog->addAction("Cancel", [dialog]() { dialog->close(false); });
                    dialog->addAction("Add", [dialog, entID, namePtr, basePtr, editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<AttributeSetComponent>(entID);
                            comp.SetBaseValue(*namePtr, *basePtr);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AttributeSetComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                        dialog->close(true);
                    });
                    dialog->show();
                });
            *addRow << hSlot().fill() << hSlot().autoWidth()[addBtn];
            *container << vSlot().autoHeight().padding(0, 10, 0, 0)[addRow];

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [container];
        }
    }

    void AttributeSetCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        std::weak_ptr<Scene> weakScene = scene;
        auto activeScene = DetailEditUtils::ResolveScene(weakScene);
        if (!activeScene || entities.empty()) return;

        auto& reg = activeScene->GetRegistry();
        std::vector<entt::entity> validEntities;
        for (entt::entity e : entities) {
            if (reg.valid(e) && reg.all_of<AttributeSetComponent>(e)) validEntities.push_back(e);
        }
        if (validEntities.empty()) return;

        const auto& firstAsc = reg.get<AttributeSetComponent>(validEntities.front());
        auto container = SNew(SVerticalBox).spacing(8);
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("Gameplay Attribute Set (" + std::to_string(validEntities.size()) + " selected)").bold().fontSize(13)
        ];

        for (const auto& [attrName, firstVal] : firstAsc.Attributes) {
            bool allHaveAttr = true;
            bool isMixed = false;
            for (size_t i = 1; i < validEntities.size(); ++i) {
                const auto& otherAttrs = reg.get<AttributeSetComponent>(validEntities[i]).Attributes;
                auto it = otherAttrs.find(attrName);
                if (it == otherAttrs.end()) {
                    allHaveAttr = false;
                    break;
                }
                if (std::abs(it->second.BaseValue - firstVal.BaseValue) > 1e-4f) {
                    isMixed = true;
                }
            }
            if (!allHaveAttr) continue;

            auto session = std::make_shared<DetailEditUtils::MultiEditSession<AttributeSetComponent>>();
            auto applyBase = [attrName](const std::shared_ptr<Scene>& s, const std::vector<entt::entity>& ids, float v) {
                auto& r = s->GetRegistry();
                for (entt::entity e : ids) {
                    if (r.valid(e) && r.all_of<AttributeSetComponent>(e)) {
                        r.get<AttributeSetComponent>(e).SetBaseValue(attrName, v);
                        r.patch<AttributeSetComponent>(e);
                    }
                }
            };

            auto baseField = SNew(SNumberField).value(firstVal.BaseValue)
                .onValueChanged([weakScene, validEntities, applyBase, session](float v) {
                    if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                        session->CaptureIfIdle(s, validEntities);
                        applyBase(s, validEntities, v);
                    }
                })
                .onValueCommitted([weakScene, validEntities, applyBase, session, attrName](float v) {
                    if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                        session->CaptureIfIdle(s, validEntities);
                        applyBase(s, validEntities, v);
                        session->CommitAndReset(s, "Multi-Edit Attribute " + attrName);
                    }
                });
            baseField->widthOverride(60.0f);

            auto row = SNew(SHorizontalBox).spacing(8);
            *row << hSlot().basis(100).vCenter()[
                SNew(SLabel)
                    .text(isMixed ? (attrName + " *") : attrName)
                    .bold()
                    .color(isMixed ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f) : editor::EditorColors::TextPrimary)
            ]
            << hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Base:").fontSize(10).color(editor::EditorColors::TextSecondary)]
            << hSlot().autoWidth().vCenter()[baseField];
            *container << vSlot().autoHeight()[row];
        }

        *detailsContent <<
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [container];
    }

    void AudioSourceCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();

        if (entity.HasComponent<AudioSourceComponent>()) {
            auto& asc = entity.GetComponent<AudioSourceComponent>();
            auto container = SNew(SVerticalBox).spacing(8);

            *container << vSlot().autoHeight()[ SNew(STextBlock).text("Audio Source").bold().fontSize(13) ];

            // Sound Path Row
            auto pathRow = SNew(SHorizontalBox).spacing(8);
            *pathRow << hSlot().basis(80).vCenter()[SNew(SLabel).text("Sound Path").bold()]
                     << hSlot().fill().vCenter()[SNew(SEditableText).text(asc.SoundPath).onTextCommitted([entID, editor](const std::string& val) {
                         if (auto scene = Application::Get().GetActiveScene()) {
                             auto& comp = scene->GetRegistry().get<AudioSourceComponent>(entID);
                             comp.SoundPath = val;
                             DetailsPanel::Refresh(editor);
                         }
                     })];
            *container << vSlot().autoHeight()[pathRow];

            // 3D Attenuation Min Distance Row
            auto minDistRow = SNew(SHorizontalBox).spacing(8);
            *minDistRow << hSlot().basis(80).vCenter()[SNew(SLabel).text("Min Distance").bold()]
                        << hSlot().fill().vCenter()[
                            BindProperty<AudioSourceComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::MinDistance, [editor](){ DetailsPanel::Refresh(editor); })
                        ];
            *container << vSlot().autoHeight()[minDistRow];

            // 3D Attenuation Max Distance Row
            auto maxDistRow = SNew(SHorizontalBox).spacing(8);
            *maxDistRow << hSlot().basis(80).vCenter()[SNew(SLabel).text("Max Distance").bold()]
                        << hSlot().fill().vCenter()[
                            BindProperty<AudioSourceComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::MaxDistance, [editor](){ DetailsPanel::Refresh(editor); })
                        ];
            *container << vSlot().autoHeight()[maxDistRow];

            // Playing & Looping Checkboxes Row
            auto checkRow = SNew(SHorizontalBox).spacing(8);
            auto loopCheck = BindProperty<AudioSourceComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::IsLooping, [editor](){ DetailsPanel::Refresh(editor); });
            auto playCheck = BindProperty<AudioSourceComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &AudioSourceComponent::IsPlaying, [editor](){ DetailsPanel::Refresh(editor); });

            *checkRow << hSlot().autoWidth().vCenter()[SNew(SLabel).text("Looping")]
                      << hSlot().autoWidth().vCenter()[loopCheck]
                      << hSlot().autoWidth().vCenter().p(20, 0, 0, 0)[SNew(SLabel).text("Playing")]
                      << hSlot().autoWidth().vCenter()[playCheck];
            *container << vSlot().autoHeight()[checkRow];

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [container];
        }
    }

    void AudioSourceCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<AudioSourceComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void VehicleAudioCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (!scene || !scene->GetRegistry().valid(entID) || !scene->GetRegistry().all_of<VehicleAudioComponent>(entID)) return;

        auto& vac = scene->GetRegistry().get<VehicleAudioComponent>(entID);
        const bool isExpert = DetailsPanel::IsExpertMode("Vehicle Audio");
        auto bodyBox = SNew(SVerticalBox).spacing(6);

        // Header + Basic/Expert toggle
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).vCenter()
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("Vehicle Engine Audio").bold().fontSize(13) ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).text(isExpert ? "Hide Expert" : "Expert").padding(6, 2)
                    .color(isExpert ? glm::vec4(0.18f, 0.36f, 0.56f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.26f, 1.0f))
                    .onClicked([editor]() {
                        DetailsPanel::ToggleExpertMode("Vehicle Audio");
                        DetailsPanel::Refresh(editor);
                    })
            ]
        ];

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(8)
            + hSlot().autoWidth().vCenter()[ SNew(SLabel).text("Enabled") ]
            + hSlot().autoWidth().vCenter()[ BindProperty<VehicleAudioComponent>(SNew(SCheckbox), scene, entID, &VehicleAudioComponent::Enabled) ]
            + hSlot().fill().vCenter().p(12, 0, 0, 0)[
                SNew(STextBlock).text("Freq: " + std::to_string(static_cast<int>(vac.CurrentFrequencyHz)) + " Hz").fontSize(11).color(editor::EditorColors::TextSecondary)
            ]
        ];

        // 1-Click Engine Presets
        static const char* kPresets[4] = { "Inline 4", "V6 Sport", "V8 Muscle", "Electric EV" };
        auto presetRow = SNew(SHorizontalBox).spacing(4);
        for (int p = 0; p < 4; ++p) {
            const bool active = (vac.Preset == p);
            *presetRow << hSlot().fill()[
                SNew(SButton).text(kPresets[p]).padding(4, 3)
                    .color(active ? glm::vec4(0.22f, 0.48f, 0.78f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
                    .onClicked([entID, editor, p]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleAudioComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<VehicleAudioComponent>(entID);
                            comp.Preset = p;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleAudioComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ];
        }
        *bodyBox << vSlot().autoHeight()[ presetRow ];

        auto addFloatRow = [&](const char* label, float curVal, auto setter) {
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill()[
                    SNew(SNumberField).value(curVal).onValueChanged([entID, setter](float v) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleAudioComponent>(entID)) return;
                            setter(s->GetRegistry().get<VehicleAudioComponent>(entID), v);
                        }
                    })
                ]
            ];
        };

        addFloatRow("Master Volume", vac.MasterVolume, [](VehicleAudioComponent& c, float v) { c.MasterVolume = std::clamp(v, 0.0f, 1.0f); });

        if (isExpert) {
            addFloatRow("Idle RPM", vac.IdleRPM, [](VehicleAudioComponent& c, float v) { c.IdleRPM = std::clamp(v, 100.0f, 4000.0f); });
            addFloatRow("Redline RPM", vac.RedlineRPM, [](VehicleAudioComponent& c, float v) { c.RedlineRPM = std::clamp(v, 1500.0f, 18000.0f); });
            addFloatRow("Exhaust Rasp", vac.ExhaustRasp, [](VehicleAudioComponent& c, float v) { c.ExhaustRasp = std::clamp(v, 0.0f, 1.0f); });
            addFloatRow("Turbo Whine", vac.TurboWhine, [](VehicleAudioComponent& c, float v) { c.TurboWhine = std::clamp(v, 0.0f, 1.0f); });
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Procedural Synth") ]
                + hSlot().autoWidth().vCenter()[ BindProperty<VehicleAudioComponent>(SNew(SCheckbox), scene, entID, &VehicleAudioComponent::UseProceduralSynth) ]
            ];
        }

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[ bodyBox ];
    }

}

