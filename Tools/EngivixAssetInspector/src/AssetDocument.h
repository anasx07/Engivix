#pragma once

#include <Engivix/Audio/AudioCue.h>
#include <Engivix/Animation/SkeletalAnimation.h>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Engivix::Tools {

    enum class AssetKind {
        Unknown = 0,
        Material,   // .exmat
        Animation,  // .exanim
        AudioCue    // .excue
    };

    struct MaterialInspectorData {
        glm::vec4 AlbedoColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        glm::vec4 EmissiveColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        float Roughness = 0.5f;
        float Metallic = 0.0f;
        float EmissiveIntensity = 0.0f;
        float Opacity = 1.0f;
        float OpacityMaskClipValue = 0.5f;

        int BlendMode = 0;     // 0=Opaque, 1=Masked, 2=Translucent, 3=Additive
        int ShadingModel = 0;  // 0=DefaultLit, 1=Unlit, 2=Subsurface, 3=ClearCoat, 4=TwoSidedFoliage
        bool TwoSided = false;

        std::string ShaderPath;
        std::string AlbedoMap;
        std::string NormalMap;
        std::string RoughnessMap;
        std::string MetallicMap;
        std::string AOMap;
        std::string EmissiveMap;
    };

    struct AnimInspectorData {
        std::string Name;
        std::string SourceMeshPath;
        float DurationSeconds = 0.0f;
        float FPS = 30.0f;
        float TotalFrames = 0.0f;
        bool Compressed = false;
        bool RootMotion = false;

        size_t ChannelCount = 0;
        size_t TotalPosKeys = 0;
        size_t TotalRotKeys = 0;
        size_t TotalScaleKeys = 0;
        std::vector<std::string> BoneNames;
        std::vector<Engivix::AnimNotifyEvent> Notifies;

        bool IsCookedInDDC = false;
        uint64_t DDCHash = 0;
        size_t FileSizeBytes = 0;
    };

    struct AssetDocument {
        std::string FilePath;
        std::string DisplayName;
        AssetKind Kind = AssetKind::Unknown;
        bool Dirty = false;
        bool ExternalChangeDetected = false;
        std::filesystem::file_time_type LastWriteTime{};
        std::string LastError;

        // Raw JSON preserved so saving never destroys unknown keys (e.g. Material Graph or 50k anim tracks).
        nlohmann::json RawJson;

        MaterialInspectorData Material;
        AnimInspectorData Anim;
        Engivix::AudioCueAsset AudioCue;

        static AssetKind DetectKind(const std::filesystem::path& path);
        static const char* KindTag(AssetKind kind);
        static const char* KindLabel(AssetKind kind);

        bool Load(const std::string& path);
        bool Save();
        bool Reload();

        // Sync structured fields back into RawJson before save or JSON preview.
        void SyncToRawJson();

        // Apply edited JSON text (from SCodeEditor) back into structured data.
        // For .exanim, preserves existing "tracks" if omitted in the compact JSON preview.
        bool ApplyJsonText(const std::string& jsonText, std::string& outError);

        // Build formatted JSON for SCodeEditor (compact for .exanim so 50k keyframes never freeze UI).
        std::string BuildPreviewJson() const;

        // Check if file mtime changed on disk since Load/Save.
        bool HasDiskModification() const;

        // Recompute DerivedDataCache status for .exanim.
        void RefreshAnimDDCStatus();

        // Cook current .exanim to DerivedDataCache (ENGANIM1 binary).
        bool CookAnimToDDC(std::string& outStatus);

        // Apply 1-click PBR presets to Material.
        void ApplyMaterialPreset(const std::string& presetName);

        // Create a starter .excue file on disk and load it.
        bool CreateStarterAudioCue(const std::string& targetPath);
    };

} // namespace Engivix::Tools
