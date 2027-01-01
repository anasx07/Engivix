#include "Engivix/Audio/AudioCue.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <unordered_map>

namespace Engivix {

    using json = nlohmann::json;

    namespace {
        struct CueRuntimeState {
            int LastVariantIndex = -1;
            double LastPlayTimeSec = -1e9;
            std::vector<uint32_t> ActiveVoices;
        };

        struct CachedCueEntry {
            int64_t WriteTime = 0;
            AudioCueAsset Asset;
        };

        std::mutex s_CueCacheMutex;
        std::unordered_map<std::string, CachedCueEntry> s_CueCache;

        std::mutex s_CueStateMutex;
        std::unordered_map<std::string, CueRuntimeState> s_CueStates;

        double GetNowSeconds() {
            using Clock = std::chrono::steady_clock;
            static const auto s_Start = Clock::now();
            return std::chrono::duration<double>(Clock::now() - s_Start).count();
        }

        float NextRandom01() {
            thread_local std::mt19937 rng{ std::random_device{}() };
            thread_local std::uniform_real_distribution<float> dist(0.0f, 1.0f);
            return dist(rng);
        }

        std::string ResolveCuePath(const std::string& path) {
            if (path.empty()) return {};
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) return path;
            std::string resolved = VFS::Resolve(path);
            return resolved.empty() ? path : resolved;
        }
    }

    bool AudioCueAsset::SaveToFile(const std::string& filePath) const {
        try {
            json j;
            j["Version"] = 1;
            j["Name"] = Name;
            j["Category"] = Category;
            j["Bus"] = AudioMixer::AudioBusToString(Bus);
            j["VolumeMin"] = VolumeMin;
            j["VolumeMax"] = VolumeMax;
            j["PitchMin"] = PitchMin;
            j["PitchMax"] = PitchMax;
            j["AvoidLastIndex"] = AvoidLastIndex;
            j["CooldownSeconds"] = CooldownSeconds;
            j["MaxConcurrentVoices"] = MaxConcurrentVoices;
            j["Is3D"] = Is3D;
            j["MinDistance"] = MinDistance;
            j["MaxDistance"] = MaxDistance;

            json vars = json::array();
            for (const auto& v : Variants) {
                vars.push_back({
                    { "SoundPath", v.SoundPath },
                    { "Weight", v.Weight },
                    { "VolumeScale", v.VolumeScale },
                    { "PitchScale", v.PitchScale }
                });
            }
            j["Variants"] = vars;

            std::filesystem::path p(filePath);
            if (p.has_parent_path()) {
                std::filesystem::create_directories(p.parent_path());
            }
            std::ofstream out(p);
            if (!out.is_open()) return false;
            out << j.dump(4);
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AudioCueAsset::SaveToFile failed for '{}': {}", filePath, e.what());
            return false;
        }
    }

    bool AudioCueAsset::LoadFromFile(const std::string& filePath, AudioCueAsset& outCue) {
        const std::string resolved = ResolveCuePath(filePath);

        try {
            json j;
            if (!resolved.empty()) {
                std::ifstream in(resolved);
                if (!in.is_open()) return false;
                in >> j;
            } else if (VFS::Exists(filePath)) {
                auto bytes = VFS::ReadFile(filePath);
                if (bytes.empty()) return false;
                j = json::parse(bytes.begin(), bytes.end());
            } else {
                return false;
            }

            AudioCueAsset parsed;
            parsed.Name = j.value("Name", parsed.Name);
            parsed.Category = j.value("Category", parsed.Category);
            parsed.Bus = AudioMixer::ParseAudioBus(j.value("Bus", std::string("SFX")));
            parsed.VolumeMin = j.value("VolumeMin", parsed.VolumeMin);
            parsed.VolumeMax = j.value("VolumeMax", parsed.VolumeMax);
            parsed.PitchMin = j.value("PitchMin", parsed.PitchMin);
            parsed.PitchMax = j.value("PitchMax", parsed.PitchMax);
            parsed.AvoidLastIndex = j.value("AvoidLastIndex", parsed.AvoidLastIndex);
            parsed.CooldownSeconds = j.value("CooldownSeconds", parsed.CooldownSeconds);
            parsed.MaxConcurrentVoices = j.value("MaxConcurrentVoices", parsed.MaxConcurrentVoices);
            parsed.Is3D = j.value("Is3D", parsed.Is3D);
            parsed.MinDistance = j.value("MinDistance", parsed.MinDistance);
            parsed.MaxDistance = j.value("MaxDistance", parsed.MaxDistance);

            if (j.contains("Variants") && j["Variants"].is_array()) {
                for (const auto& item : j["Variants"]) {
                    AudioCueVariant v;
                    v.SoundPath = item.value("SoundPath", std::string());
                    v.Weight = std::max(0.0f, item.value("Weight", 1.0f));
                    v.VolumeScale = item.value("VolumeScale", 1.0f);
                    v.PitchScale = item.value("PitchScale", 1.0f);
                    if (!v.SoundPath.empty() && v.Weight > 0.0f) {
                        parsed.Variants.push_back(std::move(v));
                    }
                }
            }

            if (parsed.VolumeMax < parsed.VolumeMin) std::swap(parsed.VolumeMin, parsed.VolumeMax);
            if (parsed.PitchMax < parsed.PitchMin) std::swap(parsed.PitchMin, parsed.PitchMax);

            outCue = std::move(parsed);
            return outCue.IsValid();
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AudioCueAsset::LoadFromFile failed for '{}': {}", resolved, e.what());
            return false;
        }
    }

    const AudioCueAsset* AudioCueAsset::LoadCached(const std::string& filePath) {
        const std::string resolved = ResolveCuePath(filePath);
        if (resolved.empty()) return nullptr;

        std::error_code ec;
        if (!std::filesystem::exists(resolved, ec)) return nullptr;
        const int64_t mtime = static_cast<int64_t>(std::filesystem::last_write_time(resolved, ec).time_since_epoch().count());

        {
            std::lock_guard<std::mutex> lock(s_CueCacheMutex);
            auto it = s_CueCache.find(resolved);
            if (it != s_CueCache.end() && it->second.WriteTime == mtime) {
                return &it->second.Asset;
            }
        }

        AudioCueAsset loaded;
        if (!LoadFromFile(resolved, loaded)) return nullptr;

        std::lock_guard<std::mutex> lock(s_CueCacheMutex);
        auto& entry = s_CueCache[resolved];
        entry.WriteTime = mtime;
        entry.Asset = std::move(loaded);
        return &entry.Asset;
    }

    AudioCuePlayer& AudioCuePlayer::Get() {
        static AudioCuePlayer s_Instance;
        return s_Instance;
    }

    void AudioCuePlayer::ResetState() {
        std::lock_guard<std::mutex> lock(s_CueStateMutex);
        s_CueStates.clear();
    }

    AudioCueSelection AudioCuePlayer::SelectVariant(const std::string& cueKey,
                                                    const AudioCueAsset& cue,
                                                    double nowSeconds,
                                                    float volumeMultiplier,
                                                    float randomVariant01,
                                                    float randomVolume01,
                                                    float randomPitch01) {
        AudioCueSelection sel;
        if (!cue.IsValid()) return sel;

        const std::string key = cueKey.empty() ? cue.Name : cueKey;
        std::lock_guard<std::mutex> lock(s_CueStateMutex);
        CueRuntimeState& state = s_CueStates[key];

        if (cue.CooldownSeconds > 0.0f && (nowSeconds - state.LastPlayTimeSec) < static_cast<double>(cue.CooldownSeconds)) {
            return sel;
        }

        const int count = static_cast<int>(cue.Variants.size());
        const bool skipLast = cue.AvoidLastIndex && count >= 2 && state.LastVariantIndex >= 0 && state.LastVariantIndex < count;

        float totalWeight = 0.0f;
        for (int i = 0; i < count; ++i) {
            if (skipLast && i == state.LastVariantIndex) continue;
            totalWeight += std::max(0.0f, cue.Variants[i].Weight);
        }

        int chosen = 0;
        if (totalWeight > 1e-6f) {
            const float r = (randomVariant01 >= 0.0f) ? std::clamp(randomVariant01, 0.0f, 0.999999f) : NextRandom01();
            float cursor = r * totalWeight;
            for (int i = 0; i < count; ++i) {
                if (skipLast && i == state.LastVariantIndex) continue;
                const float w = std::max(0.0f, cue.Variants[i].Weight);
                if (w <= 0.0f) continue;
                if (cursor <= w) {
                    chosen = i;
                    break;
                }
                cursor -= w;
                chosen = i;
            }
        } else {
            chosen = skipLast ? ((state.LastVariantIndex + 1) % count) : 0;
        }

        const float rv = (randomVolume01 >= 0.0f) ? std::clamp(randomVolume01, 0.0f, 1.0f) : NextRandom01();
        const float rp = (randomPitch01 >= 0.0f) ? std::clamp(randomPitch01, 0.0f, 1.0f) : NextRandom01();

        const auto& v = cue.Variants[chosen];
        sel.Index = chosen;
        sel.SoundPath = v.SoundPath;
        sel.Volume = std::max(0.0f, (cue.VolumeMin + (cue.VolumeMax - cue.VolumeMin) * rv) * v.VolumeScale * volumeMultiplier);
        sel.Pitch = std::clamp((cue.PitchMin + (cue.PitchMax - cue.PitchMin) * rp) * v.PitchScale, 0.1f, 4.0f);

        state.LastVariantIndex = chosen;
        state.LastPlayTimeSec = nowSeconds;
        return sel;
    }

    uint32_t AudioCuePlayer::PlayCue2D(Scene* scene, const AudioCueAsset& cue, float volumeMultiplier, const std::string& cueKeyOverride) {
        if (!scene || !cue.IsValid()) return 0;
        const std::string key = cueKeyOverride.empty() ? cue.Name : cueKeyOverride;

        if (cue.MaxConcurrentVoices > 0) {
            std::lock_guard<std::mutex> lock(s_CueStateMutex);
            auto& active = s_CueStates[key].ActiveVoices;
            active.erase(std::remove_if(active.begin(), active.end(), [&](uint32_t h) {
                return !AudioMixer::Get().IsSourcePlaying(scene, h);
            }), active.end());
            if (static_cast<int>(active.size()) >= cue.MaxConcurrentVoices) return 0;
        }

        const AudioCueSelection sel = SelectVariant(key, cue, GetNowSeconds(), volumeMultiplier);
        if (sel.Index < 0 || sel.SoundPath.empty()) return 0;

        const uint32_t handle = AudioMixer::Get().PlayPooled2D(scene, sel.SoundPath, sel.Volume, false, cue.Bus);
        if (handle != 0) {
            AudioMixer::Get().SetSourcePitch(scene, handle, sel.Pitch);
            std::lock_guard<std::mutex> lock(s_CueStateMutex);
            s_CueStates[key].ActiveVoices.push_back(handle);
        }
        return handle;
    }

    uint32_t AudioCuePlayer::PlayCue2D(Scene* scene, const std::string& cueFilePath, float volumeMultiplier) {
        const AudioCueAsset* cue = AudioCueAsset::LoadCached(cueFilePath);
        if (!cue) return 0;
        return PlayCue2D(scene, *cue, volumeMultiplier, cueFilePath);
    }

    uint32_t AudioCuePlayer::PlayCue3D(Scene* scene, const AudioCueAsset& cue, float x, float y, float z, float volumeMultiplier, const std::string& cueKeyOverride) {
        if (!scene || !cue.IsValid()) return 0;
        const std::string key = cueKeyOverride.empty() ? cue.Name : cueKeyOverride;

        if (cue.MaxConcurrentVoices > 0) {
            std::lock_guard<std::mutex> lock(s_CueStateMutex);
            auto& active = s_CueStates[key].ActiveVoices;
            active.erase(std::remove_if(active.begin(), active.end(), [&](uint32_t h) {
                return !AudioMixer::Get().IsSourcePlaying(scene, h);
            }), active.end());
            if (static_cast<int>(active.size()) >= cue.MaxConcurrentVoices) return 0;
        }

        const AudioCueSelection sel = SelectVariant(key, cue, GetNowSeconds(), volumeMultiplier);
        if (sel.Index < 0 || sel.SoundPath.empty()) return 0;

        const uint32_t handle = AudioMixer::Get().PlayPooled3D(
            scene, sel.SoundPath, x, y, z, sel.Volume, cue.MinDistance, cue.MaxDistance, false, cue.Bus);
        if (handle != 0) {
            AudioMixer::Get().SetSourcePitch(scene, handle, sel.Pitch);
            std::lock_guard<std::mutex> lock(s_CueStateMutex);
            s_CueStates[key].ActiveVoices.push_back(handle);
        }
        return handle;
    }

    uint32_t AudioCuePlayer::PlayCue3D(Scene* scene, const std::string& cueFilePath, float x, float y, float z, float volumeMultiplier) {
        const AudioCueAsset* cue = AudioCueAsset::LoadCached(cueFilePath);
        if (!cue) return 0;
        return PlayCue3D(scene, *cue, x, y, z, volumeMultiplier, cueFilePath);
    }

} // namespace Engivix
