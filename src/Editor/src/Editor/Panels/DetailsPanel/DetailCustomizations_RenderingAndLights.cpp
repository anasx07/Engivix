#include "DetailCustomizations_Internal.h"
#include "ParticleVFXPresets.h"
#include <fstream>
#include "Editor/ContentBrowser/ContentBrowserCommon.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/NativeDialogs.h"
#include "Editor/UI/Widgets/SAssetDropTarget.h"
#include "Editor/UI/Widgets/SThumbnailPreview.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Crowd/VATAnimationData.h"
#include "Engivix/VFX/RibbonTrail.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Texture.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SExpandableSection.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include <filesystem>

namespace Engivix {
    void MeshRendererCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<MeshRendererComponent>()) {
                    auto& mrc = entity.GetComponent<MeshRendererComponent>();
                    
            // --- Static Mesh Slot (Smart SAssetDropTarget) ---
            auto meshDropTarget = SNew(SAssetDropTarget)
                .allowedType(AssetType::Mesh)
                .asset(mrc.MeshData)
                .editor(editor)
                .slotName("Static Mesh")
                .onAssetChanged([entID, editor](AssetHandle newHandle, const std::string& /*path*/) {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto mrcComp = scene->GetRegistry().get<MeshRendererComponent>(entID);
                        mrcComp.MeshData = newHandle;
                        mrcComp.MeshCached = nullptr;
                        mrcComp.CachedMeshHandle = 0;
                        mrcComp.MeshCachedLoaded = false;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<MeshRendererComponent>>(scene, entID, mrcComp));
                        DetailsPanel::Refresh(editor);
                    }
                });

            auto staticMeshSection = SNew(SExpandableSection);
            staticMeshSection->title("Static Mesh")
                .expanded(true)
                .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
                .contentWidget(
                    SNew(SBox).padding(6, 4, 4, 4)[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text("Static Mesh").color(editor::EditorColors::TextSecondary)]
                        + hSlot().fill()[meshDropTarget]
                    ]
                );
            *detailsContent << vSlot().autoHeight()[staticMeshSection];

            // --- Material Section (Smart SAssetDropTarget - Multi-Slot / Submeshes) ---
            auto materialsBox = SNew(SVerticalBox).spacing(4);
            size_t numSlots = 1;
            if (mrc.MeshCached && !mrc.MeshCached->GetSubmeshes().empty()) {
                numSlots = std::max(mrc.Materials.size(), mrc.MeshCached->GetSubmeshes().size());
            } else if (mrc.Materials.size() > 1) {
                numSlots = mrc.Materials.size();
            }

            for (size_t slotIdx = 0; slotIdx < numSlots; ++slotIdx) {
                AssetHandle currentMat = mrc.GetMaterial(slotIdx);
                std::string shortLabel = "Element " + std::to_string(slotIdx);
                std::string slotLabel = shortLabel;
                if (mrc.MeshCached && slotIdx < mrc.MeshCached->GetSubmeshes().size()) {
                    const auto& sub = mrc.MeshCached->GetSubmeshes()[slotIdx];
                    if (!sub.Name.empty()) {
                        slotLabel += " (" + sub.Name + ")";
                    }
                }

                auto matDropTarget = SNew(SAssetDropTarget)
                    .allowedType(AssetType::Material)
                    .asset(currentMat)
                    .editor(editor)
                    .slotName("Material " + slotLabel)
                    .onAssetChanged([entID, editor, slotIdx](AssetHandle newHandle, const std::string& /*path*/) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto mrcComp = scene->GetRegistry().get<MeshRendererComponent>(entID);
                            mrcComp.SetMaterial(slotIdx, newHandle);
                            mrcComp.MaterialCached = nullptr;
                            mrcComp.CachedMaterialHandle = 0;
                            mrcComp.MaterialCachedLoaded = false;
                            mrcComp.SubmeshMaterialsCached.clear();
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<MeshRendererComponent>>(scene, entID, mrcComp));
                            DetailsPanel::Refresh(editor);
                        }
                    });

                materialsBox->addSlot()
                    .autoHeight()[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text(shortLabel).tooltip(slotLabel).color(editor::EditorColors::TextSecondary)]
                        + hSlot().fill()[matDropTarget]
                    ];
            }

            auto materialsSection = SNew(SExpandableSection);
            materialsSection->title("Materials")
                .expanded(true)
                .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
                .contentWidget(
                    SNew(SBox).padding(6, 4, 4, 4)[
                        materialsBox
                    ]
                );
            *detailsContent << vSlot().autoHeight()[materialsSection];
                    
                    auto advancedCombo = SNew(SComboBox);
                    advancedCombo->addItem("Create Blocking Volume");
                    advancedCombo->selectIndex(0);
                    advancedCombo->heightOverride(24);

                    auto advancedContent = SNew(SBox).padding(6, 4, 4, 4)[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().basis(PropertyLabelWidth)[SNew(SSpacer).widget]
                        + hSlot().fill()[advancedCombo]
                    ];
                        
                    auto advancedSection = SNew(SExpandableSection);
                    advancedSection->title("Advanced")
                        .expanded(false)
                        .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
                        .contentWidget(advancedContent);
                    *detailsContent << vSlot().autoHeight()[advancedSection];
                }
    }

    void SkeletalMeshCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (!entity.HasComponent<SkeletalMeshComponent>() || !scene) return;

        auto& smc = entity.GetComponent<SkeletalMeshComponent>();
        const bool isExpert = DetailsPanel::IsExpertMode("Skeletal Mesh");

        // Resolve mesh handle & cached mesh pointer so submesh material slots are discovered automatically
        AssetHandle meshHandle = smc.MeshData;
        if (meshHandle == 0 && !smc.MeshPath.empty()) {
            meshHandle = AssetManager::ImportAsset(smc.MeshPath);
        }
        Ref<Mesh> resolvedMesh = (meshHandle != 0) ? AssetManager::GetMesh(meshHandle) : smc.MeshCached;

        // --- Header row with Show Expert Settings toggle ---
        auto headerRow = SNew(SHorizontalBox).vCenter()
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("Skeletal Mesh").bold().fontSize(13) ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton)
                    .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                    .padding(6, 2)
                    .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                    .onClicked([editor, isExpert]() {
                        DetailsPanel::SetExpertMode("Skeletal Mesh", !isExpert);
                        DetailsPanel::Refresh(editor);
                    })
            ];

        auto bodyBox = SNew(SVerticalBox).spacing(6);
        *bodyBox << vSlot().autoHeight()[ headerRow ];

        // --- Mesh Asset Picker / Drop Target ---
        auto meshDropTarget = SNew(SAssetDropTarget)
            .allowedType(AssetType::Mesh)
            .asset(meshHandle)
            .editor(editor)
            .slotName("Skeletal Mesh")
            .onAssetChanged([entID, editor](AssetHandle newHandle, const std::string& path) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SkeletalMeshComponent>(entID)) return;
                    auto comp = s->GetRegistry().get<SkeletalMeshComponent>(entID);
                    comp.MeshData = newHandle;
                    comp.MeshPath = path.empty() ? std::string() : VFS::ToVirtualPath(path);
                    comp.MeshCached = nullptr;
                    comp.CachedMeshHandle = 0;
                    comp.MeshCachedLoaded = false;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SkeletalMeshComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            });

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(STextBlock).text("Mesh").color(editor::EditorColors::TextSecondary) ]
            + hSlot().fill()[ meshDropTarget ]
        ];

        // --- Per-Submesh Material Slots (UE5-style Element 0..N Pickers) ---
        size_t meshSubmeshSlotCount = 1;
        std::vector<std::string> slotSubmeshNames;
        if (resolvedMesh && !resolvedMesh->GetSubmeshes().empty()) {
            uint32_t maxMatIdx = 0;
            for (const auto& sub : resolvedMesh->GetSubmeshes()) {
                if (sub.MaterialIndex > maxMatIdx) maxMatIdx = sub.MaterialIndex;
            }
            meshSubmeshSlotCount = static_cast<size_t>(maxMatIdx) + 1;
            slotSubmeshNames.resize(meshSubmeshSlotCount);
            for (const auto& sub : resolvedMesh->GetSubmeshes()) {
                if (sub.MaterialIndex < meshSubmeshSlotCount && !sub.Name.empty()) {
                    auto& dst = slotSubmeshNames[sub.MaterialIndex];
                    if (dst.empty()) dst = sub.Name;
                    else if (dst.find(sub.Name) == std::string::npos) dst += ", " + sub.Name;
                }
            }
        }
        const size_t numSlots = std::max({ size_t(1), meshSubmeshSlotCount, smc.Materials.size(), smc.MaterialPaths.size() });

        auto materialsBox = SNew(SVerticalBox).spacing(4);
        for (size_t slotIdx = 0; slotIdx < numSlots; ++slotIdx) {
            AssetHandle currentMat = 0;
            if (slotIdx < smc.Materials.size() && smc.Materials[slotIdx] != 0) {
                currentMat = smc.Materials[slotIdx];
            } else if (slotIdx < smc.MaterialPaths.size() && !smc.MaterialPaths[slotIdx].empty()) {
                currentMat = AssetManager::ImportAsset(smc.MaterialPaths[slotIdx]);
            } else if (slotIdx == 0) {
                currentMat = smc.Material;
                if (currentMat == 0 && !smc.MaterialPath.empty()) {
                    currentMat = AssetManager::ImportAsset(smc.MaterialPath);
                }
            }

            std::string shortLabel = "Slot " + std::to_string(slotIdx);
            std::string tipLabel = "Element " + std::to_string(slotIdx);
            if (slotIdx < slotSubmeshNames.size() && !slotSubmeshNames[slotIdx].empty()) {
                const std::string& subName = slotSubmeshNames[slotIdx];
                tipLabel += " (" + subName + ")";
                if (subName.size() <= 14) {
                    shortLabel = "Slot " + std::to_string(slotIdx) + " · " + subName;
                }
            }

            auto matDropTarget = SNew(SAssetDropTarget)
                .allowedType(AssetType::Material)
                .asset(currentMat)
                .editor(editor)
                .slotName("Material " + tipLabel)
                .onAssetChanged([entID, editor, slotIdx](AssetHandle newHandle, const std::string& path) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SkeletalMeshComponent>(entID)) return;
                        auto comp = s->GetRegistry().get<SkeletalMeshComponent>(entID);
                        std::string vpath = path.empty() ? std::string() : VFS::ToVirtualPath(path);
                        if (vpath.empty() && newHandle != 0) {
                            const std::string& p = AssetManager::GetPath(newHandle);
                            if (!p.empty()) vpath = VFS::ToVirtualPath(p);
                        }
                        if (comp.Materials.size() <= slotIdx) comp.Materials.resize(slotIdx + 1, 0);
                        if (comp.MaterialPaths.size() <= slotIdx) comp.MaterialPaths.resize(slotIdx + 1);
                        comp.Materials[slotIdx] = newHandle;
                        comp.MaterialPaths[slotIdx] = vpath;
                        if (slotIdx == 0) {
                            comp.Material = newHandle;
                            comp.MaterialPath = vpath;
                        }
                        comp.MaterialCached = nullptr;
                        comp.CachedMaterialHandle = 0;
                        comp.MaterialCachedLoaded = false;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SkeletalMeshComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });

            auto slotRow = SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[
                    SNew(STextBlock).text(shortLabel).tooltip(tipLabel).fontSize(11).color(editor::EditorColors::TextSecondary)
                ]
                + hSlot().fill()[ matDropTarget ];

            if (slotIdx >= meshSubmeshSlotCount && slotIdx > 0) {
                *slotRow << hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text("X")
                        .padding(5, 3)
                        .tooltip("Remove extra material slot")
                        .onClicked([entID, editor, slotIdx]() {
                            if (auto s = Application::Get().GetActiveScene()) {
                                if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SkeletalMeshComponent>(entID)) return;
                                auto comp = s->GetRegistry().get<SkeletalMeshComponent>(entID);
                                if (slotIdx < comp.Materials.size()) comp.Materials.erase(comp.Materials.begin() + static_cast<ptrdiff_t>(slotIdx));
                                if (slotIdx < comp.MaterialPaths.size()) comp.MaterialPaths.erase(comp.MaterialPaths.begin() + static_cast<ptrdiff_t>(slotIdx));
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SkeletalMeshComponent>>(s, entID, comp));
                                DetailsPanel::Refresh(editor);
                            }
                        })
                ];
            }

            materialsBox->addSlot().autoHeight()[ slotRow ];
        }

        // + Add Material Slot button
        materialsBox->addSlot().autoHeight().padding(0, 2, 0, 0)[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth)[ SNew(SSpacer).widget ]
            + hSlot().autoWidth()[
                SNew(SButton)
                    .text("+ Add Material Slot")
                    .padding(8, 3)
                    .color(glm::vec4(0.18f, 0.22f, 0.28f, 1.0f))
                    .onClicked([entID, editor, numSlots]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SkeletalMeshComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<SkeletalMeshComponent>(entID);
                            comp.Materials.resize(numSlots + 1, 0);
                            comp.MaterialPaths.resize(numSlots + 1);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SkeletalMeshComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        auto materialsSection = SNew(SExpandableSection);
        materialsSection->title("Materials (" + std::to_string(numSlots) + ")")
            .expanded(true)
            .headerColor(glm::vec4{0.14f, 0.14f, 0.14f, 1.0f})
            .contentWidget(SNew(SBox).padding(6, 4, 4, 4)[ materialsBox ]);
        *bodyBox << vSlot().autoHeight()[ materialsSection ];

        // --- Rendering Toggles ---
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Cast Shadows") ]
            + hSlot().fill()[ BindProperty<SkeletalMeshComponent>(SNew(SCheckbox), scene, entID, &SkeletalMeshComponent::CastShadows) ]
        ];
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Receive Shadows") ]
            + hSlot().fill()[ BindProperty<SkeletalMeshComponent>(SNew(SCheckbox), scene, entID, &SkeletalMeshComponent::ReceiveShadows) ]
        ];

        // --- Expert Settings (raw handles hidden from Basic view) ---
        if (isExpert) {
            *bodyBox << vSlot().autoHeight().padding(0, 4, 0, 2)[
                SNew(STextBlock).text("Expert Asset Handles (Read-Only)").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Mesh Handle") ]
                + hSlot().fill().vCenter()[ SNew(STextBlock).text(std::to_string(static_cast<uint64_t>(meshHandle))).fontSize(10).color(glm::vec4(0.65f, 0.72f, 0.80f, 1.0f)) ]
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Default Mat Handle") ]
                + hSlot().fill().vCenter()[ SNew(STextBlock).text(std::to_string(static_cast<uint64_t>(smc.Material))).fontSize(10).color(glm::vec4(0.65f, 0.72f, 0.80f, 1.0f)) ]
            ];
            if (resolvedMesh) {
                *bodyBox << vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6)
                    + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Submeshes") ]
                    + hSlot().fill().vCenter()[ SNew(STextBlock).text(std::to_string(resolvedMesh->GetSubmeshes().size())).fontSize(10).color(glm::vec4(0.65f, 0.72f, 0.80f, 1.0f)) ]
                ];
            }
        }

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[ bodyBox ];
    }

    void AnimatorCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (!entity.HasComponent<AnimatorComponent>() || !scene) return;

        auto& anim = entity.GetComponent<AnimatorComponent>();
        const bool isExpert = DetailsPanel::IsExpertMode("Animator");

        auto isAnimPathValid = [](const std::string& p) -> bool {
            if (p.empty()) return false;
            std::string ext = std::filesystem::path(p).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return ext == ".exanim" || ext == ".fbx" || ext == ".bvh" || ext == ".glb" || ext == ".gltf";
        };

        auto makeAnimPickerRow = [&](const std::string& label, const std::string& currentPath, auto assignPathFn) {
            const std::string displayText = currentPath.empty()
                ? "None (Drag .exanim / .fbx)"
                : std::filesystem::path(currentPath).stem().string();
            auto dropBorder = SNew(SBorder)
                .backgroundColor(editor::EditorColors::BackgroundDark)
                .borderColor(glm::vec4(0.24f, 0.27f, 0.32f, 0.9f))
                .borderThickness(1.0f)
                .cornerRadius(3.0f)
                .padding(6, 3)
                .tooltip(currentPath.empty() ? "Drop an animation asset (.exanim, .fbx, .bvh) here" : currentPath);
            dropBorder->onDrop([entID, editor, isAnimPathValid, assignPathFn](const FDragDropEvent& e) {
                if (!e.operation || e.operation->getTag() != "Asset") return false;
                std::string dropped = e.operation->getPayload<std::string>();
                if (!isAnimPathValid(dropped)) return false;
                if (auto s = Application::Get().GetActiveScene()) {
                    if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return false;
                    auto comp = s->GetRegistry().get<AnimatorComponent>(entID);
                    assignPathFn(comp, VFS::ToVirtualPath(dropped));
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AnimatorComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                    return true;
                }
                return false;
            });
            dropBorder->setContent(
                SNew(STextBlock)
                    .text(displayText)
                    .fontSize(11)
                    .color(currentPath.empty() ? editor::EditorColors::TextSecondary : editor::EditorColors::TextPrimary)
            );

            auto browseBtn = SNew(SButton)
                .text("...")
                .padding(6, 3)
                .tooltip("Browse animation file (.exanim, .fbx, .bvh)")
                .onClicked([entID, editor, isAnimPathValid, assignPathFn]() {
                    auto picked = NativeDialogs::OpenFile(L"Animation Files (*.exanim;*.fbx;*.bvh;*.glb)", L"*.exanim;*.fbx;*.bvh;*.glb");
                    if (!picked || picked->empty()) return;
                    std::string p = *picked;
                    if (!isAnimPathValid(p)) return;
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return;
                        auto comp = s->GetRegistry().get<AnimatorComponent>(entID);
                        assignPathFn(comp, VFS::ToVirtualPath(p));
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AnimatorComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });

            auto row = SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill()[ dropBorder ]
                + hSlot().autoWidth()[ browseBtn ];

            if (!currentPath.empty()) {
                *row << hSlot().autoWidth()[
                    SNew(SButton)
                        .text("X")
                        .padding(5, 3)
                        .tooltip("Clear animation slot")
                        .onClicked([entID, editor, assignPathFn]() {
                            if (auto s = Application::Get().GetActiveScene()) {
                                if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return;
                                auto comp = s->GetRegistry().get<AnimatorComponent>(entID);
                                assignPathFn(comp, std::string());
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AnimatorComponent>>(s, entID, comp));
                                DetailsPanel::Refresh(editor);
                            }
                        })
                ];
            }
            return row;
        };

        auto bodyBox = SNew(SVerticalBox).spacing(6);

        // --- Header row with Expert Toggle ---
        auto headerRow = SNew(SHorizontalBox).vCenter()
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("Animator").bold().fontSize(13) ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton)
                    .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                    .padding(6, 2)
                    .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                    .onClicked([editor, isExpert]() {
                        DetailsPanel::SetExpertMode("Animator", !isExpert);
                        DetailsPanel::Refresh(editor);
                    })
            ];
        *bodyBox << vSlot().autoHeight()[ headerRow ];

        // --- Basic: Current Animation Picker ---
        *bodyBox << vSlot().autoHeight()[
            makeAnimPickerRow("Animation", anim.CurrentAnimationPath, [](AnimatorComponent& c, const std::string& p) {
                c.CurrentAnimationPath = p;
                if (c.RuntimeAnimator && p.empty()) {
                    c.RuntimeAnimator->Pause();
                }
            })
        ];

        // --- Basic: Playback Controls ---
        auto playBtn = SNew(SButton)
            .text(anim.IsPlaying ? "Pause" : "Play")
            .padding(10, 4)
            .color(anim.IsPlaying ? glm::vec4(0.60f, 0.36f, 0.14f, 1.0f) : glm::vec4(0.16f, 0.50f, 0.32f, 1.0f))
            .onClicked([entID, editor]() {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return;
                    auto comp = s->GetRegistry().get<AnimatorComponent>(entID);
                    comp.IsPlaying = !comp.IsPlaying;
                    if (comp.RuntimeAnimator) comp.RuntimeAnimator->SetPlaying(comp.IsPlaying);
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AnimatorComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            });

        auto restartBtn = SNew(SButton)
            .text("Restart")
            .padding(10, 4)
            .color(glm::vec4(0.20f, 0.24f, 0.30f, 1.0f))
            .onClicked([entID]() {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return;
                    auto& comp = s->GetRegistry().get<AnimatorComponent>(entID);
                    if (comp.RuntimeAnimator) {
                        comp.RuntimeAnimator->SetCurrentTime(0.0f);
                    }
                }
            });

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Playback") ]
            + hSlot().autoWidth()[ playBtn ]
            + hSlot().autoWidth()[ restartBtn ]
        ];

        // --- Basic: Timeline Scrub Slider ---
        {
            const float durSec = anim.RuntimeAnimator ? std::max(anim.RuntimeAnimator->GetDurationInSeconds(), 0.001f) : 1.0f;
            const float currSec = anim.RuntimeAnimator ? std::clamp(anim.RuntimeAnimator->GetCurrentTimeInSeconds(), 0.0f, durSec) : 0.0f;

            char timeBuf[64];
            std::snprintf(timeBuf, sizeof(timeBuf), "%.2fs / %.2fs", currSec, anim.RuntimeAnimator ? anim.RuntimeAnimator->GetDurationInSeconds() : 0.0f);
            auto timeLabel = SNew(STextBlock).text(timeBuf).fontSize(10).color(editor::EditorColors::TextSecondary).widget;
            auto scrubSlider = SNew(SSlider)
                .min(0.0f)
                .max(durSec)
                .value(currSec)
                .onChanged([entID, timeLabel](float v) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return;
                        auto& comp = s->GetRegistry().get<AnimatorComponent>(entID);
                        if (comp.RuntimeAnimator) {
                            comp.IsPlaying = false;
                            comp.RuntimeAnimator->SetPlaying(false);
                            comp.RuntimeAnimator->SetCurrentTimeInSeconds(v);
                            char buf[64];
                            std::snprintf(buf, sizeof(buf), "%.2fs / %.2fs",
                                comp.RuntimeAnimator->GetCurrentTimeInSeconds(),
                                comp.RuntimeAnimator->GetDurationInSeconds());
                            timeLabel->text(std::string(buf));
                        }
                    }
                });

            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Scrub") ]
                + hSlot().fill().vCenter()[ scrubSlider ]
                + hSlot().autoWidth().vCenter()[ timeLabel ]
            ];
        }

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Loop") ]
            + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SCheckbox), scene, entID, &AnimatorComponent::IsLooping) ]
        ];

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Playback Speed") ]
            + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SNumberField), scene, entID, &AnimatorComponent::PlaybackSpeed) ]
        ];

        // --- Expert Settings (Blending, Aim, Sockets, AnimGraph, BlendSpace 2D) ---
        if (isExpert) {
            *bodyBox << vSlot().autoHeight().padding(0, 4, 0, 2)[
                SNew(STextBlock).text("Blending, Sockets & State Machine").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ];
            *bodyBox << vSlot().autoHeight()[
                makeAnimPickerRow("Target Animation", anim.TargetAnimationPath, [](AnimatorComponent& c, const std::string& p) {
                    c.TargetAnimationPath = p;
                })
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Blend Weight") ]
                + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SNumberField), scene, entID, &AnimatorComponent::BlendWeight) ]
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Aim Pitch") ]
                + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SNumberField), scene, entID, &AnimatorComponent::AimPitch) ]
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Aim Yaw") ]
                + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SNumberField), scene, entID, &AnimatorComponent::AimYaw) ]
            ];
            auto makeStringRow = [&](const std::string& label, const std::string& val, auto setter) {
                auto edit = SNew(SEditableText).text(val)
                    .onTextCommitted([entID, setter](const std::string& txt) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<AnimatorComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<AnimatorComponent>(entID);
                            setter(comp, txt);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<AnimatorComponent>>(s, entID, comp));
                        }
                    });
                return SNew(SHorizontalBox).spacing(6)
                    + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                    + hSlot().fill()[ edit ];
            };
            *bodyBox << vSlot().autoHeight()[
                makeStringRow("Socket Bone", anim.SocketBoneName, [](AnimatorComponent& c, const std::string& v) { c.SocketBoneName = v; })
            ];
            *bodyBox << vSlot().autoHeight()[
                makeStringRow("Anim Graph Path", anim.AnimGraphPath, [](AnimatorComponent& c, const std::string& v) { c.AnimGraphPath = v; })
            ];
            *bodyBox << vSlot().autoHeight()[
                makeStringRow("Current Anim State", anim.CurrentAnimState, [](AnimatorComponent& c, const std::string& v) { c.CurrentAnimState = v; })
            ];
            *bodyBox << vSlot().autoHeight()[
                makeStringRow("Blend Space 2D Path", anim.BlendSpace2DPath, [](AnimatorComponent& c, const std::string& v) { c.BlendSpace2DPath = v; })
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Blend Direction") ]
                + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SNumberField), scene, entID, &AnimatorComponent::BlendSpaceDirection) ]
            ];
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Blend Speed") ]
                + hSlot().fill()[ BindProperty<AnimatorComponent>(SNew(SNumberField), scene, entID, &AnimatorComponent::BlendSpaceSpeed) ]
            ];
        }

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[ bodyBox ];
    }

    void SocketAttachmentCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (!entity.HasComponent<SocketAttachmentComponent>() || !scene) return;

        auto& sa = entity.GetComponent<SocketAttachmentComponent>();
        const bool isExpert = DetailsPanel::IsExpertMode("Socket Attachment");
        auto bodyBox = SNew(SVerticalBox).spacing(6);

        // Header
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).vCenter()
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("Socket Attachment").bold().fontSize(13) ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).text(isExpert ? "Hide Expert" : "Expert").padding(6, 2)
                    .color(isExpert ? glm::vec4(0.18f, 0.36f, 0.56f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.26f, 1.0f))
                    .onClicked([editor]() {
                        DetailsPanel::ToggleExpertMode("Socket Attachment");
                        DetailsPanel::Refresh(editor);
                    })
            ]
        ];

        // Enabled toggle
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Enabled") ]
            + hSlot().autoWidth().vCenter()[
                BindProperty<SocketAttachmentComponent>(SNew(SCheckbox), scene, entID, &SocketAttachmentComponent::Enabled)
            ]
        ];

        // Target Entity Dropdown (all Animator / SkeletalMesh entities + Parent fallback)
        std::vector<std::pair<std::string, uint64_t>> targetOptions;
        targetOptions.push_back({ "(Use Parent Entity)", 0 });
        auto animView = scene->GetRegistry().view<AnimatorComponent, IDComponent>();
        for (auto te : animView) {
            if (te == entID) continue;
            uint64_t uuid = animView.get<IDComponent>(te).ID;
            std::string label = scene->GetRegistry().all_of<TagComponent>(te)
                ? scene->GetRegistry().get<TagComponent>(te).Tag
                : ("Entity " + std::to_string(uuid));
            targetOptions.push_back({ label, uuid });
        }

        auto targetCombo = SNew(SComboBox);
        int selectedTargetIdx = 0;
        for (size_t i = 0; i < targetOptions.size(); ++i) {
            targetCombo->addItem(targetOptions[i].first);
            if (targetOptions[i].second == sa.TargetEntityUUID) {
                selectedTargetIdx = static_cast<int>(i);
            }
        }
        targetCombo->selectIndex(selectedTargetIdx);
        targetCombo->onSelectionChanged([entID, editor, targetOptions](int idx, const FComboBoxItem&) {
            if (idx < 0 || static_cast<size_t>(idx) >= targetOptions.size()) return;
            if (auto s = Application::Get().GetActiveScene()) {
                if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SocketAttachmentComponent>(entID)) return;
                auto comp = s->GetRegistry().get<SocketAttachmentComponent>(entID);
                comp.TargetEntityUUID = targetOptions[static_cast<size_t>(idx)].second;
                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SocketAttachmentComponent>>(s, entID, comp));
                DetailsPanel::Refresh(editor);
            }
        });

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Target Character") ]
            + hSlot().fill()[ targetCombo ]
        ];

        // Resolve target skeleton bones for the 1-click Bone Dropdown
        std::vector<std::string> boneNames;
        entt::entity resolvedTarget = entt::null;
        if (sa.TargetEntityUUID != 0) {
            Entity found = scene->FindEntityByUUID(UUID(sa.TargetEntityUUID));
            if (found) resolvedTarget = static_cast<entt::entity>(found);
        } else if (scene->GetRegistry().all_of<RelationshipComponent>(entID)) {
            auto& rel = scene->GetRegistry().get<RelationshipComponent>(entID);
            if (rel.Parent != entt::null && scene->GetRegistry().valid(rel.Parent)) {
                resolvedTarget = rel.Parent;
            }
        }
        if (resolvedTarget != entt::null && scene->GetRegistry().all_of<AnimatorComponent>(resolvedTarget)) {
            auto& tAnim = scene->GetRegistry().get<AnimatorComponent>(resolvedTarget);
            if (tAnim.RuntimeAnimator) {
                tAnim.RuntimeAnimator->GetAllBoneNames(boneNames);
            }
        }
        if (boneNames.empty()) {
            boneNames = {
                "mixamorig:RightHand", "mixamorig:LeftHand",
                "mixamorig:RightForeArm", "mixamorig:LeftForeArm",
                "mixamorig:Head", "mixamorig:Spine2", "mixamorig:Hips",
                "RightHand", "LeftHand", "Head"
            };
        }
        std::sort(boneNames.begin(), boneNames.end());

        auto boneCombo = SNew(SComboBox);
        int selectedBoneIdx = -1;
        for (size_t i = 0; i < boneNames.size(); ++i) {
            boneCombo->addItem(boneNames[i]);
            if (boneNames[i] == sa.BoneName) selectedBoneIdx = static_cast<int>(i);
        }
        if (selectedBoneIdx < 0 && !sa.BoneName.empty()) {
            boneCombo->addItem(sa.BoneName);
            selectedBoneIdx = static_cast<int>(boneNames.size());
            boneNames.push_back(sa.BoneName);
        }
        if (selectedBoneIdx >= 0) boneCombo->selectIndex(selectedBoneIdx);
        boneCombo->onSelectionChanged([entID, boneNames](int idx, const FComboBoxItem&) {
            if (idx < 0 || static_cast<size_t>(idx) >= boneNames.size()) return;
            if (auto s = Application::Get().GetActiveScene()) {
                if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SocketAttachmentComponent>(entID)) return;
                auto comp = s->GetRegistry().get<SocketAttachmentComponent>(entID);
                comp.BoneName = boneNames[static_cast<size_t>(idx)];
                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SocketAttachmentComponent>>(s, entID, comp));
            }
        });

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Socket Bone") ]
            + hSlot().fill()[ boneCombo ]
        ];

        // Location / Rotation / Scale Offsets
        auto makeVec3Row = [&](const char* label, const glm::vec3& cur, auto setter) {
            auto makeField = [&](float val, int axis) {
                return SNew(SNumberField).value(val).onValueChanged([entID, axis, setter](float v) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SocketAttachmentComponent>(entID)) return;
                        auto& comp = s->GetRegistry().get<SocketAttachmentComponent>(entID);
                        glm::vec3 vec = setter(comp, v, axis);
                        (void)vec;
                    }
                });
            };
            return SNew(SHorizontalBox).spacing(4)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill()[ makeField(cur.x, 0) ]
                + hSlot().fill()[ makeField(cur.y, 1) ]
                + hSlot().fill()[ makeField(cur.z, 2) ];
        };

        *bodyBox << vSlot().autoHeight()[
            makeVec3Row("Location Offset", sa.LocationOffset, [](SocketAttachmentComponent& c, float v, int a) {
                c.LocationOffset[a] = v; return c.LocationOffset;
            })
        ];
        *bodyBox << vSlot().autoHeight()[
            makeVec3Row("Rotation (deg)", sa.RotationOffset, [](SocketAttachmentComponent& c, float v, int a) {
                c.RotationOffset[a] = v; return c.RotationOffset;
            })
        ];
        *bodyBox << vSlot().autoHeight()[
            makeVec3Row("Scale Offset", sa.ScaleOffset, [](SocketAttachmentComponent& c, float v, int a) {
                c.ScaleOffset[a] = v; return c.ScaleOffset;
            })
        ];

        if (isExpert) {
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Inherit Scale") ]
                + hSlot().autoWidth().vCenter()[
                    BindProperty<SocketAttachmentComponent>(SNew(SCheckbox), scene, entID, &SocketAttachmentComponent::InheritScale)
                ]
            ];
        }

        // 1-Click Reset Offset button
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("") ]
            + hSlot().autoWidth()[
                SNew(SButton).text("Reset Offset").padding(8, 3)
                    .color(glm::vec4(0.22f, 0.24f, 0.28f, 1.0f))
                    .onClicked([entID, editor]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<SocketAttachmentComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<SocketAttachmentComponent>(entID);
                            comp.LocationOffset = glm::vec3(0.0f);
                            comp.RotationOffset = glm::vec3(0.0f);
                            comp.ScaleOffset = glm::vec3(1.0f);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SocketAttachmentComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[ bodyBox ];
    }

    void VATCrowdCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (!scene || !scene->GetRegistry().valid(entID) || !scene->GetRegistry().all_of<VATCrowdComponent>(entID)) return;

        auto& vc = scene->GetRegistry().get<VATCrowdComponent>(entID);
        const bool isExpert = DetailsPanel::IsExpertMode("VAT Crowd");
        auto bodyBox = SNew(SVerticalBox).spacing(6);

        // Header + Basic/Expert toggle
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).vCenter()
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("VAT Crowd").bold().fontSize(13) ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).text(isExpert ? "Hide Expert" : "Expert").padding(6, 2)
                    .color(isExpert ? glm::vec4(0.18f, 0.36f, 0.56f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.26f, 1.0f))
                    .onClicked([editor]() {
                        DetailsPanel::ToggleExpertMode("VAT Crowd");
                        DetailsPanel::Refresh(editor);
                    })
            ]
        ];

        // Basic controls
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Enabled") ]
            + hSlot().autoWidth().vCenter()[ BindProperty<VATCrowdComponent>(SNew(SCheckbox), scene, entID, &VATCrowdComponent::Enabled) ]
        ];

        auto addIntRow = [&](const char* label, int curVal, auto setter) {
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill()[
                    SNew(SNumberField).value(static_cast<float>(curVal)).onValueChanged([entID, setter](float v) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VATCrowdComponent>(entID)) return;
                            setter(s->GetRegistry().get<VATCrowdComponent>(entID), static_cast<int>(std::lround(v)));
                        }
                    })
                ]
            ];
        };
        auto addFloatRow = [&](const char* label, float curVal, auto setter) {
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill()[
                    SNew(SNumberField).value(curVal).onValueChanged([entID, setter](float v) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VATCrowdComponent>(entID)) return;
                            setter(s->GetRegistry().get<VATCrowdComponent>(entID), v);
                        }
                    })
                ]
            ];
        };

        addIntRow("Instance Count", vc.InstanceCount, [](VATCrowdComponent& c, int v) { c.InstanceCount = std::clamp(v, 0, 20000); });
        addFloatRow("Inner Radius", vc.InnerRadius, [](VATCrowdComponent& c, float v) { c.InnerRadius = std::max(1.0f, v); });
        addIntRow("Rows", vc.Rows, [](VATCrowdComponent& c, int v) { c.Rows = std::clamp(v, 1, 100); });

        // Custom Fan Mesh slot (Smart SAssetDropTarget: drag/drop, picker, thumbnail!)
        auto meshDrop = SNew(SAssetDropTarget)
            .allowedType(AssetType::Mesh)
            .asset(vc.FanMesh)
            .editor(editor)
            .slotName("Fan Mesh")
            .onAssetChanged([entID, editor](AssetHandle newHandle, const std::string& /*path*/) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VATCrowdComponent>(entID)) {
                        auto comp = s->GetRegistry().get<VATCrowdComponent>(entID);
                        comp.FanMesh = newHandle;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VATCrowdComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                }
            });

        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Fan Mesh") ]
            + hSlot().fill()[ meshDrop ]
        ];

        // Baked .exvat asset path
        auto vatInput = SNew(SEditableText).text(vc.VATAssetPath).onTextChanged([entID](const std::string& val) {
            if (auto s = Application::Get().GetActiveScene()) {
                if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VATCrowdComponent>(entID)) {
                    s->GetRegistry().get<VATCrowdComponent>(entID).VATAssetPath = val;
                }
            }
        });
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("VAT (.exvat)") ]
            + hSlot().fill()[ vatInput ]
        ];

        if (isExpert) {
            auto animInput = SNew(SEditableText).text(vc.SourceAnimPath).onTextChanged([entID](const std::string& val) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VATCrowdComponent>(entID)) {
                        s->GetRegistry().get<VATCrowdComponent>(entID).SourceAnimPath = val;
                    }
                }
            });
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Source .exanim") ]
                + hSlot().fill()[ animInput ]
            ];
            addIntRow("Bake Frames", vc.BakeFrameCount, [](VATCrowdComponent& c, int v) { c.BakeFrameCount = std::clamp(v, 2, 120); });
            addFloatRow("Row Spacing", vc.RowSpacing, [](VATCrowdComponent& c, float v) { c.RowSpacing = std::max(0.25f, v); });
            addFloatRow("Row Height", vc.RowHeightStep, [](VATCrowdComponent& c, float v) { c.RowHeightStep = v; });
            addFloatRow("Clip Duration", vc.ClipDuration, [](VATCrowdComponent& c, float v) { c.ClipDuration = std::max(0.1f, v); });
            addFloatRow("Cheer Amp", vc.CheerAmplitude, [](VATCrowdComponent& c, float v) { c.CheerAmplitude = std::clamp(v, 0.0f, 1.5f); });
            addIntRow("Seed", vc.Seed, [](VATCrowdComponent& c, int v) { c.Seed = v; });
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Use CrowdAgents") ]
                + hSlot().autoWidth().vCenter()[ BindProperty<VATCrowdComponent>(SNew(SCheckbox), scene, entID, &VATCrowdComponent::UseSceneCrowdAgents) ]
            ];
        }

        // 1-Click Bake .exvat button
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("") ]
            + hSlot().autoWidth()[
                SNew(SButton).text("Bake .exvat from Mesh + Anim").padding(8, 4)
                    .color(glm::vec4(0.18f, 0.45f, 0.72f, 1.0f))
                    .onClicked([entID, editor]() {
                        auto s = Application::Get().GetActiveScene();
                        if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VATCrowdComponent>(entID)) return;
                        auto comp = s->GetRegistry().get<VATCrowdComponent>(entID);
                        if (comp.FanMesh == 0 || comp.SourceAnimPath.empty()) {
                            ENG_CORE_WARN("[VATCrowd] Assign both Fan Mesh (.exmesh) and Source .exanim (in Expert Settings) before baking.");
                            return;
                        }
                        Ref<Mesh> mesh = AssetManager::GetMesh(comp.FanMesh);
                        if (!mesh || !mesh->GetSkeleton()) {
                            ENG_CORE_WARN("[VATCrowd] Fan Mesh must be a rigged skeletal mesh.");
                            return;
                        }
                        Ref<AnimationClip> clip = AnimationClip::LoadFromFile(comp.SourceAnimPath, mesh->GetSkeleton());
                        if (!clip) {
                            ENG_CORE_WARN("[VATCrowd] Could not load animation clip '{}'.", comp.SourceAnimPath);
                            return;
                        }
                        const VATClipTexture baked = VATBaker::BakeFromSkeletalClip(mesh, clip, static_cast<uint32_t>(std::clamp(comp.BakeFrameCount, 2, 120)));
                        if (!baked.IsValid()) {
                            ENG_CORE_WARN("[VATCrowd] Bake failed.");
                            return;
                        }
                        const std::string outPath = std::filesystem::path(comp.SourceAnimPath).replace_extension(".exvat").string();
                        if (VATBaker::SaveExvat(outPath, baked)) {
                            comp.VATAssetPath = outPath;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VATCrowdComponent>>(s, entID, comp));
                            ENG_CORE_INFO("[VATCrowd] Baked {} verts x {} frames -> '{}'", baked.VertexCount, baked.FrameCount, outPath);
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[ bodyBox ];
    }

    void RibbonTrailCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (!scene || !scene->GetRegistry().valid(entID) || !scene->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;

        auto& tc = scene->GetRegistry().get<RibbonTrailComponent>(entID);
        const bool isExpert = DetailsPanel::IsExpertMode("Ribbon Trail");
        auto bodyBox = SNew(SVerticalBox).spacing(6);

        // Header + Basic/Expert toggle
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).vCenter()
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("Ribbon Trail").bold().fontSize(13) ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).text(isExpert ? "Hide Expert" : "Expert").padding(6, 2)
                    .color(isExpert ? glm::vec4(0.18f, 0.36f, 0.56f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.26f, 1.0f))
                    .onClicked([editor]() {
                        DetailsPanel::ToggleExpertMode("Ribbon Trail");
                        DetailsPanel::Refresh(editor);
                    })
            ]
        ];

        // Enabled + Emitting + Preview Swing toggle
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(8)
            + hSlot().autoWidth().vCenter()[ SNew(SLabel).text("Enabled") ]
            + hSlot().autoWidth().vCenter()[ BindProperty<RibbonTrailComponent>(SNew(SCheckbox), scene, entID, &RibbonTrailComponent::Enabled) ]
            + hSlot().autoWidth().vCenter().p(12, 0, 0, 0)[ SNew(SLabel).text("Emitting") ]
            + hSlot().autoWidth().vCenter()[ BindProperty<RibbonTrailComponent>(SNew(SCheckbox), scene, entID, &RibbonTrailComponent::Emitting) ]
            + hSlot().fill().vCenter().p(8, 0, 0, 0)[
                SNew(SButton).text(tc.PreviewSwing ? "Stop Preview" : "Preview Swing").padding(6, 2)
                    .color(tc.PreviewSwing ? glm::vec4(0.75f, 0.28f, 0.22f, 1.0f) : glm::vec4(0.18f, 0.45f, 0.72f, 1.0f))
                    .onClicked([entID, editor]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            auto& c = s->GetRegistry().get<RibbonTrailComponent>(entID);
                            c.PreviewSwing = !c.PreviewSwing;
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        // Optional Bone Socket Tracking (e.g. mixamorig:RightHand) + 1-click helper
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(4)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Socket Bone") ]
            + hSlot().fill()[
                SNew(SEditableText).text(tc.SocketBoneName).placeholder("mixamorig:RightHand")
                    .onTextCommitted([entID, editor](const std::string& bone) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<RibbonTrailComponent>(entID);
                            comp.SocketBoneName = bone;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RibbonTrailComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).text("RightHand").padding(5, 2)
                    .color(glm::vec4(0.20f, 0.24f, 0.30f, 1.0f))
                    .onClicked([entID, editor]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<RibbonTrailComponent>(entID);
                            comp.SocketBoneName = "mixamorig:RightHand";
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RibbonTrailComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        // 1-Click Rigmatik Style Preset Pills
        static const char* kPresetNames[6] = { "Sword", "Fire", "Frost", "Neon", "Arcane", "Blood" };
        auto presetRow = SNew(SHorizontalBox).spacing(4);
        for (int p = 0; p < 6; ++p) {
            const bool active = (tc.Preset == p);
            *presetRow << hSlot().fill()[
                SNew(SButton).text(kPresetNames[p]).padding(4, 3)
                    .color(active ? glm::vec4(0.22f, 0.48f, 0.78f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
                    .onClicked([entID, editor, p]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<RibbonTrailComponent>(entID);
                            comp.Preset = p;
                            comp.RigmatikJsonPath.clear();
                            comp.LastAppliedJsonPath.clear();
                            const auto st = RibbonTrailBuilder::GetPresetStyle(static_cast<RibbonTrailPreset>(p));
                            comp.BaseColor = st.BaseColor; comp.MidColor = st.MidColor; comp.TipColor = st.TipColor;
                            comp.Layers = st.Layers; comp.Reach = st.Reach; comp.Width = st.Width;
                            comp.Streak = st.Streak; comp.RimGlow = st.RimGlow; comp.NoiseScale = st.NoiseScale;
                            comp.FlowSpeed = st.FlowSpeed; comp.Erosion = st.Erosion; comp.Intensity = st.Intensity;
                            comp.Lifetime = st.Lifetime;
                            comp.LastAppliedPreset = p;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RibbonTrailComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ];
        }
        *bodyBox << vSlot().autoHeight()[ presetRow ];

        auto addFloatRow = [&](const char* label, float curVal, float minVal, float maxVal, auto setter) {
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill()[
                    SNew(SNumberField).value(curVal).min(minVal).max(maxVal).onValueChanged([entID, setter](float v) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            setter(s->GetRegistry().get<RibbonTrailComponent>(entID), v);
                        }
                    })
                ]
            ];
        };

        auto addColorRow = [&](const char* label, const glm::vec3& curCol, auto getter, auto setter) {
            auto colorSwatch = SNew(SButton)
                .padding(0)
                [ SNew(SBox).heightOverride(18)[ SNew(SBorder).backgroundColor(glm::vec4(curCol, 1.0f)).cornerRadius(3).padding(0) ] ]
                .onClicked([entID, editor, getter, setter]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                    const glm::vec3 startCol = getter(s->GetRegistry().get<RibbonTrailComponent>(entID));
                    auto picker = SNew(SColorPicker).color(glm::vec4(startCol, 1.0f)).onColorChanged([entID, setter](const glm::vec4& c) {
                        if (auto sc = Application::Get().GetActiveScene()) {
                            if (!sc->GetRegistry().valid(entID) || !sc->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            setter(sc->GetRegistry().get<RibbonTrailComponent>(entID), glm::vec3(c));
                        }
                    });
                    auto popup = SNew(SPopup)[ picker ];
                    auto mp = UIApplication::get().getInputRouter()->getLastMousePosition();
                    popup->show(mp);
                    PopupManager::get().addPopup(popup).anchorPoint(mp).orientation(EPopupOrientation::Below).autoFlip(true);
                });
            *bodyBox << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text(label) ]
                + hSlot().fill().vCenter()[ colorSwatch ]
            ];
        };

        // Live Color Ramp Pickers (Base -> Mid -> Tip) so users can craft unique signature trails!
        addColorRow("Base Color", tc.BaseColor,
            [](const RibbonTrailComponent& c) { return c.BaseColor; },
            [](RibbonTrailComponent& c, const glm::vec3& v) { c.BaseColor = v; });
        addColorRow("Mid Color", tc.MidColor,
            [](const RibbonTrailComponent& c) { return c.MidColor; },
            [](RibbonTrailComponent& c, const glm::vec3& v) { c.MidColor = v; });
        addColorRow("Tip Color", tc.TipColor,
            [](const RibbonTrailComponent& c) { return c.TipColor; },
            [](RibbonTrailComponent& c, const glm::vec3& v) { c.TipColor = v; });

        addFloatRow("Lifetime", tc.Lifetime, 0.05f, 3.0f, [](RibbonTrailComponent& c, float v) { c.Lifetime = std::clamp(v, 0.05f, 3.0f); });
        addFloatRow("Glow (HDR)", tc.Intensity, 0.0f, 8.0f, [](RibbonTrailComponent& c, float v) { c.Intensity = std::clamp(v, 0.0f, 8.0f); });
        addFloatRow("Width", tc.Width, 0.05f, 3.0f, [](RibbonTrailComponent& c, float v) { c.Width = std::clamp(v, 0.05f, 3.0f); });
        addFloatRow("Reach", tc.Reach, 0.1f, 4.0f, [](RibbonTrailComponent& c, float v) { c.Reach = std::clamp(v, 0.1f, 4.0f); });

        // Blade Length / Tip Offset (X / Y / Z)
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(4)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Tip Offset") ]
            + hSlot().fill()[ SNew(SNumberField).value(tc.TipOffset.x).onValueChanged([entID](float v) {
                if (auto s = Application::Get().GetActiveScene(); s && s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RibbonTrailComponent>(entID))
                    s->GetRegistry().get<RibbonTrailComponent>(entID).TipOffset.x = v;
            }) ]
            + hSlot().fill()[ SNew(SNumberField).value(tc.TipOffset.y).onValueChanged([entID](float v) {
                if (auto s = Application::Get().GetActiveScene(); s && s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RibbonTrailComponent>(entID))
                    s->GetRegistry().get<RibbonTrailComponent>(entID).TipOffset.y = v;
            }) ]
            + hSlot().fill()[ SNew(SNumberField).value(tc.TipOffset.z).onValueChanged([entID](float v) {
                if (auto s = Application::Get().GetActiveScene(); s && s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RibbonTrailComponent>(entID))
                    s->GetRegistry().get<RibbonTrailComponent>(entID).TipOffset.z = v;
            }) ]
        ];

        // Rigmatik JSON Load + Save custom preset row
        *bodyBox << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(4)
            + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Preset JSON") ]
            + hSlot().fill()[
                SNew(SEditableText).text(tc.RigmatikJsonPath).placeholder("Content/VFX/my_slash.json")
                    .onTextCommitted([entID, editor](const std::string& path) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (!s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                            auto comp = s->GetRegistry().get<RibbonTrailComponent>(entID);
                            comp.RigmatikJsonPath = path;
                            RibbonTrailStyle st = RibbonTrailBuilder::GetPresetStyle(static_cast<RibbonTrailPreset>(std::clamp(comp.Preset, 0, 5)));
                            if (!path.empty() && RibbonTrailBuilder::LoadRigmatikTrailJson(path, st)) {
                                comp.BaseColor = st.BaseColor; comp.MidColor = st.MidColor; comp.TipColor = st.TipColor;
                                comp.Layers = st.Layers; comp.Reach = st.Reach; comp.Width = st.Width;
                                comp.Streak = st.Streak; comp.RimGlow = st.RimGlow; comp.NoiseScale = st.NoiseScale;
                                comp.FlowSpeed = st.FlowSpeed; comp.Erosion = st.Erosion; comp.Intensity = st.Intensity;
                                comp.Lifetime = st.Lifetime;
                                comp.LastAppliedJsonPath = path;
                                ENG_CORE_INFO("[RibbonTrail] Loaded Rigmatik preset '{}'", path);
                            }
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RibbonTrailComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton).text("Save").padding(6, 2)
                    .color(glm::vec4(0.18f, 0.45f, 0.32f, 1.0f))
                    .onClicked([entID, editor]() {
                        auto s = Application::Get().GetActiveScene();
                        if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RibbonTrailComponent>(entID)) return;
                        auto& c = s->GetRegistry().get<RibbonTrailComponent>(entID);
                        std::string outPath = c.RigmatikJsonPath.empty() ? "Content/VFX/custom_ribbon.json" : c.RigmatikJsonPath;
                        auto toHex = [](const glm::vec3& col) {
                            auto b = [](float v) { return static_cast<int>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
                            char buf[8];
                            snprintf(buf, sizeof(buf), "#%02X%02X%02X", b(col.r), b(col.g), b(col.b));
                            return std::string(buf);
                        };
                        std::string resolved = VFS::Resolve(outPath);
                        if (resolved.empty()) resolved = outPath;
                        std::filesystem::path p(resolved);
                        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
                        nlohmann::json j;
                        j["format"] = "animforge.effect.export";
                        j["version"] = 1;
                        j["effect"]["fps"] = 30;
                        j["effect"]["layers"] = nlohmann::json::array({{
                            { "type", "trail" },
                            { "params", {{ "look", {
                                { "color", toHex(c.BaseColor) }, { "mid", toHex(c.MidColor) }, { "tip", toHex(c.TipColor) },
                                { "layers", c.Layers }, { "reach", c.Reach }, { "width", c.Width },
                                { "streak", c.Streak }, { "rim", c.RimGlow }, { "noise", c.NoiseScale },
                                { "flow", c.FlowSpeed }, { "erosion", c.Erosion }, { "intensity", c.Intensity },
                                { "length", c.Lifetime * 30.0f }
                            }}}}
                        }});
                        std::ofstream out(p);
                        if (out.is_open()) {
                            out << j.dump(2);
                            c.RigmatikJsonPath = outPath;
                            c.LastAppliedJsonPath = outPath;
                            ENG_CORE_INFO("[RibbonTrail] Saved custom preset -> '{}'", p.string());
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        if (isExpert) {
            // Layers selector (1 / 2 / 3)
            auto layerRow = SNew(SHorizontalBox).spacing(4);
            *layerRow << hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Layers") ];
            for (int l = 1; l <= 3; ++l) {
                const bool active = (tc.Layers == l);
                *layerRow << hSlot().fill()[
                    SNew(SButton).text(std::to_string(l)).padding(4, 2)
                        .color(active ? glm::vec4(0.22f, 0.48f, 0.78f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
                        .onClicked([entID, editor, l]() {
                            if (auto s = Application::Get().GetActiveScene(); s && s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RibbonTrailComponent>(entID)) {
                                s->GetRegistry().get<RibbonTrailComponent>(entID).Layers = l;
                                DetailsPanel::Refresh(editor);
                            }
                        })
                ];
            }
            *bodyBox << vSlot().autoHeight()[ layerRow ];

            addFloatRow("Streak", tc.Streak, 0.0f, 1.0f, [](RibbonTrailComponent& c, float v) { c.Streak = std::clamp(v, 0.0f, 1.0f); });
            addFloatRow("Flow Speed", tc.FlowSpeed, 0.0f, 10.0f, [](RibbonTrailComponent& c, float v) { c.FlowSpeed = std::clamp(v, 0.0f, 10.0f); });
            addFloatRow("Erosion", tc.Erosion, 0.0f, 2.0f, [](RibbonTrailComponent& c, float v) { c.Erosion = std::clamp(v, 0.0f, 2.0f); });
            addFloatRow("Rim Glow", tc.RimGlow, 0.0f, 3.0f, [](RibbonTrailComponent& c, float v) { c.RimGlow = std::clamp(v, 0.0f, 3.0f); });
            addFloatRow("Noise Scale", tc.NoiseScale, 0.1f, 5.0f, [](RibbonTrailComponent& c, float v) { c.NoiseScale = std::clamp(v, 0.1f, 5.0f); });
            addFloatRow("Ground Clip Y", tc.GroundClipY, -100000.0f, 10000.0f, [](RibbonTrailComponent& c, float v) { c.GroundClipY = v; });
        }

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[ bodyBox ];
    }

    void SpriteRendererCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<SpriteRendererComponent>()) {
                    auto& src = entity.GetComponent<SpriteRendererComponent>();
                    auto colorBtn = SNew(Engivix::UI::SButton)[SNew(Engivix::UI::SBox).widthOverride(40).heightOverride(20)[SNew(Engivix::UI::SBorder).backgroundColor(src.Color).padding(0)]]
                        .onClicked([entID, editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto picker = SNew(Engivix::UI::SColorPicker).color(scene->GetRegistry().get<SpriteRendererComponent>(entID).Color).onColorChanged([entID, editor](const glm::vec4& color) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto srcComp = scene->GetRegistry().get<SpriteRendererComponent>(entID);
                                        srcComp.Color = color;
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SpriteRendererComponent>>(scene, entID, srcComp));
                                        DetailsPanel::Refresh(editor);
                                    }
                                });
                                auto popup = SNew(Engivix::UI::SPopup)[picker];
                                popup->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition());
                                Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
                            }
                        });
                    std::string textureLabel = src.Texture ? VFS::ToVirtualPath(AssetManager::GetPath(src.Texture)) : "None (Drag Texture Here)";
                    auto textureDropTarget = SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(4).cornerRadius(2)
                        | [entID, editor](Engivix::UI::SBorder& border) {
                            border.onDrop([entID, editor](const Engivix::UI::FDragDropEvent& e) {
                                if (e.operation && e.operation->getTag() == "Asset") {
                                    std::string path = e.operation->getPayload<std::string>();
                                    if (path.ends_with(".png") || path.ends_with(".jpg")) {
                                        if (auto scene = Application::Get().GetActiveScene()) {
                                            auto srcComp = scene->GetRegistry().get<SpriteRendererComponent>(entID);
                                            srcComp.Texture = AssetManager::ImportAsset(path);
                                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SpriteRendererComponent>>(scene, entID, srcComp));
                                            DetailsPanel::Refresh(editor);
                                            return true;
                                        }
                                    }
                                }
                                return false;
                            });
                        };
                    textureDropTarget->setContent(SNew(STextBlock).text(textureLabel).fontSize(12).color(editor::EditorColors::TextSecondary));
                    auto textureContent = SNew(Engivix::UI::SHorizontalBox).spacing(4) + Engivix::UI::hSlot().fill()[textureDropTarget];
                    if (src.Texture) {
                        *textureContent << SNew(Engivix::UI::SButton).text("X").padding(8, 4).onClicked([entID, editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto srcComp = scene->GetRegistry().get<SpriteRendererComponent>(entID);
                                srcComp.Texture = 0;
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<SpriteRendererComponent>>(scene, entID, srcComp));
                                DetailsPanel::Refresh(editor);
                            }
                        }).autoWidth();
                    }
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Sprite Renderer").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Color") ] + hSlot().fill()[colorBtn] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Texture") ] + hSlot().fill()[textureContent] ]
                        ]
                    ;
                }
    }

    void DirectionalLightCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto scene = Application::Get().GetActiveScene();
        if (entity.HasComponent<DirectionalLightComponent>() && scene) {
            auto& light = entity.GetComponent<DirectionalLightComponent>();
            bool isExpert = DetailsPanel::IsExpertMode("Directional Light");

            auto colorBlock = SNew(SColorBlock)
                .color(glm::vec4(light.Color, 1.0f))
                .size(54.0f, 20.0f)
                .cornerRadius(3.0f)
                .onClicked([entID, editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto picker = SNew(SColorPicker).color(glm::vec4(scene->GetRegistry().get<DirectionalLightComponent>(entID).Color, 1.0f)).onColorChanged([entID, editor](const glm::vec4& color) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<DirectionalLightComponent>(entID);
                                comp.Color = glm::vec3(color);
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<DirectionalLightComponent>>(scene, entID, comp));
                                DetailsPanel::Refresh(editor);
                            }
                        });
                        auto popup = SNew(SPopup)[picker];
                        popup->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition());
                        Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()).orientation(EPopupOrientation::Below).autoFlip(true);
                    }
                });

            auto container = SNew(SVerticalBox).spacing(8);

            // Header row with Expert Toggle
            auto headerRow = SNew(SHorizontalBox).vCenter()
                + hSlot().fill().vCenter()[ SNew(STextBlock).text("Directional Light").bold().fontSize(13) ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                        .padding(6, 2)
                        .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                        .onClicked([editor, isExpert]() {
                            DetailsPanel::SetExpertMode("Directional Light", !isExpert);
                            DetailsPanel::Refresh(editor);
                        })
                ];
            *container << vSlot().autoHeight()[ headerRow ];

            // Simple Controls
            *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Color") ] + hSlot().autoWidth().vCenter()[colorBlock] ];
            *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Intensity") ] + hSlot().fill()[
                BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::Intensity)
            ]];
            *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Light Shafts") ] + hSlot().fill()[
                BindProperty<DirectionalLightComponent>(SNew(SCheckbox), scene, entID, &DirectionalLightComponent::CastLightShafts)
            ]];

            // Expert Settings (Hidden unless Expert Mode is toggled on)
            if (isExpert) {
                *container << vSlot().autoHeight().padding(0, 4, 0, 2)[
                    SNew(STextBlock).text("CSM & Physical Parameters").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];

                // Cascade Split Lambda (0.0=uniform, 1.0=logarithmic)
                auto lambdaBox = SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[ SNew(SLabel).text("CascadeSplitLambda") ]
                    + hSlot().fill()[
                        SNew(SSlider).min(0.0f).max(1.0f).value(light.CascadeSplitLambda)
                        .onChanged([entID, scene](float v) {
                            if (scene && scene->GetRegistry().valid(entID)) {
                                auto comp = scene->GetRegistry().get<DirectionalLightComponent>(entID);
                                comp.CascadeSplitLambda = v;
                                scene->GetRegistry().replace<DirectionalLightComponent>(entID, comp);
                            }
                        })
                    ];
                *container << vSlot().autoHeight()[ lambdaBox ];

                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Specular Scale") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::SpecularScale)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Density") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftDensity)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Weight") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftWeight)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Decay") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftDecay)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Shaft Exposure") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::LightShaftExposure)
                ]];
                *container << vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(140).vCenter()[ SNew(SLabel).text("Fog Scattering") ] + hSlot().fill()[
                    BindProperty<DirectionalLightComponent>(SNew(SNumberField), scene, entID, &DirectionalLightComponent::VolumetricFogScattering)
                ]];
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [ container ];
        }
    }

    void PointLightCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<PointLightComponent>()) {
                    auto& light = entity.GetComponent<PointLightComponent>();
                    auto colorBlock = SNew(SColorBlock)
                        .color(glm::vec4(light.Color, 1.0f))
                        .size(54.0f, 20.0f)
                        .cornerRadius(3.0f)
                        .onClicked([entID, editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto picker = SNew(SColorPicker).color(glm::vec4(scene->GetRegistry().get<PointLightComponent>(entID).Color, 1.0f)).onColorChanged([entID, editor](const glm::vec4& color) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<PointLightComponent>(entID);
                                        comp.Color = glm::vec3(color);
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PointLightComponent>>(scene, entID, comp));
                                        DetailsPanel::Refresh(editor);
                                    }
                                });
                                auto popup = SNew(SPopup)[picker];
                                popup->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition());
                                Engivix::UI::PopupManager::get().addPopup(popup).anchorPoint(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()).orientation(EPopupOrientation::Below).autoFlip(true);
                            }
                        });
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Point Light").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Color") ] + hSlot().autoWidth().vCenter()[colorBlock] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Intensity") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &PointLightComponent::Intensity)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Radius") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &PointLightComponent::Radius)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Falloff") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &PointLightComponent::Falloff)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(100).vCenter()[ SNew(SLabel).text("Cast Shadows") ] + hSlot().fill()[
                                BindProperty<PointLightComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &PointLightComponent::CastShadows)
                            ]]
                        ]
                    ;
                }
    }

    void CameraCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto s = Application::Get().GetActiveScene();
        if (entity.HasComponent<CameraComponent>() && s) {
                    auto& cc = entity.GetComponent<CameraComponent>();
                    auto projTypeCombo = SNew(SComboBox);
                    projTypeCombo->addItem("Orthographic"); projTypeCombo->addItem("Perspective");
                    projTypeCombo->selectIndex((int)cc.ProjectionType);
                    projTypeCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<CameraComponent>(entID);
                            comp.ProjectionType = (CameraProjectionType)index;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<CameraComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });
                    auto cameraFields = SNew(SVerticalBox).spacing(8);
                    
                    constexpr float CameraLabelWidth = 105.0f;

                    *cameraFields
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Projection")]
                            + hSlot().fill()[projTypeCombo]
                        ];

                    if (cc.ProjectionType == CameraProjectionType::Orthographic) {
                        *cameraFields << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Size")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, &CameraComponent::OrthoSize)]
                        ];
                    } else {
                        *cameraFields << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("FOV")]
                            + hSlot().fill()[BindPropertyDegrees<CameraComponent>(SNew(SNumberField), s, entID, &CameraComponent::PerspFOV)]
                        ];
                    }
                    
                    float CameraComponent::* nearMember = (cc.ProjectionType == CameraProjectionType::Orthographic) ? &CameraComponent::OrthoNear : &CameraComponent::PerspNear;
                    float CameraComponent::* farMember = (cc.ProjectionType == CameraProjectionType::Orthographic) ? &CameraComponent::OrthoFar : &CameraComponent::PerspFar;

                    *cameraFields
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Near")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, nearMember)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Far")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, farMember)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Primary")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::Primary)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Auto Aspect")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::AutoAspectRatio)]
                        ];

                    auto filmbackCombo = SNew(SComboBox);
                    filmbackCombo->addItem("16:9 Standard");
                    filmbackCombo->addItem("2.39:1 Cinemascope");
                    filmbackCombo->addItem("4:3 Classic Academy");
                    filmbackCombo->addItem("1:1 Square");
                    filmbackCombo->addItem("9:16 Vertical");
                    filmbackCombo->selectIndex((int)cc.FilmbackPreset);
                    filmbackCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<CameraComponent>(entID);
                            comp.FilmbackPreset = (uint32_t)index;
                            comp.AspectRatio = comp.GetFilmbackAspectRatio();
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<CameraComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    });

                    *cameraFields
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Filmback")]
                            + hSlot().fill()[filmbackCombo]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Safe Frames")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::ShowSafeFrames)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Focus Plane")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::DrawDebugFocusPlane)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Focus Dist")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SNumberField), s, entID, &CameraComponent::FocusDistance)]
                        ]
                        << vSlot().autoHeight()[
                            SNew(SHorizontalBox)
                            + hSlot().basis(CameraLabelWidth).vCenter()[SNew(SLabel).text("Preview PiP")]
                            + hSlot().fill()[BindProperty<CameraComponent>(SNew(SCheckbox), s, entID, &CameraComponent::ShowMiniPreview)]
                        ];

                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Camera").bold().fontSize(13) ]
                            + vSlot().autoHeight()[cameraFields]
                        ]
                    ;
                }
    }

    void SkySphereCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto s = Application::Get().GetActiveScene();
        if (entity.HasComponent<SkySphereComponent>() && s) {
            auto& sky = entity.GetComponent<SkySphereComponent>();
            bool isExpert = DetailsPanel::IsExpertMode("Sky Sphere");

            auto container = SNew(SVerticalBox).spacing(8);

            // 1. Header row with Expert Toggle
            auto headerRow = SNew(SHorizontalBox).vCenter()
                + hSlot().fill().vCenter()[ SNew(STextBlock).text("Sky Atmosphere").bold().fontSize(13) ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                        .padding(6, 2)
                        .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                        .onClicked([editor, isExpert]() {
                            DetailsPanel::SetExpertMode("Sky Sphere", !isExpert);
                            DetailsPanel::Refresh(editor);
                        })
                ];
            *container << vSlot().autoHeight()[ headerRow ];

            // 2. Ready Environment Presets Dropdown
            auto presetCombo = SNew(SComboBox);
            presetCombo->addItem("Select Preset...");
            presetCombo->addItem("Sunny AAA Day");
            presetCombo->addItem("Cyberpunk Night");
            presetCombo->addItem("Golden Hour Sunset");
            presetCombo->addItem("Horror Fog");
            presetCombo->selectIndex(0);
            presetCombo->onSelectionChanged([editor, s](int idx, const FComboBoxItem& item) {
                if (idx > 0) {
                    EnvironmentAtmosphereManager::ApplyNamedPreset(s, item.label);
                    DetailsPanel::Refresh(editor);
                    editor->ShowNotification("Applied Environment Preset: " + item.label, 1);
                }
            });

            auto presetRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Environment Preset") ]
                + hSlot().fill().vCenter()[ presetCombo ];
            *container << vSlot().autoHeight()[ presetRow ];

            // 3. 4 Simple Environment Sliders
            *container << vSlot().autoHeight().padding(0, 4, 0, 2)[
                SNew(STextBlock).text("Quick Environment Controls").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ];

            // Slider 1: Sun Pitch / Time of Day (-90 to +90 degrees)
            float initialPitch = -45.0f;
            float initialYaw = 35.0f;
            entt::entity primarySun = EnvironmentAtmosphereManager::FindPrimarySun(s);
            if (primarySun != entt::null && s->GetRegistry().valid(primarySun) && s->GetRegistry().all_of<TransformComponent>(primarySun)) {
                glm::vec3 rot = s->GetRegistry().get<TransformComponent>(primarySun).Rotation;
                initialPitch = glm::degrees(rot.x);
                initialYaw = glm::degrees(rot.y);
            }

            auto sunPitchSlider = SNew(SSlider).min(-90.0f).max(90.0f).value(initialPitch)
                .onChanged([s, initialYaw](float pitch) {
                    EnvironmentAtmosphereManager::SetSunAngles(s, pitch, initialYaw);
                });
            auto sunPitchRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Time of Day (Sun Pitch)") ]
                + hSlot().fill().vCenter()[ sunPitchSlider ];
            *container << vSlot().autoHeight()[ sunPitchRow ];

            // Slider 2: Sun Brightness / Intensity (0.0 to 50.0)
            auto sunIntensitySlider = SNew(SSlider).min(0.0f).max(50.0f).value(sky.SunIntensity)
                .onChanged([s, entID](float val) {
                    if (s && s->GetRegistry().valid(entID)) {
                        auto& sc = s->GetRegistry().get<SkySphereComponent>(entID);
                        sc.SunIntensity = val;
                        Renderer3D::SetEnvironment(sc);

                        // Also scale primary directional light
                        entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(s);
                        if (sun != entt::null && s->GetRegistry().valid(sun) && s->GetRegistry().all_of<DirectionalLightComponent>(sun)) {
                            s->GetRegistry().get<DirectionalLightComponent>(sun).Intensity = std::max(0.05f, val / 16.0f);
                        }
                    }
                });
            auto sunIntensityRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Sun Brightness") ]
                + hSlot().fill().vCenter()[ sunIntensitySlider ];
            *container << vSlot().autoHeight()[ sunIntensityRow ];

            // Slider 3: Atmosphere / Fog Density (0.0 to 2.0 mapped to Mie)
            float curHaze = std::clamp((sky.MieScattering * 1e6f - 10.0f) / 100.0f, 0.0f, 2.0f);
            auto fogDensitySlider = SNew(SSlider).min(0.0f).max(2.0f).value(curHaze)
                .onChanged([s, entID](float val) {
                    if (s && s->GetRegistry().valid(entID)) {
                        auto& sc = s->GetRegistry().get<SkySphereComponent>(entID);
                        sc.MieScattering = (val * 100.0f + 10.0f) * 1e-6f;
                        Renderer3D::SetEnvironment(sc);
                    }
                });
            auto fogDensityRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Fog / Haze Density") ]
                + hSlot().fill().vCenter()[ fogDensitySlider ];
            *container << vSlot().autoHeight()[ fogDensityRow ];

            // Slider 4: Cloud Density / Coverage (0.0 to 1.0)
            auto cloudsDensitySlider = SNew(SSlider).min(0.0f).max(1.0f).value(sky.CloudsDensity)
                .onChanged([s, entID](float val) {
                    if (s && s->GetRegistry().valid(entID)) {
                        auto& sc = s->GetRegistry().get<SkySphereComponent>(entID);
                        sc.CloudsDensity = val;
                        Renderer3D::SetEnvironment(sc);
                    }
                });
            auto cloudsDensityRow = SNew(SHorizontalBox).vCenter()
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Cloud Coverage") ]
                + hSlot().fill().vCenter()[ cloudsDensitySlider ];
            *container << vSlot().autoHeight()[ cloudsDensityRow ];

            // 4. Profile Sharing Buttons (Save / Load PostProcessProfile.json)
            auto profileBox = SNew(SHorizontalBox).spacing(8).vCenter()
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Save Preset / Profile").padding(6, 4).color(glm::vec4(0.18f, 0.38f, 0.60f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::SavePostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                editor->ShowNotification("Saved Profile to Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("Failed to save profile", 2);
                            }
                        })
                ]
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Load Profile").padding(6, 4).color(glm::vec4(0.24f, 0.50f, 0.35f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::LoadPostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                DetailsPanel::Refresh(editor);
                                editor->ShowNotification("Loaded Profile from Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("No profile found at Saved/PostProcessProfile.json", 2);
                            }
                        })
                ];
            *container << vSlot().autoHeight().padding(0, 4)[ profileBox ];

            // 5. Expert Settings (reveals all precise physical atmospheric parameters)
            if (isExpert) {
                *container << vSlot().autoHeight().padding(0, 6, 0, 2)[
                    SNew(STextBlock).text("Precise Physical Atmosphere").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];

                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Rayleigh Scatter")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::RayleighScattering)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Rayleigh Height")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::RayleighScaleHeight)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Mie Scattering")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::MieScattering)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Mie Height")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::MieScaleHeight)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Mie Directional G")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::MieDirectionalG)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Planet Radius")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::PlanetRadius)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Atmosphere Radius")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::AtmosphereRadius)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Sky Tint")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::SkyTint)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Horizon Tint")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::HorizonTint)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Clouds Height")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::CloudsHeight)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Clouds Speed")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SNumberField), s, entID, &SkySphereComponent::CloudsSpeed)]
                ];
                *container << vSlot().autoHeight()[ 
                    SNew(SHorizontalBox) + hSlot().basis(130).vCenter()[SNew(SLabel).text("Clouds Color")]
                    + hSlot().fill()[BindProperty<SkySphereComponent>(SNew(SVectorInput), s, entID, &SkySphereComponent::CloudsColor)]
                ];
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [ container ];
        }
    }

    void PostProcessVolumeCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        auto s = Application::Get().GetActiveScene();
        if (entity.HasComponent<PostProcessVolumeComponent>() && s) {
            auto& pp = entity.GetComponent<PostProcessVolumeComponent>();
            bool isExpert = DetailsPanel::IsExpertMode("Post Process Volume");
            auto container = SNew(SVerticalBox).spacing(8);

            // 1. Header row with Expert Toggle
            auto headerRow = SNew(SHorizontalBox).vCenter()
                + hSlot().fill().vCenter()[ SNew(STextBlock).text("PostProcess Volume").bold().fontSize(13) ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton)
                        .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                        .padding(6, 2)
                        .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
                        .onClicked([editor, isExpert]() {
                            DetailsPanel::SetExpertMode("Post Process Volume", !isExpert);
                            DetailsPanel::Refresh(editor);
                        })
                ];
            *container << vSlot().autoHeight()[ headerRow ];

            // Volume Settings
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::Enabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Infinite Extent (Unbound)")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::Unbound)]
            ];

            // 2. Profile Sharing Buttons (Save / Load PostProcessProfile.json)
            auto profileBox = SNew(SHorizontalBox).spacing(8).vCenter()
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Save Preset / Profile").padding(6, 4).color(glm::vec4(0.18f, 0.38f, 0.60f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::SavePostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                editor->ShowNotification("Saved Profile to Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("Failed to save profile", 2);
                            }
                        })
                ]
                + hSlot().fill().vCenter()[
                    SNew(SButton).text("Load Profile").padding(6, 4).color(glm::vec4(0.24f, 0.50f, 0.35f, 1.0f))
                        .onClicked([editor, s]() {
                            if (EnvironmentAtmosphereManager::LoadPostProcessProfile(s, "Saved/PostProcessProfile.json")) {
                                DetailsPanel::Refresh(editor);
                                editor->ShowNotification("Loaded Profile from Saved/PostProcessProfile.json", 1);
                            } else {
                                editor->ShowNotification("No profile found at Saved/PostProcessProfile.json", 2);
                            }
                        })
                ];
            *container << vSlot().autoHeight().padding(0, 4)[ profileBox ];

            // 3. Simple Controls (Bloom, SSAO, SSR, Exposure)
            *container << vSlot().autoHeight().padding(0, 6, 0, 2)[
                SNew(STextBlock).text("Effects (Quick Controls)").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ];

            // Bloom
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Bloom Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::BloomEnabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Bloom Intensity")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::BloomIntensity)]
            ];

            // SSAO
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSAO Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::SSAOEnabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSAO Intensity")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSAOIntensity)]
            ];

            // SSR
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Enabled")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SCheckbox), s, entID, &PostProcessVolumeComponent::SSREnabled)]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Intensity")]
                + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSRIntensity)]
            ];

            // Exposure
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Auto Exposure")]
                + hSlot().fill()[
                    SNew(SCheckbox).isChecked(pp.AutoExposure.Enabled).onChanged([entID](bool checked) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                            comp.AutoExposure.Enabled = checked;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PostProcessVolumeComponent>>(scene, entID, comp));
                        }
                    })
                ]
            ];
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox)
                + hSlot().basis(140).vCenter()[SNew(SLabel).text("Exposure Compensation")]
                + hSlot().fill()[
                    SNew(SNumberField).value(pp.AutoExposure.ExposureCompensation).onValueChanged([entID](float val) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                            comp.AutoExposure.ExposureCompensation = val;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PostProcessVolumeComponent>>(scene, entID, comp));
                        }
                    })
                ]
            ];

            // 4. Expert Settings (reveals all precise physical & mathematical parameters)
            if (isExpert) {
                *container << vSlot().autoHeight().padding(0, 8, 0, 2)[
                    SNew(STextBlock).text("Expert PostProcess Parameters").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];

                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Priority")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::Priority)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Blend Weight")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::BlendWeight)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Bloom Threshold")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::BloomThreshold)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSAO Radius")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSAORadius)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Max Roughness")]
                    + hSlot().fill()[BindProperty<PostProcessVolumeComponent>(SNew(SNumberField), s, entID, &PostProcessVolumeComponent::SSRMaxRoughness)]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("SSR Steps")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(static_cast<float>(pp.SSRSteps))
                        .min(1.0f).max(128.0f)
                        .onValueChanged([entID, s](float val) {
                            if (s && s->GetRegistry().valid(entID)) {
                                auto comp = s->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.SSRSteps = static_cast<int>(std::round(val));
                                s->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];

                // Auto Exposure Expert Bounds (HistogramLogMin, HistogramLogMax, MinEV100, MaxEV100, Speeds)
                *container << vSlot().autoHeight().padding(0, 6, 0, 2)[
                    SNew(STextBlock).text("Auto-Exposure Histogram & Bounds").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("HistogramLogMin")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.HistogramLogMin).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.HistogramLogMin = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("HistogramLogMax")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.HistogramLogMax).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.HistogramLogMax = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Min EV100")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.MinEV100).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.MinEV100 = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Max EV100")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.MaxEV100).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.MaxEV100 = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Adaptation Speed Up")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.SpeedUp).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.SpeedUp = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
                *container << vSlot().autoHeight()[
                    SNew(SHorizontalBox)
                    + hSlot().basis(140).vCenter()[SNew(SLabel).text("Adaptation Speed Down")]
                    + hSlot().fill()[
                        SNew(SNumberField).value(pp.AutoExposure.SpeedDown).onValueChanged([entID](float val) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto comp = scene->GetRegistry().get<PostProcessVolumeComponent>(entID);
                                comp.AutoExposure.SpeedDown = val;
                                scene->GetRegistry().replace<PostProcessVolumeComponent>(entID, comp);
                            }
                        })
                    ]
                ];
            }

            *detailsContent << 
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                [container];
        }
    }

    void ParticleEmitterCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (!entity.HasComponent<ParticleEmitterComponent>()) return;

        entt::entity entID = entity.GetHandle();
        auto& pec = entity.GetComponent<ParticleEmitterComponent>();
        const auto& presets = GetParticleVFXPresets();
        const int curPresetIdx = DetectParticleVFXPresetIndex(pec);
        const bool isExpert = DetailsPanel::IsExpertMode("ParticleEmitterComponent");

        auto container = SNew(SVerticalBox).spacing(6);

        // Header + Active toggle
        *container << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().fill().vCenter()[
                Text("Particle Emitter (GPU VFX)").bold().fontSize(13).color(editor::EditorColors::TextPrimary)
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SCheckbox)
                    .label("Active")
                    .isChecked(pec.Active)
                    .onChanged([entID](bool checked) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto& reg = scene->GetRegistry();
                            if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                auto comp = reg.get<ParticleEmitterComponent>(entID);
                                comp.Active = checked;
                                reg.replace<ParticleEmitterComponent>(entID, comp);
                            }
                        }
                    })
            ]
        ];

        // 1-Click VFX Preset Dropdown
        auto presetCombo = SNew(SComboBox);
        for (const auto& p : presets) presetCombo->addItem(p.Label);
        presetCombo->addItem("Custom");
        presetCombo->selectIndex(curPresetIdx);
        presetCombo->onSelectionChanged([entID, editor](int idx, const FComboBoxItem&) {
            const auto& list = GetParticleVFXPresets();
            if (idx < 0 || idx >= static_cast<int>(list.size())) return;
            if (auto scene = Application::Get().GetActiveScene()) {
                auto& reg = scene->GetRegistry();
                if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                    auto comp = reg.get<ParticleEmitterComponent>(entID);
                    ApplyParticleVFXPreset(comp, list[idx]);
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<ParticleEmitterComponent>>(scene, entID, comp));
                    DetailsPanel::Refresh(editor);
                    if (editor) editor->ShowNotification("Applied VFX preset: " + list[idx].Label, 1);
                }
            }
        });
        *container << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text("Preset").color(editor::EditorColors::TextSecondary)]
            + hSlot().fill()[presetCombo]
        ];

        // Helper for HDR Color Swatch + live SColorPicker popup
        auto buildColorRow = [entID](const std::string& label, const glm::vec4& hdrCol, bool isStart) {
            float maxRgb = std::max({ hdrCol.r, hdrCol.g, hdrCol.b, 1.0f });
            glm::vec4 displayCol(
                std::clamp(hdrCol.r / maxRgb, 0.0f, 1.0f),
                std::clamp(hdrCol.g / maxRgb, 0.0f, 1.0f),
                std::clamp(hdrCol.b / maxRgb, 0.0f, 1.0f),
                1.0f
            );
            auto swatch = SNew(SBorder)
                .backgroundColor(displayCol)
                .borderColor(glm::vec4(0.0f, 0.0f, 0.0f, 0.6f))
                .borderThickness(1.0f)
                .cornerRadius(3.0f).widget;
            swatch->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, 22.0f));
            swatch->hFill();

            auto btn = SNew(SButton)[swatch];
            btn->hFill();
            btn->onClicked([entID, swatch, displayCol, maxRgb, isStart]() {
                auto picker = SNew(SColorPicker)
                    .color(displayCol)
                    .onColorChanged([entID, swatch, maxRgb, isStart](const glm::vec4& picked) {
                        swatch->backgroundColor(glm::vec4(picked.r, picked.g, picked.b, 1.0f));
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto& reg = scene->GetRegistry();
                            if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                auto comp = reg.get<ParticleEmitterComponent>(entID);
                                glm::vec4& dst = isStart ? comp.ColorStart : comp.ColorEnd;
                                float keepAlpha = dst.a;
                                dst = glm::vec4(picked.r * maxRgb, picked.g * maxRgb, picked.b * maxRgb, keepAlpha);
                                reg.replace<ParticleEmitterComponent>(entID, comp);
                            }
                        }
                    });
                auto popup = SNew(SPopup)[picker];
                glm::vec2 pos = UIApplication::get().getInputRouter()->getLastMousePosition();
                popup->show(pos);
                PopupManager::get().addPopup(popup).anchorPoint(pos);
            });

            return SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text(label).color(editor::EditorColors::TextSecondary)]
                + hSlot().fill()[btn];
        };

        *container << vSlot().autoHeight()[buildColorRow("Start Color", pec.ColorStart, true)];
        *container << vSlot().autoHeight()[buildColorRow("End Color", pec.ColorEnd, false)];

        // HDR Glow Intensity slider (scales Start Color RGB brightness while preserving hue)
        float initialGlow = std::clamp(std::max({ pec.ColorStart.r, pec.ColorStart.g, pec.ColorStart.b }), 0.2f, 10.0f);
        *container << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text("Glow (HDR)").color(editor::EditorColors::TextSecondary)]
            + hSlot().fill()[
                SNew(SSlider)
                    .min(0.2f).max(10.0f).value(initialGlow)
                    .onValueChanged([entID](float newGlow) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto& reg = scene->GetRegistry();
                            if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                auto comp = reg.get<ParticleEmitterComponent>(entID);
                                float curMax = std::max({ comp.ColorStart.r, comp.ColorStart.g, comp.ColorStart.b, 0.001f });
                                float scale = newGlow / curMax;
                                comp.ColorStart.r *= scale;
                                comp.ColorStart.g *= scale;
                                comp.ColorStart.b *= scale;
                                reg.replace<ParticleEmitterComponent>(entID, comp);
                            }
                        }
                    })
            ]
        ];

        auto makeSliderRow = [entID](const std::string& label, float val, float minV, float maxV, auto setter) {
            return SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text(label).color(editor::EditorColors::TextSecondary)]
                + hSlot().fill()[
                    SNew(SSlider)
                        .min(minV).max(maxV).value(val)
                        .onValueChanged([entID, setter](float v) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto& reg = scene->GetRegistry();
                                if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                    auto comp = reg.get<ParticleEmitterComponent>(entID);
                                    setter(comp, v);
                                    reg.replace<ParticleEmitterComponent>(entID, comp);
                                }
                            }
                        })
                ];
        };

        *container << vSlot().autoHeight()[makeSliderRow("Size", pec.Size, 0.02f, 1.2f, [](ParticleEmitterComponent& c, float v) { c.Size = v; })];
        *container << vSlot().autoHeight()[makeSliderRow("Speed", pec.InitialSpeed, 0.1f, 25.0f, [](ParticleEmitterComponent& c, float v) { c.InitialSpeed = v; })];
        *container << vSlot().autoHeight()[makeSliderRow("Lifetime (s)", pec.Lifetime, 0.15f, 6.0f, [](ParticleEmitterComponent& c, float v) { c.Lifetime = v; })];

        // Action Toolbar: Test Burst + Save / Load reusable .exvfx preset asset
        auto testBurstBtn = SNew(SButton)
            .text("Test Burst")
            .padding(8, 3)
            .color(glm::vec4(0.22f, 0.42f, 0.72f, 1.0f))
            .onClicked([entID, editor]() {
                if (auto scene = Application::Get().GetActiveScene()) {
                    auto& reg = scene->GetRegistry();
                    if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent, TransformComponent>(entID)) {
                        const auto& c = reg.get<ParticleEmitterComponent>(entID);
                        const glm::vec3 pos = glm::vec3(scene->GetRenderTransform(entID)[3]);
                        Entity burstEnt = scene->CreateEntity("VFX_TestBurst");
                        burstEnt.GetComponent<TransformComponent>().Translation = pos;
                        auto& pec = burstEnt.AddComponent<ParticleEmitterComponent>(c);
                        pec.Active = true;
                        pec.MaxParticles = std::clamp(c.MaxParticles, 32u, 600u);
                        auto& vfx = burstEnt.AddComponent<TransientVFXComponent>();
                        vfx.TimeRemaining = std::clamp(c.Lifetime, 0.35f, 3.0f);
                        scene->MarkTransformDirty(burstEnt.GetHandle());
                        if (editor) editor->ShowNotification("Triggered VFX Test Burst", 1);
                    }
                }
            });

        auto saveVfxBtn = SNew(SButton)
            .text("Save .exvfx")
            .padding(8, 3)
            .onClicked([entID, editor]() {
                auto picked = NativeDialogs::SaveFile(L"Engivix VFX Preset (*.exvfx)\0*.exvfx\0All Files (*.*)\0*.*\0", L"VFX_Custom.exvfx");
                if (!picked || picked->empty()) return;
                std::string outPath = *picked;
                if (outPath.size() < 6 || outPath.substr(outPath.size() - 6) != ".exvfx") outPath += ".exvfx";
                if (auto scene = Application::Get().GetActiveScene()) {
                    auto& reg = scene->GetRegistry();
                    if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                        nlohmann::json j;
                        Reflect::SerializeToJson(reg.get<ParticleEmitterComponent>(entID), j);
                        j["Version"] = 1;
                        std::ofstream f(outPath);
                        if (f.is_open()) {
                            f << j.dump(2) << "\n";
                            if (editor) editor->ShowNotification("Saved VFX preset: " + std::filesystem::path(outPath).filename().string(), 1);
                        }
                    }
                }
            });

        auto loadVfxBtn = SNew(SButton)
            .text("Load .exvfx")
            .padding(8, 3)
            .onClicked([entID, editor]() {
                auto picked = NativeDialogs::OpenFile(L"Engivix VFX Preset (*.exvfx)\0*.exvfx\0All Files (*.*)\0*.*\0");
                if (!picked || picked->empty()) return;
                if (auto scene = Application::Get().GetActiveScene()) {
                    auto& reg = scene->GetRegistry();
                    if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                        try {
                            std::ifstream f(*picked);
                            if (!f.is_open()) return;
                            nlohmann::json j;
                            f >> j;
                            auto comp = reg.get<ParticleEmitterComponent>(entID);
                            Reflect::DeserializeFromJson(comp, j);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<ParticleEmitterComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                            if (editor) editor->ShowNotification("Loaded VFX preset: " + std::filesystem::path(*picked).filename().string(), 1);
                        } catch (const std::exception& e) {
                            if (editor) editor->ShowNotification(std::string("Failed to load .exvfx: ") + e.what(), 3);
                        }
                    }
                }
            });

        *container << vSlot().autoHeight().padding(0, 2)[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().fill()[testBurstBtn]
            + hSlot().fill()[saveVfxBtn]
            + hSlot().fill()[loadVfxBtn]
        ];

        // Progressive Complexity Toggle: Show/Hide Expert Settings
        auto expertToggle = SNew(SButton)
            .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
            .padding(6, 3)
            .color(isExpert ? glm::vec4(0.18f, 0.40f, 0.25f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([editor, isExpert]() {
                DetailsPanel::SetExpertMode("ParticleEmitterComponent", !isExpert);
                DetailsPanel::Refresh(editor);
            });
        *container << vSlot().autoHeight().padding(0, 4)[expertToggle];

        if (isExpert) {
            auto typeCombo = SNew(SComboBox);
            typeCombo->addItem("Sparks");
            typeCombo->addItem("Smoke");
            typeCombo->addItem("Fire");
            typeCombo->addItem("Rain");
            typeCombo->addItem("Custom");
            typeCombo->selectIndex(static_cast<int>(pec.Type));
            typeCombo->onSelectionChanged([entID](int idx, const FComboBoxItem&) {
                if (auto scene = Application::Get().GetActiveScene()) {
                    auto& reg = scene->GetRegistry();
                    if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                        auto comp = reg.get<ParticleEmitterComponent>(entID);
                        comp.Type = static_cast<GPUParticleType>(std::clamp(idx, 0, 4));
                        reg.replace<ParticleEmitterComponent>(entID, comp);
                    }
                }
            });

            auto makeNumberRow = [entID](const std::string& label, float val, auto setter) {
                return SNew(SHorizontalBox).spacing(6)
                    + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text(label).color(editor::EditorColors::TextSecondary)]
                    + hSlot().fill()[
                        SNew(SNumberField).value(val).onValueChanged([entID, setter](float v) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto& reg = scene->GetRegistry();
                                if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                    auto comp = reg.get<ParticleEmitterComponent>(entID);
                                    setter(comp, v);
                                    reg.replace<ParticleEmitterComponent>(entID, comp);
                                }
                            }
                        })
                    ];
            };

            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text("Emitter Type").color(editor::EditorColors::TextSecondary)]
                + hSlot().fill()[typeCombo]
            ];
            *container << vSlot().autoHeight()[makeNumberRow("Max Particles", static_cast<float>(pec.MaxParticles), [](ParticleEmitterComponent& c, float v) { c.MaxParticles = static_cast<uint32_t>(std::clamp(v, 1.0f, 50000.0f)); })];
            *container << vSlot().autoHeight()[makeNumberRow("Spawn Rate", pec.SpawnRate, [](ParticleEmitterComponent& c, float v) { c.SpawnRate = std::max(0.0f, v); })];
            *container << vSlot().autoHeight()[makeNumberRow("Spread", pec.Spread, [](ParticleEmitterComponent& c, float v) { c.Spread = std::clamp(v, 0.0f, 2.0f); })];
            *container << vSlot().autoHeight()[makeNumberRow("Gravity Y", pec.Gravity.y, [](ParticleEmitterComponent& c, float v) { c.Gravity.y = v; })];
            *container << vSlot().autoHeight()[makeNumberRow("Bounce", pec.Bounce, [](ParticleEmitterComponent& c, float v) { c.Bounce = std::clamp(v, 0.0f, 1.0f); })];
            *container << vSlot().autoHeight()[makeNumberRow("Collision Damping", pec.CollisionDamping, [](ParticleEmitterComponent& c, float v) { c.CollisionDamping = std::clamp(v, 0.0f, 1.0f); })];

            // Sprite / Flipbook Texture Sheet Control (SAssetDropTarget with live thumbnail + drag-drop!)
            AssetHandle currentSpriteHandle = !pec.TexturePath.empty() ? AssetManager::ImportAsset(pec.TexturePath) : AssetHandle(0);
            auto spriteDropTarget = SNew(SAssetDropTarget)
                .allowedType(AssetType::Texture2D)
                .asset(currentSpriteHandle)
                .editor(editor)
                .slotName("Sprite / Flipbook")
                .onAssetChanged([entID, editor](AssetHandle newHandle, const std::string& path) {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto& reg = scene->GetRegistry();
                        if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                            auto comp = reg.get<ParticleEmitterComponent>(entID);
                            if (newHandle == 0 && path.empty()) {
                                comp.TexturePath.clear();
                                comp.FlipbookCols = 1;
                                comp.FlipbookRows = 1;
                            } else {
                                std::string resolved = !path.empty() ? path : AssetManager::GetPath(newHandle);
                                std::string virt = VFS::ToVirtualPath(resolved);
                                comp.TexturePath = !virt.empty() ? virt : resolved;
                                if (comp.FlipbookCols < 1) comp.FlipbookCols = 1;
                                if (comp.FlipbookRows < 1) comp.FlipbookRows = 1;
                            }
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<ParticleEmitterComponent>>(scene, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    }
                });
            *container << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(PropertyLabelWidth).vCenter()[SNew(STextBlock).text("Sprite / Flipbook").color(editor::EditorColors::TextSecondary)]
                + hSlot().fill()[spriteDropTarget]
            ];
            *container << vSlot().autoHeight()[makeNumberRow("Flipbook Cols", static_cast<float>(pec.FlipbookCols), [](ParticleEmitterComponent& c, float v) { c.FlipbookCols = static_cast<uint32_t>(std::clamp(v, 1.0f, 16.0f)); })];
            *container << vSlot().autoHeight()[makeNumberRow("Flipbook Rows", static_cast<float>(pec.FlipbookRows), [](ParticleEmitterComponent& c, float v) { c.FlipbookRows = static_cast<uint32_t>(std::clamp(v, 1.0f, 16.0f)); })];
            *container << vSlot().autoHeight()[
                SNew(SCheckbox)
                    .label("Blend Flipbook Frames")
                    .isChecked(pec.BlendFlipbookFrames)
                    .onChanged([entID](bool checked) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto& reg = scene->GetRegistry();
                            if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                auto comp = reg.get<ParticleEmitterComponent>(entID);
                                comp.BlendFlipbookFrames = checked;
                                reg.replace<ParticleEmitterComponent>(entID, comp);
                            }
                        }
                    })
            ];

            *container << vSlot().autoHeight()[
                SNew(SCheckbox)
                    .label("Enable Depth Collision")
                    .isChecked(pec.EnableDepthCollision)
                    .onChanged([entID](bool checked) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto& reg = scene->GetRegistry();
                            if (reg.valid(entID) && reg.all_of<ParticleEmitterComponent>(entID)) {
                                auto comp = reg.get<ParticleEmitterComponent>(entID);
                                comp.EnableDepthCollision = checked;
                                reg.replace<ParticleEmitterComponent>(entID, comp);
                            }
                        }
                    })
            ];
        }

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[container];
    }
}
