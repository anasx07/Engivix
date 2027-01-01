#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Scene/Entity.h"
#include <string>
#include <vector>
#include <functional>
#include <glm/glm.hpp>

namespace Engivix {

    using PipelineProgressCallback = std::function<void(const std::string& status, float progressFraction)>;

    enum class ETextureMapType {
        Unknown = 0,
        Albedo,
        Normal,
        Roughness,
        Metallic,
        AO,
        Height,
        Emissive,
        ORM
    };

    struct PBRTextureSet {
        std::string BaseName;
        std::string Directory;
        std::string AlbedoPath;
        std::string NormalPath;
        std::string RoughnessPath;
        std::string MetallicPath;
        std::string AOPath;
        std::string HeightPath;
        std::string EmissivePath;
        std::string ORMPath;

        glm::vec4 BaseColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        glm::vec3 EmissiveColor{ 0.0f, 0.0f, 0.0f };
        float Roughness = 0.5f;
        float Metallic = 0.0f;
        bool AlphaMasked = false;
        bool Translucent = false;
        float AlphaCutoff = 0.5f;
        bool DoubleSided = false;

        bool HasTextures() const {
            return !AlbedoPath.empty() || !NormalPath.empty() || !RoughnessPath.empty() ||
                   !MetallicPath.empty() || !AOPath.empty() || !ORMPath.empty() || !EmissivePath.empty();
        }
    };

    enum class EAutoColliderType {
        Box = 0,
        Sphere,
        Capsule,
        ConvexHull
    };

    struct AutoColliderSettings {
        EAutoColliderType Type = EAutoColliderType::Box;
        bool AddRigidbody = true;
        bool IsStatic = true;
        float Friction = 0.5f;
        float Restitution = 0.0f;
    };

    /**
     * Folder Import Rules (ImportProfile.json):
     * Configurable rules per directory with hierarchical inheritance up the folder tree.
     */
    struct ENG_EDITOR_SUPPORT_API ImportProfile {
        // --- Mesh & Geometry ---
        float UniformScale = 1.0f;
        bool FlipNormals = false;
        EAxisConversion AxisConversion = EAxisConversion::Auto;
        bool MergeAllMeshes = false;

        // Auto-LOD Generation (LOD0..LOD3: 4 distinct LOD levels)
        bool AutoGenerateLODs = true;
        int LODCount = 4;
        std::vector<float> LODRatios = { 0.60f, 0.35f, 0.15f };       // Ratios for LOD1, LOD2, LOD3
        std::vector<float> LODDistances = { 15.0f, 35.0f, 60.0f };    // Transition thresholds

        // Auto-Collider Generation
        bool GenerateCollision = true;
        EAutoColliderType ColliderType = EAutoColliderType::Box;
        bool CollisionStatic = true;
        float CollisionFriction = 0.5f;
        float CollisionRestitution = 0.0f;
        bool AddRigidbody = true;

        // Auto-Material & Textures
        bool AutoAssignMaterial = true;
        bool UseMaterialInstances = false; // Share Master Materials (MM_PBR_*) & emit lightweight MI_*.exmat
        bool PackORM = true;

        // Skeleton & Animation
        bool SkeletonCompression = false;
        bool ImportAnimations = true;

        // --- Texture Settings ---
        bool GenerateMipmaps = true;
        bool sRGB = true;
        std::string FilterMode = "Bilinear"; // "Nearest", "Bilinear", "Trilinear"
        std::string WrapMode = "Repeat";     // "Repeat", "Clamp", "Mirror"
        bool CompressTextures = true; // Auto-cook PBR textures to native GPU BC7/BC5/BC4 .dds + mipmaps on import
        std::string TextureType = "Default"; // "Default", "UI", "Sprite", "NormalMap"

        // Serialization
        std::string ToJson() const;
        static ImportProfile FromJson(const std::string& jsonStr);
        bool SaveToFile(const std::string& filePath) const;
        static ImportProfile LoadFromFile(const std::string& filePath);

        // Studio Presets
        static ImportProfile GetDefault();
        static ImportProfile GetUIProfile();
        static ImportProfile GetCharacterProfile();
        static ImportProfile GetEnvironmentPropProfile();
        static ImportProfile GetVehicleProfile();
    };

    struct ENG_EDITOR_SUPPORT_API HeadlessImportConfig {
        std::string SourcePath;      // File or directory to import
        std::string DestinationPath; // Optional destination directory inside Content
        std::string ProfilePath;     // Optional custom ImportProfile.json
        bool CookAssets = false;     // Whether to run asset cooking & pre-baking
        bool Verbose = false;
    };

    struct ENG_EDITOR_SUPPORT_API HeadlessImportResult {
        bool Success = false;
        int ProcessedMeshes = 0;
        int GeneratedLODs = 0;
        int CreatedMaterials = 0;
        int ProcessedTextures = 0;
        int Errors = 0;
        std::vector<std::string> Messages;
    };

    struct ENG_EDITOR_SUPPORT_API SceneHierarchyImportOptions {
        std::string SourceFile;          // Path to .fbx, .gltf, .glb, .dae (external or inside Content)
        std::string OutputDirectory;     // Destination folder for Meshes/, Materials/, Textures/, .exprefab
        float UniformScale = 1.0f;
        bool FlipNormals = false;
        EAxisConversion AxisConversion = EAxisConversion::Auto;
        bool ExtractMaterials = true;
        bool GenerateLODs = false;
        bool GenerateCollision = true;
        EAutoColliderType ColliderType = EAutoColliderType::Box;
        bool CollisionStatic = true;
        bool CreatePrefab = true;        // Exports <OutputDirectory>/<Stem>.exprefab
        bool PlaceInActiveScene = true;  // Instantiates hierarchy into targetScene
        glm::vec3 PlacementOffset{ 0.0f };
    };

    struct ENG_EDITOR_SUPPORT_API SceneHierarchyImportResult {
        bool Success = false;
        Entity RootEntity;
        std::string PrefabPath;
        int NodesCreated = 0;
        int UniqueMeshesCreated = 0;
        int MaterialsCreated = 0;
        std::vector<std::string> CreatedAssetPaths;
        std::vector<std::string> Messages;
    };

    struct ENG_EDITOR_SUPPORT_API SkeletalImportResult {
        bool Success = false;
        bool IsSkeletalMesh = false;
        std::string MeshPath;
        std::string SkeletonPath;
        std::string PhysicsAssetPath;
        std::string PrefabPath;
        std::vector<std::string> MaterialPaths;
        std::vector<std::string> AnimationPaths;
        uint32_t BoneCount = 0;
        uint32_t PhysicsBodiesCount = 0;
        size_t CompressedKeyframesRemoved = 0;
    };

    struct ENG_EDITOR_SUPPORT_API ReimportResult {
        bool Success = false;
        AssetHandle Handle = 0;
        std::string AssetPath;
        std::string SourceUsed;
        bool CopiedFromExternalSource = false;
        std::string Message;
    };

    class ENG_EDITOR_SUPPORT_API SmartAssetPipeline {
    public:
        /**
         * Resolves the effective ImportProfile for a directory by searching for ImportProfile.json
         * in targetDirectory and ascending parent directories up to project root.
         * Falls back to folder naming heuristics (/UI/, /Characters/) or the default profile.
         */
        static ImportProfile ResolveImportProfile(const std::string& targetDirectory);

        /**
         * Smart Zero-Touch Importer for a 3D mesh (.fbx, .gltf, .obj):
         * 1. Detects and auto-wires matching PBR textures into M_<MeshName>.exmat
         * 2. Auto-generates 4 LOD levels (LOD0..LOD3) using MeshLODGenerator
         * 3. Fits and auto-generates collider settings so players don't clip through walls
         * 4. Writes companion .meta file for seamless zero-touch workflow
         */
        static bool ImportMeshZeroTouch(const std::string& meshPath, const ImportProfile& profile = ImportProfile::GetDefault(), PipelineProgressCallback progressCb = nullptr);

        /**
         * Smart Zero-Touch Importer for a Texture (.png, .jpg, .tga):
         * Applies mipmap policies (disabled in /UI/), sRGB, and filter modes to .meta.
         */
        static bool ImportTextureZeroTouch(const std::string& texturePath, const ImportProfile& profile = ImportProfile::GetDefault());

        /**
         * CLI Headless Importer for Studio CI/CD servers and overnight builds.
         * Executes batch zero-touch imports and cooking without launching an interactive GUI window.
         */
        static HeadlessImportResult RunHeadlessImport(const HeadlessImportConfig& config);
        /**
         * Identifies the texture map type from its filename (e.g. "Stone_Albedo.png" -> Albedo, BaseName: "Stone").
         */
        static ETextureMapType DetectTextureMapType(const std::string& filename, std::string& outBaseName);

        /**
         * Scans a list of file paths and clusters textures into PBR texture sets by common base name.
         */
        static std::vector<PBRTextureSet> FindPBRTextureSets(const std::vector<std::string>& filePaths);

        /**
         * Scans an entire directory for texture sets.
         */
        static std::vector<PBRTextureSet> ScanDirectoryForPBRSets(const std::string& directoryPath);

        /**
         * Extracts embedded or referenced materials/textures from a 3D mesh (.fbx, .gltf, .glb, .obj),
         * resolves companion textures from nearby Textures/ directories, creates deduplicated .exmat
         * files, and outputs one material path per submesh material slot.
         */
        static bool ExtractAndCreateMaterialsForMesh(
            const std::string& meshPath,
            const ImportProfile& profile,
            std::vector<std::string>& outMaterialPaths
        );

        /**
         * Generates an .exmat material file from a PBR texture set and registers it with the AssetManager.
         * If outputMaterialPath is empty, saves as "<Directory>/M_<BaseName>.exmat".
         * Returns the canonical path of the generated material.
         */
        static std::string CreatePBRMaterial(const PBRTextureSet& textureSet, const std::string& outputMaterialPath = "");

        /**
         * Creates (or reuses) a shared Master PBR Material (MM_PBR_Opaque.exmat, MM_PBR_Masked.exmat,
         * or MM_PBR_Translucent.exmat) in masterDirectory for lightweight Material Instances.
         */
        static std::string EnsureMasterPBRMaterial(
            const std::string& masterDirectory,
            bool alphaMasked = false,
            bool translucent = false,
            bool twoSided = false
        );

        /**
         * Generates a lightweight Material Instance (MI_<BaseName>.exmat) inheriting from parentMasterPath
         * with only overridden parameters and textures marked override=true.
         */
        static std::string CreateMaterialInstance(
            const PBRTextureSet& textureSet,
            const std::string& parentMasterPath,
            const std::string& outputInstancePath = ""
        );

        /**
         * Compresses a texture (.png/.jpg/.tga/.bmp) to a hardware-ready DX10 .dds file
         * (BC7_UNORM_SRGB for Albedo/Emissive, BC5_UNORM for Normal, BC4_UNORM for Roughness/Metallic/AO, BC7_UNORM for ORM).
         */
        static std::string CompressTextureToDDSForPipeline(
            const std::string& sourceTexturePath,
            ETextureMapType mapType,
            bool generateMipmaps = true,
            const std::string& outputDirectory = ""
        );

        /**
         * Packs Ambient Occlusion (R), Roughness (G), and Metallic (B) into a single ORM texture file.
         */
        static std::string PackORMTexture(const std::string& aoPath, const std::string& roughnessPath, const std::string& metallicPath, const std::string& outputPath);

        /**
         * Looks for an existing or creates a matching PBR material (e.g. M_<MeshName>.exmat) and assigns it to the mesh entity.
         */
        static bool AutoAssignPBRMaterialToMesh(Entity entity, const std::string& meshPath);

        /**
         * Automatically generates and fits a collision shape (Box, Sphere, Capsule, Convex Hull) and Rigidbody to an entity.
         */
        static bool AutoGenerateCollision(Entity entity, const std::string& meshPath, const AutoColliderSettings& settings = {});

        /**
         * Automatically generates LODs for a mesh (LOD0: 100%, LOD1: 60%, LOD2: 35%, LOD3: 15%),
         * saves the LOD files, and assigns them to the MeshRendererComponent.
         */
        static bool AutoGenerateMeshLODs(Entity entity, const std::string& meshPath, const std::vector<float>& ratios = { 0.60f, 0.35f, 0.15f }, const std::vector<float>& distances = { 15.0f, 35.0f, 60.0f });

        /**
         * Complete all-in-one Smart Import Automation for a mesh:
         * 1. Fits and adds collision (Box/ConvexHull/Sphere)
         * 2. Finds/creates and links matching PBR material
         * 3. Generates and links LODs (LOD1: 50%, LOD2: 20%)
         */
        static bool ProcessMeshAutomations(Entity entity, const std::string& meshPath, bool generateCollision = true, bool generateLODs = true, bool autoAssignMaterial = true, const AutoColliderSettings& colliderSettings = {});

        /**
         * Complete One-Step Skeletal Character Importer (UE5-style):
         * Extracts Skeletal Mesh, Skeleton (.exskel), all embedded Animation Clips (.exanim with optional compression),
         * PBR Materials (.exmat), auto-fitted Ragdoll Physics Asset (.exphysasset), and optional Character .exprefab.
         */
        static SkeletalImportResult ImportSkeletalCharacterZeroTouch(
            const std::string& meshPath,
            const ImportProfile& profile = ImportProfile::GetCharacterProfile(),
            PipelineProgressCallback progressCb = nullptr,
            bool createCharacterPrefab = true,
            const std::string& outputDirOverride = ""
        );

        /**
         * Combines multiple imported mesh files (.fbx/.obj/.gltf/.glb/.exmesh) into a single
         * multi-material .exmesh asset (+ .meta, optional LODs & materials), applying UniformScale & AxisConversion.
         */
        static std::string MergeMeshesToExMesh(
            const std::vector<std::string>& meshPaths,
            const std::string& outputExmeshPath,
            const ImportProfile& profile = ImportProfile::GetDefault(),
            PipelineProgressCallback progressCb = nullptr
        );

        /**
         * UE5-style Import Into Level / Scene Hierarchy Importer:
         * Splits multi-node .gltf/.glb/.fbx/.dae scenes into deduplicated local-space .exmesh assets,
         * extracts .exmat PBR materials & textures, optionally generates .exprefab, and places all nodes
         * with parent/child transforms & colliders into targetScene.
         */
        static SceneHierarchyImportResult ImportSceneHierarchy(
            const SceneHierarchyImportOptions& options,
            Scene* targetScene = nullptr,
            PipelineProgressCallback progressCb = nullptr
        );

        /**
         * Stores / retrieves the external SourceFilePath (e.g. Blender export outside Content/) inside .meta.
         */
        static bool SetAssetSourceFile(const std::string& assetPath, const std::string& sourceFilePath);
        static std::string GetAssetSourceFile(const std::string& assetPath);

        /**
         * UE5-style One-Click Reimport / Reimport With New File:
         * Copies any updated external source file, re-runs Zero-Touch material/LOD/skeleton/collider
         * generation preserving the exact existing AssetHandle, and reloads AssetManager + GPU + Scene caches.
         */
        static ReimportResult ReimportAsset(
            const std::string& assetPath,
            const std::string& newSourceFile = "",
            PipelineProgressCallback progressCb = nullptr
        );
    };

}
