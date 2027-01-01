#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/UUID.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Core/ScriptableAsset.h"
#include "Engivix/Core/VFS.h"
#include <string>
#include <memory>
#include <unordered_map>
#include <vector>
#include <mutex>
#include <filesystem>
#include <list>
#include <unordered_set>

namespace Engivix {

    // ────── Forward declarations ──────
    class Texture2D;
    class TextureCube;
    class Texture3D;
    class Mesh;
    class Shader;
    class MaterialAsset;
    class BlueprintAsset;
    class ScriptableAsset;

    // ────── Asset Type Enum ──────

    enum class AssetType : uint8_t {
        Unknown = 0,
        Texture2D,
        TextureCube,
        Texture3D,
        Mesh,
        Shader,
        Material,
        Blueprint,
        Scriptable,
        UI,
        Animation,
        Count
    };

    // ────── Typed Asset Handle ──────

    template<AssetType AT>
    struct TypedAssetHandle {
        AssetHandle Handle = 0;
        TypedAssetHandle() = default;
        explicit TypedAssetHandle(AssetHandle h) : Handle(h) {}
        explicit operator bool() const { return Handle != 0; }
        bool operator==(const TypedAssetHandle& o) const { return Handle == o.Handle; }
    };

    // ────── Trait: Map AssetType → C++ type ──────

    template<AssetType AT> struct AssetTypeTraits {};
    template<> struct AssetTypeTraits<AssetType::Texture2D>  { using Type = Texture2D;      };
    template<> struct AssetTypeTraits<AssetType::TextureCube> { using Type = TextureCube;     };
    template<> struct AssetTypeTraits<AssetType::Texture3D>   { using Type = Texture3D;       };
    template<> struct AssetTypeTraits<AssetType::Mesh>       { using Type = Mesh;            };
    template<> struct AssetTypeTraits<AssetType::Shader>     { using Type = Shader;          };
    template<> struct AssetTypeTraits<AssetType::Material>   { using Type = MaterialAsset;    };
    template<> struct AssetTypeTraits<AssetType::Blueprint>  { using Type = BlueprintAsset;   };
    template<> struct AssetTypeTraits<AssetType::Scriptable> { using Type = ScriptableAsset;  };

    template<AssetType AT>
    using AssetOfType = typename AssetTypeTraits<AT>::Type;

    // ────── AssetManager ──────

    class ENGIVIX_API AssetManager {
    public:
        // ────── Registration ──────

        static AssetHandle ImportAsset(const std::string& path);
        static void ImportAsset(AssetHandle handle, const std::string& path);
        static AssetHandle ImportTextureCube(const std::vector<std::string>& paths);
        static void ImportTextureCube(AssetHandle handle, const std::vector<std::string>& paths);

        // ────── Generic Asset Access ──────

        template<AssetType AT>
        static Ref<AssetOfType<AT>> GetAsset(AssetHandle handle);

        // ────── Typed Convenience (backward compat) ──────

        static Ref<Texture2D>      GetTexture2D(AssetHandle handle);
        static Ref<TextureCube>    GetTextureCube(AssetHandle handle);
        static Ref<Texture3D>      GetTexture3D(AssetHandle handle);
        static Ref<Mesh>           GetMesh(AssetHandle handle);
        static Ref<Shader>         GetShader(AssetHandle handle);
        static Ref<MaterialAsset>  GetMaterial(AssetHandle handle);
        static Ref<BlueprintAsset> GetBlueprint(AssetHandle handle);
        static Ref<ScriptableAsset> GetScriptable(AssetHandle handle);

        // ────── Async Loading ──────

        static void LoadAsync(AssetHandle handle);
        static void OnUpdate(float deltaTime = 1.0f / 60.0f);
        static bool IsLoading(AssetHandle handle);
        static bool IsAnyAssetLoading();
        static float GetLoadingProgress(AssetHandle handle);
        static void MockLoadingState(AssetHandle handle, bool loading, float progress = 0.0f);
        static uint64_t GetAssetRevision();
        static uint64_t GetHandleRevision(AssetHandle handle);
        static void MarkHandleDirty(AssetHandle handle);
        static void ReloadAsset(AssetHandle handle);

        using FOnAssetReloaded = std::function<void(AssetHandle)>;
        static void RegisterOnAssetReloaded(FOnAssetReloaded callback);

        // ────── Dependency Tracking ──────

        static void AddDependency(AssetHandle dependent, AssetHandle dependency);
        static void ClearDependencies(AssetHandle dependent);
        static std::vector<AssetHandle> GetDependents(AssetHandle handle);
        static std::vector<AssetHandle> GetDependencies(AssetHandle handle);

        // ────── Memory Budget, Cleanup & Garbage Collection ──────

        static void Shutdown();
        static void Clear();
        static size_t ClearProjectAssets(const std::string& projectRoot = "");
        static void SetCacheCapacity(size_t capacity);
        static size_t GetCacheCapacity();

        static void SetMemoryBudget(size_t bytes);
        static size_t GetMemoryBudget();
        static void SetMemoryBudgetMB(size_t megabytes);
        static size_t GetMemoryBudgetMB();

        static size_t GetTotalMemoryUsage();
        static size_t GetTotalMemoryUsageMB();

        static size_t CollectUnusedAssets();
        static void RemoveAsset(AssetHandle handle);
        static size_t GetLoadedAssetCount();
        static void ForEachLoadedAsset(const std::function<void(AssetHandle, const Ref<Asset>&)>& callback);

        // ────── Query ──────

        static std::string GetPath(AssetHandle handle);
        static void OnAssetMoved(AssetHandle handle, const std::string& newPath);
        static std::vector<std::string> GetCubePaths(AssetHandle handle);
        static std::recursive_mutex& GetMutex();
        static Ref<MaterialAsset> FindMaterialByName(const std::string& name);

        // ────── Direct Cache Injection ──────

        // Insert a pre-built asset directly into the loaded-assets cache,
        // bypassing the normal disk-read path. Use when the asset data is
        // already in memory (e.g. procedurally generated or just written to
        // disk) to avoid a redundant async reload and placeholder flickering.
        static void AddAssetToCache(AssetHandle handle, Ref<Asset> asset);
        static bool IsAssetLoaded(AssetHandle handle);

        // ────── Asset Locking & Lifecycle Hooks ──────
        static void LockAsset(AssetHandle handle);
        static void UnlockAsset(AssetHandle handle);
        static bool IsAssetLocked(AssetHandle handle);

        using FOnAssetReleased = std::function<void(AssetHandle)>;
        static void RegisterOnAssetReleased(FOnAssetReleased callback);


    private:
        // Per-type loading helpers (implemented in .cpp)
        static Ref<Asset> LoadTypedAsset(AssetHandle handle, AssetType type);
        static void RecordAccess(AssetHandle handle);

        static std::unordered_map<AssetHandle, Ref<Asset>> s_Assets;
        // Snapshot each cached asset's accounted size so total usage stays O(1).
        static std::unordered_map<AssetHandle, size_t> s_CachedAssetMemoryUsage;
        static size_t s_TotalMemoryUsage;
        static void CacheAsset(AssetHandle handle, Ref<Asset> asset);
        static bool EraseCachedAsset(AssetHandle handle);
        static std::unordered_map<AssetHandle, std::string> s_Registry;
        static std::unordered_map<AssetHandle, std::vector<std::string>> s_CubeRegistry;
        static std::unordered_map<AssetHandle, uint32_t> s_3DRegistry;    // handle -> depth slices
        static std::unordered_map<AssetHandle, std::filesystem::file_time_type> s_LastWriteTimes;
        static std::unordered_map<AssetHandle, std::vector<AssetHandle>> s_Dependents;
        static std::recursive_mutex s_Mutex;

        static std::unordered_set<AssetHandle> s_LockedAssets;
        static std::vector<FOnAssetReleased> s_OnAssetReleasedCallbacks;

        static std::list<AssetHandle> s_LruList;
        static std::unordered_map<AssetHandle, std::list<AssetHandle>::iterator> s_LruMap;
        static size_t s_MemoryBudget;
        static size_t s_CacheCapacity;
    };

    // ═══════════════════════════════════════════════════════════════
    //  Template implementation (inline — delegates to LoadTypedAsset)
    // ═══════════════════════════════════════════════════════════════

    template<AssetType AT>
    Ref<AssetOfType<AT>> AssetManager::GetAsset(AssetHandle handle) {
        if (handle == 0) return nullptr;

        AssetType type = AT;
        Ref<Asset> asset = LoadTypedAsset(handle, type);
        return dynamic_pointer_cast<AssetOfType<AT>>(asset);
    }

}
