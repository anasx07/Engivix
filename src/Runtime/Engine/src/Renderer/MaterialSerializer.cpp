#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/GraphSerialization.h"
#include "Engivix/Core/Archive.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "Engivix/Renderer/MaterialGraph.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Renderer3D.h"
#include <charconv>
#include <fstream>
#include <iomanip>
#include <string_view>
#include <unordered_set>

namespace Engivix {

static const char* ParamTypeToString(MaterialParameter::Type t) {
    switch (t) {
        case MaterialParameter::Type::Scalar:   return "Scalar";
        case MaterialParameter::Type::Vector2:  return "Vector2";
        case MaterialParameter::Type::Vector3:  return "Vector3";
        case MaterialParameter::Type::Vector4:  return "Vector4";
        case MaterialParameter::Type::Color:    return "Color";
        case MaterialParameter::Type::Texture:  return "Texture";
        case MaterialParameter::Type::Bool:     return "Bool";
    }
    return "Scalar";
}

template<typename EnumT>
[[nodiscard]] static constexpr EnumT ClampEnum(int raw, EnumT minVal, EnumT maxVal, EnumT fallback) noexcept {
    if (raw < static_cast<int>(minVal) || raw > static_cast<int>(maxVal)) return fallback;
    return static_cast<EnumT>(raw);
}

[[nodiscard]] static constexpr MaterialParameter::Type ParamTypeFromString(std::string_view s) noexcept {
    if (s == "Scalar")  return MaterialParameter::Type::Scalar;
    if (s == "Vector2") return MaterialParameter::Type::Vector2;
    if (s == "Vector3") return MaterialParameter::Type::Vector3;
    if (s == "Vector4") return MaterialParameter::Type::Vector4;
    if (s == "Color")   return MaterialParameter::Type::Color;
    if (s == "Texture") return MaterialParameter::Type::Texture;
    if (s == "Bool")    return MaterialParameter::Type::Bool;
    return MaterialParameter::Type::Scalar;
}

    void MaterialSerializer::Serialize(const std::string& filePath, const Ref<MaterialAsset>& material, const Engivix::UI::Graph* graph) {
        if (!material) return;
        nlohmann::json j;

        j["Version"] = 1; // Material format version number
        j["CompilerVersion"] = CURRENT_MATERIAL_COMPILER_VERSION;

        AssetMetadata meta;
        const bool hasMeta = AssetRegistry::GetAssetData(filePath, meta);
        if (material->Handle == 0) {
            material->Handle = (hasMeta && meta.Handle != 0) ? meta.Handle : AssetHandle();
        }
        j["Handle"] = static_cast<uint64_t>(material->Handle);

        if (hasMeta && !meta.ThumbnailPath.empty()) {
            std::string serializedThumb = meta.ThumbnailPath;
            const std::string projRoot = VFS::GetActiveProjectRoot();
            if (!projRoot.empty()) {
                std::filesystem::path normThumb = std::filesystem::path(serializedThumb).lexically_normal();
                std::filesystem::path normRoot = std::filesystem::path(projRoot).lexically_normal();
                if (normThumb.is_absolute()) {
                    std::filesystem::path rel = normThumb.lexically_relative(normRoot);
                    if (!rel.empty() && rel.native().find(L"..") != 0) {
                        serializedThumb = rel.generic_string();
                    }
                }
            }
            j["ThumbnailPath"] = serializedThumb;
        }

        // Parameters are already maintained by the compiler/editor, just serialize them

        j["Parameters"] = nlohmann::json::object();
        for (const auto& [name, param] : material->Data.Parameters) {
            nlohmann::json pj;
            pj["type"] = ParamTypeToString(param.ParamType);
            if (param.IsOverride) pj["override"] = true;
            switch (param.ParamType) {
                case MaterialParameter::Type::Scalar:
                    pj["value"] = param.Scalar;
                    break;
                case MaterialParameter::Type::Vector2:
                    Archive::WriteNode(pj["value"], glm::vec2(param.Vector));
                    break;
                case MaterialParameter::Type::Vector3:
                    Archive::WriteNode(pj["value"], glm::vec3(param.Vector));
                    break;
                case MaterialParameter::Type::Vector4:
                case MaterialParameter::Type::Color:
                    Archive::WriteNode(pj["value"], param.Vector);
                    break;
                case MaterialParameter::Type::Texture:
                    if (param.Texture) {
                        pj["value"] = static_cast<uint64_t>(param.Texture);
                        std::string texPath = AssetManager::GetPath(param.Texture);
                        if (!texPath.empty()) {
                            pj["path"] = VFS::ToVirtualPath(texPath);
                        }
                    } else {
                        pj["value"] = nullptr;
                    }
                    break;
                case MaterialParameter::Type::Bool:
                    pj["value"] = param.Bool;
                    break;
            }
            j["Parameters"][name] = pj;
        }

        j["Properties"] = {
            { "Domain",                   static_cast<int>(material->Properties.Domain) },
            { "BlendMode",                static_cast<int>(material->Properties.BlendMode) },
            { "ShadingModel",             static_cast<int>(material->Properties.ShadingModel) },
            { "TwoSided",                 material->Properties.TwoSided },
            { "IsThinSurface",            material->Properties.IsThinSurface },
            { "UseMaterialAttributes",     material->Properties.UseMaterialAttributes },
            { "EnableGPWire",             material->Properties.EnableGPWire },
            { "CastRayTracedShadows",     material->Properties.CastRayTracedShadows },
            { "OpacityMaskClipValue",     material->Properties.OpacityMaskClipValue },
            { "TwoSidedSeparatePass",     material->Properties.TwoSidedSeparatePass },
            { "CastContactShadows",       material->Properties.CastContactShadows },
            { "DitheredLOD",              material->Properties.DitheredLOD },
            { "DitherOpacityMask",        material->Properties.DitherOpacityMask },
            { "TranslucencyLightingMode", material->Properties.TranslucencyLightingMode },
            { "RefractionDepthBias",      material->Properties.RefractionDepthBias },
            { "SeparateTranslucency",     material->Properties.SeparateTranslucency },
            { "DisableDepthTest",         material->Properties.DisableDepthTest },
            { "WriteDepthPass",           material->Properties.WriteDepthPass }
        };

        if (material->ParentMaterial || material->PropertyOverrides.HasAnyOverrides()) {
            j["PropertyOverrides"] = {
                { "Domain",                   material->PropertyOverrides.bOverride_Domain },
                { "BlendMode",                material->PropertyOverrides.bOverride_BlendMode },
                { "ShadingModel",             material->PropertyOverrides.bOverride_ShadingModel },
                { "TwoSided",                 material->PropertyOverrides.bOverride_TwoSided },
                { "IsThinSurface",            material->PropertyOverrides.bOverride_IsThinSurface },
                { "UseMaterialAttributes",     material->PropertyOverrides.bOverride_UseMaterialAttributes },
                { "EnableGPWire",             material->PropertyOverrides.bOverride_EnableGPWire },
                { "CastRayTracedShadows",     material->PropertyOverrides.bOverride_CastRayTracedShadows },
                { "OpacityMaskClipValue",     material->PropertyOverrides.bOverride_OpacityMaskClipValue },
                { "TwoSidedSeparatePass",     material->PropertyOverrides.bOverride_TwoSidedSeparatePass },
                { "CastContactShadows",       material->PropertyOverrides.bOverride_CastContactShadows },
                { "DitheredLOD",              material->PropertyOverrides.bOverride_DitheredLOD },
                { "DitherOpacityMask",        material->PropertyOverrides.bOverride_DitherOpacityMask },
                { "TranslucencyLightingMode", material->PropertyOverrides.bOverride_TranslucencyLightingMode },
                { "RefractionDepthBias",      material->PropertyOverrides.bOverride_RefractionDepthBias },
                { "SeparateTranslucency",     material->PropertyOverrides.bOverride_SeparateTranslucency },
                { "DisableDepthTest",         material->PropertyOverrides.bOverride_DisableDepthTest },
                { "WriteDepthPass",           material->PropertyOverrides.bOverride_WriteDepthPass }
            };
        }

        if (material->ShaderHandle) j["ShaderHandle"] = static_cast<uint64_t>(material->ShaderHandle);
        if (material->Data.InstructionCount > 0) j["InstructionCount"] = material->Data.InstructionCount;
        if (material->Data.TextureCount > 0) j["TextureCount"] = material->Data.TextureCount;
        if (material->ParentMaterial) {
            j["ParentMaterialHandle"] = static_cast<uint64_t>(material->ParentMaterial);
            std::string parentPath = AssetManager::GetPath(material->ParentMaterial);
            if (!parentPath.empty()) {
                j["ParentMaterial"] = VFS::ToVirtualPath(parentPath);
            }
        }

        GraphSerialization::SerializeGraph(j, graph);
        GraphSerialization::WriteJSON(filePath, j);
    }

    bool MaterialSerializer::Deserialize(const std::string& filePath, Ref<MaterialAsset>& material, Engivix::UI::Graph* graph) {
        try {
            nlohmann::json j;
            if (!GraphSerialization::ReadJSON(filePath, j)) {
                ENG_CORE_ERROR("MaterialSerializer: Failed to read JSON from {}", filePath);
                return false;
            }
     
            uint32_t version = j.value("Version", 0);
            if (version > 1) {
                ENG_CORE_ERROR("MaterialSerializer: Unsupported material format version {0}! Max supported version is 1.", version);
                return false;
            }

            if (!material) material = CreateRef<MaterialAsset>();
            if (j.contains("Handle")) {
                if (j["Handle"].is_number()) {
                    material->Handle = AssetHandle(j["Handle"].get<uint64_t>());
                } else if (j["Handle"].is_string()) {
                    const auto s = j["Handle"].get<std::string>();
                    uint64_t parsed = 0;
                    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), parsed);
                    if (ec == std::errc{} && ptr == s.data() + s.size()) {
                        material->Handle = AssetHandle(parsed);
                    }
                }
            } else {
                AssetMetadata metadata;
                if (AssetRegistry::GetAssetData(filePath, metadata) && metadata.Handle != 0) {
                    material->Handle = metadata.Handle;
                }
            }
            material->Data.Parameters.clear();
            AssetManager::ClearDependencies(material->Handle);

            if (j.contains("Parameters") && j["Parameters"].is_object()) {
                for (auto& [name, pj] : j["Parameters"].items()) {
                    if (!pj.is_object()) continue;
                    auto type = ParamTypeFromString(pj.value("type", "Scalar"));
                    switch (type) {
                        case MaterialParameter::Type::Scalar:
                            material->SetScalar(name, pj.value("value", 0.0f));
                            break;
                        case MaterialParameter::Type::Vector2: {
                            glm::vec2 v{0.0f};
                            if (pj.contains("value")) Archive::ReadNode(pj["value"], v);
                            material->SetVector2(name, v);
                            break;
                        }
                        case MaterialParameter::Type::Vector3: {
                            glm::vec3 v{0.0f};
                            if (pj.contains("value")) Archive::ReadNode(pj["value"], v);
                            material->SetVector3(name, v);
                            break;
                        }
                        case MaterialParameter::Type::Vector4: {
                            glm::vec4 v{0.0f};
                            if (pj.contains("value")) Archive::ReadNode(pj["value"], v);
                            material->SetVector4(name, v);
                            break;
                        }
                        case MaterialParameter::Type::Color: {
                            glm::vec4 v{0.0f};
                            if (pj.contains("value")) Archive::ReadNode(pj["value"], v);
                            material->SetColor(name, v);
                            break;
                        }
                        case MaterialParameter::Type::Texture: {
                            if (pj.contains("value") && !pj["value"].is_null()) {
                                AssetHandle texHandle = 0;
                                if (pj["value"].is_number_integer()) {
                                    texHandle = pj["value"].get<uint64_t>();
                                } else if (pj["value"].is_string()) {
                                    std::string path = pj["value"].get<std::string>();
                                    texHandle = AssetManager::ImportAsset(path);
                                }
                                if ((texHandle == 0 || AssetManager::GetPath(texHandle).empty()) &&
                                    pj.contains("path") && pj["path"].is_string()) {
                                    std::string texPath = pj["path"].get<std::string>();
                                    if (!texPath.empty()) {
                                        AssetHandle importedTex = AssetManager::ImportAsset(texPath);
                                        if (importedTex != 0) texHandle = importedTex;
                                    }
                                }
                                material->SetTexture(name, texHandle);
                                if (texHandle != 0) {
                                    AssetManager::AddDependency(material->Handle, texHandle);
                                }
                            } else {
                                material->SetTexture(name, 0);
                            }
                            break;
                        }
                        case MaterialParameter::Type::Bool: {
                            material->SetBool(name, pj.value("value", false));
                            break;
                        }
                    }
                    if (pj.value("override", false)) {
                        material->Data.Parameters[name].IsOverride = true;
                    }
                }
            } else {
                // Backward compat: read legacy field format
                if (j.contains("AlbedoColor") && j["AlbedoColor"].is_array() && j["AlbedoColor"].size() >= 4) {
                    auto& c = j["AlbedoColor"];
                    material->SetColor("AlbedoColor", { c[0].get<float>(), c[1].get<float>(), c[2].get<float>(), c[3].get<float>() });
                } else {
                    material->SetColor("AlbedoColor", {1.0f, 1.0f, 1.0f, 1.0f});
                }
                if (j.contains("EmissiveColor") && j["EmissiveColor"].is_array() && j["EmissiveColor"].size() >= 3) {
                    auto& c = j["EmissiveColor"];
                    material->SetVector3("EmissiveColor", { c[0].get<float>(), c[1].get<float>(), c[2].get<float>() });
                }
                material->SetScalar("Opacity", j.value("Opacity", 1.0f));
                material->SetScalar("Metallic", j.value("Metallic", 0.0f));
                material->SetScalar("Roughness", j.value("Roughness", 0.5f));

                if (j.contains("AlbedoMapPath") && j["AlbedoMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["AlbedoMapPath"].get<std::string>());
                    material->SetTexture("AlbedoMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }
                if (j.contains("NormalMapPath") && j["NormalMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["NormalMapPath"].get<std::string>());
                    material->SetTexture("NormalMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }
                if (j.contains("MetallicMapPath") && j["MetallicMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["MetallicMapPath"].get<std::string>());
                    material->SetTexture("MetallicMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }
                if (j.contains("RoughnessMapPath") && j["RoughnessMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["RoughnessMapPath"].get<std::string>());
                    material->SetTexture("RoughnessMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }
                if (j.contains("AOMapPath") && j["AOMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["AOMapPath"].get<std::string>());
                    material->SetTexture("AOMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }
                if (j.contains("ORMMapPath") && j["ORMMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["ORMMapPath"].get<std::string>());
                    material->SetTexture("ORMMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }
                if (j.contains("EmissiveMapPath") && j["EmissiveMapPath"].is_string()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(j["EmissiveMapPath"].get<std::string>());
                    material->SetTexture("EmissiveMap", texHandle);
                    if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                }

                if (j.contains("Textures") && j["Textures"].is_object()) {
                    for (auto& [name, val] : j["Textures"].items()) {
                        if (val.is_string()) {
                            std::string mapName = name;
                            if (mapName.find("Map") == std::string::npos) mapName += "Map";
                            AssetHandle texHandle = AssetManager::ImportAsset(val.get<std::string>());
                            material->SetTexture(mapName, texHandle);
                            if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                        }
                    }
                }

                if (j.contains("TextureParams") && j["TextureParams"].is_object()) {
                    for (auto& [name, val] : j["TextureParams"].items()) {
                        if (val.is_string()) {
                            AssetHandle texHandle = AssetManager::ImportAsset(val.get<std::string>());
                            material->SetTexture(name, texHandle);
                            if (texHandle != 0) AssetManager::AddDependency(material->Handle, texHandle);
                        }
                    }
                }
            }

            if (material->Data.Parameters.find("AlbedoColor") == material->Data.Parameters.end()) {
                if (material->Data.Parameters.find("BaseColor") != material->Data.Parameters.end()) {
                    material->SetColor("AlbedoColor", material->GetColor("BaseColor"));
                } else {
                    material->SetColor("AlbedoColor", {1.0f, 1.0f, 1.0f, 1.0f});
                }
            }
            if (material->Data.Parameters.find("EmissiveColor") == material->Data.Parameters.end())
                material->SetVector3("EmissiveColor", {0.0f, 0.0f, 0.0f});
            if (material->Data.Parameters.find("Opacity") == material->Data.Parameters.end())
                material->SetScalar("Opacity", 1.0f);
            if (material->Data.Parameters.find("Metallic") == material->Data.Parameters.end())
                material->SetScalar("Metallic", 0.0f);
            if (material->Data.Parameters.find("Roughness") == material->Data.Parameters.end())
                material->SetScalar("Roughness", 0.5f);

            if (j.contains("Properties") && j["Properties"].is_object()) {
                auto& p = j["Properties"];
                material->Properties.Domain                   = ClampEnum(p.value("Domain", 0), EMaterialDomain::Surface, EMaterialDomain::UserInterface, EMaterialDomain::Surface);
                material->Properties.BlendMode                = ClampEnum(p.value("BlendMode", 0), EBlendMode::Opaque, EBlendMode::Modulate, EBlendMode::Opaque);
                material->Properties.ShadingModel             = ClampEnum(p.value("ShadingModel", 0), EShadingModel::DefaultLit, EShadingModel::TwoSidedFoliage, EShadingModel::DefaultLit);
                material->Properties.TwoSided                 = p.value("TwoSided", false);
                material->Properties.IsThinSurface            = p.value("IsThinSurface", false);
                material->Properties.UseMaterialAttributes     = p.value("UseMaterialAttributes", false);
                material->Properties.EnableGPWire             = p.value("EnableGPWire", false);
                material->Properties.CastRayTracedShadows     = p.value("CastRayTracedShadows", true);
                material->Properties.OpacityMaskClipValue     = p.value("OpacityMaskClipValue", 0.5f);
                material->Properties.TwoSidedSeparatePass     = p.value("TwoSidedSeparatePass", false);
                material->Properties.CastContactShadows       = p.value("CastContactShadows", false);
                material->Properties.DitheredLOD              = p.value("DitheredLOD", false);
                material->Properties.DitherOpacityMask        = p.value("DitherOpacityMask", false);
                material->Properties.TranslucencyLightingMode = p.value("TranslucencyLightingMode", 0);
                material->Properties.RefractionDepthBias      = p.value("RefractionDepthBias", 0.0f);
                material->Properties.SeparateTranslucency     = p.value("SeparateTranslucency", true);
                material->Properties.DisableDepthTest         = p.value("DisableDepthTest", false);
                material->Properties.WriteDepthPass           = p.value("WriteDepthPass", false);

                material->Data.BlendMode = material->Properties.BlendMode;
                material->Data.ShadingModel = material->Properties.ShadingModel;
                material->Data.TwoSided = material->Properties.TwoSided;
                material->Data.SetScalar("OpacityMaskClipValue", material->Properties.OpacityMaskClipValue);
            }

            if (j.contains("ShaderHandle") && j["ShaderHandle"].is_number()) {
                material->ShaderHandle = j["ShaderHandle"].get<uint64_t>();
            } else if (j.contains("ShaderPath") && j["ShaderPath"].is_string()) {
                material->ShaderHandle = AssetManager::ImportAsset(j["ShaderPath"].get<std::string>());
            }
            if (material->ShaderHandle == 0) {
                std::filesystem::path exshP = std::filesystem::path(filePath).replace_extension(".exsh");
                if (std::filesystem::exists(exshP)) {
                    material->ShaderHandle = AssetManager::ImportAsset(exshP.generic_string());
                }
            }

            material->Data.InstructionCount = j.value("InstructionCount", 0);
            material->Data.TextureCount = j.value("TextureCount", 0);

            if (j.contains("ParentMaterialHandle") && j["ParentMaterialHandle"].is_number()) {
                material->ParentMaterial = j["ParentMaterialHandle"].get<uint64_t>();
            }
            if (j.contains("ParentMaterial") && j["ParentMaterial"].is_string()) {
                std::string parentPath = j["ParentMaterial"].get<std::string>();
                if (!parentPath.empty() && (material->ParentMaterial == 0 || AssetManager::GetPath(material->ParentMaterial).empty())) {
                    AssetHandle importedParent = AssetManager::ImportAsset(parentPath);
                    if (importedParent != 0) {
                        material->ParentMaterial = importedParent;
                    }
                }
            }

            if (j.contains("PropertyOverrides")) {
                auto& po = j["PropertyOverrides"];
                material->PropertyOverrides.bOverride_Domain                   = po.value("Domain", false);
                material->PropertyOverrides.bOverride_BlendMode                = po.value("BlendMode", false);
                material->PropertyOverrides.bOverride_ShadingModel             = po.value("ShadingModel", false);
                material->PropertyOverrides.bOverride_TwoSided                 = po.value("TwoSided", false);
                material->PropertyOverrides.bOverride_IsThinSurface            = po.value("IsThinSurface", false);
                material->PropertyOverrides.bOverride_UseMaterialAttributes     = po.value("UseMaterialAttributes", false);
                material->PropertyOverrides.bOverride_EnableGPWire             = po.value("EnableGPWire", false);
                material->PropertyOverrides.bOverride_CastRayTracedShadows     = po.value("CastRayTracedShadows", false);
                material->PropertyOverrides.bOverride_OpacityMaskClipValue     = po.value("OpacityMaskClipValue", false);
                material->PropertyOverrides.bOverride_TwoSidedSeparatePass     = po.value("TwoSidedSeparatePass", false);
                material->PropertyOverrides.bOverride_CastContactShadows       = po.value("CastContactShadows", false);
                material->PropertyOverrides.bOverride_DitheredLOD              = po.value("DitheredLOD", false);
                material->PropertyOverrides.bOverride_DitherOpacityMask        = po.value("DitherOpacityMask", false);
                material->PropertyOverrides.bOverride_TranslucencyLightingMode = po.value("TranslucencyLightingMode", false);
                material->PropertyOverrides.bOverride_RefractionDepthBias      = po.value("RefractionDepthBias", false);
                material->PropertyOverrides.bOverride_SeparateTranslucency     = po.value("SeparateTranslucency", false);
                material->PropertyOverrides.bOverride_DisableDepthTest         = po.value("DisableDepthTest", false);
                material->PropertyOverrides.bOverride_WriteDepthPass           = po.value("WriteDepthPass", false);
            }

            if (material->ParentMaterial) {
                auto parent = AssetManager::GetMaterial(material->ParentMaterial);
                if (parent) {
                    *material = MergeMaterial(parent->GetEffectiveMaterial(), *material);
                }
            }

            Ref<Engivix::UI::Graph> localGraph = nullptr;
            Engivix::UI::Graph* graphToUse = graph;
            if (!graphToUse && j.contains("Graph")) {
                localGraph = CreateRef<Engivix::UI::Graph>();
                graphToUse = localGraph.get();
            }

            if (graphToUse && !j.contains("Graph") && material->ParentMaterial) {
                std::string parentPath = AssetManager::GetPath(material->ParentMaterial);
                if (!parentPath.empty()) {
                    auto dummyMat = CreateRef<MaterialAsset>();
                    MaterialSerializer::Deserialize(parentPath, dummyMat, graphToUse);
                }
            }

            if (graphToUse && j.contains("Graph")) {
                if (!GraphSerialization::DeserializeGraph(j, graphToUse,
                    [](const std::string& t) { return NodeRegistry<MaterialDomain>::Get().CreateNode(t); })) {
                    ENG_CORE_ERROR("MaterialSerializer: Graph deserialization failed!");
                    return false;
                }

                // Strict Node ID validation (non-empty & uniqueness)
                std::unordered_set<std::string> seenNodeIds;
                for (const auto& node : graphToUse->getNodes()) {
                    if (!node || node->id.empty()) {
                        ENG_CORE_ERROR("MaterialSerializer: Empty or invalid Node ID found in graph!");
                        return false;
                    }
                    if (seenNodeIds.find(node->id) != seenNodeIds.end()) {
                        ENG_CORE_ERROR("MaterialSerializer: Duplicate Node ID '{0}' found in graph!", node->id);
                        return false;
                    }
                    seenNodeIds.insert(node->id);
                }

                // Link pin-reference integrity validation
                if (j["Graph"].contains("links")) {
                    for (const auto& linkJson : j["Graph"]["links"]) {
                        std::string startPinId = linkJson.value("startPin", "");
                        std::string endPinId = linkJson.value("endPin", "");
                        if (startPinId.empty() || endPinId.empty()) {
                            ENG_CORE_ERROR("MaterialSerializer: Link with empty startPin/endPin found!");
                            return false;
                        }
                        auto* startPin = graphToUse->findPinById(startPinId);
                        auto* endPin = graphToUse->findPinById(endPinId);
                        if (!startPin || !endPin) {
                            ENG_CORE_ERROR("MaterialSerializer: Link references non-existent pin ID '{0}' or '{1}'!", startPinId, endPinId);
                            return false;
                        }
                    }
                }

                // Initialize material HLSL compiler state & parameter layout in-memory (Fix Bug #11)
                bool hasOutputNode = false;
                for (const auto& node : graphToUse->getNodes()) {
                    if (node && node->nodeType == "MaterialOutput") {
                        hasOutputNode = true;
                        break;
                    }
                }

                if (hasOutputNode) {
                    try {
                        Ref<Engivix::UI::Graph> graphRef(graphToUse);
                        MaterialGraphCompiler compiler(material);
                        CompileResult compileRes = compiler.CompileHLSL(graphRef);
                        if (compileRes.Success) {
                            material->ParameterLayout = compileRes.ParameterLayout;
                            material->StaticKey = compileRes.StaticKey;
                            material->CompiledHLSL = compileRes.Source;
                        } else if (!compileRes.Diagnostics.empty()) {
                            ENG_CORE_WARN("MaterialSerializer: HLSL compilation diagnostics for '{0}': {1}",
                                          filePath, compileRes.Diagnostics.begin()->second);
                        }
                    } catch (const std::exception& e) {
                        ENG_CORE_WARN("MaterialSerializer: Failed to compile HLSL for '{0}': {1}", filePath, e.what());
                    } catch (...) {
                        ENG_CORE_WARN("MaterialSerializer: Unknown error compiling HLSL for '{0}'", filePath);
                    }
                }
            }

            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("MaterialSerializer: Exception caught during material deserialization: {}", e.what());
            return false;
        } catch (...) {
            ENG_CORE_ERROR("MaterialSerializer: Unknown exception caught during material deserialization.");
            return false;
        }
    }

}
