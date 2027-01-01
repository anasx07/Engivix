#pragma once
#include "Engivix/Core.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include <string>
#include <memory>
#include <functional>

namespace Engivix {

    struct BatchImportSummary {
        int EntryCount = 0;
        bool ContainsFolder = false;
        std::string DisplayTitle;
        std::string TargetDirectory;
    };

    class ENG_EDITOR_CORE_API AssetImportWizard {
    public:
        /**
         * Opens the asset import wizard for a specific file.
         */
        static void Show(const std::string& filePath = "");

        /**
         * Opens a file picker first, then the wizard.
         */
        static void ImportWithPicker();

        /**
         * Opens UE5-style "Import Into Level / Scene Hierarchy" dialog for multi-node .fbx/.gltf/.glb/.dae files.
         */
        static void ShowSceneHierarchyImport(const std::string& filePath, const std::string& outputDirOverride = "");

        /**
         * Opens a 3D scene file picker and launches ShowSceneHierarchyImport.
         */
        static void ImportIntoLevelWithPicker(const std::string& outputDirOverride = "");

        /**
         * Opens quick Batch / Folder Import options dialog (Axis conversion, Unit Scale, Merge All Meshes, LODs toggle)
         * and invokes onConfirm with the configured ImportProfile before copying/importing files.
         */
        static void ShowBatchImportDialog(
            const BatchImportSummary& summary,
            const ImportProfile& initialProfile,
            std::function<void(const ImportProfile& chosenProfile)> onConfirm
        );
    };

}