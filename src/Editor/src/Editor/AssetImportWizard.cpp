#include "AssetImportWizard.h"
#include "EditorApp.h"
#include "Editor/NativeDialogs.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "Editor/ContentBrowser/SContentBrowser.h"


#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"

#include <filesystem>

namespace Engivix {

    static void ExecuteSceneHierarchyImportFromUI(const SceneHierarchyImportOptions& opts) {
        std::shared_ptr<Scene> activeScene = Application::HasInstance() ? Application::Get().GetActiveScene() : nullptr;
        Scene* targetScene = (opts.PlaceInActiveScene && activeScene) ? activeScene.get() : nullptr;

        auto result = SmartAssetPipeline::ImportSceneHierarchy(opts, targetScene);
        if (!result.Success) {
            std::string err = result.Messages.empty() ? "Scene hierarchy import failed!" : result.Messages[0];
            EditorUI::ShowNotification(err, 2);
            return;
        }

        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& editorUI = app.GetEditorUI();

        if (result.RootEntity && activeScene) {
            if (auto selection = editorUI.GetSelectionState()) {
                selection->SetSelection(result.RootEntity.GetHandle());
            }
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(activeScene, result.RootEntity.GetHandle()));
            app.SetSceneDirty(true);
            OutlinerPanel::Refresh(&editorUI);
        }
        if (auto cb = editorUI.GetContentBrowser()) {
            cb->refresh();
        }

        std::string msg = "Imported Hierarchy (" + std::to_string(result.NodesCreated) + " nodes, " +
                          std::to_string(result.UniqueMeshesCreated) + " split meshes)";
        if (!result.PrefabPath.empty()) {
            msg += " + " + std::filesystem::path(result.PrefabPath).filename().string();
        }
        EditorUI::ShowNotification(msg, 1);
    }

    void AssetImportWizard::ImportWithPicker() {
        auto files = NativeDialogs::PickFiles();
        if (!files.empty()) {
            Show(files[0]);
        }
    }

    void AssetImportWizard::ImportIntoLevelWithPicker(const std::string& outputDirOverride) {
        auto fileOpt = NativeDialogs::OpenFile(
            L"3D Scene / Environment (*.fbx;*.gltf;*.glb;*.dae)",
            L"*.fbx;*.gltf;*.glb;*.dae"
        );
        if (fileOpt.has_value() && !fileOpt->empty()) {
            ShowSceneHierarchyImport(*fileOpt, outputDirOverride);
        }
    }

    void AssetImportWizard::ShowSceneHierarchyImport(const std::string& filePath, const std::string& outputDirOverride) {
        using namespace Engivix::UI;

        auto dialog = SNew(SFormDialog);
        dialog->construct();
        dialog->title("Import Into Level: " + std::filesystem::path(filePath).filename().string());
        dialog->size({ 470, 440 });

        auto scaleInput = SNew(SNumberField).value(1.0f);
        auto extractMaterials = SNew(SCheckbox).isChecked(true);
        auto generateCollision = SNew(SCheckbox).isChecked(true);
        auto colliderType = SNew(SComboBox);
        colliderType->items({ "Box Collider", "Convex Hull", "Sphere Collider", "Capsule Collider" });
        colliderType->selectIndex(0);
        auto generateLODs = SNew(SCheckbox).isChecked(false);
        auto flipNormals = SNew(SCheckbox).isChecked(false);
        auto createPrefab = SNew(SCheckbox).isChecked(true);
        auto placeInScene = SNew(SCheckbox).isChecked(true);

        dialog->addInputSection("Uniform Scale:", scaleInput);
        dialog->addInputSection("Extract PBR Materials:", extractMaterials);
        dialog->addInputSection("Generate Collision:", generateCollision);
        dialog->addInputSection("Collider Type:", colliderType);
        dialog->addInputSection("Generate Split LODs:", generateLODs);
        dialog->addInputSection("Flip Normals:", flipNormals);
        dialog->addInputSection("Create Prefab (.exprefab):", createPrefab);
        dialog->addInputSection("Place Into Current Level:", placeInScene);

        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
        dialog->addAction("Import Into Level", [dialog, filePath, outputDirOverride, scaleInput, extractMaterials, generateCollision, colliderType, generateLODs, flipNormals, createPrefab, placeInScene]() mutable {
            SceneHierarchyImportOptions opts;
            opts.SourceFile = filePath;
            opts.OutputDirectory = outputDirOverride;
            opts.UniformScale = scaleInput->getValue();
            opts.FlipNormals = flipNormals->isChecked();
            opts.ExtractMaterials = extractMaterials->isChecked();
            opts.GenerateCollision = generateCollision->isChecked();
            opts.ColliderType = static_cast<EAutoColliderType>(std::clamp(colliderType->getSelectedIndex(), 0, 3));
            opts.CollisionStatic = true;
            opts.GenerateLODs = generateLODs->isChecked();
            opts.CreatePrefab = createPrefab->isChecked();
            opts.PlaceInActiveScene = placeInScene->isChecked();

            ExecuteSceneHierarchyImportFromUI(opts);
            dialog->close(true);
        });

        dialog->show();
    }

    static const char* AxisEnumToMetaString(EAxisConversion mode) {
        switch (mode) {
            case EAxisConversion::ZUpToYUp: return "ZUpToYUp";
            case EAxisConversion::Plus90X:  return "Plus90X";
            case EAxisConversion::FlipY180: return "FlipY180";
            case EAxisConversion::Auto:
            default:                        return "Auto";
        }
    }

    void AssetImportWizard::ShowBatchImportDialog(
        const BatchImportSummary& summary,
        const ImportProfile& initialProfile,
        std::function<void(const ImportProfile& chosenProfile)> onConfirm
    ) {
        using namespace Engivix::UI;

        auto dialog = SNew(SFormDialog);
        dialog->construct();
        std::string titleText = summary.DisplayTitle.empty()
            ? (summary.ContainsFolder ? "Batch Folder Import Options" : "Batch Import Options")
            : ("Batch Import: " + summary.DisplayTitle);
        dialog->title(titleText);
        dialog->size({ 500, 680 });

        auto axisCombo = SNew(SComboBox);
        axisCombo->items(std::vector<std::string>{
            "Auto (From File / Assimp)",
            "Blender Z-Up -> Y-Up (-90 deg X)",
            "Rotate +90 deg X",
            "Rotate 180 deg Y"
        });
        axisCombo->selectIndex(std::clamp(static_cast<int>(initialProfile.AxisConversion), 0, 3));

        auto unitPresetCombo = SNew(SComboBox);
        unitPresetCombo->items(std::vector<std::string>{
            "Use Uniform Scale Field Below",
            "Meters (1.0x)",
            "Centimeters -> Meters (0.01x)",
            "Millimeters -> Meters (0.001x)",
            "Meters -> Centimeters (100.0x)"
        });
        unitPresetCombo->selectIndex(0);

        auto scaleInput = SNew(SNumberField).value(initialProfile.UniformScale);
        auto mergeAllMeshes = SNew(SCheckbox).isChecked(initialProfile.MergeAllMeshes);
        auto generateLODs = SNew(SCheckbox).isChecked(initialProfile.AutoGenerateLODs);
        auto generateCollision = SNew(SCheckbox).isChecked(initialProfile.GenerateCollision);
        auto colliderType = SNew(SComboBox);
        colliderType->items(std::vector<std::string>{ "Box Collider", "Convex Hull", "Sphere Collider", "Capsule Collider" });
        colliderType->selectIndex(std::clamp(static_cast<int>(initialProfile.ColliderType), 0, 3));

        auto autoMaterials = SNew(SCheckbox).isChecked(initialProfile.AutoAssignMaterial);
        auto useMaterialInstances = SNew(SCheckbox).isChecked(initialProfile.UseMaterialInstances || summary.ContainsFolder || summary.EntryCount > 1);
        auto compressTextures = SNew(SCheckbox).isChecked(initialProfile.CompressTextures || summary.ContainsFolder || summary.EntryCount > 1);
        auto flipNormals = SNew(SCheckbox).isChecked(initialProfile.FlipNormals);
        auto importAnimations = SNew(SCheckbox).isChecked(initialProfile.ImportAnimations);
        auto skeletonCompression = SNew(SCheckbox).isChecked(initialProfile.SkeletonCompression);

        if (!summary.TargetDirectory.empty()) {
            auto destLabel = SNew(STextBlock).text("Dest: " + summary.TargetDirectory).fontSize(11);
            dialog->addInputSection("Target Folder:", destLabel);
        }
        dialog->addInputSection("Axis Conversion:", axisCombo);
        dialog->addInputSection("Unit Scale Preset:", unitPresetCombo);
        dialog->addInputSection("Uniform Scale:", scaleInput);
        dialog->addInputSection("Merge All Meshes:", mergeAllMeshes);
        dialog->addInputSection("Auto-Generate LODs (Pack):", generateLODs);
        dialog->addInputSection("Generate Collision:", generateCollision);
        dialog->addInputSection("Collider Type:", colliderType);
        dialog->addInputSection("Auto-PBR Materials:", autoMaterials);
        dialog->addInputSection("Material Instances (MM/MI):", useMaterialInstances);
        dialog->addInputSection("GPU Compress Textures (BC7/BC5):", compressTextures);
        dialog->addInputSection("Flip Normals:", flipNormals);
        dialog->addInputSection("Import Skeletal Clips:", importAnimations);
        dialog->addInputSection("Compress Keyframes:", skeletonCompression);

        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
        dialog->addAction("Import Batch", [
            dialog,
            initialProfile,
            onConfirm,
            axisCombo,
            unitPresetCombo,
            scaleInput,
            mergeAllMeshes,
            generateLODs,
            generateCollision,
            colliderType,
            autoMaterials,
            useMaterialInstances,
            compressTextures,
            flipNormals,
            importAnimations,
            skeletonCompression
        ]() mutable {
            ImportProfile chosen = initialProfile;
            chosen.AxisConversion = static_cast<EAxisConversion>(std::clamp(axisCombo->getSelectedIndex(), 0, 3));

            float scaleVal = scaleInput->getValue();
            int presetIdx = unitPresetCombo->getSelectedIndex();
            if (presetIdx == 1) scaleVal = 1.0f;
            else if (presetIdx == 2) scaleVal = 0.01f;
            else if (presetIdx == 3) scaleVal = 0.001f;
            else if (presetIdx == 4) scaleVal = 100.0f;
            chosen.UniformScale = std::max(0.0001f, scaleVal);

            chosen.MergeAllMeshes = mergeAllMeshes->isChecked();
            chosen.AutoGenerateLODs = generateLODs->isChecked();
            chosen.GenerateCollision = generateCollision->isChecked();
            chosen.ColliderType = static_cast<EAutoColliderType>(std::clamp(colliderType->getSelectedIndex(), 0, 3));
            chosen.AutoAssignMaterial = autoMaterials->isChecked();
            chosen.UseMaterialInstances = useMaterialInstances->isChecked();
            chosen.CompressTextures = compressTextures->isChecked();
            chosen.FlipNormals = flipNormals->isChecked();
            chosen.ImportAnimations = importAnimations->isChecked();
            chosen.SkeletonCompression = skeletonCompression->isChecked();

            dialog->close(true);
            if (onConfirm) {
                onConfirm(chosen);
            }
        });

        dialog->show();
    }

    void AssetImportWizard::Show(const std::string& filePath) {
        using namespace Engivix::UI;
        
        auto dialog = SNew(SFormDialog);
        dialog->construct();
        dialog->title("Import Asset: " + std::filesystem::path(filePath).filename().string());
        dialog->size({ 450, 420 });

        std::filesystem::path p(filePath);
        std::string ext = p.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        bool isTexture = (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp");

        if (isTexture) {
            // Texture import options
            auto srgb = SNew(SCheckbox).isChecked(true);
            auto generateMipmaps = SNew(SCheckbox).isChecked(true);
            auto compressTexture = SNew(SCheckbox).isChecked(false);
            
            auto filterMode = SNew(SComboBox);
            filterMode->items({"Nearest", "Bilinear", "Trilinear"});
            filterMode->selectIndex(1); // Bilinear default

            auto wrapMode = SNew(SComboBox);
            wrapMode->items({"Repeat", "Clamp", "Mirror"});
            wrapMode->selectIndex(0); // Repeat default

            dialog->addInputSection("sRGB:", srgb);
            dialog->addInputSection("Filter Mode:", filterMode);
            dialog->addInputSection("Wrap Mode:", wrapMode);
            dialog->addInputSection("Generate Mipmaps:", generateMipmaps);
            dialog->addInputSection("Compress (DXT):", compressTexture);

            dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });

            dialog->addAction("Import", [dialog, filePath, srgb, filterMode, wrapMode, generateMipmaps, compressTexture]() mutable {
                bool bSrgb = srgb->isChecked();
                bool bMips = generateMipmaps->isChecked();
                bool bCompress = compressTexture->isChecked();

                int filterIdx = filterMode->getSelectedIndex();
                std::string filterStr = "Bilinear";
                if (filterIdx == 0) filterStr = "Nearest";
                else if (filterIdx == 2) filterStr = "Trilinear";

                int wrapIdx = wrapMode->getSelectedIndex();
                std::string wrapStr = "Repeat";
                if (wrapIdx == 1) wrapStr = "Clamp";
                else if (wrapIdx == 2) wrapStr = "Mirror";

                nlohmann::json metaJson;
                metaJson["sRGB"] = bSrgb;
                metaJson["FilterMode"] = filterStr;
                metaJson["WrapMode"] = wrapStr;
                metaJson["GenerateMipmaps"] = bMips;
                metaJson["Compress"] = bCompress;

                std::ofstream out(filePath + ".meta");
                if (out.is_open()) {
                    out << metaJson.dump(4);
                    out.close();
                }

                if (bCompress) {
                    ImportProfile texProfile = ImportProfile::GetDefault();
                    texProfile.sRGB = bSrgb;
                    texProfile.FilterMode = filterStr;
                    texProfile.WrapMode = wrapStr;
                    texProfile.GenerateMipmaps = bMips;
                    texProfile.CompressTextures = true;
                    SmartAssetPipeline::ImportTextureZeroTouch(filePath, texProfile);
                }

                auto texture = AssetManager::ImportAsset(filePath);
                if (texture) {
                    EditorUI::ShowNotification("Imported Texture " + std::filesystem::path(filePath).filename().string(), 1);
                } else {
                    EditorUI::ShowNotification("Failed to import texture!", 2);
                }

                dialog->close(true);
            });
        } else {
            // Mesh Import Settings
            auto importMode = SNew(SComboBox);
            importMode->items(std::vector<std::string>{ "Single Merged Static Mesh", "Scene Hierarchy (Split Actors & Prefab)" });
            importMode->selectIndex(0);

            auto axisCombo = SNew(SComboBox);
            axisCombo->items(std::vector<std::string>{
                "Auto (From File)",
                "Blender Z-Up -> Y-Up (-90 deg X)",
                "Rotate +90 deg X",
                "Rotate 180 deg Y"
            });
            axisCombo->selectIndex(0);

            auto scaleInput = SNew(SNumberField).value(1.0f);
            auto generateCollision = SNew(SCheckbox).isChecked(true);
            auto colliderType = SNew(SComboBox);
            colliderType->items({ "Box Collider", "Convex Hull", "Sphere Collider", "Capsule Collider" });
            colliderType->selectIndex(0);

            auto generateLODs = SNew(SCheckbox).isChecked(true);
            auto importMaterials = SNew(SCheckbox).isChecked(true);
            auto flipNormals = SNew(SCheckbox).isChecked(false);
            auto spawnInScene = SNew(SCheckbox).isChecked(true);
            auto createPrefab = SNew(SCheckbox).isChecked(true);

            dialog->size({ 470, 540 });
            dialog->addInputSection("Import Mode:", importMode);
            dialog->addInputSection("Axis Conversion:", axisCombo);
            dialog->addInputSection("Uniform Scale:", scaleInput);
            dialog->addInputSection("Generate Collision:", generateCollision);
            dialog->addInputSection("Collider Type:", colliderType);
            dialog->addInputSection("Auto-Generate LODs:", generateLODs);
            dialog->addInputSection("Auto-PBR Materials:", importMaterials);
            dialog->addInputSection("Flip Normals:", flipNormals);
            dialog->addInputSection("Spawn in Scene:", spawnInScene);
            dialog->addInputSection("Create Prefab (Hierarchy):", createPrefab);

            dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
            
            dialog->addAction("Import", [dialog, filePath, importMode, axisCombo, scaleInput, spawnInScene, createPrefab, flipNormals, generateCollision, colliderType, generateLODs, importMaterials]() mutable {
                float scale = scaleInput->getValue();
                EAxisConversion axisMode = static_cast<EAxisConversion>(std::clamp(axisCombo->getSelectedIndex(), 0, 3));
                bool spawn = spawnInScene->isChecked();
                bool flip = flipNormals->isChecked();
                bool collision = generateCollision->isChecked();
                int colTypeIdx = colliderType->getSelectedIndex();
                bool bLODs = generateLODs->isChecked();
                bool bMaterials = importMaterials->isChecked();

                if (importMode->getSelectedIndex() == 1) {
                    SceneHierarchyImportOptions opts;
                    opts.SourceFile = filePath;
                    opts.UniformScale = scale;
                    opts.FlipNormals = flip;
                    opts.AxisConversion = axisMode;
                    opts.ExtractMaterials = bMaterials;
                    opts.GenerateCollision = collision;
                    opts.ColliderType = static_cast<EAutoColliderType>(std::clamp(colTypeIdx, 0, 3));
                    opts.CollisionStatic = true;
                    opts.GenerateLODs = bLODs;
                    opts.CreatePrefab = createPrefab->isChecked();
                    opts.PlaceInActiveScene = spawn;
                    ExecuteSceneHierarchyImportFromUI(opts);
                    dialog->close(true);
                    return;
                }

                nlohmann::json metaJson;
                metaJson["Scale"] = scale;
                metaJson["FlipNormals"] = flip;
                metaJson["AxisConversion"] = AxisEnumToMetaString(axisMode);
                metaJson["GenerateCollision"] = collision;
                metaJson["AutoGenerateLODs"] = bLODs;
                metaJson["AutoPBRMaterials"] = bMaterials;

                std::ofstream out(filePath + ".meta");
                if (out.is_open()) {
                    out << metaJson.dump(4);
                    out.close();
                }

                auto mesh = AssetManager::ImportAsset(filePath);

                if (mesh) {
                    EditorUI::ShowNotification("Imported " + std::filesystem::path(filePath).filename().string(), 1);
                    
                    AutoColliderSettings colSettings;
                    colSettings.Type = static_cast<EAutoColliderType>(std::clamp(colTypeIdx, 0, 3));
                    colSettings.IsStatic = true;
                    colSettings.AddRigidbody = true;

                    if (spawn) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            std::string entityName = std::filesystem::path(filePath).stem().string();
                            auto entity = scene->CreateEntity(entityName);
                            auto& transform = entity.GetComponent<Engivix::TransformComponent>();
                            (void)transform;

                            bool isSkeletal = false;
                            uint32_t boneCount = 0, animCount = 0;
                            Mesh::InspectAssetInfo(filePath, isSkeletal, boneCount, animCount);
                            if (isSkeletal) {
                                auto profile = SmartAssetPipeline::ResolveImportProfile(std::filesystem::path(filePath).parent_path().string());
                                profile.UniformScale = scale;
                                profile.FlipNormals = flip;
                                profile.GenerateCollision = collision;
                                profile.AutoAssignMaterial = bMaterials;
                                profile.ImportAnimations = true;
                                auto skelRes = SmartAssetPipeline::ImportSkeletalCharacterZeroTouch(filePath, profile, nullptr, false);

                                auto& smc = entity.AddComponent<SkeletalMeshComponent>();
                                smc.MeshData = mesh;
                                smc.MeshPath = filePath;
                                SmartAssetPipeline::ProcessMeshAutomations(entity, filePath, collision, false, bMaterials, colSettings);
                                if (skelRes.Success) {
                                    EditorUI::ShowNotification(
                                        "Skeletal Rig: " + std::to_string(skelRes.BoneCount) + " bones, " +
                                        std::to_string(skelRes.AnimationPaths.size()) + " anim(s), " +
                                        std::to_string(skelRes.PhysicsBodiesCount) + " physics bodies", 1);
                                }
                            } else {
                                entity.AddComponent<MeshRendererComponent>().MeshData = mesh;
                                // Run complete smart asset pipeline automations
                                SmartAssetPipeline::ProcessMeshAutomations(entity, filePath, collision, bLODs, bMaterials, colSettings);
                            }

                            auto& app = static_cast<EditorApp&>(Application::Get());
                            if (auto selection = app.GetEditorUI().GetSelectionState()) {
                                selection->SetSelection(entity.GetHandle());
                            }
                            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, entity.GetHandle()));
                            app.SetSceneDirty(true);
                            OutlinerPanel::Refresh(&app.GetEditorUI());
                            if (auto cb = app.GetEditorUI().GetContentBrowser()) cb->refresh();
                        }
                    } else if (bLODs) {
                        std::vector<AssetHandle> lodHandles;
                        std::vector<float> lodDistances;
                        MeshLODGenerator::GenerateLODFiles(filePath, lodHandles, lodDistances, { 0.60f, 0.35f, 0.15f }, { 15.0f, 35.0f, 60.0f });
                    }
                } else {
                    EditorUI::ShowNotification("Failed to import asset!", 2);
                }

                dialog->close(true);
            });
        }

        dialog->show();
    }

}
