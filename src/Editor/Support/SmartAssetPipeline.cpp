#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Engivix/Renderer/MeshLODAutomation.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Application.h"

#include <stb_image.h>
#include <stb_image_write.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <unordered_map>

namespace Engivix {

    static std::string ToLower(const std::string& str) {
        std::string s = str;
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
        return s;
    }

    ETextureMapType SmartAssetPipeline::DetectTextureMapType(const std::string& filename, std::string& outBaseName) {
        std::filesystem::path p(filename);
        std::string stem = p.stem().string();
        std::string lowerStem = ToLower(stem);

        struct SuffixPattern {
            const char* suffix;
            ETextureMapType type;
        };

        // Longest/most specific suffixes first
        static const SuffixPattern patterns[] = {
            { "_ambient_occlusion", ETextureMapType::AO },
            { "_ambientocclusion",  ETextureMapType::AO },
            { "_base_color",        ETextureMapType::Albedo },
            { "_basecolor",         ETextureMapType::Albedo },
            { "_displacement",      ETextureMapType::Height },
            { "_roughness",         ETextureMapType::Roughness },
            { "_metalness",         ETextureMapType::Metallic },
            { "_metallic",          ETextureMapType::Metallic },
            { "_emission",          ETextureMapType::Emissive },
            { "_emissive",          ETextureMapType::Emissive },
            { "_occlusion",         ETextureMapType::AO },
            { "_diffuse",           ETextureMapType::Albedo },
            { "_albedo",            ETextureMapType::Albedo },
            { "_normal",            ETextureMapType::Normal },
            { "_height",            ETextureMapType::Height },
            { "_rough",             ETextureMapType::Roughness },
            { "_metal",             ETextureMapType::Metallic },
            { "_color",             ETextureMapType::Albedo },
            { "_norm",              ETextureMapType::Normal },
            { "_bump",              ETextureMapType::Normal },
            { "_emit",              ETextureMapType::Emissive },
            { "_disp",              ETextureMapType::Height },
            { "_rgh",               ETextureMapType::Roughness },
            { "_met",               ETextureMapType::Metallic },
            { "_occ",               ETextureMapType::AO },
            { "_alb",               ETextureMapType::Albedo },
            { "_col",               ETextureMapType::Albedo },
            { "_nor",               ETextureMapType::Normal },
            { "_nrm",               ETextureMapType::Normal },
            { "_orm",               ETextureMapType::ORM },
            { "_rma",               ETextureMapType::ORM },
            { "_arm",               ETextureMapType::ORM },
            { "_ao",                ETextureMapType::AO },
            { "_bc",                ETextureMapType::Albedo },
            { "_d",                 ETextureMapType::Albedo },
            { "_n",                 ETextureMapType::Normal },
            { "_r",                 ETextureMapType::Roughness },
            { "_m",                 ETextureMapType::Metallic },
            { "_e",                 ETextureMapType::Emissive },
            { "_h",                 ETextureMapType::Height }
        };

        for (const auto& pat : patterns) {
            std::string patStr = pat.suffix;
            if (lowerStem.size() >= patStr.size()) {
                if (lowerStem.compare(lowerStem.size() - patStr.size(), patStr.size(), patStr) == 0) {
                    size_t cutPos = stem.size() - patStr.size();
                    outBaseName = stem.substr(0, cutPos);
                    // Strip optional leading 'T_' or 't_' if desired, or keep as is
                    return pat.type;
                }
            }
        }

        outBaseName = stem;
        return ETextureMapType::Unknown;
    }

    std::vector<PBRTextureSet> SmartAssetPipeline::FindPBRTextureSets(const std::vector<std::string>& filePaths) {
        std::unordered_map<std::string, PBRTextureSet> sets;

        for (const auto& pathStr : filePaths) {
            std::filesystem::path p(pathStr);
            std::string ext = ToLower(p.extension().string());

            if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".tga" && ext != ".bmp") {
                continue;
            }

            std::string baseName;
            ETextureMapType type = DetectTextureMapType(p.filename().string(), baseName);
            if (type == ETextureMapType::Unknown) continue;

            std::string dir = p.has_parent_path() ? p.parent_path().generic_string() : "";
            std::string setKey = dir + "/" + baseName;

            auto& set = sets[setKey];
            set.BaseName = baseName;
            set.Directory = dir;

            std::string relPath = p.generic_string();

            switch (type) {
                case ETextureMapType::Albedo:    set.AlbedoPath = relPath; break;
                case ETextureMapType::Normal:    set.NormalPath = relPath; break;
                case ETextureMapType::Roughness: set.RoughnessPath = relPath; break;
                case ETextureMapType::Metallic:  set.MetallicPath = relPath; break;
                case ETextureMapType::AO:        set.AOPath = relPath; break;
                case ETextureMapType::Height:    set.HeightPath = relPath; break;
                case ETextureMapType::Emissive:  set.EmissivePath = relPath; break;
                case ETextureMapType::ORM:       set.ORMPath = relPath; break;
                default: break;
            }
        }

        std::vector<PBRTextureSet> result;
        for (auto& [key, set] : sets) {
            if (set.HasTextures()) {
                result.push_back(set);
            }
        }
        return result;
    }

    std::vector<PBRTextureSet> SmartAssetPipeline::ScanDirectoryForPBRSets(const std::string& directoryPath) {
        std::vector<std::string> files;
        std::error_code ec;
        if (std::filesystem::exists(directoryPath, ec) && std::filesystem::is_directory(directoryPath, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(directoryPath, ec)) {
                if (entry.is_regular_file(ec)) {
                    files.push_back(entry.path().generic_string());
                }
            }
        }
        return FindPBRTextureSets(files);
    }

    std::string SmartAssetPipeline::CreatePBRMaterial(const PBRTextureSet& textureSet, const std::string& outputMaterialPath) {
        std::string outPath = outputMaterialPath;
        if (outPath.empty()) {
            std::filesystem::path dir(textureSet.Directory);
            outPath = (dir / ("M_" + textureSet.BaseName + ".exmat")).generic_string();
        }

        nlohmann::json j;
        j["Version"] = 1;
        j["Handle"] = static_cast<uint64_t>(AssetHandle());
        j["ShaderPath"] = "assets/shaders/Renderer3D.exsh";

        if (!textureSet.AlbedoPath.empty())    j["AlbedoMapPath"]    = textureSet.AlbedoPath;
        if (!textureSet.NormalPath.empty())    j["NormalMapPath"]    = textureSet.NormalPath;
        if (!textureSet.RoughnessPath.empty()) j["RoughnessMapPath"] = textureSet.RoughnessPath;
        if (!textureSet.MetallicPath.empty())  j["MetallicMapPath"]  = textureSet.MetallicPath;
        if (!textureSet.AOPath.empty())        j["AOMapPath"]        = textureSet.AOPath;
        if (!textureSet.ORMPath.empty())       j["ORMMapPath"]       = textureSet.ORMPath;
        if (!textureSet.EmissivePath.empty())  j["EmissiveMapPath"]  = textureSet.EmissivePath;

        j["AlbedoColor"] = {
            textureSet.BaseColor.r,
            textureSet.BaseColor.g,
            textureSet.BaseColor.b,
            textureSet.BaseColor.a
        };
        j["Roughness"] = textureSet.Roughness;
        j["Metallic"] = textureSet.Metallic;
        bool hasEmissiveColor = glm::length(textureSet.EmissiveColor) > 0.001f;
        if (!textureSet.EmissivePath.empty() || hasEmissiveColor) {
            glm::vec3 em = hasEmissiveColor ? textureSet.EmissiveColor : glm::vec3(1.0f);
            j["EmissiveColor"] = { em.r, em.g, em.b };
        }

        nlohmann::json textures = nlohmann::json::object();
        if (!textureSet.AlbedoPath.empty())    textures["Albedo"]    = textureSet.AlbedoPath;
        if (!textureSet.NormalPath.empty())    textures["Normal"]    = textureSet.NormalPath;
        if (!textureSet.RoughnessPath.empty()) textures["Roughness"] = textureSet.RoughnessPath;
        if (!textureSet.MetallicPath.empty())  textures["Metallic"]  = textureSet.MetallicPath;
        if (!textureSet.AOPath.empty())        textures["AO"]        = textureSet.AOPath;
        if (!textureSet.ORMPath.empty())       textures["ORM"]       = textureSet.ORMPath;
        if (!textureSet.EmissivePath.empty())  textures["Emissive"]  = textureSet.EmissivePath;
        j["Textures"] = textures;

        nlohmann::json params = nlohmann::json::object();
        if (!textureSet.AlbedoPath.empty()) {
            params["AlbedoMap"] = { { "type", "Texture" }, { "value", textureSet.AlbedoPath } };
        }
        if (!textureSet.NormalPath.empty()) {
            params["NormalMap"] = { { "type", "Texture" }, { "value", textureSet.NormalPath } };
        }
        if (!textureSet.RoughnessPath.empty()) {
            params["RoughnessMap"] = { { "type", "Texture" }, { "value", textureSet.RoughnessPath } };
        }
        if (!textureSet.MetallicPath.empty()) {
            params["MetallicMap"] = { { "type", "Texture" }, { "value", textureSet.MetallicPath } };
        }
        if (!textureSet.AOPath.empty()) {
            params["AOMap"] = { { "type", "Texture" }, { "value", textureSet.AOPath } };
        }
        if (!textureSet.ORMPath.empty()) {
            params["ORMMap"] = { { "type", "Texture" }, { "value", textureSet.ORMPath } };
        }
        if (!textureSet.EmissivePath.empty()) {
            params["EmissiveMap"] = { { "type", "Texture" }, { "value", textureSet.EmissivePath } };
        }
        if (!textureSet.EmissivePath.empty() || hasEmissiveColor) {
            glm::vec3 em = hasEmissiveColor ? textureSet.EmissiveColor : glm::vec3(1.0f);
            params["EmissiveColor"] = { { "type", "Vector3" }, { "value", { em.r, em.g, em.b } } };
        }
        params["AlbedoColor"] = {
            { "type", "Color" },
            { "value", { textureSet.BaseColor.r, textureSet.BaseColor.g, textureSet.BaseColor.b, textureSet.BaseColor.a } }
        };
        params["Roughness"] = { { "type", "Scalar" }, { "value", textureSet.Roughness } };
        params["Metallic"] = { { "type", "Scalar" }, { "value", textureSet.Metallic } };

        int blendMode = textureSet.Translucent ? 2 : (textureSet.AlphaMasked ? 1 : 0);
        int shadingModel = (textureSet.AlphaMasked && textureSet.DoubleSided) ? 4 : 0; // TwoSidedFoliage

        j["Parameters"] = params;
        j["Properties"] = {
            { "Domain", 0 },
            { "BlendMode", blendMode },
            { "ShadingModel", shadingModel },
            { "TwoSided", textureSet.DoubleSided },
            { "OpacityMaskClipValue", textureSet.AlphaCutoff }
        };

        std::filesystem::path p(outPath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        std::ofstream out(outPath);
        if (out.is_open()) {
            out << j.dump(4);
            out.close();
            AssetManager::ImportAsset(outPath);
            ENG_CORE_INFO("SmartAssetPipeline: Created PBR Material '{}'", outPath);
            return outPath;
        }

        return "";
    }

    static void WriteMetaPreservingExisting(const std::string& metaPath, const nlohmann::json& updates) {
        nlohmann::json merged = nlohmann::json::object();
        std::error_code ec;
        if (std::filesystem::exists(metaPath, ec)) {
            std::ifstream in(metaPath);
            if (in.is_open()) {
                try {
                    nlohmann::json existing = nlohmann::json::parse(in);
                    if (existing.is_object()) {
                        merged = std::move(existing);
                    }
                } catch (...) {
                }
            }
        }
        for (auto it = updates.begin(); it != updates.end(); ++it) {
            merged[it.key()] = it.value();
        }
        std::ofstream out(metaPath);
        if (out.is_open()) {
            out << merged.dump(4);
            out.close();
        }
    }

    std::string SmartAssetPipeline::CompressTextureToDDSForPipeline(
        const std::string& sourceTexturePath,
        ETextureMapType mapType,
        bool generateMipmaps,
        const std::string& outputDirectory
    ) {
        if (sourceTexturePath.empty()) return "";
        if (TextureCompression::IsDDSFile(sourceTexturePath)) {
            AssetManager::ImportAsset(sourceTexturePath);
            return sourceTexturePath;
        }

        std::error_code ec;
        std::filesystem::path src(sourceTexturePath);
        if (!std::filesystem::exists(src, ec)) return "";

        std::filesystem::path outDir = outputDirectory.empty()
            ? (src.has_parent_path() ? src.parent_path() : std::filesystem::current_path())
            : std::filesystem::path(outputDirectory);
        std::filesystem::path outDDS = outDir / (src.stem().string() + ".dds");
        std::string outDDSStr = outDDS.generic_string();

        // Reuse existing up-to-date .dds companion file
        if (std::filesystem::exists(outDDS, ec)) {
            auto srcTime = std::filesystem::last_write_time(src, ec);
            auto ddsTime = std::filesystem::last_write_time(outDDS, ec);
            if (!ec && ddsTime >= srcTime) {
                AssetManager::ImportAsset(outDDSStr);
                return outDDSStr;
            }
        }

        ETextureCompressFormat fmt = ETextureCompressFormat::BC7_UNORM_SRGB;
        switch (mapType) {
            case ETextureMapType::Albedo:
            case ETextureMapType::Emissive:
                fmt = ETextureCompressFormat::BC7_UNORM_SRGB;
                break;
            case ETextureMapType::Normal:
                fmt = ETextureCompressFormat::BC5_UNORM;
                break;
            case ETextureMapType::Roughness:
            case ETextureMapType::Metallic:
            case ETextureMapType::AO:
            case ETextureMapType::Height:
                fmt = ETextureCompressFormat::BC4_UNORM;
                break;
            case ETextureMapType::ORM:
            default:
                fmt = ETextureCompressFormat::BC7_UNORM;
                break;
        }

        if (!TextureCompression::CompressImageFileToDDS(sourceTexturePath, outDDSStr, fmt, generateMipmaps)) {
            return "";
        }

        nlohmann::json ddsMeta;
        ddsMeta["sRGB"] = (fmt == ETextureCompressFormat::BC7_UNORM_SRGB);
        ddsMeta["GenerateMipmaps"] = generateMipmaps;
        ddsMeta["Compress"] = true;
        ddsMeta["CompressionFormat"] = TextureCompression::FormatToString(fmt);
        ddsMeta["SourceTexture"] = src.generic_string();
        if (mapType == ETextureMapType::Normal) {
            ddsMeta["Type"] = "NormalMap";
        }
        WriteMetaPreservingExisting(outDDSStr + ".meta", ddsMeta);

        AssetManager::ImportAsset(outDDSStr);
        return outDDSStr;
    }

    std::string SmartAssetPipeline::EnsureMasterPBRMaterial(
        const std::string& masterDirectory,
        bool alphaMasked,
        bool translucent,
        bool twoSided
    ) {
        std::filesystem::path dir(masterDirectory.empty() ? "." : masterDirectory);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        std::string masterName = "MM_PBR_Opaque";
        int blendMode = 0;
        int shadingModel = 0;
        if (translucent) {
            masterName = "MM_PBR_Translucent";
            blendMode = 2;
        } else if (alphaMasked) {
            masterName = twoSided ? "MM_PBR_FoliageMasked" : "MM_PBR_Masked";
            blendMode = 1;
            shadingModel = twoSided ? 4 : 0;
        }

        std::string outPath = (dir / (masterName + ".exmat")).generic_string();
        if (std::filesystem::exists(outPath, ec)) {
            AssetManager::ImportAsset(outPath);
            return outPath;
        }

        AssetHandle handle;
        nlohmann::json j;
        j["Version"] = 1;
        j["IsMasterMaterial"] = true;
        j["Handle"] = static_cast<uint64_t>(handle);
        j["ShaderPath"] = "assets/shaders/Renderer3D.exsh";
        j["Parameters"] = {
            { "AlbedoColor",   { { "type", "Color" },   { "value", { 1.0f, 1.0f, 1.0f, 1.0f } } } },
            { "EmissiveColor", { { "type", "Vector3" }, { "value", { 0.0f, 0.0f, 0.0f } } } },
            { "Opacity",       { { "type", "Scalar" },  { "value", 1.0f } } },
            { "Roughness",     { { "type", "Scalar" },  { "value", 0.5f } } },
            { "Metallic",      { { "type", "Scalar" },  { "value", 0.0f } } },
            { "Specular",      { { "type", "Scalar" },  { "value", 0.5f } } }
        };
        j["Properties"] = {
            { "Domain", 0 },
            { "BlendMode", blendMode },
            { "ShadingModel", shadingModel },
            { "TwoSided", twoSided },
            { "OpacityMaskClipValue", 0.3333f }
        };

        std::ofstream out(outPath);
        if (!out.is_open()) return "";
        out << j.dump(4);
        out.close();

        AssetManager::ImportAsset(outPath);
        ENG_CORE_INFO("SmartAssetPipeline: Created Shared Master Material '{}'", outPath);
        return outPath;
    }

    std::string SmartAssetPipeline::CreateMaterialInstance(
        const PBRTextureSet& textureSet,
        const std::string& parentMasterPath,
        const std::string& outputInstancePath
    ) {
        if (parentMasterPath.empty()) {
            return CreatePBRMaterial(textureSet, outputInstancePath);
        }

        AssetHandle parentHandle = AssetManager::ImportAsset(parentMasterPath);
        if (parentHandle == 0) {
            return CreatePBRMaterial(textureSet, outputInstancePath);
        }

        std::string outPath = outputInstancePath;
        if (outPath.empty()) {
            std::filesystem::path dir(textureSet.Directory);
            outPath = (dir / ("MI_" + textureSet.BaseName + ".exmat")).generic_string();
        }

        AssetHandle instHandle;
        nlohmann::json j;
        j["Version"] = 1;
        j["IsMaterialInstance"] = true;
        j["Handle"] = static_cast<uint64_t>(instHandle);
        j["ParentMaterial"] = VFS::ToVirtualPath(parentMasterPath);
        j["ParentMaterialHandle"] = static_cast<uint64_t>(parentHandle);

        nlohmann::json params = nlohmann::json::object();
        auto addTexOverride = [&](const char* paramName, const std::string& texPath) {
            if (texPath.empty()) return;
            AssetHandle th = AssetManager::ImportAsset(texPath);
            std::string vTexPath = VFS::ToVirtualPath(texPath);
            if (th != 0) {
                params[paramName] = { { "type", "Texture" }, { "value", static_cast<uint64_t>(th) }, { "path", vTexPath }, { "override", true } };
            } else {
                params[paramName] = { { "type", "Texture" }, { "value", vTexPath }, { "path", vTexPath }, { "override", true } };
            }
        };

        addTexOverride("AlbedoMap",    textureSet.AlbedoPath);
        addTexOverride("NormalMap",    textureSet.NormalPath);
        addTexOverride("RoughnessMap", textureSet.RoughnessPath);
        addTexOverride("MetallicMap",  textureSet.MetallicPath);
        addTexOverride("AOMap",        textureSet.AOPath);
        addTexOverride("ORMMap",       textureSet.ORMPath);
        addTexOverride("EmissiveMap",  textureSet.EmissivePath);

        if (glm::length(textureSet.BaseColor - glm::vec4(1.0f)) > 0.005f) {
            params["AlbedoColor"] = {
                { "type", "Color" },
                { "value", { textureSet.BaseColor.r, textureSet.BaseColor.g, textureSet.BaseColor.b, textureSet.BaseColor.a } },
                { "override", true }
            };
        }
        if (std::abs(textureSet.Roughness - 0.5f) > 0.005f) {
            params["Roughness"] = { { "type", "Scalar" }, { "value", textureSet.Roughness }, { "override", true } };
        }
        if (textureSet.Metallic > 0.005f) {
            params["Metallic"] = { { "type", "Scalar" }, { "value", textureSet.Metallic }, { "override", true } };
        }
        if (glm::length(textureSet.EmissiveColor) > 0.001f || !textureSet.EmissivePath.empty()) {
            glm::vec3 em = glm::length(textureSet.EmissiveColor) > 0.001f ? textureSet.EmissiveColor : glm::vec3(1.0f);
            params["EmissiveColor"] = { { "type", "Vector3" }, { "value", { em.r, em.g, em.b } }, { "override", true } };
        }
        j["Parameters"] = params;

        int blendMode = textureSet.Translucent ? 2 : (textureSet.AlphaMasked ? 1 : 0);
        int shadingModel = (textureSet.AlphaMasked && textureSet.DoubleSided) ? 4 : 0;
        bool diffClip = textureSet.AlphaMasked && std::abs(textureSet.AlphaCutoff - 0.3333f) > 0.005f;
        j["Properties"] = {
            { "Domain", 0 },
            { "BlendMode", blendMode },
            { "ShadingModel", shadingModel },
            { "TwoSided", textureSet.DoubleSided },
            { "OpacityMaskClipValue", textureSet.AlphaCutoff }
        };
        j["PropertyOverrides"] = {
            { "BlendMode", true },
            { "ShadingModel", true },
            { "TwoSided", textureSet.DoubleSided },
            { "OpacityMaskClipValue", diffClip }
        };

        std::filesystem::path p(outPath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        std::ofstream out(outPath);
        if (!out.is_open()) return "";
        out << j.dump(4);
        out.close();

        AssetManager::ImportAsset(outPath);
        ENG_CORE_INFO("SmartAssetPipeline: Created Material Instance '{}' -> Parent: '{}'", outPath, parentMasterPath);
        return outPath;
    }

    std::string SmartAssetPipeline::PackORMTexture(const std::string& aoPath, const std::string& roughnessPath, const std::string& metallicPath, const std::string& outputPath) {
        int aow = 0, aoh = 0, comp = 0;
        unsigned char* aoData = !aoPath.empty() ? stbi_load(aoPath.c_str(), &aow, &aoh, &comp, 1) : nullptr;
        
        int rw = 0, rh = 0, rcomp = 0;
        unsigned char* roughData = !roughnessPath.empty() ? stbi_load(roughnessPath.c_str(), &rw, &rh, &rcomp, 1) : nullptr;

        int mw = 0, mh = 0, mcomp = 0;
        unsigned char* metalData = !metallicPath.empty() ? stbi_load(metallicPath.c_str(), &mw, &mh, &mcomp, 1) : nullptr;

        int w = std::max({ aow, rw, mw });
        int h = std::max({ aoh, rh, mh });

        if (w <= 0 || h <= 0) {
            if (aoData) stbi_image_free(aoData);
            if (roughData) stbi_image_free(roughData);
            if (metalData) stbi_image_free(metalData);
            return "";
        }

        std::vector<unsigned char> packedPixels(static_cast<size_t>(w) * h * 4);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                size_t outIdx = (static_cast<size_t>(y) * w + x) * 4;

                // AO (Red)
                unsigned char r = 255;
                if (aoData) {
                    int ax = (aow == w) ? x : std::clamp(x * aow / w, 0, aow - 1);
                    int ay = (aoh == h) ? y : std::clamp(y * aoh / h, 0, aoh - 1);
                    r = aoData[ay * aow + ax];
                }

                // Roughness (Green)
                unsigned char g = 128;
                if (roughData) {
                    int rx = (rw == w) ? x : std::clamp(x * rw / w, 0, rw - 1);
                    int ry = (rh == h) ? y : std::clamp(y * rh / h, 0, rh - 1);
                    g = roughData[ry * rw + rx];
                }

                // Metallic (Blue)
                unsigned char b = 0;
                if (metalData) {
                    int mx = (mw == w) ? x : std::clamp(x * mw / w, 0, mw - 1);
                    int my = (mh == h) ? y : std::clamp(y * mh / h, 0, mh - 1);
                    b = metalData[my * mw + mx];
                }

                packedPixels[outIdx + 0] = r;
                packedPixels[outIdx + 1] = g;
                packedPixels[outIdx + 2] = b;
                packedPixels[outIdx + 3] = 255;
            }
        }

        if (aoData) stbi_image_free(aoData);
        if (roughData) stbi_image_free(roughData);
        if (metalData) stbi_image_free(metalData);

        std::filesystem::path p(outputPath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        if (stbi_write_png(outputPath.c_str(), w, h, 4, packedPixels.data(), w * 4)) {
            AssetManager::ImportAsset(outputPath);
            ENG_CORE_INFO("SmartAssetPipeline: Packed ORM texture '{}'", outputPath);
            return outputPath;
        }

        return "";
    }

    static std::string SanitizeAssetFileName(const std::string& name) {
        std::string out;
        out.reserve(name.size());
        bool prevUnderscore = false;
        for (unsigned char c : name) {
            if (std::isalnum(c) || c == '-') {
                out.push_back(static_cast<char>(c));
                prevUnderscore = false;
            } else if (!prevUnderscore && !out.empty()) {
                out.push_back('_');
                prevUnderscore = true;
            }
        }
        while (!out.empty() && out.back() == '_') {
            out.pop_back();
        }
        return out.empty() ? "Material" : out;
    }

    static bool IsGenericAssimpMaterialName(const std::string& name) {
        std::string low = ToLower(name);
        if (low.empty()) return true;
        if (low == "defaultmaterial" || low == "material" || low == "lambert1" ||
            low == "initialshadinggroup" || low == "none" || low == "default") {
            return true;
        }
        if (low.rfind("material.", 0) == 0 || low.rfind("material_", 0) == 0) {
            bool digitsOnly = true;
            for (size_t i = 9; i < low.size(); ++i) {
                if (!std::isdigit(static_cast<unsigned char>(low[i]))) { digitsOnly = false; break; }
            }
            if (digitsOnly) return true;
        }
        return false;
    }

    static bool IsFoliageMaterialName(const std::string& name) {
        std::string low = ToLower(name);
        static const char* kFoliageKeywords[] = {
            "leaf", "leaves", "foliage", "grass", "flower", "fern", "bush",
            "vine", "twig", "needle", "clover", "petal", "frond", "moss",
            "reed", "cattail", "lilypad", "ivy", "hedge"
        };
        for (const char* kw : kFoliageKeywords) {
            if (low.find(kw) != std::string::npos) return true;
        }
        return false;
    }

    static bool IsSupportedImageExtension(const std::filesystem::path& p) {
        std::string ext = ToLower(p.extension().string());
        return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".webp" || ext == ".dds";
    }

    struct TextureLookupIndex {
        std::filesystem::path MeshDir;
        std::vector<std::string> AllImageFiles;
        std::unordered_map<std::string, std::string> ByFileNameLower;
        std::unordered_map<std::string, std::string> ByStemLower;

        void Build(const std::filesystem::path& meshDir) {
            MeshDir = meshDir;
            std::error_code ec;

            auto addImage = [&](const std::filesystem::path& imgPath) {
                if (!IsSupportedImageExtension(imgPath)) return;
                std::string generic = imgPath.generic_string();
                AllImageFiles.push_back(generic);
                std::string fnameLow = ToLower(imgPath.filename().string());
                std::string stemLow = ToLower(imgPath.stem().string());
                if (ByFileNameLower.find(fnameLow) == ByFileNameLower.end()) {
                    ByFileNameLower[fnameLow] = generic;
                }
                if (ByStemLower.find(stemLow) == ByStemLower.end()) {
                    ByStemLower[stemLow] = generic;
                }
            };

            auto scanDir = [&](const std::filesystem::path& dir, bool recursive) {
                if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) return;
                if (recursive) {
                    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
                        if (entry.is_regular_file(ec)) addImage(entry.path());
                    }
                } else {
                    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                        if (entry.is_regular_file(ec)) addImage(entry.path());
                    }
                }
            };

            // Prioritize dedicated Textures folders first
            scanDir(meshDir / "Textures", true);
            scanDir(meshDir / "textures", true);
            scanDir(meshDir / "Texture", true);
            scanDir(meshDir / "texture", true);
            if (meshDir.has_parent_path()) {
                auto parent = meshDir.parent_path();
                scanDir(parent / "Textures", true);
                scanDir(parent / "textures", true);
                scanDir(parent / "Texture", true);
                scanDir(parent / "texture", true);
            }
            scanDir(meshDir, false);
            if (meshDir.has_parent_path()) {
                scanDir(meshDir.parent_path(), false);
            }
        }

        std::string Resolve(const std::string& rawUri, const std::string& matName, ETextureMapType mapType, bool isFoliage) const {
            std::error_code ec;
            // 1. Explicit Assimp URI (relative, embedded output path, or author absolute path)
            if (!rawUri.empty()) {
                std::string uri = rawUri;
                if (uri.rfind("file://", 0) == 0) uri = uri.substr(7);
                std::replace(uri.begin(), uri.end(), '\\', '/');

                if (uri[0] != '*') {
                    std::filesystem::path direct(uri);
                    if (direct.is_absolute() && std::filesystem::exists(direct, ec)) {
                        return direct.lexically_normal().generic_string();
                    }
                    std::filesystem::path relToMesh = (MeshDir / direct).lexically_normal();
                    if (std::filesystem::exists(relToMesh, ec)) {
                        return relToMesh.generic_string();
                    }
                    std::string fnameLow = ToLower(direct.filename().string());
                    if (auto it = ByFileNameLower.find(fnameLow); it != ByFileNameLower.end()) {
                        return it->second;
                    }
                    std::string stemLow = ToLower(direct.stem().string());
                    if (auto it = ByStemLower.find(stemLow); it != ByStemLower.end()) {
                        return it->second;
                    }
                }
            }

            // 2. Fallback by Material Name + Map Type
            if (matName.empty()) return "";
            std::vector<std::string> baseCandidates;
            auto pushUniqueBase = [&](const std::string& b) {
                std::string low = ToLower(b);
                if (!low.empty() && std::find(baseCandidates.begin(), baseCandidates.end(), low) == baseCandidates.end()) {
                    baseCandidates.push_back(low);
                }
            };

            std::string rawMatLow = ToLower(matName);
            std::string cleanMatLow = ToLower(SanitizeAssetFileName(matName));
            pushUniqueBase(rawMatLow);
            pushUniqueBase(cleanMatLow);
            // Strip Blender-style .001/.002 numeric suffix
            if (size_t dotPos = rawMatLow.rfind('.'); dotPos != std::string::npos && dotPos + 1 < rawMatLow.size()) {
                bool allDigits = true;
                for (size_t k = dotPos + 1; k < rawMatLow.size(); ++k) {
                    if (!std::isdigit(static_cast<unsigned char>(rawMatLow[k]))) { allDigits = false; break; }
                }
                if (allDigits) pushUniqueBase(rawMatLow.substr(0, dotPos));
            }
            // Strip trailing _C / _Cutout when looking up secondary maps (e.g. Normal/Roughness)
            if (mapType != ETextureMapType::Albedo) {
                std::vector<std::string> stripped;
                for (const auto& b : baseCandidates) {
                    if (b.size() > 2 && b.compare(b.size() - 2, 2, "_c") == 0) stripped.push_back(b.substr(0, b.size() - 2));
                    if (b.size() > 7 && b.compare(b.size() - 7, 7, "_cutout") == 0) stripped.push_back(b.substr(0, b.size() - 7));
                }
                for (const auto& s : stripped) pushUniqueBase(s);
            }

            std::vector<std::string> suffixes;
            switch (mapType) {
                case ETextureMapType::Albedo:
                    if (isFoliage) {
                        suffixes = { "_c", "_cutout", "_alpha", "_opacity", "", "_diffuse", "_albedo", "_basecolor", "_base_color", "_color", "_d", "_bc" };
                    } else {
                        suffixes = { "", "_diffuse", "_albedo", "_basecolor", "_base_color", "_color", "_d", "_bc", "_c" };
                    }
                    break;
                case ETextureMapType::Normal:
                    suffixes = { "_normal", "_norm", "_nrm", "_n", "_bump" };
                    break;
                case ETextureMapType::Roughness:
                    suffixes = { "_roughness", "_rough", "_rgh", "_r" };
                    break;
                case ETextureMapType::Metallic:
                    suffixes = { "_metallic", "_metalness", "_metal", "_m" };
                    break;
                case ETextureMapType::AO:
                    suffixes = { "_ao", "_ambientocclusion", "_ambient_occlusion", "_occlusion", "_occ" };
                    break;
                case ETextureMapType::Emissive:
                    suffixes = { "_emissive", "_emission", "_emit", "_e" };
                    break;
                case ETextureMapType::ORM:
                    suffixes = { "_orm", "_arm", "_rma" };
                    break;
                default:
                    break;
            }

            for (const auto& base : baseCandidates) {
                for (const auto& suf : suffixes) {
                    if (auto it = ByStemLower.find(base + suf); it != ByStemLower.end()) {
                        return it->second;
                    }
                }
            }
            return "";
        }
    };

    bool SmartAssetPipeline::ExtractAndCreateMaterialsForMesh(
        const std::string& meshPath,
        const ImportProfile& profile,
        std::vector<std::string>& outMaterialPaths
    ) {
        outMaterialPaths.clear();
        std::error_code ec;
        std::filesystem::path p(meshPath);
        if (!std::filesystem::exists(p, ec)) return false;

        std::filesystem::path dir = p.has_parent_path() ? p.parent_path() : std::filesystem::current_path();
        std::string stem = p.stem().string();
        std::string embeddedTexOutDir = (dir / "Textures").generic_string();

        TextureLookupIndex texIndex;
        texIndex.Build(dir);

        std::vector<ExtractedMaterialInfo> extracted;
        Mesh::ExtractMaterialsFromFile(meshPath, extracted, embeddedTexOutDir);

        // Rebuild index only if ExtractMaterialsFromFile wrote new embedded textures into dir/Textures
        if (std::filesystem::exists(embeddedTexOutDir, ec)) {
            bool hadAnyFile = !texIndex.AllImageFiles.empty();
            if (!hadAnyFile) texIndex.Build(dir);
        }

        const bool singleMaterialMesh = (extracted.size() <= 1);
        bool anyMaterialResolved = false;

        if (!extracted.empty()) {
            outMaterialPaths.resize(extracted.size());
            std::filesystem::path materialsSubDir = dir / "Materials";

            for (size_t i = 0; i < extracted.size(); ++i) {
                const auto& info = extracted[i];
                bool genericName = IsGenericAssimpMaterialName(info.Name);
                std::string effectiveName = genericName
                    ? (singleMaterialMesh ? stem : (stem + "_Mat" + std::to_string(i)))
                    : info.Name;
                std::string safeMatName = SanitizeAssetFileName(effectiveName);
                bool isFoliage = IsFoliageMaterialName(effectiveName) || (genericName && IsFoliageMaterialName(stem));

                // Preserve M_<Stem>.exmat directly in dir for single generic-material meshes (backward compatible)
                bool placeInMeshDir = singleMaterialMesh && !profile.UseMaterialInstances && (genericName || ToLower(safeMatName) == ToLower(stem));
                std::filesystem::path targetDir = placeInMeshDir ? dir : materialsSubDir;
                const std::string matPrefix = profile.UseMaterialInstances ? "MI_" : "M_";
                std::filesystem::path matOutPath = targetDir / (matPrefix + safeMatName + ".exmat");

                PBRTextureSet set;
                set.BaseName = safeMatName;
                set.Directory = targetDir.generic_string();
                set.BaseColor = info.BaseColor;
                set.EmissiveColor = info.EmissiveColor;
                set.Roughness = info.Roughness;
                set.Metallic = info.Metallic;
                set.AlphaMasked = info.AlphaMasked;
                set.Translucent = info.Translucent;
                set.AlphaCutoff = info.AlphaCutoff;
                set.DoubleSided = info.DoubleSided;

                set.AlbedoPath    = texIndex.Resolve(info.AlbedoTexture,    effectiveName, ETextureMapType::Albedo,    isFoliage);
                set.NormalPath    = texIndex.Resolve(info.NormalTexture,    effectiveName, ETextureMapType::Normal,    isFoliage);
                set.RoughnessPath = texIndex.Resolve(info.RoughnessTexture, effectiveName, ETextureMapType::Roughness, isFoliage);
                set.MetallicPath  = texIndex.Resolve(info.MetallicTexture,  effectiveName, ETextureMapType::Metallic,  isFoliage);
                set.AOPath        = texIndex.Resolve(info.AOTexture,        effectiveName, ETextureMapType::AO,        isFoliage);
                set.EmissivePath  = texIndex.Resolve(info.EmissiveTexture,  effectiveName, ETextureMapType::Emissive,  isFoliage);
                set.ORMPath       = texIndex.Resolve("",                      effectiveName, ETextureMapType::ORM,       isFoliage);

                // If generic material name had no textures, also retry by mesh stem
                if (!set.HasTextures() && genericName && singleMaterialMesh) {
                    set.AlbedoPath    = texIndex.Resolve(info.AlbedoTexture,    stem, ETextureMapType::Albedo,    isFoliage);
                    set.NormalPath    = texIndex.Resolve(info.NormalTexture,    stem, ETextureMapType::Normal,    isFoliage);
                    set.RoughnessPath = texIndex.Resolve(info.RoughnessTexture, stem, ETextureMapType::Roughness, isFoliage);
                    set.MetallicPath  = texIndex.Resolve(info.MetallicTexture,  stem, ETextureMapType::Metallic,  isFoliage);
                    set.AOPath        = texIndex.Resolve(info.AOTexture,        stem, ETextureMapType::AO,        isFoliage);
                    set.EmissivePath  = texIndex.Resolve(info.EmissiveTexture,  stem, ETextureMapType::Emissive,  isFoliage);
                    set.ORMPath       = texIndex.Resolve("",                      stem, ETextureMapType::ORM,       isFoliage);
                }

                // Auto-invert Spec-Gloss (Mixamo/Sketchfab) Glossiness/Smoothness maps into PBR Roughness (1 - Gloss)
                if (!set.RoughnessPath.empty()) {
                    std::string roughLow = ToLower(set.RoughnessPath);
                    if (roughLow.find("gloss") != std::string::npos || roughLow.find("smooth") != std::string::npos) {
                        std::filesystem::path glossP(set.RoughnessPath);
                        std::filesystem::path invRoughP = glossP.parent_path() / (glossP.stem().string() + "_Roughness.png");
                        std::error_code invEc;
                        if (!std::filesystem::exists(invRoughP, invEc)) {
                            int gw = 0, gh = 0, gch = 0;
                            if (unsigned char* gData = stbi_load(set.RoughnessPath.c_str(), &gw, &gh, &gch, 4)) {
                                const size_t pxCount = static_cast<size_t>(gw) * static_cast<size_t>(gh);
                                for (size_t pi = 0; pi < pxCount; ++pi) {
                                    // Clamp minimum roughness to ~0.15 (38/255) so glossy wet eyes/surfaces never become 0.0 mirror blowouts
                                    gData[pi * 4 + 0] = static_cast<unsigned char>(std::max(38, 255 - static_cast<int>(gData[pi * 4 + 0])));
                                    gData[pi * 4 + 1] = static_cast<unsigned char>(std::max(38, 255 - static_cast<int>(gData[pi * 4 + 1])));
                                    gData[pi * 4 + 2] = static_cast<unsigned char>(std::max(38, 255 - static_cast<int>(gData[pi * 4 + 2])));
                                }
                                stbi_write_png(invRoughP.string().c_str(), gw, gh, 4, gData, gw * 4);
                                stbi_image_free(gData);
                                ENG_CORE_INFO("SmartAssetPipeline: Inverted Glossiness -> Roughness '{}'", invRoughP.generic_string());
                            }
                        }
                        if (std::filesystem::exists(invRoughP, invEc)) {
                            set.RoughnessPath = invRoughP.generic_string();
                        }
                    }
                }

                if (!set.AlbedoPath.empty()) {
                    std::string albLow = ToLower(set.AlbedoPath);
                    if (albLow.find("_c.") != std::string::npos || albLow.find("_cutout") != std::string::npos) {
                        set.AlphaMasked = true;
                        set.DoubleSided = true;
                    }
                }
                if (isFoliage && !set.Translucent) {
                    set.AlphaMasked = true;
                    set.DoubleSided = true;
                }
                {
                    // Auto-detect automotive / architectural glass materials (UE5/Unity-style smart default)
                    const std::string matLow = ToLower(effectiveName);
                    const bool looksLikeGlass =
                        matLow.find("glass") != std::string::npos ||
                        matLow.find("windscreen") != std::string::npos ||
                        matLow.find("windshield") != std::string::npos ||
                        (matLow.find("window") != std::string::npos &&
                         matLow.find("frame") == std::string::npos &&
                         matLow.find("seal") == std::string::npos &&
                         matLow.find("trim") == std::string::npos &&
                         matLow.find("rubber") == std::string::npos &&
                         matLow.find("wiper") == std::string::npos);
                    if (looksLikeGlass) {
                        set.Translucent = true;
                        set.AlphaMasked = false;
                        set.DoubleSided = true;
                        set.Roughness = std::min(set.Roughness, 0.08f);
                        if (set.BaseColor.a >= 0.99f) {
                            set.BaseColor = glm::vec4(0.06f, 0.09f, 0.13f, 0.30f);
                        }
                    }
                }
                if (set.AlphaMasked && set.AlphaCutoff <= 0.0f) {
                    set.AlphaCutoff = 0.25f;
                }

                bool hasNonDefaultScalar = glm::length(glm::vec3(set.BaseColor) - glm::vec3(1.0f)) > 0.01f
                    || glm::length(set.EmissiveColor) > 0.001f
                    || std::abs(set.Roughness - 0.5f) > 0.02f
                    || set.Metallic > 0.01f
                    || set.AlphaMasked || set.Translucent;

                if (set.HasTextures() || (!genericName && (extracted.size() > 1 || hasNonDefaultScalar))) {
                    if (profile.PackORM && set.ORMPath.empty() && (!set.AOPath.empty() || !set.RoughnessPath.empty() || !set.MetallicPath.empty())) {
                        std::string ormOut = (targetDir / ("T_" + safeMatName + "_ORM.png")).generic_string();
                        if (std::filesystem::exists(ormOut, ec)) {
                            set.ORMPath = ormOut;
                        } else {
                            std::string packed = PackORMTexture(set.AOPath, set.RoughnessPath, set.MetallicPath, ormOut);
                            if (!packed.empty()) set.ORMPath = packed;
                        }
                    }

                    if (profile.CompressTextures) {
                        auto compressSlot = [&](std::string& slotPath, ETextureMapType mapType) {
                            if (slotPath.empty()) return;
                            std::string ddsPath = CompressTextureToDDSForPipeline(slotPath, mapType, profile.GenerateMipmaps);
                            if (!ddsPath.empty()) {
                                slotPath = ddsPath;
                            }
                        };
                        compressSlot(set.AlbedoPath,    ETextureMapType::Albedo);
                        compressSlot(set.NormalPath,    ETextureMapType::Normal);
                        compressSlot(set.RoughnessPath, ETextureMapType::Roughness);
                        compressSlot(set.MetallicPath,  ETextureMapType::Metallic);
                        compressSlot(set.AOPath,        ETextureMapType::AO);
                        compressSlot(set.EmissivePath,  ETextureMapType::Emissive);
                        compressSlot(set.ORMPath,       ETextureMapType::ORM);
                    }

                    std::string matPathStr = matOutPath.generic_string();
                    if (std::filesystem::exists(matOutPath, ec)) {
                        AssetManager::ImportAsset(matPathStr);
                        outMaterialPaths[i] = matPathStr;
                    } else if (profile.UseMaterialInstances) {
                        std::string masterPath = EnsureMasterPBRMaterial(
                            materialsSubDir.generic_string(),
                            set.AlphaMasked,
                            set.Translucent,
                            set.DoubleSided
                        );
                        outMaterialPaths[i] = CreateMaterialInstance(set, masterPath, matPathStr);
                    } else {
                        outMaterialPaths[i] = CreatePBRMaterial(set, matPathStr);
                    }
                    if (!outMaterialPaths[i].empty()) {
                        anyMaterialResolved = true;
                    }
                }
            }
        }

        // Fallback: legacy stem-based texture cluster search if Assimp extraction didn't resolve materials
        if (!anyMaterialResolved) {
            std::filesystem::path legacyCandidates[] = {
                dir / ("M_" + stem + ".exmat"),
                dir / (stem + ".exmat"),
                dir / "Materials" / ("M_" + stem + ".exmat")
            };
            for (const auto& cand : legacyCandidates) {
                std::string candStr = cand.generic_string();
                if (std::filesystem::exists(candStr, ec)) {
                    AssetManager::ImportAsset(candStr);
                    outMaterialPaths = { candStr };
                    return true;
                }
            }

            auto sets = FindPBRTextureSets(texIndex.AllImageFiles);
            std::string stemLow = ToLower(stem);
            for (auto& set : sets) {
                std::string baseLow = ToLower(set.BaseName);
                if (baseLow == stemLow || stemLow.find(baseLow) != std::string::npos || baseLow.find(stemLow) != std::string::npos) {
                    if (profile.PackORM && set.ORMPath.empty() && (!set.AOPath.empty() || !set.RoughnessPath.empty() || !set.MetallicPath.empty())) {
                        std::string ormOut = (dir / ("T_" + stem + "_ORM.png")).generic_string();
                        std::string packed = PackORMTexture(set.AOPath, set.RoughnessPath, set.MetallicPath, ormOut);
                        if (!packed.empty()) set.ORMPath = packed;
                    }
                    if (profile.CompressTextures) {
                        auto compressSlot = [&](std::string& slotPath, ETextureMapType mapType) {
                            if (slotPath.empty()) return;
                            std::string ddsPath = CompressTextureToDDSForPipeline(slotPath, mapType, profile.GenerateMipmaps);
                            if (!ddsPath.empty()) slotPath = ddsPath;
                        };
                        compressSlot(set.AlbedoPath,    ETextureMapType::Albedo);
                        compressSlot(set.NormalPath,    ETextureMapType::Normal);
                        compressSlot(set.RoughnessPath, ETextureMapType::Roughness);
                        compressSlot(set.MetallicPath,  ETextureMapType::Metallic);
                        compressSlot(set.AOPath,        ETextureMapType::AO);
                        compressSlot(set.EmissivePath,  ETextureMapType::Emissive);
                        compressSlot(set.ORMPath,       ETextureMapType::ORM);
                    }
                    std::string created;
                    if (profile.UseMaterialInstances) {
                        std::string masterPath = EnsureMasterPBRMaterial(
                            (dir / "Materials").generic_string(),
                            set.AlphaMasked,
                            set.Translucent,
                            set.DoubleSided
                        );
                        created = CreateMaterialInstance(set, masterPath, (dir / "Materials" / ("MI_" + stem + ".exmat")).generic_string());
                    } else {
                        created = CreatePBRMaterial(set, (dir / ("M_" + stem + ".exmat")).generic_string());
                    }
                    if (!created.empty()) {
                        outMaterialPaths = { created };
                        return true;
                    }
                }
            }
            outMaterialPaths.clear();
            return false;
        }

        return anyMaterialResolved;
    }

    bool SmartAssetPipeline::AutoAssignPBRMaterialToMesh(Entity entity, const std::string& meshPath) {
        if (!entity || !entity.HasComponent<MeshRendererComponent>()) return false;

        std::vector<std::string> matPaths;
        if (!ExtractAndCreateMaterialsForMesh(meshPath, ImportProfile::GetDefault(), matPaths) || matPaths.empty()) {
            return false;
        }

        auto& mrc = entity.GetComponent<MeshRendererComponent>();
        bool anyAssigned = false;
        for (size_t i = 0; i < matPaths.size(); ++i) {
            if (matPaths[i].empty()) continue;
            AssetHandle matHandle = AssetManager::ImportAsset(matPaths[i]);
            if (matHandle != 0) {
                mrc.SetMaterial(i, matHandle);
                anyAssigned = true;
            }
        }
        return anyAssigned;
    }

    bool SmartAssetPipeline::AutoGenerateCollision(Entity entity, const std::string& meshPath, const AutoColliderSettings& settings) {
        if (!entity) return false;

        // Check if collision already exists on entity
        if (entity.HasComponent<BoxColliderComponent>() ||
            entity.HasComponent<SphereColliderComponent>() ||
            entity.HasComponent<CapsuleColliderComponent>() ||
            entity.HasComponent<MeshColliderComponent>() ||
            entity.HasComponent<BoxCollider2DComponent>()) {
            return true;
        }

        // Retrieve bounds
        BoundingSphere bounds;
        bool boundsFound = false;

        if (entity.HasComponent<MeshRendererComponent>()) {
            auto& mrc = entity.GetComponent<MeshRendererComponent>();
            if (mrc.MeshData) {
                if (auto mesh = AssetManager::GetMesh(mrc.MeshData)) {
                    bounds = mesh->GetBounds();
                    boundsFound = (bounds.Radius >= 0.001f);
                }
            }
        }

        if (!boundsFound && !meshPath.empty()) {
            std::vector<Vertex> verts;
            std::vector<uint32_t> inds;
            if (Mesh::LoadFromFile(meshPath, verts, inds) && !verts.empty()) {
                bounds.Min = glm::vec3(std::numeric_limits<float>::max());
                bounds.Max = glm::vec3(-std::numeric_limits<float>::max());
                for (const auto& v : verts) {
                    bounds.Min = glm::min(bounds.Min, v.Position);
                    bounds.Max = glm::max(bounds.Max, v.Position);
                }
                bounds.Center = (bounds.Min + bounds.Max) * 0.5f;
                bounds.Radius = glm::length(bounds.Max - bounds.Center);
                boundsFound = true;
            }
        }

        if (!boundsFound) {
            bounds.Min = glm::vec3(-0.5f);
            bounds.Max = glm::vec3(0.5f);
            bounds.Center = glm::vec3(0.0f);
            bounds.Radius = 0.5f;
        }

        glm::vec3 halfExtents = glm::max((bounds.Max - bounds.Min) * 0.5f, glm::vec3(0.01f));
        glm::vec3 center = bounds.Center;

        bool is3D = true;
        if (Application::HasInstance()) {
            is3D = Application::Get().GetEngineMode() == EngineMode::Mode3D;
        }

        if (is3D) {
            if (settings.AddRigidbody && !entity.HasComponent<RigidbodyComponent>()) {
                auto& rb = entity.AddComponent<RigidbodyComponent>();
                rb.Type = settings.IsStatic ? RigidbodyComponent::BodyType::Static : RigidbodyComponent::BodyType::Dynamic;
            }

            switch (settings.Type) {
                case EAutoColliderType::Box: {
                    auto& bc = entity.AddComponent<BoxColliderComponent>();
                    bc.Size = halfExtents;
                    bc.Offset = center;
                    bc.Friction = settings.Friction;
                    bc.Restitution = settings.Restitution;
                    break;
                }
                case EAutoColliderType::Sphere: {
                    auto& sc = entity.AddComponent<SphereColliderComponent>();
                    sc.Radius = std::max(0.01f, bounds.Radius);
                    sc.Offset = center;
                    sc.Friction = settings.Friction;
                    sc.Restitution = settings.Restitution;
                    break;
                }
                case EAutoColliderType::Capsule: {
                    auto& cc = entity.AddComponent<CapsuleColliderComponent>();
                    cc.Height = std::max(0.02f, bounds.Max.y - bounds.Min.y);
                    cc.Radius = std::max(0.01f, std::max(bounds.Max.x - bounds.Min.x, bounds.Max.z - bounds.Min.z) * 0.5f);
                    cc.Offset = center;
                    cc.Friction = settings.Friction;
                    cc.Restitution = settings.Restitution;
                    break;
                }
                case EAutoColliderType::ConvexHull: {
                    auto& mc = entity.AddComponent<MeshColliderComponent>();
                    mc.IsConvex = true;
                    mc.Offset = center;
                    mc.Friction = settings.Friction;
                    mc.Restitution = settings.Restitution;
                    break;
                }
            }
        } else {
            if (settings.AddRigidbody && !entity.HasComponent<Rigidbody2DComponent>()) {
                auto& rb2d = entity.AddComponent<Rigidbody2DComponent>();
                rb2d.Type = settings.IsStatic ? Rigidbody2DComponent::BodyType::Static : Rigidbody2DComponent::BodyType::Dynamic;
            }

            auto& bc2d = entity.AddComponent<BoxCollider2DComponent>();
            bc2d.Size = glm::vec2(halfExtents.x * 2.0f, halfExtents.y * 2.0f);
            bc2d.Offset = glm::vec2(center.x, center.y);
            bc2d.Friction = settings.Friction;
            bc2d.Restitution = settings.Restitution;
        }

        ENG_CORE_INFO("SmartAssetPipeline: Auto-generated collision for entity '{}'", entity.GetComponent<TagComponent>().Tag);
        return true;
    }

    // =========================================================================
    // ImportProfile Implementation (Folder Import Rules & Presets)
    // =========================================================================

    static const char* AxisConversionToString(EAxisConversion mode) {
        switch (mode) {
            case EAxisConversion::ZUpToYUp: return "ZUpToYUp";
            case EAxisConversion::Plus90X:  return "Plus90X";
            case EAxisConversion::FlipY180: return "FlipY180";
            case EAxisConversion::Auto:
            default:                        return "Auto";
        }
    }

    static EAxisConversion ParseAxisConversionString(const std::string& raw) {
        std::string low = ToLower(raw);
        if (low == "zuptoyup" || low == "z_up_to_y_up" || low == "blender") return EAxisConversion::ZUpToYUp;
        if (low == "plus90x" || low == "+90x") return EAxisConversion::Plus90X;
        if (low == "flipy180" || low == "180y") return EAxisConversion::FlipY180;
        return EAxisConversion::Auto;
    }

    std::string ImportProfile::ToJson() const {
        nlohmann::json j;
        j["UniformScale"] = UniformScale;
        j["FlipNormals"] = FlipNormals;
        j["AxisConversion"] = AxisConversionToString(AxisConversion);
        j["MergeAllMeshes"] = MergeAllMeshes;
        j["AutoGenerateLODs"] = AutoGenerateLODs;
        j["LODCount"] = LODCount;
        j["LODRatios"] = LODRatios;
        j["LODDistances"] = LODDistances;
        j["GenerateCollision"] = GenerateCollision;

        std::string colTypeStr = "Box";
        if (ColliderType == EAutoColliderType::Sphere) colTypeStr = "Sphere";
        else if (ColliderType == EAutoColliderType::Capsule) colTypeStr = "Capsule";
        else if (ColliderType == EAutoColliderType::ConvexHull) colTypeStr = "ConvexHull";
        j["ColliderType"] = colTypeStr;

        j["CollisionStatic"] = CollisionStatic;
        j["CollisionFriction"] = CollisionFriction;
        j["CollisionRestitution"] = CollisionRestitution;
        j["AddRigidbody"] = AddRigidbody;
        j["AutoAssignMaterial"] = AutoAssignMaterial;
        j["UseMaterialInstances"] = UseMaterialInstances;
        j["PackORM"] = PackORM;
        j["SkeletonCompression"] = SkeletonCompression;
        j["ImportAnimations"] = ImportAnimations;

        j["GenerateMipmaps"] = GenerateMipmaps;
        j["sRGB"] = sRGB;
        j["FilterMode"] = FilterMode;
        j["WrapMode"] = WrapMode;
        j["CompressTextures"] = CompressTextures;
        j["TextureType"] = TextureType;
        return j.dump(4);
    }

    ImportProfile ImportProfile::FromJson(const std::string& jsonStr) {
        ImportProfile p = ImportProfile::GetDefault();
        try {
            nlohmann::json j = nlohmann::json::parse(jsonStr);
            if (j.contains("UniformScale")) p.UniformScale = j["UniformScale"];
            if (j.contains("FlipNormals")) p.FlipNormals = j["FlipNormals"];
            if (j.contains("AxisConversion") && j["AxisConversion"].is_string()) {
                p.AxisConversion = ParseAxisConversionString(j["AxisConversion"].get<std::string>());
            }
            if (j.contains("MergeAllMeshes")) p.MergeAllMeshes = j["MergeAllMeshes"];
            if (j.contains("AutoGenerateLODs")) p.AutoGenerateLODs = j["AutoGenerateLODs"];
            if (j.contains("LODCount")) p.LODCount = j["LODCount"];
            if (j.contains("LODRatios")) p.LODRatios = j["LODRatios"].get<std::vector<float>>();
            if (j.contains("LODDistances")) p.LODDistances = j["LODDistances"].get<std::vector<float>>();
            if (j.contains("GenerateCollision")) p.GenerateCollision = j["GenerateCollision"];
            if (j.contains("ColliderType")) {
                std::string ct = ToLower(j["ColliderType"].get<std::string>());
                if (ct == "sphere") p.ColliderType = EAutoColliderType::Sphere;
                else if (ct == "capsule") p.ColliderType = EAutoColliderType::Capsule;
                else if (ct == "convexhull" || ct == "convex" || ct == "mesh") p.ColliderType = EAutoColliderType::ConvexHull;
                else p.ColliderType = EAutoColliderType::Box;
            }
            if (j.contains("CollisionStatic")) p.CollisionStatic = j["CollisionStatic"];
            if (j.contains("CollisionFriction")) p.CollisionFriction = j["CollisionFriction"];
            if (j.contains("CollisionRestitution")) p.CollisionRestitution = j["CollisionRestitution"];
            if (j.contains("AddRigidbody")) p.AddRigidbody = j["AddRigidbody"];
            if (j.contains("AutoAssignMaterial")) p.AutoAssignMaterial = j["AutoAssignMaterial"];
            if (j.contains("UseMaterialInstances")) p.UseMaterialInstances = j["UseMaterialInstances"];
            if (j.contains("PackORM")) p.PackORM = j["PackORM"];
            if (j.contains("SkeletonCompression")) p.SkeletonCompression = j["SkeletonCompression"];
            if (j.contains("ImportAnimations")) p.ImportAnimations = j["ImportAnimations"];

            if (j.contains("GenerateMipmaps")) p.GenerateMipmaps = j["GenerateMipmaps"];
            if (j.contains("sRGB")) p.sRGB = j["sRGB"];
            if (j.contains("FilterMode")) p.FilterMode = j["FilterMode"];
            if (j.contains("WrapMode")) p.WrapMode = j["WrapMode"];
            if (j.contains("CompressTextures")) p.CompressTextures = j["CompressTextures"];
            if (j.contains("TextureType")) p.TextureType = j["TextureType"];
        } catch (...) {}
        return p;
    }

    bool ImportProfile::SaveToFile(const std::string& filePath) const {
        std::filesystem::path p(filePath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }
        std::ofstream out(filePath);
        if (!out.is_open()) return false;
        out << ToJson();
        return true;
    }

    ImportProfile ImportProfile::LoadFromFile(const std::string& filePath) {
        if (!std::filesystem::exists(filePath)) return ImportProfile::GetDefault();
        std::ifstream in(filePath);
        if (!in.is_open()) return ImportProfile::GetDefault();
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return FromJson(content);
    }

    ImportProfile ImportProfile::GetDefault() {
        ImportProfile p;
        p.UniformScale = 1.0f;
        p.FlipNormals = false;
        p.AutoGenerateLODs = true;
        p.LODCount = 4;
        p.LODRatios = { 0.60f, 0.35f, 0.15f };
        p.LODDistances = { 15.0f, 35.0f, 60.0f };
        p.GenerateCollision = true;
        p.ColliderType = EAutoColliderType::Box;
        p.CollisionStatic = true;
        p.CollisionFriction = 0.5f;
        p.CollisionRestitution = 0.0f;
        p.AddRigidbody = true;
        p.AutoAssignMaterial = true;
        p.PackORM = true;
        p.SkeletonCompression = false;
        p.ImportAnimations = true;
        p.GenerateMipmaps = true;
        p.sRGB = true;
        p.FilterMode = "Bilinear";
        p.WrapMode = "Repeat";
        p.CompressTextures = false;
        p.TextureType = "Default";
        return p;
    }

    ImportProfile ImportProfile::GetUIProfile() {
        ImportProfile p = GetDefault();
        p.GenerateMipmaps = false; // UI textures must remain sharp with zero mipmap blur
        p.sRGB = true;
        p.FilterMode = "Bilinear";
        p.WrapMode = "Clamp";
        p.TextureType = "UI";
        p.CompressTextures = false;
        return p;
    }

    ImportProfile ImportProfile::GetCharacterProfile() {
        ImportProfile p = GetDefault();
        p.ColliderType = EAutoColliderType::Capsule; // Characters require capsule collision
        p.CollisionStatic = false;
        p.SkeletonCompression = true;
        p.ImportAnimations = true;
        p.LODRatios = { 0.70f, 0.40f, 0.20f };
        p.LODDistances = { 12.0f, 28.0f, 50.0f };
        return p;
    }

    ImportProfile ImportProfile::GetEnvironmentPropProfile() {
        ImportProfile p = GetDefault();
        p.ColliderType = EAutoColliderType::Box;
        p.CollisionStatic = true;
        p.LODRatios = { 0.60f, 0.30f, 0.12f };
        p.LODDistances = { 15.0f, 35.0f, 60.0f };
        return p;
    }

    ImportProfile ImportProfile::GetVehicleProfile() {
        ImportProfile p = GetDefault();
        p.ColliderType = EAutoColliderType::Box;
        p.CollisionStatic = false;
        p.CollisionFriction = 0.8f;
        p.CollisionRestitution = 0.1f;
        p.CompressTextures = true;
        p.GenerateMipmaps = true;
        return p;
    }

    // =========================================================================
    // Hierarchical Profile Resolution
    // =========================================================================

    ImportProfile SmartAssetPipeline::ResolveImportProfile(const std::string& targetDirectory) {
        std::filesystem::path currentDir = targetDirectory;
        if (currentDir.empty()) currentDir = std::filesystem::current_path();

        std::error_code ec;
        currentDir = std::filesystem::absolute(currentDir, ec);

        // 1. Ascend directory tree searching for nearest ImportProfile.json
        std::filesystem::path searchDir = currentDir;
        for (int depth = 0; depth < 16; ++depth) {
            std::filesystem::path candidate = searchDir / "ImportProfile.json";
            if (std::filesystem::exists(candidate, ec)) {
                ENG_CORE_INFO("SmartAssetPipeline: Loaded ImportProfile from '{}'", candidate.generic_string());
                return ImportProfile::LoadFromFile(candidate.generic_string());
            }

            if (!searchDir.has_parent_path() || searchDir == searchDir.parent_path()) {
                break;
            }
            searchDir = searchDir.parent_path();
        }

        // 2. Contextual heuristics based on directory name
        std::string lowerPath = ToLower(currentDir.generic_string());
        if (lowerPath.find("/ui") != std::string::npos || lowerPath.find("\\ui") != std::string::npos) {
            ENG_CORE_INFO("SmartAssetPipeline: Applying contextual UI profile to '{}'", targetDirectory);
            return ImportProfile::GetUIProfile();
        }
        if (lowerPath.find("/character") != std::string::npos || lowerPath.find("\\character") != std::string::npos) {
            ENG_CORE_INFO("SmartAssetPipeline: Applying contextual Character profile to '{}'", targetDirectory);
            return ImportProfile::GetCharacterProfile();
        }
        if (lowerPath.find("/vehicle") != std::string::npos || lowerPath.find("\\vehicle") != std::string::npos) {
            ENG_CORE_INFO("SmartAssetPipeline: Applying contextual Vehicle profile to '{}'", targetDirectory);
            return ImportProfile::GetVehicleProfile();
        }
        if (lowerPath.find("/prop") != std::string::npos || lowerPath.find("\\prop") != std::string::npos ||
            lowerPath.find("/environment") != std::string::npos || lowerPath.find("\\environment") != std::string::npos) {
            ENG_CORE_INFO("SmartAssetPipeline: Applying contextual Environment Prop profile to '{}'", targetDirectory);
            return ImportProfile::GetEnvironmentPropProfile();
        }

        return ImportProfile::GetDefault();
    }

    // =========================================================================
    // Zero-Touch Importers
    // =========================================================================

    bool SmartAssetPipeline::ImportMeshZeroTouch(const std::string& meshPath, const ImportProfile& profile, PipelineProgressCallback progressCb) {
        std::filesystem::path p(meshPath);
        if (!std::filesystem::exists(p)) {
            ENG_CORE_ERROR("SmartAssetPipeline: Mesh file not found: '{}'", meshPath);
            return false;
        }

        // Auto-detect skeletal meshes / embedded animation rigs -> full UE5 Skeletal + Animations + Physics Asset workflow
        bool hasSkeleton = false;
        uint32_t boneCount = 0;
        uint32_t animCount = 0;
        if (Mesh::InspectAssetInfo(meshPath, hasSkeleton, boneCount, animCount) && (hasSkeleton || animCount > 0)) {
            SkeletalImportResult skelRes = ImportSkeletalCharacterZeroTouch(meshPath, profile, progressCb, false);
            return skelRes.Success;
        }

        std::filesystem::path dir = p.has_parent_path() ? p.parent_path() : std::filesystem::current_path();
        std::string stem = p.stem().string();

        std::vector<std::string> materialPaths;
        std::string materialPath = "";

        // 0. Write pre-load transform .meta so Mesh::LoadFromFile & LOD generation apply Scale/Axis/FlipNormals consistently
        nlohmann::json meta;
        {
            std::error_code ec;
            if (std::filesystem::exists(meshPath + ".meta", ec)) {
                std::ifstream existingIn(meshPath + ".meta");
                if (existingIn.is_open()) {
                    try { existingIn >> meta; } catch (...) {}
                }
            }
            meta["Scale"] = profile.UniformScale;
            meta["FlipNormals"] = profile.FlipNormals;
            meta["AxisConversion"] = AxisConversionToString(profile.AxisConversion);
            std::ofstream preOut(meshPath + ".meta");
            if (preOut.is_open()) {
                preOut << meta.dump(4);
            }
        }

        // 1. Auto-PBR Material Detection & Extraction (Assimp + companion Textures/ + ORM pack)
        if (profile.AutoAssignMaterial) {
            if (progressCb) progressCb("Extracting & generating PBR materials for " + stem + "...", 0.1f);
            if (ExtractAndCreateMaterialsForMesh(meshPath, profile, materialPaths)) {
                for (const auto& mp : materialPaths) {
                    if (!mp.empty()) { materialPath = mp; break; }
                }
            }
        }

        // 2. Auto-LOD Generation (LOD0..LOD3: 4 distinct LOD levels)
        std::vector<AssetHandle> lodHandles;
        std::vector<float> lodDistances;
        std::vector<std::string> lodFilePaths;
        BoundingSphere cachedBounds;
        bool hasCachedBounds = false;

        if (profile.AutoGenerateLODs) {
            auto lodCb = [progressCb, &stem](int currentLOD, int totalLODs, float frac) {
                if (progressCb) {
                    std::string msg = "Generating LOD " + std::to_string(currentLOD) + "/" + std::to_string(totalLODs) + " for " + stem;
                    progressCb(msg, 0.2f + frac * 0.7f);
                }
            };
            if (MeshLODGenerator::GenerateLODFiles(meshPath, lodHandles, lodDistances, profile.LODRatios, profile.LODDistances, lodCb, &cachedBounds)) {
                hasCachedBounds = (cachedBounds.Radius > 0.0f || glm::length(cachedBounds.Max - cachedBounds.Min) > 0.0f);
            }
            for (size_t i = 1; i <= profile.LODRatios.size(); ++i) {
                std::string lodFilename = stem + "_LOD" + std::to_string(i) + ".obj";
                std::filesystem::path lodP = dir / lodFilename;
                if (std::filesystem::exists(lodP)) {
                    lodFilePaths.push_back(lodP.generic_string());
                }
            }
        }

        // 3. Auto-Collider Bounds Calculation (reuse bounds from LOD pass to avoid duplicate Assimp parse!)
        glm::vec3 boundsMin(-0.5f);
        glm::vec3 boundsMax(0.5f);
        glm::vec3 boundsCenter(0.0f);
        float boundsRadius = 0.5f;

        if (hasCachedBounds) {
            boundsMin = cachedBounds.Min;
            boundsMax = cachedBounds.Max;
            boundsCenter = cachedBounds.Center;
            boundsRadius = cachedBounds.Radius;
        } else {
            std::vector<Vertex> baseVerts;
            std::vector<uint32_t> baseInds;
            if (Mesh::LoadFromFile(meshPath, baseVerts, baseInds) && !baseVerts.empty()) {
                boundsMin = glm::vec3(std::numeric_limits<float>::max());
                boundsMax = glm::vec3(-std::numeric_limits<float>::max());
                for (const auto& v : baseVerts) {
                    boundsMin = glm::min(boundsMin, v.Position);
                    boundsMax = glm::max(boundsMax, v.Position);
                }
                boundsCenter = (boundsMin + boundsMax) * 0.5f;
                boundsRadius = glm::length(boundsMax - boundsCenter);
            }
        }
        glm::vec3 halfExtents = glm::max((boundsMax - boundsMin) * 0.5f, glm::vec3(0.01f));

        // 4. Write full companion .meta file for zero-touch configuration
        meta["Scale"] = profile.UniformScale;
        meta["FlipNormals"] = profile.FlipNormals;
        meta["AxisConversion"] = AxisConversionToString(profile.AxisConversion);
        meta["AutoGenerateLODs"] = profile.AutoGenerateLODs;
        meta["LODCount"] = profile.AutoGenerateLODs ? static_cast<int>(lodHandles.size()) : 1;
        meta["LODFiles"] = lodFilePaths;
        meta["LODDistances"] = lodDistances;
        meta["GenerateCollision"] = profile.GenerateCollision;

        std::string colTypeStr = "Box";
        if (profile.ColliderType == EAutoColliderType::Sphere) colTypeStr = "Sphere";
        else if (profile.ColliderType == EAutoColliderType::Capsule) colTypeStr = "Capsule";
        else if (profile.ColliderType == EAutoColliderType::ConvexHull) colTypeStr = "ConvexHull";
        meta["ColliderType"] = colTypeStr;

        meta["ColliderHalfExtents"] = { halfExtents.x, halfExtents.y, halfExtents.z };
        meta["ColliderCenter"] = { boundsCenter.x, boundsCenter.y, boundsCenter.z };
        meta["ColliderRadius"] = boundsRadius;
        meta["ColliderHeight"] = std::max(0.02f, boundsMax.y - boundsMin.y);
        meta["CollisionStatic"] = profile.CollisionStatic;
        meta["CollisionFriction"] = profile.CollisionFriction;
        meta["CollisionRestitution"] = profile.CollisionRestitution;
        meta["AddRigidbody"] = profile.AddRigidbody;
        meta["MaterialPath"] = materialPath;
        if (!materialPaths.empty()) {
            meta["MaterialPaths"] = materialPaths;
        }
        meta["SkeletonCompression"] = profile.SkeletonCompression;

        std::ofstream out(meshPath + ".meta");
        if (out.is_open()) {
            out << meta.dump(4);
            out.close();
        }

        // Import base mesh into AssetManager
        AssetManager::ImportAsset(meshPath);

        ENG_CORE_INFO("SmartAssetPipeline: Zero-Touch import completed for '{}' -> Material: '{}', {} LODs, Collider: {}",
                      meshPath, materialPath.empty() ? "None" : materialPath, lodHandles.size(), colTypeStr);
        return true;
    }

    bool SmartAssetPipeline::ImportTextureZeroTouch(const std::string& texturePath, const ImportProfile& profile) {
        if (!std::filesystem::exists(texturePath)) return false;

        std::string compressedDDSPath;
        if (profile.CompressTextures && !TextureCompression::IsDDSFile(texturePath)) {
            std::string dummyBase;
            ETextureMapType detectedType = DetectTextureMapType(std::filesystem::path(texturePath).filename().string(), dummyBase);
            if (ToLower(profile.TextureType) == "normalmap" || ToLower(profile.TextureType) == "normal") {
                detectedType = ETextureMapType::Normal;
            } else if (detectedType == ETextureMapType::Unknown) {
                detectedType = profile.sRGB ? ETextureMapType::Albedo : ETextureMapType::ORM;
            }
            compressedDDSPath = CompressTextureToDDSForPipeline(texturePath, detectedType, profile.GenerateMipmaps);
        }

        nlohmann::json meta;
        meta["sRGB"] = profile.sRGB;
        meta["GenerateMipmaps"] = profile.GenerateMipmaps;
        meta["FilterMode"] = profile.FilterMode;
        meta["WrapMode"] = profile.WrapMode;
        meta["Compress"] = profile.CompressTextures;
        meta["Type"] = profile.TextureType;
        if (!compressedDDSPath.empty()) {
            meta["CompressedDDSPath"] = compressedDDSPath;
        }

        WriteMetaPreservingExisting(texturePath + ".meta", meta);

        AssetManager::ImportAsset(texturePath);
        ENG_CORE_INFO("SmartAssetPipeline: Zero-Touch texture import for '{}' (Mipmaps: {}, Compress: {}, Type: {})",
                      texturePath, profile.GenerateMipmaps, profile.CompressTextures, profile.TextureType);
        return true;
    }

    // =========================================================================
    // CLI Headless Importer
    // =========================================================================

    HeadlessImportResult SmartAssetPipeline::RunHeadlessImport(const HeadlessImportConfig& config) {
        HeadlessImportResult result;
        auto startTime = std::chrono::steady_clock::now();

        ENG_CORE_INFO("[Headless Importer] Starting Batch Zero-Touch Import...");
        ENG_CORE_INFO("  Source Path:    {}", config.SourcePath);
        ENG_CORE_INFO("  Destination:    {}", config.DestinationPath.empty() ? "(In-Place)" : config.DestinationPath);
        ENG_CORE_INFO("  Custom Profile: {}", config.ProfilePath.empty() ? "(Inherit per folder)" : config.ProfilePath);
        ENG_CORE_INFO("  Cook Assets:    {}", config.CookAssets ? "YES" : "NO");

        if (config.SourcePath.empty() || !std::filesystem::exists(config.SourcePath)) {
            result.Success = false;
            result.Errors++;
            std::string err = "Source path does not exist: " + config.SourcePath;
            ENG_CORE_ERROR("[ERROR] {}", err);
            result.Messages.push_back(err);
            return result;
        }

        ImportProfile customProfile;
        bool hasCustomProfile = false;
        if (!config.ProfilePath.empty() && std::filesystem::exists(config.ProfilePath)) {
            customProfile = ImportProfile::LoadFromFile(config.ProfilePath);
            hasCustomProfile = true;
        }

        std::vector<std::string> meshPaths;
        std::vector<std::string> texturePaths;

        std::error_code ec;
        if (std::filesystem::is_directory(config.SourcePath, ec)) {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(config.SourcePath, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::string ext = ToLower(entry.path().extension().string());
                if (ext == ".fbx" || ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".dae") {
                    std::string stem = entry.path().stem().string();
                    if (stem.find("_LOD") != std::string::npos) continue; // Skip already generated LODs
                    meshPaths.push_back(entry.path().generic_string());
                } else if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp") {
                    texturePaths.push_back(entry.path().generic_string());
                }
            }
        } else {
            std::string ext = ToLower(std::filesystem::path(config.SourcePath).extension().string());
            if (ext == ".fbx" || ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".dae") {
                meshPaths.push_back(config.SourcePath);
            } else if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp") {
                texturePaths.push_back(config.SourcePath);
            }
        }

        // Process Textures first so materials can bind them
        for (const auto& texPath : texturePaths) {
            std::string targetPath = texPath;
            if (!config.DestinationPath.empty()) {
                std::filesystem::path dst = std::filesystem::path(config.DestinationPath) / std::filesystem::path(texPath).filename();
                std::filesystem::copy_file(texPath, dst, std::filesystem::copy_options::overwrite_existing, ec);
                targetPath = dst.generic_string();
            }

            ImportProfile p = hasCustomProfile ? customProfile : ResolveImportProfile(std::filesystem::path(targetPath).parent_path().generic_string());
            if (ImportTextureZeroTouch(targetPath, p)) {
                result.ProcessedTextures++;
            } else {
                result.Errors++;
            }
        }

        // Process 3D Meshes (Zero-Touch: Materials + 4 LODs + Colliders)
        std::vector<std::string> successfullyImportedMeshes;
        for (const auto& meshPath : meshPaths) {
            std::string targetPath = meshPath;
            if (!config.DestinationPath.empty()) {
                std::filesystem::path dst = std::filesystem::path(config.DestinationPath) / std::filesystem::path(meshPath).filename();
                std::filesystem::copy_file(meshPath, dst, std::filesystem::copy_options::overwrite_existing, ec);
                targetPath = dst.generic_string();
            }

            ImportProfile p = hasCustomProfile ? customProfile : ResolveImportProfile(std::filesystem::path(targetPath).parent_path().generic_string());
            if (ImportMeshZeroTouch(targetPath, p)) {
                result.ProcessedMeshes++;
                successfullyImportedMeshes.push_back(targetPath);
                if (p.AutoGenerateLODs) {
                    result.GeneratedLODs += static_cast<int>(p.LODRatios.size());
                }
                if (p.AutoAssignMaterial) {
                    std::filesystem::path matPath = std::filesystem::path(targetPath).parent_path() / ("M_" + std::filesystem::path(targetPath).stem().string() + ".exmat");
                    if (std::filesystem::exists(matPath)) result.CreatedMaterials++;
                }
            } else {
                result.Errors++;
            }
        }

        // Optional Asset Cooking
        if (config.CookAssets) {
            ENG_CORE_INFO("[Headless Importer] Cooking & pre-baking processed assets...");
            for (const auto& meshPath : successfullyImportedMeshes) {
                const std::string cookedPath = meshPath + ".cooked";
                if (!Mesh::CookToFile(meshPath, cookedPath)) {
                    const std::string message = "Failed to cook mesh: " + meshPath;
                    result.Messages.push_back(message);
                    result.Errors++;
                    ENG_CORE_ERROR("[Headless Importer] {}", message);
                    continue;
                }
                ENG_CORE_INFO("[Headless Importer] Cooked '{}' -> '{}'", meshPath, cookedPath);
            }
            ENG_CORE_INFO("[Headless Importer] Cooking phase finished ({} mesh(es)).", successfullyImportedMeshes.size());
        }

        auto endTime = std::chrono::steady_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();

        result.Success = (result.Errors == 0);
        ENG_CORE_INFO("==================================================================");
        ENG_CORE_INFO("[Engivix CLI Headless Importer] Batch Import Finished in {} ms", elapsedMs);
        ENG_CORE_INFO("  - Processed Meshes:    {}", result.ProcessedMeshes);
        ENG_CORE_INFO("  - Generated LODs:      {} (4 LODs per mesh)", result.GeneratedLODs);
        ENG_CORE_INFO("  - Created Materials:   {} (PBR Auto-Wired)", result.CreatedMaterials);
        ENG_CORE_INFO("  - Processed Textures:  {}", result.ProcessedTextures);
        ENG_CORE_INFO("  - Errors:              {}", result.Errors);
        ENG_CORE_INFO("  - Status:              {}", result.Success ? "SUCCESS (Exit 0)" : "FAILED (Errors Detected)");
        ENG_CORE_INFO("==================================================================");

        return result;
    }

    bool SmartAssetPipeline::AutoGenerateMeshLODs(Entity entity, const std::string& meshPath, const std::vector<float>& ratios, const std::vector<float>& distances) {
        return MeshLODAutomation::GenerateAndAssign(entity, meshPath, ratios, distances);
    }

    bool SmartAssetPipeline::ProcessMeshAutomations(Entity entity, const std::string& meshPath, bool generateCollision, bool generateLODs, bool autoAssignMaterial, const AutoColliderSettings& colliderSettings) {
        if (!entity) return false;

        // 1. Check for companion .meta file for pre-configured zero-touch data
        std::string metaPath = meshPath + ".meta";
        nlohmann::json metaJson;
        bool hasMeta = false;

        if (std::filesystem::exists(metaPath)) {
            std::ifstream in(metaPath);
            if (in.is_open()) {
                try {
                    in >> metaJson;
                    hasMeta = true;
                } catch (...) {}
            }
        }

        // 2. Material Assignment (multi-material submesh slots first, single-material fallback)
        if (autoAssignMaterial) {
            bool assigned = false;
            std::string firstMatPath = (hasMeta && metaJson.contains("MaterialPath") && metaJson["MaterialPath"].is_string())
                ? metaJson["MaterialPath"].get<std::string>()
                : "";
            if (entity.HasComponent<SkeletalMeshComponent>()) {
                auto& smc = entity.GetComponent<SkeletalMeshComponent>();
                if (!firstMatPath.empty() && std::filesystem::exists(firstMatPath)) {
                    AssetHandle matHandle = AssetManager::ImportAsset(firstMatPath);
                    if (matHandle != 0) {
                        smc.Material = matHandle;
                        smc.MaterialPath = firstMatPath;
                        assigned = true;
                    }
                }
            }
            if (hasMeta && metaJson.contains("MaterialPaths") && metaJson["MaterialPaths"].is_array() && entity.HasComponent<MeshRendererComponent>()) {
                auto& mrc = entity.GetComponent<MeshRendererComponent>();
                const auto& matPaths = metaJson["MaterialPaths"];
                for (size_t i = 0; i < matPaths.size(); ++i) {
                    if (!matPaths[i].is_string()) continue;
                    std::string mp = matPaths[i].get<std::string>();
                    if (!mp.empty() && std::filesystem::exists(mp)) {
                        AssetHandle matHandle = AssetManager::ImportAsset(mp);
                        if (matHandle != 0) {
                            mrc.SetMaterial(i, matHandle);
                            assigned = true;
                        }
                    }
                }
            }
            if (!assigned && !firstMatPath.empty() && std::filesystem::exists(firstMatPath)) {
                AssetHandle matHandle = AssetManager::ImportAsset(firstMatPath);
                if (entity.HasComponent<MeshRendererComponent>() && matHandle != 0) {
                    entity.GetComponent<MeshRendererComponent>().SetMaterial(0, matHandle);
                    assigned = true;
                }
            }
            if (!assigned) {
                AutoAssignPBRMaterialToMesh(entity, meshPath);
            }
        }

        // 2b. Skeletal Animation Rig & Default Clip Wiring
        if (hasMeta && metaJson.value("IsSkeletalMesh", false)) {
            if (!entity.HasComponent<AnimatorComponent>()) {
                entity.AddComponent<AnimatorComponent>();
            }
            auto& animComp = entity.GetComponent<AnimatorComponent>();
            std::string defaultAnim = metaJson.value("DefaultAnimationPath", std::string(""));
            if (!defaultAnim.empty() && std::filesystem::exists(defaultAnim)) {
                animComp.CurrentAnimationPath = defaultAnim;
                Ref<Skeleton> skel;
                std::string skelPath = metaJson.value("SkeletonPath", std::string(""));
                if (!skelPath.empty() && std::filesystem::exists(skelPath)) {
                    skel = Skeleton::LoadFromExskel(skelPath);
                }
                if (!skel) {
                    skel = Skeleton::ExtractFromFile(meshPath);
                }
                if (skel) {
                    auto animator = CreateRef<Animator>(skel);
                    if (auto clip = AnimationClip::LoadFromFile(defaultAnim, skel)) {
                        animator->PlayAnimation(clip, true);
                    }
                    animComp.RuntimeAnimator = animator;
                }
            }
        }

        // 3. LOD Linking / Generation (4 levels: LOD0..LOD3)
        if (generateLODs && entity.HasComponent<MeshRendererComponent>()) {
            auto& mrc = entity.GetComponent<MeshRendererComponent>();
            bool lodsSet = false;

            if (hasMeta && metaJson.contains("LODFiles")) {
                auto lodFiles = metaJson["LODFiles"].get<std::vector<std::string>>();
                auto lodDistances = metaJson.value("LODDistances", std::vector<float>{ 15.0f, 35.0f, 60.0f });

                std::vector<AssetHandle> handles;
                for (const auto& lf : lodFiles) {
                    if (std::filesystem::exists(lf)) {
                        handles.push_back(AssetManager::ImportAsset(lf));
                    }
                }

                if (!handles.empty()) {
                    mrc.LODMeshes = handles;
                    mrc.LODDistances = lodDistances;
                    lodsSet = true;
                }
            }

            if (!lodsSet) {
                // Generate 4 LOD levels: LOD0 (100%), LOD1 (60%), LOD2 (35%), LOD3 (15%)
                AutoGenerateMeshLODs(entity, meshPath, { 0.60f, 0.35f, 0.15f }, { 15.0f, 35.0f, 60.0f });
            }
        }

        // 4. Collision Generation
        if (generateCollision) {
            AutoColliderSettings effectiveSettings = colliderSettings;
            if (hasMeta && metaJson.contains("ColliderType")) {
                std::string ct = ToLower(metaJson["ColliderType"].get<std::string>());
                if (ct == "sphere") effectiveSettings.Type = EAutoColliderType::Sphere;
                else if (ct == "capsule") effectiveSettings.Type = EAutoColliderType::Capsule;
                else if (ct == "convexhull" || ct == "convex" || ct == "mesh") effectiveSettings.Type = EAutoColliderType::ConvexHull;
                else effectiveSettings.Type = EAutoColliderType::Box;

                if (metaJson.contains("CollisionStatic")) effectiveSettings.IsStatic = metaJson["CollisionStatic"];
                if (metaJson.contains("CollisionFriction")) effectiveSettings.Friction = metaJson["CollisionFriction"];
                if (metaJson.contains("CollisionRestitution")) effectiveSettings.Restitution = metaJson["CollisionRestitution"];
                if (metaJson.contains("AddRigidbody")) effectiveSettings.AddRigidbody = metaJson["AddRigidbody"];
            }

            AutoGenerateCollision(entity, meshPath, effectiveSettings);
        }

        return true;
    }

    static bool IsSceneTextureFile(const std::filesystem::path& p) {
        std::string ext = ToLower(p.extension().string());
        return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".webp" || ext == ".dds";
    }

    static std::string CopyExternalSceneWithDependencies(
        const std::filesystem::path& srcPath,
        const std::filesystem::path& outputDir
    ) {
        std::error_code ec;
        std::filesystem::create_directories(outputDir, ec);
        std::filesystem::path destMeshPath = (outputDir / srcPath.filename()).lexically_normal();

        std::filesystem::path srcNorm = srcPath.lexically_normal();
        if (srcNorm != destMeshPath) {
            std::filesystem::copy_file(srcPath, destMeshPath, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                return srcPath.generic_string();
            }

            std::string extLow = ToLower(srcPath.extension().string());
            if (extLow == ".gltf") {
                std::filesystem::path binSrc = srcPath;
                binSrc.replace_extension(".bin");
                if (std::filesystem::exists(binSrc, ec)) {
                    std::filesystem::copy_file(binSrc, outputDir / binSrc.filename(), std::filesystem::copy_options::overwrite_existing, ec);
                }
            } else if (extLow == ".obj") {
                std::filesystem::path mtlSrc = srcPath;
                mtlSrc.replace_extension(".mtl");
                if (std::filesystem::exists(mtlSrc, ec)) {
                    std::filesystem::copy_file(mtlSrc, outputDir / mtlSrc.filename(), std::filesystem::copy_options::overwrite_existing, ec);
                }
            }

            // Copy companion loose textures referenced by the source scene into outputDir/Textures/
            std::vector<ExtractedMaterialInfo> previewMats;
            Mesh::ExtractMaterialsFromFile(srcPath.generic_string(), previewMats);
            std::filesystem::path srcParent = srcPath.parent_path();
            std::filesystem::path srcGrand = srcParent.has_parent_path() ? srcParent.parent_path() : std::filesystem::path{};

            std::unordered_map<std::string, std::filesystem::path> srcTexByName;
            for (const auto& dirCand : { srcParent, srcParent / "Textures", srcParent / "textures", srcGrand / "Textures", srcGrand / "textures" }) {
                if (dirCand.empty() || !std::filesystem::exists(dirCand, ec)) continue;
                for (const auto& entry : std::filesystem::directory_iterator(dirCand, ec)) {
                    if (entry.is_regular_file(ec) && IsSceneTextureFile(entry.path())) {
                        std::string fnLow = ToLower(entry.path().filename().string());
                        if (srcTexByName.find(fnLow) == srcTexByName.end()) {
                            srcTexByName[fnLow] = entry.path();
                        }
                    }
                }
            }

            std::filesystem::path destTexDir = outputDir / "Textures";
            auto copyTex = [&](const std::filesystem::path& texSrc) {
                if (!std::filesystem::exists(texSrc, ec) || !std::filesystem::is_regular_file(texSrc, ec)) return;
                std::filesystem::create_directories(destTexDir, ec);
                std::filesystem::path dst = destTexDir / texSrc.filename();
                if (!std::filesystem::exists(dst, ec)) {
                    std::filesystem::copy_file(texSrc, dst, std::filesystem::copy_options::overwrite_existing, ec);
                }
            };

            for (const auto& mat : previewMats) {
                const std::string* uris[] = { &mat.AlbedoTexture, &mat.NormalTexture, &mat.RoughnessTexture, &mat.MetallicTexture, &mat.AOTexture, &mat.EmissiveTexture };
                for (const std::string* uriPtr : uris) {
                    if (uriPtr->empty()) continue;
                    std::string cleanUri = *uriPtr;
                    std::replace(cleanUri.begin(), cleanUri.end(), '\\', '/');
                    std::filesystem::path relCand = (srcParent / cleanUri).lexically_normal();
                    if (std::filesystem::exists(relCand, ec)) {
                        copyTex(relCand);
                    } else {
                        std::string fnLow = ToLower(std::filesystem::path(cleanUri).filename().string());
                        if (auto it = srcTexByName.find(fnLow); it != srcTexByName.end()) {
                            copyTex(it->second);
                        }
                    }
                }
            }
            SmartAssetPipeline::SetAssetSourceFile(destMeshPath.generic_string(), srcPath.generic_string());
        }
        return destMeshPath.generic_string();
    }

    static void ApplyColliderFromBounds(
        Entity entity,
        const BoundingSphere& bounds,
        AssetHandle meshHandle,
        const AutoColliderSettings& settings
    ) {
        (void)meshHandle;
        if (!entity) return;
        const glm::vec3 halfExtents = glm::max((bounds.Max - bounds.Min) * 0.5f, glm::vec3(0.01f));
        const glm::vec3 center = bounds.Center;

        if (settings.AddRigidbody && !entity.HasComponent<RigidbodyComponent>()) {
            auto& rb = entity.AddComponent<RigidbodyComponent>();
            rb.Type = settings.IsStatic ? RigidbodyComponent::BodyType::Static : RigidbodyComponent::BodyType::Dynamic;
        }

        switch (settings.Type) {
            case EAutoColliderType::Box: {
                auto& bc = entity.AddComponent<BoxColliderComponent>();
                bc.Size = halfExtents;
                bc.Offset = center;
                bc.Friction = settings.Friction;
                bc.Restitution = settings.Restitution;
                break;
            }
            case EAutoColliderType::Sphere: {
                auto& sc = entity.AddComponent<SphereColliderComponent>();
                sc.Radius = std::max(0.01f, bounds.Radius);
                sc.Offset = center;
                sc.Friction = settings.Friction;
                sc.Restitution = settings.Restitution;
                break;
            }
            case EAutoColliderType::Capsule: {
                auto& cc = entity.AddComponent<CapsuleColliderComponent>();
                cc.Height = std::max(0.02f, bounds.Max.y - bounds.Min.y);
                cc.Radius = std::max(0.01f, std::max(bounds.Max.x - bounds.Min.x, bounds.Max.z - bounds.Min.z) * 0.5f);
                cc.Offset = center;
                cc.Friction = settings.Friction;
                cc.Restitution = settings.Restitution;
                break;
            }
            case EAutoColliderType::ConvexHull: {
                auto& mc = entity.AddComponent<MeshColliderComponent>();
                mc.IsConvex = true;
                mc.Offset = center;
                mc.Friction = settings.Friction;
                mc.Restitution = settings.Restitution;
                break;
            }
        }
    }

    SceneHierarchyImportResult SmartAssetPipeline::ImportSceneHierarchy(
        const SceneHierarchyImportOptions& options,
        Scene* targetScene,
        PipelineProgressCallback progressCb
    ) {
        SceneHierarchyImportResult result;
        std::error_code ec;
        std::filesystem::path srcPath(options.SourceFile);
        if (options.SourceFile.empty() || !std::filesystem::exists(srcPath, ec)) {
            result.Messages.push_back("Source file does not exist: " + options.SourceFile);
            return result;
        }

        const std::string stem = srcPath.stem().string();
        std::filesystem::path outputDir;
        if (!options.OutputDirectory.empty()) {
            outputDir = std::filesystem::path(options.OutputDirectory).lexically_normal();
        } else {
            std::string projRoot = VFS::GetActiveProjectRoot();
            if (!projRoot.empty()) {
                outputDir = (std::filesystem::path(projRoot) / "Content" / "Imported" / SanitizeAssetFileName(stem)).lexically_normal();
            } else {
                outputDir = srcPath.has_parent_path() ? srcPath.parent_path() : std::filesystem::current_path();
            }
        }

        if (progressCb) progressCb("Preparing scene assets for " + stem + "...", 0.05f);
        std::string workingMeshPath = CopyExternalSceneWithDependencies(srcPath, outputDir);

        ImportProfile profile = ResolveImportProfile(outputDir.generic_string());
        profile.UniformScale = options.UniformScale;
        profile.FlipNormals = options.FlipNormals;
        profile.AutoAssignMaterial = options.ExtractMaterials;
        profile.AutoGenerateLODs = options.GenerateLODs;
        profile.GenerateCollision = options.GenerateCollision;
        profile.ColliderType = options.ColliderType;
        profile.CollisionStatic = options.CollisionStatic;

        // 1. Extract all scene materials (.exmat) & textures cleanly
        std::vector<std::string> sceneMaterialPaths;
        std::vector<AssetHandle> sceneMaterialHandles;
        if (options.ExtractMaterials) {
            if (progressCb) progressCb("Extracting materials & PBR textures...", 0.15f);
            ExtractAndCreateMaterialsForMesh(workingMeshPath, profile, sceneMaterialPaths);
            sceneMaterialHandles.resize(sceneMaterialPaths.size(), 0);
            for (size_t i = 0; i < sceneMaterialPaths.size(); ++i) {
                if (!sceneMaterialPaths[i].empty()) {
                    sceneMaterialHandles[i] = AssetManager::ImportAsset(sceneMaterialPaths[i]);
                    result.MaterialsCreated++;
                    result.CreatedAssetPaths.push_back(sceneMaterialPaths[i]);
                }
            }

            // Auto-cook extracted PBR textures to native GPU block-compressed .dds (BC7/BC5/BC4 + mipmaps)
            const std::filesystem::path texDir = outputDir / "Textures";
            if (profile.CompressTextures && std::filesystem::exists(texDir, ec)) {
                if (progressCb) progressCb("Compressing PBR textures to BC7/BC5/BC4 .dds...", 0.24f);
                for (const auto& entry : std::filesystem::directory_iterator(texDir, ec)) {
                    if (!entry.is_regular_file()) continue;
                    std::string ext = entry.path().extension().string();
                    for (char& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    if (ext != ".png" && ext != ".jpg" && ext != ".jpeg" && ext != ".tga" && ext != ".bmp") continue;

                    std::string lowStem = entry.path().stem().string();
                    for (char& ch : lowStem) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    ETextureMapType mapType = ETextureMapType::Albedo;
                    if (lowStem.find("norm") != std::string::npos || lowStem.find("nrm") != std::string::npos || lowStem.find("bump") != std::string::npos) {
                        mapType = ETextureMapType::Normal;
                    } else if (lowStem.find("rough") != std::string::npos) {
                        mapType = ETextureMapType::Roughness;
                    } else if (lowStem.find("metal") != std::string::npos) {
                        mapType = ETextureMapType::Metallic;
                    } else if (lowStem.find("_ao") != std::string::npos || lowStem.find("ambient") != std::string::npos || lowStem.find("alpha") != std::string::npos || lowStem.find("mask") != std::string::npos) {
                        mapType = ETextureMapType::AO;
                    } else if (lowStem.find("orm") != std::string::npos) {
                        mapType = ETextureMapType::ORM;
                    }

                    std::string srcTex = entry.path().generic_string();
                    std::string ddsPath = CompressTextureToDDSForPipeline(srcTex, mapType, profile.GenerateMipmaps, texDir.generic_string());
                    if (!ddsPath.empty()) {
                        nlohmann::json srcMeta;
                        srcMeta["CompressedDDSPath"] = VFS::ToVirtualPath(ddsPath);
                        WriteMetaPreservingExisting(srcTex + ".meta", srcMeta);
                        result.CreatedAssetPaths.push_back(ddsPath);
                    }
                }
            }
        }

        // 2. Extract node hierarchy and deduplicated local-space unique meshes via Assimp
        if (progressCb) progressCb("Extracting scene hierarchy & splitting meshes...", 0.30f);
        ExtractedSceneHierarchy hierarchy;
        if (!Mesh::ExtractSceneHierarchy(workingMeshPath, hierarchy, options.UniformScale, options.FlipNormals, options.AxisConversion)) {
            result.Messages.push_back("Failed to extract mesh hierarchy from: " + workingMeshPath);
            return result;
        }

        // 3. Export each unique mesh as a fast lossless binary .exmesh + .meta + optional LODs
        const std::filesystem::path meshesDir = outputDir / "Meshes";
        std::filesystem::create_directories(meshesDir, ec);

        std::vector<AssetHandle> uniqueMeshHandles(hierarchy.UniqueMeshes.size(), 0);
        std::vector<glm::vec3> uniqueMeshPivotShifts(hierarchy.UniqueMeshes.size(), glm::vec3(0.0f));
        std::vector<std::vector<AssetHandle>> uniqueMeshMaterials(hierarchy.UniqueMeshes.size());
        std::vector<std::vector<AssetHandle>> uniqueMeshLODs(hierarchy.UniqueMeshes.size());
        std::vector<std::vector<float>> uniqueMeshLODDists(hierarchy.UniqueMeshes.size());

        const std::string lowerOutDir = [&]() {
            std::string s = outputDir.generic_string();
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        }();
        const bool isVehicleImport = (lowerOutDir.find("/vehicle") != std::string::npos ||
                                      lowerOutDir.find("\\vehicle") != std::string::npos ||
                                      profile.ColliderType == EAutoColliderType::Box && !profile.CollisionStatic && profile.CollisionFriction > 0.75f);

        auto isWheelOrDiscName = [](const std::string& name) -> bool {
            std::string low = name;
            for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (low.find("steering") != std::string::npos ||
                low.find("spare") != std::string::npos ||
                low.find("arch") != std::string::npos ||
                low.find("well") != std::string::npos ||
                low.find("liner") != std::string::npos ||
                low.find("mud") != std::string::npos ||
                low.find("bolt") != std::string::npos) {
                return false;
            }
            return low.find("wheel") != std::string::npos ||
                   low.find("tyre") != std::string::npos ||
                   low.find("tire") != std::string::npos ||
                   low.find("rim") != std::string::npos ||
                   low.find("disc") != std::string::npos ||
                   low.find("rotor") != std::string::npos;
        };

        std::string colTypeStr = "Box";
        if (options.ColliderType == EAutoColliderType::Sphere) colTypeStr = "Sphere";
        else if (options.ColliderType == EAutoColliderType::Capsule) colTypeStr = "Capsule";
        else if (options.ColliderType == EAutoColliderType::ConvexHull) colTypeStr = "ConvexHull";

        for (size_t u = 0; u < hierarchy.UniqueMeshes.size(); ++u) {
            const auto& um = hierarchy.UniqueMeshes[u];
            if (progressCb) {
                float frac = 0.35f + 0.45f * (static_cast<float>(u) / static_cast<float>(std::max<size_t>(1, hierarchy.UniqueMeshes.size())));
                progressCb("Exporting mesh " + um.Name + "...", frac);
            }

            std::string safeName = SanitizeAssetFileName(um.Name);
            if (safeName.empty()) safeName = "Part_" + std::to_string(u);
            std::filesystem::path exmeshPath = meshesDir / ("SM_" + safeName + ".exmesh");
            if (std::filesystem::exists(exmeshPath, ec)) {
                exmeshPath = meshesDir / ("SM_" + safeName + "_" + std::to_string(u) + ".exmesh");
            }
            std::string exmeshStr = exmeshPath.generic_string();

            bool saved = false;
            if (isVehicleImport && isWheelOrDiscName(um.Name) && !um.Vertices.empty()) {
                glm::vec3 mn(std::numeric_limits<float>::max());
                glm::vec3 mx(std::numeric_limits<float>::lowest());
                for (const auto& v : um.Vertices) {
                    mn = glm::min(mn, v.Position);
                    mx = glm::max(mx, v.Position);
                }
                const glm::vec3 c = 0.5f * (mn + mx);
                if (glm::length(c) > 0.0005f) {
                    auto shiftedVerts = um.Vertices;
                    auto shiftedSubs = um.Submeshes;
                    for (auto& v : shiftedVerts) v.Position -= c;
                    for (auto& sm : shiftedSubs) {
                        sm.Bounds.Center -= c;
                        sm.Bounds.Min -= c;
                        sm.Bounds.Max -= c;
                    }
                    saved = Mesh::SaveToExMesh(exmeshStr, shiftedVerts, um.Indices, shiftedSubs);
                    if (saved) uniqueMeshPivotShifts[u] = c;
                } else {
                    saved = Mesh::SaveToExMesh(exmeshStr, um.Vertices, um.Indices, um.Submeshes);
                }
            } else {
                saved = Mesh::SaveToExMesh(exmeshStr, um.Vertices, um.Indices, um.Submeshes);
            }
            if (!saved) {
                result.Messages.push_back("Failed to save split mesh: " + exmeshStr);
                continue;
            }

            AssetHandle meshHandle = AssetManager::ImportAsset(exmeshStr);
            uniqueMeshHandles[u] = meshHandle;
            result.UniqueMeshesCreated++;
            result.CreatedAssetPaths.push_back(exmeshStr);

            // Map local material slots -> extracted .exmat paths & handles
            std::vector<std::string> localMatPaths;
            std::string firstMatPath;
            uniqueMeshMaterials[u].resize(um.MaterialIndices.size(), 0);
            localMatPaths.resize(um.MaterialIndices.size());
            for (size_t slot = 0; slot < um.MaterialIndices.size(); ++slot) {
                uint32_t origIdx = um.MaterialIndices[slot];
                if (origIdx < sceneMaterialPaths.size()) {
                    localMatPaths[slot] = sceneMaterialPaths[origIdx];
                    uniqueMeshMaterials[u][slot] = sceneMaterialHandles[origIdx];
                    if (firstMatPath.empty() && !localMatPaths[slot].empty()) {
                        firstMatPath = localMatPaths[slot];
                    }
                }
            }

            // Optional LODs per unique split mesh
            std::vector<std::string> lodFiles;
            if (options.GenerateLODs) {
                std::vector<AssetHandle> lodHandles;
                std::vector<float> lodDists;
                if (MeshLODGenerator::GenerateLODFiles(exmeshStr, lodHandles, lodDists, profile.LODRatios, profile.LODDistances)) {
                    uniqueMeshLODs[u] = std::move(lodHandles);
                    uniqueMeshLODDists[u] = std::move(lodDists);
                    for (size_t l = 1; l <= profile.LODRatios.size(); ++l) {
                        std::filesystem::path lp = meshesDir / ("SM_" + safeName + "_LOD" + std::to_string(l) + ".obj");
                        if (std::filesystem::exists(lp, ec)) lodFiles.push_back(lp.generic_string());
                    }
                }
            }

            // Write companion .meta file so dragging individual .exmesh assets later keeps materials & bounds
            glm::vec3 halfExtents = glm::max((um.Bounds.Max - um.Bounds.Min) * 0.5f, glm::vec3(0.01f));
            nlohmann::json meta;
            meta["Scale"] = 1.0f;
            meta["FlipNormals"] = false;
            meta["AutoGenerateLODs"] = options.GenerateLODs;
            meta["LODCount"] = options.GenerateLODs ? static_cast<int>(uniqueMeshLODs[u].size()) : 1;
            meta["LODFiles"] = lodFiles;
            meta["LODDistances"] = uniqueMeshLODDists[u];
            meta["GenerateCollision"] = options.GenerateCollision;
            meta["ColliderType"] = colTypeStr;
            meta["ColliderHalfExtents"] = { halfExtents.x, halfExtents.y, halfExtents.z };
            meta["ColliderCenter"] = { um.Bounds.Center.x, um.Bounds.Center.y, um.Bounds.Center.z };
            meta["ColliderRadius"] = um.Bounds.Radius;
            meta["ColliderHeight"] = std::max(0.02f, um.Bounds.Max.y - um.Bounds.Min.y);
            meta["CollisionStatic"] = options.CollisionStatic;
            meta["CollisionFriction"] = profile.CollisionFriction;
            meta["CollisionRestitution"] = profile.CollisionRestitution;
            meta["AddRigidbody"] = true;
            meta["MaterialPath"] = firstMatPath;
            if (!localMatPaths.empty()) meta["MaterialPaths"] = localMatPaths;

            std::ofstream metaOut(exmeshStr + ".meta");
            if (metaOut.is_open()) {
                metaOut << meta.dump(4);
            }
        }

        // 4. Construct ECS hierarchy in targetScene (if placing) or temporary Scene (if prefab-only)
        std::shared_ptr<Scene> ownedTempScene;
        Scene* buildScene = (options.PlaceInActiveScene && targetScene != nullptr) ? targetScene : nullptr;
        if (!buildScene) {
            ownedTempScene = std::make_shared<Scene>();
            buildScene = ownedTempScene.get();
        }

        if (progressCb) progressCb("Constructing level hierarchy & prefabs...", 0.85f);

        std::vector<Entity> createdEntities(hierarchy.Nodes.size());
        AutoColliderSettings colSettings;
        colSettings.Type = options.ColliderType;
        colSettings.IsStatic = options.CollisionStatic;
        colSettings.AddRigidbody = true;
        colSettings.Friction = profile.CollisionFriction;
        colSettings.Restitution = profile.CollisionRestitution;

        for (size_t i = 0; i < hierarchy.Nodes.size(); ++i) {
            const auto& node = hierarchy.Nodes[i];
            Entity ent = buildScene->CreateEntity(node.Name);
            auto& tc = ent.GetComponent<TransformComponent>();
            tc.Translation = node.LocalTranslation;
            if (node.UniqueMeshIndex >= 0 && node.UniqueMeshIndex < static_cast<int>(uniqueMeshPivotShifts.size())) {
                tc.Translation += uniqueMeshPivotShifts[node.UniqueMeshIndex];
            }
            tc.SetRotation(node.LocalRotation);
            tc.Scale = node.LocalScale;

            if (node.UniqueMeshIndex >= 0 && node.UniqueMeshIndex < static_cast<int>(hierarchy.UniqueMeshes.size())) {
                int uIdx = node.UniqueMeshIndex;
                AssetHandle meshHandle = uniqueMeshHandles[uIdx];
                if (meshHandle != 0) {
                    auto& mrc = ent.AddComponent<MeshRendererComponent>();
                    mrc.MeshData = meshHandle;

                    const auto& mats = uniqueMeshMaterials[uIdx];
                    for (size_t slot = 0; slot < mats.size(); ++slot) {
                        if (mats[slot] != 0) {
                            mrc.SetMaterial(slot, mats[slot]);
                        }
                    }

                    if (!uniqueMeshLODs[uIdx].empty()) {
                        mrc.LODMeshes = uniqueMeshLODs[uIdx];
                        mrc.LODDistances = uniqueMeshLODDists[uIdx];
                    }

                    if (options.GenerateCollision) {
                        ApplyColliderFromBounds(ent, hierarchy.UniqueMeshes[uIdx].Bounds, meshHandle, colSettings);
                    }
                }
            }

            createdEntities[i] = ent;
            result.NodesCreated++;
        }

        // Attach children in reverse order so ParentEntity (head-insert) preserves original sibling order
        for (int i = static_cast<int>(hierarchy.Nodes.size()) - 1; i >= 1; --i) {
            int parentIdx = hierarchy.Nodes[i].ParentIndex;
            if (parentIdx >= 0 && parentIdx < i && createdEntities[parentIdx] && createdEntities[i]) {
                buildScene->ParentEntity(createdEntities[i], createdEntities[parentIdx]);
            }
        }

        // 5. Export .exprefab and link PrefabComponent / PrefabChildComponent
        Entity rootEnt = createdEntities.empty() ? Entity{} : createdEntities[0];
        if (options.CreatePrefab && rootEnt) {
            std::filesystem::path prefabFile = outputDir / (SanitizeAssetFileName(stem) + ".exprefab");
            std::string prefabPath = prefabFile.generic_string();
            if (PrefabManager::CreatePrefabFromEntity(rootEnt, prefabPath)) {
                result.PrefabPath = prefabPath;
                result.CreatedAssetPaths.push_back(prefabPath);

                if (rootEnt.HasComponent<PrefabComponent>()) {
                    auto& pc = rootEnt.GetComponent<PrefabComponent>();
                    pc.InstanceChildren.clear();
                    for (size_t i = 1; i < createdEntities.size(); ++i) {
                        if (!createdEntities[i]) continue;
                        if (!createdEntities[i].HasComponent<PrefabChildComponent>()) {
                            createdEntities[i].AddComponent<PrefabChildComponent>(rootEnt.GetHandle(), static_cast<uint32_t>(i));
                        }
                        pc.InstanceChildren.push_back(createdEntities[i].GetHandle());
                    }
                }
            }
        }

        if (options.PlaceInActiveScene && targetScene != nullptr) {
            if (rootEnt && options.PlacementOffset != glm::vec3(0.0f)) {
                rootEnt.GetComponent<TransformComponent>().Translation += options.PlacementOffset;
                rootEnt.GetComponent<TransformComponent>().SetDirty();
            }
            result.RootEntity = rootEnt;
        }
        result.Success = (result.UniqueMeshesCreated > 0 && result.NodesCreated > 0);

        if (progressCb) progressCb("Scene Hierarchy Import complete!", 1.0f);
        ENG_CORE_INFO("SmartAssetPipeline::ImportSceneHierarchy: '{}' -> {} nodes, {} unique meshes, {} materials, prefab='{}'",
            srcPath.filename().string(), result.NodesCreated, result.UniqueMeshesCreated, result.MaterialsCreated,
            result.PrefabPath.empty() ? "None" : result.PrefabPath);
        return result;
    }

    SkeletalImportResult SmartAssetPipeline::ImportSkeletalCharacterZeroTouch(
        const std::string& meshPath,
        const ImportProfile& profile,
        PipelineProgressCallback progressCb,
        bool createCharacterPrefab,
        const std::string& outputDirOverride
    ) {
        SkeletalImportResult result;
        result.MeshPath = meshPath;
        std::error_code ec;
        std::filesystem::path p(meshPath);
        if (meshPath.empty() || !std::filesystem::exists(p, ec)) {
            ENG_CORE_ERROR("SmartAssetPipeline::ImportSkeletalCharacterZeroTouch: File not found: '{}'", meshPath);
            return result;
        }

        const std::filesystem::path dir = p.has_parent_path() ? p.parent_path() : std::filesystem::current_path();
        const std::filesystem::path outBaseDir = !outputDirOverride.empty()
            ? std::filesystem::path(outputDirOverride)
            : dir;
        if (!outputDirOverride.empty()) {
            std::filesystem::create_directories(outBaseDir, ec);
        }
        const std::string stem = p.stem().string();
        const std::string safeStem = SanitizeAssetFileName(stem);

        bool hasSkel = false;
        uint32_t boneCount = 0;
        uint32_t animCount = 0;
        Mesh::InspectAssetInfo(meshPath, hasSkel, boneCount, animCount);
        result.BoneCount = boneCount;

        // 1. Extract & create PBR materials (skip for animation-only FBX without skin)
        std::string firstMatPath;
        if (profile.AutoAssignMaterial && hasSkel) {
            if (progressCb) progressCb("Extracting character PBR materials for " + stem + "...", 0.15f);
            if (ExtractAndCreateMaterialsForMesh(meshPath, profile, result.MaterialPaths)) {
                for (const auto& mp : result.MaterialPaths) {
                    if (!mp.empty()) {
                        firstMatPath = mp;
                        break;
                    }
                }
            }
        }

        // 2. Extract & save Skeleton (.exskel)
        if (progressCb) progressCb("Extracting Skeleton for " + stem + "...", 0.35f);
        Ref<Skeleton> skeleton = Skeleton::ExtractFromFile(meshPath);
        if (skeleton && skeleton->BoneCounter > 0) {
            result.IsSkeletalMesh = true;
            result.BoneCount = static_cast<uint32_t>(skeleton->BoneCounter);
            std::filesystem::path skelOut = outBaseDir / "Skeletons" / ("SK_" + safeStem + ".exskel");
            if (skeleton->SaveToExskel(skelOut.generic_string())) {
                result.SkeletonPath = skelOut.generic_string();
            }
        }

        // 3. Extract all embedded Animation Clips (.exanim) with optional keyframe compression
        if (profile.ImportAnimations && animCount > 0) {
            if (progressCb) progressCb("Extracting " + std::to_string(animCount) + " animation clip(s)...", 0.55f);
            std::vector<Ref<AnimationClip>> clips = AnimationClip::LoadAllFromFile(meshPath, skeleton);
            std::filesystem::path animDir = !outputDirOverride.empty() ? outBaseDir : (dir / "Animations");
            std::unordered_map<std::string, int> usedClipNames;

            for (size_t i = 0; i < clips.size(); ++i) {
                const auto& clip = clips[i];
                if (!clip) continue;

                if (profile.SkeletonCompression) {
                    result.CompressedKeyframesRemoved += clip->CompressChannels();
                }

                std::string rawClipName = clip->Name;
                std::string clipLow = ToLower(rawClipName);
                if (rawClipName.empty() || clipLow == "mixamo.com" || clipLow == "take 001" || clipLow == "scene") {
                    rawClipName = (clips.size() > 1) ? (safeStem + "_Anim" + std::to_string(i)) : safeStem;
                }
                std::string safeClipName = SanitizeAssetFileName(rawClipName);
                int count = ++usedClipNames[safeClipName];
                if (count > 1) safeClipName += "_" + std::to_string(count);

                std::filesystem::path exanimPath = animDir / (safeClipName + ".exanim");
                std::string exanimStr = exanimPath.generic_string();
                if (clip->SaveToExanim(exanimStr, p.generic_string(), static_cast<int>(i), profile.SkeletonCompression)) {
                    AssetManager::ImportAsset(exanimStr);
                    result.AnimationPaths.push_back(exanimStr);
                }
            }
        }

        // 4. Auto-generate Physics Asset (.exphysasset) fitted to skinned bones
        if (progressCb) progressCb("Generating Ragdoll Physics Asset for " + stem + "...", 0.75f);
        if (skeleton && skeleton->BoneCounter > 0) {
            PhysicsAsset physAsset = PhysicsAsset::GenerateFromFile(meshPath, skeleton);
            physAsset.SkeletonPath = result.SkeletonPath;
            physAsset.SourceMeshPath = p.generic_string();
            if (!physAsset.Bodies.empty()) {
                std::filesystem::path physOut = dir / "Physics" / ("PA_" + safeStem + ".exphysasset");
                if (physAsset.SaveToFile(physOut.generic_string())) {
                    result.PhysicsAssetPath = physOut.generic_string();
                    result.PhysicsBodiesCount = static_cast<uint32_t>(physAsset.Bodies.size());
                }
            }
        }

        // 5. Compute tight bounds for Character Capsule & save Skeletal .meta (skip mesh load for animation-only FBX)
        glm::vec3 boundsMin(-0.4f, 0.0f, -0.4f);
        glm::vec3 boundsMax(0.4f, 1.8f, 0.4f);
        glm::vec3 boundsCenter(0.0f, 0.9f, 0.0f);
        float boundsRadius = 0.9f;
        if (hasSkel) {
            std::vector<Vertex> verts;
            std::vector<uint32_t> inds;
            if (Mesh::LoadFromFile(meshPath, verts, inds) && !verts.empty()) {
                boundsMin = glm::vec3(std::numeric_limits<float>::max());
                boundsMax = glm::vec3(-std::numeric_limits<float>::max());
                for (const auto& v : verts) {
                    boundsMin = glm::min(boundsMin, v.Position);
                    boundsMax = glm::max(boundsMax, v.Position);
                }
                boundsCenter = (boundsMin + boundsMax) * 0.5f;
                boundsRadius = glm::length(boundsMax - boundsCenter);
            }
        }
        glm::vec3 halfExtents = glm::max((boundsMax - boundsMin) * 0.5f, glm::vec3(0.05f));
        float capsuleHeight = std::max(0.2f, boundsMax.y - boundsMin.y);
        float capsuleRadius = std::max(0.1f, std::min(halfExtents.x, halfExtents.z));

        nlohmann::json meta;
        if (std::filesystem::exists(meshPath + ".meta", ec)) {
            std::ifstream existingIn(meshPath + ".meta");
            if (existingIn.is_open()) {
                try { existingIn >> meta; } catch (...) {}
            }
        }
        meta["IsSkeletalMesh"] = true;
        meta["BoneCount"] = result.BoneCount;
        meta["Scale"] = profile.UniformScale;
        meta["FlipNormals"] = profile.FlipNormals;
        meta["AutoGenerateLODs"] = false; // Preserve vertex bone skinning weights
        meta["GenerateCollision"] = true;
        meta["ColliderType"] = "Capsule";
        meta["ColliderHalfExtents"] = { halfExtents.x, halfExtents.y, halfExtents.z };
        meta["ColliderCenter"] = { boundsCenter.x, boundsCenter.y, boundsCenter.z };
        meta["ColliderRadius"] = capsuleRadius;
        meta["ColliderHeight"] = capsuleHeight;
        meta["CollisionStatic"] = false;
        meta["AddRigidbody"] = false;
        meta["MaterialPath"] = firstMatPath;
        if (!result.MaterialPaths.empty()) meta["MaterialPaths"] = result.MaterialPaths;
        if (!result.SkeletonPath.empty()) meta["SkeletonPath"] = result.SkeletonPath;
        if (!result.PhysicsAssetPath.empty()) meta["PhysicsAssetPath"] = result.PhysicsAssetPath;
        if (!result.AnimationPaths.empty()) {
            meta["AnimationPaths"] = result.AnimationPaths;
            meta["DefaultAnimationPath"] = result.AnimationPaths.front();
        }
        meta["SkeletonCompression"] = profile.SkeletonCompression;

        std::ofstream metaOut(meshPath + ".meta");
        if (metaOut.is_open()) {
            metaOut << meta.dump(4);
        }

        AssetHandle meshHandle = AssetManager::ImportAsset(meshPath);

        // 6. Optional ready-to-drop Rig Prefab (.exprefab) with SkeletalMesh + Animator + Capsule
        if (createCharacterPrefab && meshHandle != 0) {
            auto tempScene = std::make_shared<Scene>();
            Entity charEnt = tempScene->CreateEntity(stem);
            auto& smc = charEnt.AddComponent<SkeletalMeshComponent>();
            smc.MeshData = meshHandle;
            smc.MeshPath = p.generic_string();
            if (!firstMatPath.empty()) {
                smc.Material = AssetManager::ImportAsset(firstMatPath);
                smc.MaterialPath = firstMatPath;
            }
            auto& anim = charEnt.AddComponent<AnimatorComponent>();
            if (!result.AnimationPaths.empty()) {
                anim.CurrentAnimationPath = result.AnimationPaths.front();
            }
            auto& cap = charEnt.AddComponent<CapsuleColliderComponent>();
            cap.Radius = capsuleRadius;
            cap.Height = capsuleHeight;
            cap.Offset = boundsCenter;

            std::filesystem::path prefabOut = dir / ("SKEL_" + safeStem + ".exprefab");
            if (PrefabManager::CreatePrefabFromEntity(charEnt, prefabOut.generic_string())) {
                result.PrefabPath = prefabOut.generic_string();
            }
        }

        result.Success = (meshHandle != 0) && (result.IsSkeletalMesh || !result.AnimationPaths.empty());
        if (progressCb) progressCb("Skeletal Character import complete!", 1.0f);
        ENG_CORE_INFO("SmartAssetPipeline::ImportSkeletalCharacterZeroTouch: '{}' -> {} bones, {} anim(s), physics bodies={}, compressedKeysRemoved={}",
            p.filename().string(), result.BoneCount, result.AnimationPaths.size(), result.PhysicsBodiesCount, result.CompressedKeyframesRemoved);
        return result;
    }

    std::string SmartAssetPipeline::MergeMeshesToExMesh(
        const std::vector<std::string>& meshPaths,
        const std::string& outputExmeshPath,
        const ImportProfile& profile,
        PipelineProgressCallback progressCb
    ) {
        if (meshPaths.empty() || outputExmeshPath.empty()) return "";

        std::vector<Vertex> mergedVertices;
        std::vector<uint32_t> mergedIndices;
        std::vector<Submesh> mergedSubmeshes;
        std::vector<std::string> mergedMaterialPaths;
        std::unordered_map<std::string, uint32_t> matPathToMergedSlot;

        std::error_code ec;
        for (size_t mIdx = 0; mIdx < meshPaths.size(); ++mIdx) {
            const std::string& mp = meshPaths[mIdx];
            if (!std::filesystem::exists(mp, ec)) continue;
            if (progressCb) {
                float frac = 0.1f + 0.7f * (static_cast<float>(mIdx) / static_cast<float>(meshPaths.size()));
                progressCb("Merging " + std::filesystem::path(mp).filename().string() + "...", frac);
            }

            // Write pre-meta so Mesh::LoadFromFile honors Scale, FlipNormals, and AxisConversion cleanly
            {
                nlohmann::json preMeta;
                if (std::filesystem::exists(mp + ".meta", ec)) {
                    std::ifstream pin(mp + ".meta");
                    if (pin.is_open()) { try { pin >> preMeta; } catch (...) {} }
                }
                preMeta["Scale"] = profile.UniformScale;
                preMeta["FlipNormals"] = profile.FlipNormals;
                preMeta["AxisConversion"] = AxisConversionToString(profile.AxisConversion);
                std::ofstream pout(mp + ".meta");
                if (pout.is_open()) pout << preMeta.dump(4);
            }

            std::vector<Vertex> verts;
            std::vector<uint32_t> inds;
            std::vector<Submesh> subs;
            if (!Mesh::LoadFromFile(mp, verts, inds, &subs) || verts.empty() || inds.empty()) {
                continue;
            }

            std::vector<std::string> srcMats;
            if (profile.AutoAssignMaterial) {
                ExtractAndCreateMaterialsForMesh(mp, profile, srcMats);
            }

            const uint32_t vOffset = static_cast<uint32_t>(mergedVertices.size());
            const uint32_t iOffset = static_cast<uint32_t>(mergedIndices.size());
            mergedVertices.insert(mergedVertices.end(), verts.begin(), verts.end());
            mergedIndices.reserve(mergedIndices.size() + inds.size());
            for (uint32_t idx : inds) {
                mergedIndices.push_back(vOffset + idx);
            }

            auto remapMaterialSlot = [&](uint32_t origSlot) -> uint32_t {
                std::string matPath = (origSlot < srcMats.size()) ? srcMats[origSlot] : "";
                if (matPath.empty()) return 0;
                if (auto it = matPathToMergedSlot.find(matPath); it != matPathToMergedSlot.end()) {
                    return it->second;
                }
                uint32_t newSlot = static_cast<uint32_t>(mergedMaterialPaths.size());
                matPathToMergedSlot[matPath] = newSlot;
                mergedMaterialPaths.push_back(matPath);
                return newSlot;
            };

            if (subs.empty()) {
                Submesh sub;
                sub.BaseIndex = iOffset;
                sub.IndexCount = static_cast<uint32_t>(inds.size());
                sub.MaterialIndex = remapMaterialSlot(0);
                sub.Name = std::filesystem::path(mp).stem().string();
                mergedSubmeshes.push_back(std::move(sub));
            } else {
                for (auto sub : subs) {
                    sub.BaseVertex = 0;
                    sub.BaseIndex = iOffset + sub.BaseIndex;
                    sub.MaterialIndex = remapMaterialSlot(sub.MaterialIndex);
                    if (sub.Name.empty()) sub.Name = std::filesystem::path(mp).stem().string();
                    mergedSubmeshes.push_back(std::move(sub));
                }
            }
        }

        if (mergedVertices.empty() || mergedIndices.empty()) {
            return "";
        }
        if (!Mesh::SaveToExMesh(outputExmeshPath, mergedVertices, mergedIndices, mergedSubmeshes)) {
            return "";
        }

        glm::vec3 bMin(std::numeric_limits<float>::max()), bMax(-std::numeric_limits<float>::max());
        for (const auto& v : mergedVertices) {
            bMin = glm::min(bMin, v.Position);
            bMax = glm::max(bMax, v.Position);
        }
        glm::vec3 bCenter = (bMin + bMax) * 0.5f;
        float bRadius = glm::length(bMax - bCenter);
        glm::vec3 halfExtents = glm::max((bMax - bMin) * 0.5f, glm::vec3(0.01f));

        std::vector<AssetHandle> lodHandles;
        std::vector<float> lodDists;
        std::vector<std::string> lodFiles;
        std::filesystem::path outP(outputExmeshPath);
        std::filesystem::path outDir = outP.has_parent_path() ? outP.parent_path() : std::filesystem::current_path();
        std::string outStem = outP.stem().string();

        if (profile.AutoGenerateLODs) {
            MeshLODGenerator::GenerateLODFiles(outputExmeshPath, lodHandles, lodDists, profile.LODRatios, profile.LODDistances);
            for (size_t i = 1; i <= profile.LODRatios.size(); ++i) {
                std::filesystem::path lp = outDir / (outStem + "_LOD" + std::to_string(i) + ".obj");
                if (std::filesystem::exists(lp, ec)) lodFiles.push_back(lp.generic_string());
            }
        }

        std::string colTypeStr = "Box";
        if (profile.ColliderType == EAutoColliderType::Sphere) colTypeStr = "Sphere";
        else if (profile.ColliderType == EAutoColliderType::Capsule) colTypeStr = "Capsule";
        else if (profile.ColliderType == EAutoColliderType::ConvexHull) colTypeStr = "ConvexHull";

        nlohmann::json meta;
        meta["Scale"] = 1.0f; // Already baked into merged vertices
        meta["FlipNormals"] = false;
        meta["AxisConversion"] = AxisConversionToString(profile.AxisConversion);
        meta["AutoGenerateLODs"] = profile.AutoGenerateLODs;
        meta["LODCount"] = profile.AutoGenerateLODs ? static_cast<int>(lodHandles.size()) : 1;
        meta["LODFiles"] = lodFiles;
        meta["LODDistances"] = lodDists;
        meta["GenerateCollision"] = profile.GenerateCollision;
        meta["ColliderType"] = colTypeStr;
        meta["ColliderHalfExtents"] = { halfExtents.x, halfExtents.y, halfExtents.z };
        meta["ColliderCenter"] = { bCenter.x, bCenter.y, bCenter.z };
        meta["ColliderRadius"] = bRadius;
        meta["ColliderHeight"] = std::max(0.02f, bMax.y - bMin.y);
        meta["CollisionStatic"] = profile.CollisionStatic;
        meta["CollisionFriction"] = profile.CollisionFriction;
        meta["CollisionRestitution"] = profile.CollisionRestitution;
        meta["AddRigidbody"] = profile.AddRigidbody;
        if (!mergedMaterialPaths.empty()) {
            meta["MaterialPath"] = mergedMaterialPaths.front();
            meta["MaterialPaths"] = mergedMaterialPaths;
        }
        std::ofstream metaOut(outputExmeshPath + ".meta");
        if (metaOut.is_open()) {
            metaOut << meta.dump(4);
        }

        AssetManager::ImportAsset(outputExmeshPath);
        if (progressCb) progressCb("Merged pack mesh created!", 1.0f);
        ENG_CORE_INFO("SmartAssetPipeline::MergeMeshesToExMesh: Combined {} meshes -> '{}' ({} verts, {} submeshes, {} materials)",
            meshPaths.size(), outputExmeshPath, mergedVertices.size(), mergedSubmeshes.size(), mergedMaterialPaths.size());
        return outP.generic_string();
    }

    bool SmartAssetPipeline::SetAssetSourceFile(const std::string& assetPath, const std::string& sourceFilePath) {
        if (assetPath.empty() || sourceFilePath.empty()) return false;
        std::string canonicalAsset = AssetRegistry::CanonicalizePath(assetPath);
        std::string metaPath = canonicalAsset + ".meta";
        std::error_code ec;

        nlohmann::json meta;
        if (std::filesystem::exists(metaPath, ec)) {
            std::ifstream in(metaPath);
            if (in.is_open()) {
                try { in >> meta; } catch (...) {}
            }
        }
        std::string normSrc = std::filesystem::path(sourceFilePath).lexically_normal().generic_string();
        meta["SourceFilePath"] = normSrc;
        if (std::filesystem::exists(sourceFilePath, ec)) {
            auto wt = std::filesystem::last_write_time(sourceFilePath, ec);
            if (!ec) {
                meta["SourceModifiedTicks"] = static_cast<int64_t>(wt.time_since_epoch().count());
            }
        }

        std::ofstream out(metaPath);
        if (!out.is_open()) return false;
        out << meta.dump(4);
        out.close();

        AssetMetadata regMeta;
        if (AssetRegistry::GetAssetData(canonicalAsset, regMeta)) {
            regMeta.SourceFilePath = normSrc;
            AssetRegistry::RegisterAsset(regMeta);
        }
        return true;
    }

    std::string SmartAssetPipeline::GetAssetSourceFile(const std::string& assetPath) {
        if (assetPath.empty()) return "";
        std::string canonicalAsset = AssetRegistry::CanonicalizePath(assetPath);
        std::string metaPath = canonicalAsset + ".meta";
        std::error_code ec;
        if (std::filesystem::exists(metaPath, ec)) {
            std::ifstream in(metaPath);
            if (in.is_open()) {
                try {
                    nlohmann::json meta;
                    in >> meta;
                    if (meta.contains("SourceFilePath") && meta["SourceFilePath"].is_string()) {
                        return meta["SourceFilePath"].get<std::string>();
                    }
                } catch (...) {}
            }
        }
        AssetMetadata regMeta;
        if (AssetRegistry::GetAssetData(canonicalAsset, regMeta)) {
            return regMeta.SourceFilePath;
        }
        return "";
    }

    ReimportResult SmartAssetPipeline::ReimportAsset(
        const std::string& assetPath,
        const std::string& newSourceFile,
        PipelineProgressCallback progressCb
    ) {
        ReimportResult res;
        std::error_code ec;
        std::string canonicalAsset = AssetRegistry::CanonicalizePath(assetPath);
        res.AssetPath = canonicalAsset;

        std::filesystem::path assetP(canonicalAsset);
        if (canonicalAsset.empty() || !std::filesystem::exists(assetP, ec)) {
            res.Message = "Asset file not found: " + assetPath;
            return res;
        }

        // 1. Preserve the exact AssetHandle so Level & Prefab references never break
        AssetMetadata existingMeta;
        AssetHandle preservedHandle = AssetRegistry::GetHandleFromPath(canonicalAsset);
        if (preservedHandle == 0 && AssetRegistry::ReadMetadataFromFile(canonicalAsset, existingMeta)) {
            preservedHandle = existingMeta.Handle;
        }
        if (preservedHandle == 0) {
            preservedHandle = AssetManager::ImportAsset(canonicalAsset);
        }
        res.Handle = preservedHandle;

        // 2. Resolve source file (explicit newSourceFile > tracked SourceFilePath > in-place asset file)
        std::string candidateSrc = !newSourceFile.empty() ? newSourceFile : GetAssetSourceFile(canonicalAsset);
        res.SourceUsed = canonicalAsset;

        std::string extLow = ToLower(assetP.extension().string());
        const bool isMesh = (extLow == ".fbx" || extLow == ".obj" || extLow == ".gltf" || extLow == ".glb" || extLow == ".dae" || extLow == ".exmesh");
        const bool isTexture = (extLow == ".png" || extLow == ".jpg" || extLow == ".jpeg" || extLow == ".tga" || extLow == ".bmp" || extLow == ".webp" || extLow == ".dds");

        if (!candidateSrc.empty() && std::filesystem::exists(candidateSrc, ec)) {
            std::filesystem::path srcNorm = std::filesystem::weakly_canonical(candidateSrc, ec);
            std::filesystem::path dstNorm = std::filesystem::weakly_canonical(assetP, ec);
            if (srcNorm != dstNorm) {
                if (progressCb) progressCb("Copying updated source " + std::filesystem::path(candidateSrc).filename().string() + "...", 0.1f);
                if (std::filesystem::copy_file(candidateSrc, assetP, std::filesystem::copy_options::overwrite_existing, ec) && !ec) {
                    res.CopiedFromExternalSource = true;
                    res.SourceUsed = std::filesystem::path(candidateSrc).lexically_normal().generic_string();

                    // Copy companion .bin / .mtl if updating .gltf / .obj
                    if (isMesh) {
                        std::filesystem::path srcP(candidateSrc);
                        std::string srcExtLow = ToLower(srcP.extension().string());
                        if (srcExtLow == ".gltf") {
                            std::filesystem::path binSrc = srcP;
                            binSrc.replace_extension(".bin");
                            if (std::filesystem::exists(binSrc, ec)) {
                                std::filesystem::copy_file(binSrc, assetP.parent_path() / binSrc.filename(), std::filesystem::copy_options::overwrite_existing, ec);
                            }
                        } else if (srcExtLow == ".obj") {
                            std::filesystem::path mtlSrc = srcP;
                            mtlSrc.replace_extension(".mtl");
                            if (std::filesystem::exists(mtlSrc, ec)) {
                                std::filesystem::copy_file(mtlSrc, assetP.parent_path() / mtlSrc.filename(), std::filesystem::copy_options::overwrite_existing, ec);
                            }
                        }
                    }
                }
            }
            SetAssetSourceFile(canonicalAsset, candidateSrc);
        }

        // 3. Reconstruct effective ImportProfile from folder defaults + per-asset .meta overrides
        std::filesystem::path assetDir = assetP.has_parent_path() ? assetP.parent_path() : std::filesystem::current_path();
        ImportProfile profile = ResolveImportProfile(assetDir.generic_string());
        std::vector<std::string> existingMatPaths;

        if (std::filesystem::exists(canonicalAsset + ".meta", ec)) {
            std::ifstream metaIn(canonicalAsset + ".meta");
            if (metaIn.is_open()) {
                try {
                    nlohmann::json mj;
                    metaIn >> mj;
                    if (mj.contains("Scale") && mj["Scale"].is_number()) profile.UniformScale = mj["Scale"].get<float>();
                    if (mj.contains("FlipNormals") && mj["FlipNormals"].is_boolean()) profile.FlipNormals = mj["FlipNormals"].get<bool>();
                    if (mj.contains("AxisConversion") && mj["AxisConversion"].is_string()) {
                        profile.AxisConversion = ParseAxisConversionString(mj["AxisConversion"].get<std::string>());
                    }
                    if (mj.contains("AutoGenerateLODs") && mj["AutoGenerateLODs"].is_boolean()) profile.AutoGenerateLODs = mj["AutoGenerateLODs"].get<bool>();
                    if (mj.contains("GenerateCollision") && mj["GenerateCollision"].is_boolean()) profile.GenerateCollision = mj["GenerateCollision"].get<bool>();
                    if (mj.contains("ColliderType") && mj["ColliderType"].is_string()) {
                        std::string ct = ToLower(mj["ColliderType"].get<std::string>());
                        if (ct == "sphere") profile.ColliderType = EAutoColliderType::Sphere;
                        else if (ct == "capsule") profile.ColliderType = EAutoColliderType::Capsule;
                        else if (ct == "convexhull" || ct == "convex") profile.ColliderType = EAutoColliderType::ConvexHull;
                        else profile.ColliderType = EAutoColliderType::Box;
                    }
                    if (mj.contains("SkeletonCompression") && mj["SkeletonCompression"].is_boolean()) profile.SkeletonCompression = mj["SkeletonCompression"].get<bool>();
                    if (mj.contains("sRGB") && mj["sRGB"].is_boolean()) profile.sRGB = mj["sRGB"].get<bool>();
                    if (mj.contains("GenerateMipmaps") && mj["GenerateMipmaps"].is_boolean()) profile.GenerateMipmaps = mj["GenerateMipmaps"].get<bool>();
                    if (mj.contains("FilterMode") && mj["FilterMode"].is_string()) profile.FilterMode = mj["FilterMode"].get<std::string>();
                    if (mj.contains("WrapMode") && mj["WrapMode"].is_string()) profile.WrapMode = mj["WrapMode"].get<std::string>();
                    if (mj.contains("MaterialPaths") && mj["MaterialPaths"].is_array()) {
                        for (const auto& mp : mj["MaterialPaths"]) {
                            if (mp.is_string() && !mp.get<std::string>().empty()) existingMatPaths.push_back(mp.get<std::string>());
                        }
                    }
                } catch (...) {}
            }
        }

        // 4. Re-execute pipeline cleanly
        bool pipelineOk = false;
        if (isMesh) {
            if (extLow == ".exmesh") {
                pipelineOk = std::filesystem::exists(assetP, ec);
            } else {
                pipelineOk = ImportMeshZeroTouch(canonicalAsset, profile, progressCb);
            }
        } else if (isTexture) {
            pipelineOk = ImportTextureZeroTouch(canonicalAsset, profile);
        } else {
            pipelineOk = std::filesystem::exists(assetP, ec);
        }

        if (!pipelineOk) {
            res.Message = "Reimport pipeline failed for: " + assetP.filename().string();
            return res;
        }

        // 5. Guarantee preserved Handle stays mapped & evict/reload all CPU + GPU + Scene caches!
        if (preservedHandle != 0) {
            AssetManager::ImportAsset(preservedHandle, canonicalAsset);
            AssetMetadata updatedMeta;
            AssetRegistry::ReadMetadataFromFile(canonicalAsset, updatedMeta);
            updatedMeta.Handle = preservedHandle;
            updatedMeta.FilePath = canonicalAsset;
            updatedMeta.Name = assetP.stem().string();
            updatedMeta.Type = AssetRegistry::DetermineAssetType(assetP);
            if (!res.SourceUsed.empty() && res.SourceUsed != canonicalAsset) {
                updatedMeta.SourceFilePath = res.SourceUsed;
            }
            AssetRegistry::RegisterAsset(updatedMeta);
            AssetRegistry::WriteMetadataToFile(canonicalAsset, updatedMeta);

            AssetManager::ReloadAsset(preservedHandle);
        }

        for (const auto& mp : existingMatPaths) {
            AssetHandle mh = AssetRegistry::GetHandleFromPath(mp);
            if (mh != 0) AssetManager::ReloadAsset(mh);
        }

        res.Success = true;
        res.Message = "Reimported '" + assetP.filename().string() + "' (Handle preserved)";
        ENG_CORE_INFO("SmartAssetPipeline::ReimportAsset: {} [Handle={}] (source='{}')",
            canonicalAsset, static_cast<uint64_t>(preservedHandle), res.SourceUsed);
        return res;
    }

}
