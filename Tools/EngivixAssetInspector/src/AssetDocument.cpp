#include "AssetDocument.h"

#include "EngivixUI/Runtime/Core/Interfaces/IUIFileSystem.h"
#include <Engivix/Core/DerivedDataCache.h>
#include <Engivix/Core/Log.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace Engivix::Tools {

    namespace {
        std::string ToLowerAscii(std::string s) {
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return s;
        }

        glm::vec4 ReadColorArray(const nlohmann::json& arr, const glm::vec4& fallback) {
            if (!arr.is_array() || arr.size() < 3) return fallback;
            glm::vec4 c = fallback;
            if (arr[0].is_number()) c.r = arr[0].get<float>();
            if (arr[1].is_number()) c.g = arr[1].get<float>();
            if (arr[2].is_number()) c.b = arr[2].get<float>();
            if (arr.size() >= 4 && arr[3].is_number()) c.a = arr[3].get<float>();
            return c;
        }

        nlohmann::json WriteColorArray(const glm::vec4& c) {
            return nlohmann::json::array({ c.r, c.g, c.b, c.a });
        }

        float ReadScalarParam(const nlohmann::json& j, const char* key, float fallback) {
            if (j.contains("Parameters") && j["Parameters"].is_object() && j["Parameters"].contains(key)) {
                const auto& p = j["Parameters"][key];
                if (p.is_object() && p.contains("value") && p["value"].is_number()) {
                    return p["value"].get<float>();
                }
                if (p.is_number()) {
                    return p.get<float>();
                }
            }
            if (j.contains(key) && j[key].is_number()) {
                return j[key].get<float>();
            }
            return fallback;
        }

        glm::vec4 ReadColorParam(const nlohmann::json& j, const char* key, const glm::vec4& fallback) {
            if (j.contains("Parameters") && j["Parameters"].is_object() && j["Parameters"].contains(key)) {
                const auto& p = j["Parameters"][key];
                if (p.is_object() && p.contains("value") && p["value"].is_array()) {
                    return ReadColorArray(p["value"], fallback);
                }
                if (p.is_array()) {
                    return ReadColorArray(p, fallback);
                }
            }
            if (j.contains(key) && j[key].is_array()) {
                return ReadColorArray(j[key], fallback);
            }
            return fallback;
        }

        std::string ReadTextureSlot(const nlohmann::json& j, const char* texKey, const char* topKey, const char* paramKey) {
            if (j.contains("Textures") && j["Textures"].is_object() && j["Textures"].contains(texKey) && j["Textures"][texKey].is_string()) {
                return j["Textures"][texKey].get<std::string>();
            }
            if (j.contains(topKey) && j[topKey].is_string()) {
                return j[topKey].get<std::string>();
            }
            if (j.contains("Parameters") && j["Parameters"].is_object() && j["Parameters"].contains(paramKey)) {
                const auto& p = j["Parameters"][paramKey];
                if (p.is_object()) {
                    if (p.contains("path") && p["path"].is_string()) return p["path"].get<std::string>();
                    if (p.contains("value") && p["value"].is_string()) return p["value"].get<std::string>();
                }
            }
            return {};
        }

        void WriteTextureSlot(nlohmann::json& j, const char* texKey, const char* topKey, const char* paramKey, const std::string& value) {
            if (!j.contains("Textures") || !j["Textures"].is_object()) {
                j["Textures"] = nlohmann::json::object();
            }
            if (!j.contains("Parameters") || !j["Parameters"].is_object()) {
                j["Parameters"] = nlohmann::json::object();
            }

            if (value.empty()) {
                j["Textures"].erase(texKey);
                j.erase(topKey);
                if (j["Parameters"].contains(paramKey) && j["Parameters"][paramKey].is_object() &&
                    j["Parameters"][paramKey].value("type", "") == "Texture") {
                    j["Parameters"].erase(paramKey);
                }
            } else {
                j["Textures"][texKey] = value;
                j[topKey] = value;
                j["Parameters"][paramKey] = {
                    { "type", "Texture" },
                    { "value", value },
                    { "path", value }
                };
            }
        }
    }

    AssetKind AssetDocument::DetectKind(const std::filesystem::path& path) {
        const std::string ext = ToLowerAscii(path.extension().string());
        if (ext == ".exmat") return AssetKind::Material;
        if (ext == ".exanim") return AssetKind::Animation;
        if (ext == ".excue") return AssetKind::AudioCue;
        return AssetKind::Unknown;
    }

    const char* AssetDocument::KindTag(AssetKind kind) {
        switch (kind) {
            case AssetKind::Material:  return "EXMAT";
            case AssetKind::Animation: return "EXANIM";
            case AssetKind::AudioCue:  return "EXCUE";
            default:                   return "ASSET";
        }
    }

    const char* AssetDocument::KindLabel(AssetKind kind) {
        switch (kind) {
            case AssetKind::Material:  return "Material (.exmat)";
            case AssetKind::Animation: return "Animation (.exanim)";
            case AssetKind::AudioCue:  return "Audio Cue (.excue)";
            default:                   return "Unknown Asset";
        }
    }

    bool AssetDocument::Load(const std::string& path) {
        LastError.clear();
        ExternalChangeDetected = false;

        std::filesystem::path fsPath(path);
        const AssetKind detected = DetectKind(fsPath);
        if (detected == AssetKind::Unknown) {
            LastError = "Unsupported file extension (expected .exmat, .exanim, or .excue).";
            return false;
        }

        // Read arbitrary user-dropped absolute disk files directly (avoids false VFS path-traversal errors);
        // use EngivixUI's decoupled IUIFileSystem for relative / virtual mount paths.
        std::vector<uint8_t> bytes;
        std::error_code existsEc;
        if (fsPath.is_absolute() && std::filesystem::exists(fsPath, existsEc)) {
            std::ifstream in(fsPath, std::ios::binary);
            if (!in.is_open()) {
                LastError = "Failed to open file: " + path;
                return false;
            }
            bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        } else {
            bytes = Engivix::UI::GetUIFileSystem().ReadFile(path);
            if (bytes.empty()) {
                std::ifstream in(fsPath, std::ios::binary);
                if (!in.is_open()) {
                    LastError = "Failed to open file: " + path;
                    return false;
                }
                bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
        }

        if (bytes.empty()) {
            LastError = "Asset file is empty: " + path;
            return false;
        }

        nlohmann::json parsed;
        try {
            parsed = nlohmann::json::parse(bytes.begin(), bytes.end());
        } catch (const std::exception& e) {
            LastError = std::string("JSON parse error: ") + e.what();
            return false;
        }

        FilePath = fsPath.lexically_normal().string();
        DisplayName = fsPath.filename().string();
        Kind = detected;
        RawJson = std::move(parsed);
        Dirty = false;

        std::error_code ec;
        LastWriteTime = std::filesystem::last_write_time(fsPath, ec);

        if (Kind == AssetKind::Material) {
            Material = MaterialInspectorData{};
            Material.AlbedoColor = ReadColorParam(RawJson, "AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f });
            Material.EmissiveColor = ReadColorParam(RawJson, "EmissiveColor", { 0.0f, 0.0f, 0.0f, 1.0f });
            Material.Roughness = std::clamp(ReadScalarParam(RawJson, "Roughness", 0.5f), 0.0f, 1.0f);
            Material.Metallic = std::clamp(ReadScalarParam(RawJson, "Metallic", 0.0f), 0.0f, 1.0f);
            Material.EmissiveIntensity = std::max(0.0f, ReadScalarParam(RawJson, "EmissiveIntensity", 0.0f));
            Material.Opacity = std::clamp(ReadScalarParam(RawJson, "Opacity", 1.0f), 0.0f, 1.0f);
            Material.ShaderPath = RawJson.value("ShaderPath", std::string{});

            if (RawJson.contains("Properties") && RawJson["Properties"].is_object()) {
                const auto& props = RawJson["Properties"];
                Material.BlendMode = std::clamp(props.value("BlendMode", 0), 0, 3);
                Material.ShadingModel = std::clamp(props.value("ShadingModel", 0), 0, 4);
                Material.TwoSided = props.value("TwoSided", false);
                Material.OpacityMaskClipValue = std::clamp(props.value("OpacityMaskClipValue", 0.5f), 0.0f, 1.0f);
            }

            Material.AlbedoMap    = ReadTextureSlot(RawJson, "Albedo",    "AlbedoMapPath",    "AlbedoMap");
            Material.NormalMap    = ReadTextureSlot(RawJson, "Normal",    "NormalMapPath",    "NormalMap");
            Material.RoughnessMap = ReadTextureSlot(RawJson, "Roughness", "RoughnessMapPath", "RoughnessMap");
            Material.MetallicMap  = ReadTextureSlot(RawJson, "Metallic",  "MetallicMapPath",  "MetallicMap");
            Material.AOMap        = ReadTextureSlot(RawJson, "AO",        "AOMapPath",        "AOMap");
            Material.EmissiveMap  = ReadTextureSlot(RawJson, "Emissive",  "EmissiveMapPath",  "EmissiveMap");
        } else if (Kind == AssetKind::Animation) {
            Anim = AnimInspectorData{};
            Anim.FileSizeBytes = bytes.size();
            Anim.Name = RawJson.value("name", fsPath.stem().string());
            Anim.DurationSeconds = RawJson.value("duration", 0.0f);
            Anim.FPS = RawJson.value("fps", 30.0f);
            Anim.Compressed = RawJson.value("compressed", false);
            Anim.RootMotion = RawJson.value("root_motion", false);

            if (RawJson.contains("Metadata") && RawJson["Metadata"].is_object()) {
                const auto& meta = RawJson["Metadata"];
                if (Anim.Name.empty()) Anim.Name = meta.value("AnimationName", fsPath.stem().string());
                if (Anim.DurationSeconds <= 0.0f) Anim.DurationSeconds = meta.value("Duration", 0.0f);
                if (meta.contains("FPS") && meta["FPS"].is_number()) Anim.FPS = meta["FPS"].get<float>();
                Anim.TotalFrames = meta.value("TotalFrames", Anim.DurationSeconds * Anim.FPS);
                Anim.SourceMeshPath = meta.value("SourceMeshPath", meta.value("AnimationPath", std::string{}));
                Anim.Compressed = meta.value("Compressed", Anim.Compressed);
            } else {
                Anim.TotalFrames = Anim.DurationSeconds * Anim.FPS;
            }

            if (RawJson.contains("tracks") && RawJson["tracks"].is_object()) {
                Anim.ChannelCount = RawJson["tracks"].size();
                for (auto it = RawJson["tracks"].begin(); it != RawJson["tracks"].end(); ++it) {
                    Anim.BoneNames.push_back(it.key());
                    const auto& ch = it.value();
                    if (ch.is_object()) {
                        if (ch.contains("positions") && ch["positions"].is_array()) Anim.TotalPosKeys += ch["positions"].size();
                        if (ch.contains("rotations") && ch["rotations"].is_array()) Anim.TotalRotKeys += ch["rotations"].size();
                        if (ch.contains("scales") && ch["scales"].is_array()) Anim.TotalScaleKeys += ch["scales"].size();
                    }
                }
                std::sort(Anim.BoneNames.begin(), Anim.BoneNames.end());
            }

            const nlohmann::json* notifiesArr = nullptr;
            if (RawJson.contains("notifies") && RawJson["notifies"].is_array() && !RawJson["notifies"].empty()) {
                notifiesArr = &RawJson["notifies"];
            } else if (RawJson.contains("Notifies") && RawJson["Notifies"].is_array()) {
                notifiesArr = &RawJson["Notifies"];
            } else if (RawJson.contains("notifies") && RawJson["notifies"].is_array()) {
                notifiesArr = &RawJson["notifies"];
            }

            if (notifiesArr) {
                for (const auto& item : *notifiesArr) {
                    if (!item.is_object()) continue;
                    Engivix::AnimNotifyEvent ev;
                    ev.Name = item.value("Name", item.value("name", std::string("Notify")));
                    ev.TimeStamp = item.value("TimeStamp", item.value("time", 0.0f));
                    ev.Payload = item.value("Payload", item.value("payload", std::string{}));
                    Anim.Notifies.push_back(std::move(ev));
                }
            }

            RefreshAnimDDCStatus();
        } else if (Kind == AssetKind::AudioCue) {
            Engivix::AudioCueAsset cue;
            if (!Engivix::AudioCueAsset::LoadFromFile(FilePath, cue)) {
                LastError = "Failed to parse AudioCue (.excue): " + FilePath;
                return false;
            }
            AudioCue = std::move(cue);
        }

        return true;
    }

    void AssetDocument::SyncToRawJson() {
        if (Kind == AssetKind::Material) {
            if (!RawJson.is_object()) RawJson = nlohmann::json::object();
            if (!RawJson.contains("Version")) RawJson["Version"] = 1;
            if (!RawJson.contains("Parameters") || !RawJson["Parameters"].is_object()) {
                RawJson["Parameters"] = nlohmann::json::object();
            }
            if (!RawJson.contains("Properties") || !RawJson["Properties"].is_object()) {
                RawJson["Properties"] = nlohmann::json::object();
            }

            // Keep both top-level and Parameters in sync (Engine MaterialSerializer + legacy loaders both work cleanly)
            RawJson["AlbedoColor"] = WriteColorArray(Material.AlbedoColor);
            RawJson["Parameters"]["AlbedoColor"] = {
                { "type", "Color" },
                { "value", WriteColorArray(Material.AlbedoColor) }
            };

            RawJson["EmissiveColor"] = WriteColorArray(Material.EmissiveColor);
            RawJson["Parameters"]["EmissiveColor"] = {
                { "type", "Color" },
                { "value", WriteColorArray(Material.EmissiveColor) }
            };

            RawJson["Roughness"] = Material.Roughness;
            RawJson["Parameters"]["Roughness"] = { { "type", "Scalar" }, { "value", Material.Roughness } };

            RawJson["Metallic"] = Material.Metallic;
            RawJson["Parameters"]["Metallic"] = { { "type", "Scalar" }, { "value", Material.Metallic } };

            RawJson["EmissiveIntensity"] = Material.EmissiveIntensity;
            RawJson["Parameters"]["EmissiveIntensity"] = { { "type", "Scalar" }, { "value", Material.EmissiveIntensity } };

            RawJson["Opacity"] = Material.Opacity;
            RawJson["Parameters"]["Opacity"] = { { "type", "Scalar" }, { "value", Material.Opacity } };

            if (!Material.ShaderPath.empty()) {
                RawJson["ShaderPath"] = Material.ShaderPath;
            }

            RawJson["Properties"]["BlendMode"] = Material.BlendMode;
            RawJson["Properties"]["ShadingModel"] = Material.ShadingModel;
            RawJson["Properties"]["TwoSided"] = Material.TwoSided;
            RawJson["Properties"]["OpacityMaskClipValue"] = Material.OpacityMaskClipValue;

            WriteTextureSlot(RawJson, "Albedo",    "AlbedoMapPath",    "AlbedoMap",    Material.AlbedoMap);
            WriteTextureSlot(RawJson, "Normal",    "NormalMapPath",    "NormalMap",    Material.NormalMap);
            WriteTextureSlot(RawJson, "Roughness", "RoughnessMapPath", "RoughnessMap", Material.RoughnessMap);
            WriteTextureSlot(RawJson, "Metallic",  "MetallicMapPath",  "MetallicMap",  Material.MetallicMap);
            WriteTextureSlot(RawJson, "AO",        "AOMapPath",        "AOMap",        Material.AOMap);
            WriteTextureSlot(RawJson, "Emissive",  "EmissiveMapPath",  "EmissiveMap",  Material.EmissiveMap);
        } else if (Kind == AssetKind::Animation) {
            if (!RawJson.is_object()) RawJson = nlohmann::json::object();
            RawJson["name"] = Anim.Name;
            RawJson["fps"] = Anim.FPS;
            RawJson["root_motion"] = Anim.RootMotion;
            if (RawJson.contains("Metadata") && RawJson["Metadata"].is_object()) {
                RawJson["Metadata"]["AnimationName"] = Anim.Name;
                RawJson["Metadata"]["FPS"] = Anim.FPS;
                RawJson["Metadata"]["TicksPerSecond"] = Anim.FPS;
            }

            nlohmann::json notifiesJson = nlohmann::json::array();
            for (const auto& n : Anim.Notifies) {
                notifiesJson.push_back({
                    { "Name", n.Name },
                    { "TimeStamp", n.TimeStamp },
                    { "Payload", n.Payload }
                });
            }
            RawJson["Notifies"] = notifiesJson;
            RawJson["notifies"] = notifiesJson;
        } else if (Kind == AssetKind::AudioCue) {
            nlohmann::json j;
            j["Version"] = 1;
            j["Name"] = AudioCue.Name;
            j["Category"] = AudioCue.Category;
            j["Bus"] = Engivix::AudioMixer::AudioBusToString(AudioCue.Bus);
            j["VolumeMin"] = AudioCue.VolumeMin;
            j["VolumeMax"] = AudioCue.VolumeMax;
            j["PitchMin"] = AudioCue.PitchMin;
            j["PitchMax"] = AudioCue.PitchMax;
            j["AvoidLastIndex"] = AudioCue.AvoidLastIndex;
            j["CooldownSeconds"] = AudioCue.CooldownSeconds;
            j["MaxConcurrentVoices"] = AudioCue.MaxConcurrentVoices;
            j["Is3D"] = AudioCue.Is3D;
            j["MinDistance"] = AudioCue.MinDistance;
            j["MaxDistance"] = AudioCue.MaxDistance;

            nlohmann::json vars = nlohmann::json::array();
            for (const auto& v : AudioCue.Variants) {
                vars.push_back({
                    { "SoundPath", v.SoundPath },
                    { "Weight", v.Weight },
                    { "VolumeScale", v.VolumeScale },
                    { "PitchScale", v.PitchScale }
                });
            }
            j["Variants"] = std::move(vars);
            RawJson = std::move(j);
        }
    }

    bool AssetDocument::Save() {
        LastError.clear();
        if (FilePath.empty() || Kind == AssetKind::Unknown) {
            LastError = "No active asset to save.";
            return false;
        }

        SyncToRawJson();

        if (Kind == AssetKind::AudioCue) {
            if (!AudioCue.SaveToFile(FilePath)) {
                LastError = "AudioCueAsset::SaveToFile failed.";
                return false;
            }
        } else {
            try {
                // Atomic write via temporary file to avoid partial JSON writes
                std::filesystem::path target(FilePath);
                std::filesystem::path tempPath = target;
                tempPath += ".tmp";

                {
                    std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
                    if (!out.is_open()) {
                        LastError = "Failed to open temporary file for writing: " + tempPath.string();
                        return false;
                    }
                    const std::string dumped = RawJson.dump(4);
                    out.write(dumped.data(), static_cast<std::streamsize>(dumped.size()));
                    out.flush();
                    if (!out.good()) {
                        LastError = "Disk write error while saving " + DisplayName;
                        return false;
                    }
                }

                std::error_code ec;
                std::filesystem::rename(tempPath, target, ec);
                if (ec) {
                    std::filesystem::copy_file(tempPath, target, std::filesystem::copy_options::overwrite_existing, ec);
                    std::filesystem::remove(tempPath, ec);
                    if (ec) {
                        LastError = "Failed to commit saved file: " + ec.message();
                        return false;
                    }
                }
            } catch (const std::exception& e) {
                LastError = std::string("Save failed: ") + e.what();
                return false;
            }
        }

        std::error_code ec;
        LastWriteTime = std::filesystem::last_write_time(FilePath, ec);
        Dirty = false;
        ExternalChangeDetected = false;

        if (Kind == AssetKind::Animation) {
            Engivix::AnimationClip::InvalidateCache(FilePath);
            RefreshAnimDDCStatus();
        }
        return true;
    }

    bool AssetDocument::Reload() {
        if (FilePath.empty()) return false;
        return Load(FilePath);
    }

    std::string AssetDocument::BuildPreviewJson() const {
        if (Kind == AssetKind::Unknown) return "{}";

        AssetDocument copy = *this;
        copy.SyncToRawJson();

        if (Kind == AssetKind::Animation) {
            // Compact AI-first JSON preview: omit massive 50k-keyframe "tracks" payload so SCodeEditor stays instant!
            nlohmann::json compact = copy.RawJson;
            if (compact.contains("tracks") && compact["tracks"].is_object()) {
                compact["_tracksSummary"] = {
                    { "note", "Keyframe tracks omitted in live preview (preserved intact on Save)" },
                    { "channels", Anim.ChannelCount },
                    { "posKeys", Anim.TotalPosKeys },
                    { "rotKeys", Anim.TotalRotKeys },
                    { "scaleKeys", Anim.TotalScaleKeys }
                };
                compact.erase("tracks");
            }
            return compact.dump(2);
        }

        return copy.RawJson.dump(2);
    }

    bool AssetDocument::ApplyJsonText(const std::string& jsonText, std::string& outError) {
        outError.clear();
        nlohmann::json parsed;
        try {
            parsed = nlohmann::json::parse(jsonText);
        } catch (const std::exception& e) {
            outError = std::string("Invalid JSON: ") + e.what();
            return false;
        }

        if (!parsed.is_object()) {
            outError = "Root JSON value must be an object.";
            return false;
        }

        if (Kind == AssetKind::Animation) {
            // Preserve original keyframe tracks if the compact preview omitted them
            if (!parsed.contains("tracks") && RawJson.contains("tracks")) {
                parsed["tracks"] = RawJson["tracks"];
            }
            parsed.erase("_tracksSummary");
        }

        RawJson = std::move(parsed);

        // Re-hydrate structured fields from RawJson without touching disk
        if (Kind == AssetKind::Material) {
            Material.AlbedoColor = ReadColorParam(RawJson, "AlbedoColor", Material.AlbedoColor);
            Material.EmissiveColor = ReadColorParam(RawJson, "EmissiveColor", Material.EmissiveColor);
            Material.Roughness = std::clamp(ReadScalarParam(RawJson, "Roughness", Material.Roughness), 0.0f, 1.0f);
            Material.Metallic = std::clamp(ReadScalarParam(RawJson, "Metallic", Material.Metallic), 0.0f, 1.0f);
            Material.EmissiveIntensity = std::max(0.0f, ReadScalarParam(RawJson, "EmissiveIntensity", Material.EmissiveIntensity));
            Material.Opacity = std::clamp(ReadScalarParam(RawJson, "Opacity", Material.Opacity), 0.0f, 1.0f);
            if (RawJson.contains("Properties") && RawJson["Properties"].is_object()) {
                const auto& props = RawJson["Properties"];
                Material.BlendMode = std::clamp(props.value("BlendMode", Material.BlendMode), 0, 3);
                Material.ShadingModel = std::clamp(props.value("ShadingModel", Material.ShadingModel), 0, 4);
                Material.TwoSided = props.value("TwoSided", Material.TwoSided);
                Material.OpacityMaskClipValue = std::clamp(props.value("OpacityMaskClipValue", Material.OpacityMaskClipValue), 0.0f, 1.0f);
            }
            Material.AlbedoMap    = ReadTextureSlot(RawJson, "Albedo",    "AlbedoMapPath",    "AlbedoMap");
            Material.NormalMap    = ReadTextureSlot(RawJson, "Normal",    "NormalMapPath",    "NormalMap");
            Material.RoughnessMap = ReadTextureSlot(RawJson, "Roughness", "RoughnessMapPath", "RoughnessMap");
            Material.MetallicMap  = ReadTextureSlot(RawJson, "Metallic",  "MetallicMapPath",  "MetallicMap");
            Material.AOMap        = ReadTextureSlot(RawJson, "AO",        "AOMapPath",        "AOMap");
            Material.EmissiveMap  = ReadTextureSlot(RawJson, "Emissive",  "EmissiveMapPath",  "EmissiveMap");
        } else if (Kind == AssetKind::Animation) {
            Anim.Name = RawJson.value("name", Anim.Name);
            Anim.FPS = RawJson.value("fps", Anim.FPS);
            Anim.RootMotion = RawJson.value("root_motion", Anim.RootMotion);
            Anim.Notifies.clear();
            const nlohmann::json* arr = nullptr;
            if (RawJson.contains("Notifies") && RawJson["Notifies"].is_array()) arr = &RawJson["Notifies"];
            else if (RawJson.contains("notifies") && RawJson["notifies"].is_array()) arr = &RawJson["notifies"];
            if (arr) {
                for (const auto& item : *arr) {
                    if (!item.is_object()) continue;
                    Anim.Notifies.push_back({
                        item.value("Name", item.value("name", std::string("Notify"))),
                        item.value("TimeStamp", item.value("time", 0.0f)),
                        item.value("Payload", item.value("payload", std::string{}))
                    });
                }
            }
        } else if (Kind == AssetKind::AudioCue) {
            AudioCue.Name = RawJson.value("Name", AudioCue.Name);
            AudioCue.Category = RawJson.value("Category", AudioCue.Category);
            AudioCue.Bus = Engivix::AudioMixer::ParseAudioBus(RawJson.value("Bus", std::string("SFX")));
            AudioCue.VolumeMin = RawJson.value("VolumeMin", AudioCue.VolumeMin);
            AudioCue.VolumeMax = RawJson.value("VolumeMax", AudioCue.VolumeMax);
            AudioCue.PitchMin = RawJson.value("PitchMin", AudioCue.PitchMin);
            AudioCue.PitchMax = RawJson.value("PitchMax", AudioCue.PitchMax);
            AudioCue.AvoidLastIndex = RawJson.value("AvoidLastIndex", AudioCue.AvoidLastIndex);
            AudioCue.CooldownSeconds = RawJson.value("CooldownSeconds", AudioCue.CooldownSeconds);
            AudioCue.MaxConcurrentVoices = RawJson.value("MaxConcurrentVoices", AudioCue.MaxConcurrentVoices);
            AudioCue.Is3D = RawJson.value("Is3D", AudioCue.Is3D);
            AudioCue.MinDistance = RawJson.value("MinDistance", AudioCue.MinDistance);
            AudioCue.MaxDistance = RawJson.value("MaxDistance", AudioCue.MaxDistance);
            if (RawJson.contains("Variants") && RawJson["Variants"].is_array()) {
                AudioCue.Variants.clear();
                for (const auto& v : RawJson["Variants"]) {
                    if (!v.is_object()) continue;
                    Engivix::AudioCueVariant cv;
                    cv.SoundPath = v.value("SoundPath", std::string{});
                    cv.Weight = v.value("Weight", 1.0f);
                    cv.VolumeScale = v.value("VolumeScale", 1.0f);
                    cv.PitchScale = v.value("PitchScale", 1.0f);
                    AudioCue.Variants.push_back(std::move(cv));
                }
            }
        }

        Dirty = true;
        return true;
    }

    bool AssetDocument::HasDiskModification() const {
        if (FilePath.empty()) return false;
        std::error_code ec;
        if (!std::filesystem::exists(FilePath, ec)) return false;
        auto currentWrite = std::filesystem::last_write_time(FilePath, ec);
        if (ec) return false;
        return currentWrite != LastWriteTime;
    }

    void AssetDocument::RefreshAnimDDCStatus() {
        Anim.IsCookedInDDC = false;
        Anim.DDCHash = 0;
        if (Kind != AssetKind::Animation || FilePath.empty()) return;

        const uint64_t fileHash = Engivix::DerivedDataCache::ComputeFileHash(FilePath);
        if (fileHash == 0) return;
        Anim.DDCHash = Engivix::DerivedDataCache::ComputeStringHash("ENGANIM1_v1", fileHash);
        Anim.IsCookedInDDC = Engivix::DerivedDataCache::Contains("Animations", Anim.DDCHash);
    }

    bool AssetDocument::CookAnimToDDC(std::string& outStatus) {
        if (Kind != AssetKind::Animation || FilePath.empty()) {
            outStatus = "No .exanim file selected.";
            return false;
        }
        Engivix::AnimationClip::InvalidateCache(FilePath);
        auto clip = Engivix::AnimationClip::LoadFromFile(FilePath);
        if (!clip) {
            outStatus = "Failed to load/cook animation clip.";
            return false;
        }
        RefreshAnimDDCStatus();
        if (Anim.IsCookedInDDC) {
            outStatus = "Cooked binary ENGANIM1 stored in DerivedDataCache!";
            return true;
        }
        outStatus = "Loaded clip, but DDC entry was not created.";
        return false;
    }

    void AssetDocument::ApplyMaterialPreset(const std::string& presetName) {
        if (Kind != AssetKind::Material) return;
        if (presetName == "Matte Plastic") {
            Material.AlbedoColor = { 0.85f, 0.85f, 0.88f, 1.0f };
            Material.Roughness = 0.65f;
            Material.Metallic = 0.0f;
            Material.EmissiveIntensity = 0.0f;
            Material.BlendMode = 0;
            Material.Opacity = 1.0f;
        } else if (presetName == "Brushed Metal") {
            Material.AlbedoColor = { 0.72f, 0.75f, 0.78f, 1.0f };
            Material.Roughness = 0.28f;
            Material.Metallic = 0.95f;
            Material.EmissiveIntensity = 0.0f;
            Material.BlendMode = 0;
            Material.Opacity = 1.0f;
        } else if (presetName == "Polished Gold") {
            Material.AlbedoColor = { 1.0f, 0.78f, 0.34f, 1.0f };
            Material.Roughness = 0.16f;
            Material.Metallic = 1.0f;
            Material.EmissiveIntensity = 0.0f;
            Material.BlendMode = 0;
            Material.Opacity = 1.0f;
        } else if (presetName == "Glowing Visor") {
            Material.AlbedoColor = { 0.08f, 0.12f, 0.18f, 1.0f };
            Material.EmissiveColor = { 0.15f, 0.75f, 1.0f, 1.0f };
            Material.Roughness = 0.12f;
            Material.Metallic = 0.4f;
            Material.EmissiveIntensity = 4.5f;
            Material.BlendMode = 0;
            Material.Opacity = 1.0f;
        } else if (presetName == "Glass") {
            Material.AlbedoColor = { 0.88f, 0.96f, 1.0f, 0.35f };
            Material.Roughness = 0.05f;
            Material.Metallic = 0.0f;
            Material.EmissiveIntensity = 0.0f;
            Material.BlendMode = 2; // Translucent
            Material.Opacity = 0.35f;
            Material.TwoSided = true;
        }
        Dirty = true;
    }

    bool AssetDocument::CreateStarterAudioCue(const std::string& targetPath) {
        Engivix::AudioCueAsset cue;
        cue.Name = std::filesystem::path(targetPath).stem().string();
        cue.Category = "SFX";
        cue.Bus = Engivix::AudioBus::SFX;
        cue.VolumeMin = 0.85f;
        cue.VolumeMax = 1.0f;
        cue.PitchMin = 0.94f;
        cue.PitchMax = 1.06f;
        cue.AvoidLastIndex = true;
        cue.CooldownSeconds = 0.05f;
        cue.MaxConcurrentVoices = 4;
        cue.Variants.push_back({ "Content/Audio/sfx_impact_01.wav", 1.0f, 1.0f, 1.0f });

        if (!cue.SaveToFile(targetPath)) {
            LastError = "Failed to create starter AudioCue at: " + targetPath;
            return false;
        }
        return Load(targetPath);
    }

} // namespace Engivix::Tools
