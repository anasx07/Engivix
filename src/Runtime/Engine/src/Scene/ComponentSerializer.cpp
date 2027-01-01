#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"
#include <nlohmann/json.hpp>
#include <filesystem>

namespace Engivix {
using json = nlohmann::json;

template<typename T>
static void TrySerialize(Entity entity, json& outJson) {
    if (!entity.HasComponent<T>()) return;
    json j;
    Reflect::SerializeToJson(entity.GetComponent<T>(), j);
    outJson[T::GetTypeName()] = j;
}

template<typename T>
static void TryDeserialize(Entity entity, const json& inJson) {
    auto it = inJson.find(T::GetTypeName());
    if (it == inJson.end()) return;

    try {
        if (!entity.HasComponent<T>()) {
            entity.AddComponent<T>();
        }
        Reflect::DeserializeFromJson(entity.GetComponent<T>(), *it);
    } catch (const std::exception& e) {
        ENG_CORE_ERROR("ComponentSerializer: Error deserializing component '{}': {}", T::GetTypeName(), e.what());
    } catch (...) {
        ENG_CORE_ERROR("ComponentSerializer: Unknown error deserializing component '{}'", T::GetTypeName());
    }
}

// Skip runtime-only components
template<> void TrySerialize<RelationshipComponent>(Entity, json&) {}
template<> void TryDeserialize<RelationshipComponent>(Entity, const json&) {}
template<> void TrySerialize<PrefabChildComponent>(Entity, json&) {}
template<> void TryDeserialize<PrefabChildComponent>(Entity, const json&) {}

template<>
void TrySerialize<AttributeSetComponent>(Entity entity, json& outJson) {
    if (!entity.HasComponent<AttributeSetComponent>()) return;
    auto& asc = entity.GetComponent<AttributeSetComponent>();
    
    json aj = json::object();
    for (auto& [type, val] : asc.Attributes) {
        json vj;
        vj["base"] = val.BaseValue;
        vj["current"] = val.CurrentValue;
        aj[type] = vj;
    }
    outJson["AttributeSetComponent"] = aj;
}

template<>
void TryDeserialize<AttributeSetComponent>(Entity entity, const json& inJson) {
    auto it = inJson.find("AttributeSetComponent");
    if (it == inJson.end()) return;
    
    if (!entity.HasComponent<AttributeSetComponent>()) {
        entity.AddComponent<AttributeSetComponent>();
    }
    auto& asc = entity.GetComponent<AttributeSetComponent>();
    asc.Attributes.clear();
    for (auto& [key, vj] : it->items()) {
        float base = vj.value("base", 0.0f);
        asc.SetBaseValue(key, base);
    }
}

void ComponentSerializer::SerializeEntity(Entity entity, json& outJson) {
    ForEachComponent(AllComponents{}, [&]<typename T>() {
        TrySerialize<T>(entity, outJson);
    });

    // Asset handle and path serialization
    if (entity.HasComponent<SpriteRendererComponent>()) {
        auto& src = entity.GetComponent<SpriteRendererComponent>();
        if (src.Texture != 0) {
            outJson["SpriteRendererComponent"]["TextureHandle"] = static_cast<uint64_t>(src.Texture);
            const std::string& texPath = AssetManager::GetPath(src.Texture);
            if (!texPath.empty()) {
                outJson["SpriteRendererComponent"]["TexturePath"] = VFS::ToVirtualPath(texPath);
            }
        }
    }
    if (entity.HasComponent<MeshRendererComponent>()) {
        auto& mrc = entity.GetComponent<MeshRendererComponent>();
        if (mrc.MeshData != 0) {
            outJson["MeshRendererComponent"]["MeshHandle"] = static_cast<uint64_t>(mrc.MeshData);
            const std::string& meshPath = AssetManager::GetPath(mrc.MeshData);
            if (!meshPath.empty()) {
                outJson["MeshRendererComponent"]["MeshPath"] = VFS::ToVirtualPath(meshPath);
            }
        }
        if (mrc.Material != 0) {
            outJson["MeshRendererComponent"]["MaterialHandle"] = static_cast<uint64_t>(mrc.Material);
            const std::string& matPath = AssetManager::GetPath(mrc.Material);
            if (!matPath.empty()) {
                outJson["MeshRendererComponent"]["MaterialPath"] = VFS::ToVirtualPath(matPath);
            }
        }
        if (!mrc.Materials.empty()) {
            json matHandles = json::array();
            json matPaths = json::array();
            for (auto h : mrc.Materials) {
                matHandles.push_back(static_cast<uint64_t>(h));
                matPaths.push_back(VFS::ToVirtualPath(AssetManager::GetPath(h)));
            }
            outJson["MeshRendererComponent"]["MaterialHandles"] = matHandles;
            outJson["MeshRendererComponent"]["MaterialPaths"] = matPaths;
        }

        // Serialize LOD handles as UUIDs and paths
        json lodHandles = json::array();
        json lodPaths = json::array();
        for (auto h : mrc.LODMeshes) {
            lodHandles.push_back(static_cast<uint64_t>(h));
            lodPaths.push_back(VFS::ToVirtualPath(AssetManager::GetPath(h)));
        }
        outJson["MeshRendererComponent"]["LODHandles"] = lodHandles;
        outJson["MeshRendererComponent"]["LODPaths"] = lodPaths;
        outJson["MeshRendererComponent"]["LODDistances"] = mrc.LODDistances;
    }
    if (entity.HasComponent<InstancedStaticMeshComponent>()) {
        auto& ism = entity.GetComponent<InstancedStaticMeshComponent>();
        auto& ij = outJson["InstancedStaticMeshComponent"];
        ij["CastShadows"] = ism.CastShadows;
        ij["EnableFrustumCulling"] = ism.EnableFrustumCulling;
        if (ism.MeshData != 0) {
            ij["MeshHandle"] = static_cast<uint64_t>(ism.MeshData);
            const std::string& mp = AssetManager::GetPath(ism.MeshData);
            if (!mp.empty()) ij["MeshPath"] = VFS::ToVirtualPath(mp);
        }
        if (ism.Material != 0) {
            ij["MaterialHandle"] = static_cast<uint64_t>(ism.Material);
            const std::string& matP = AssetManager::GetPath(ism.Material);
            if (!matP.empty()) ij["MaterialPath"] = VFS::ToVirtualPath(matP);
        }
        json posArr = json::array();
        json rotArr = json::array();
        json sclArr = json::array();
        const size_t n = ism.Positions.size();
        for (size_t i = 0; i < n; ++i) {
            const auto& p = ism.Positions[i];
            const glm::vec3 r = (i < ism.Rotations.size()) ? ism.Rotations[i] : glm::vec3(0.0f);
            const glm::vec3 s = (i < ism.Scales.size()) ? ism.Scales[i] : glm::vec3(1.0f);
            posArr.push_back(p.x); posArr.push_back(p.y); posArr.push_back(p.z);
            rotArr.push_back(r.x); rotArr.push_back(r.y); rotArr.push_back(r.z);
            sclArr.push_back(s.x); sclArr.push_back(s.y); sclArr.push_back(s.z);
        }
        ij["Positions"] = std::move(posArr);
        ij["Rotations"] = std::move(rotArr);
        ij["Scales"] = std::move(sclArr);
    }
    if (entity.HasComponent<RoadSplineComponent>()) {
        auto& rs = entity.GetComponent<RoadSplineComponent>();
        auto& rj = outJson["RoadSplineComponent"];
        json pts = json::array();
        for (const auto& p : rs.ControlPoints) {
            pts.push_back(p.x); pts.push_back(p.y); pts.push_back(p.z);
        }
        rj["ControlPoints"] = std::move(pts);
    }
    if (entity.HasComponent<BlueprintComponent>()) {
        auto& bc = entity.GetComponent<BlueprintComponent>();
        if (bc.BlueprintAsset != 0) {
            outJson["BlueprintComponent"]["BlueprintHandle"] = static_cast<uint64_t>(bc.BlueprintAsset);
            std::string bpPath = AssetManager::GetPath(bc.BlueprintAsset);
            if (!bpPath.empty()) {
                std::string activeRoot = VFS::GetActiveProjectRoot();
                if (!activeRoot.empty()) {
                    std::error_code ec;
                    auto normBp = std::filesystem::weakly_canonical(bpPath, ec);
                    auto normRoot = std::filesystem::weakly_canonical(activeRoot, ec);
                    auto rel = std::filesystem::relative(normBp, normRoot, ec);
                    auto relStr = rel.lexically_normal().generic_string();
                    if (!ec && !relStr.empty() && relStr.rfind("..", 0) != 0) {
                        bpPath = relStr;
                    }
                }
                outJson["BlueprintComponent"]["BlueprintPath"] = VFS::ToVirtualPath(bpPath);
            }
        }
        if (!bc.PropertyOverrides.empty()) {
            json overridesJson = json::object();
            for (const auto& [varName, varVal] : bc.PropertyOverrides) {
                if (const auto* f = std::get_if<float>(&varVal)) {
                    overridesJson[varName] = { { "type", "float" }, { "value", *f } };
                } else if (const auto* i = std::get_if<int>(&varVal)) {
                    overridesJson[varName] = { { "type", "int" }, { "value", *i } };
                } else if (const auto* b = std::get_if<bool>(&varVal)) {
                    overridesJson[varName] = { { "type", "bool" }, { "value", *b } };
                } else if (const auto* s = std::get_if<std::string>(&varVal)) {
                    overridesJson[varName] = { { "type", "string" }, { "value", *s } };
                } else if (const auto* v2 = std::get_if<glm::vec2>(&varVal)) {
                    overridesJson[varName] = { { "type", "vec2" }, { "value", { v2->x, v2->y } } };
                } else if (const auto* v3 = std::get_if<glm::vec3>(&varVal)) {
                    overridesJson[varName] = { { "type", "vec3" }, { "value", { v3->x, v3->y, v3->z } } };
                } else if (const auto* v4 = std::get_if<glm::vec4>(&varVal)) {
                    overridesJson[varName] = { { "type", "vec4" }, { "value", { v4->x, v4->y, v4->z, v4->w } } };
                } else if (const auto* entRef = std::get_if<Entity>(&varVal)) {
                    uint64_t refUuid = (entRef->IsValid() && entRef->HasComponent<IDComponent>())
                        ? static_cast<uint64_t>(entRef->GetUUID())
                        : 0ULL;
                    overridesJson[varName] = { { "type", "entity" }, { "uuid", refUuid } };
                }
            }
            if (!overridesJson.empty()) {
                outJson["BlueprintComponent"]["PropertyOverrides"] = std::move(overridesJson);
            }
        }
    }
}

void ComponentSerializer::DeserializeEntity(Entity entity, const json& inJson, uint32_t sceneVersion) {
    try {
        ForEachComponent(AllComponents{}, [&]<typename T>() {
            TryDeserialize<T>(entity, inJson);
        });

        // Asset handle import with robust fallback
        if (entity.HasComponent<SpriteRendererComponent>()) {
            auto& src = entity.GetComponent<SpriteRendererComponent>();
            if (inJson.contains("SpriteRendererComponent")) {
                auto& s_json = inJson["SpriteRendererComponent"];
                if (s_json.contains("TexturePath") && s_json["TexturePath"].is_string() && !s_json["TexturePath"].get<std::string>().empty()) {
                    src.Texture = AssetManager::ImportAsset(s_json["TexturePath"].get<std::string>());
                } else if (s_json.contains("TextureHandle")) {
                    src.Texture = s_json["TextureHandle"].get<uint64_t>();
                }
            }
        }

        if (entity.HasComponent<InstancedStaticMeshComponent>()) {
            auto& ism = entity.GetComponent<InstancedStaticMeshComponent>();
            if (auto it = inJson.find("InstancedStaticMeshComponent"); it != inJson.end()) {
                ism.CastShadows = it->value("CastShadows", true);
                ism.EnableFrustumCulling = it->value("EnableFrustumCulling", true);
                if (it->contains("MeshPath") && (*it)["MeshPath"].is_string() && !(*it)["MeshPath"].get<std::string>().empty()) {
                    ism.MeshData = AssetManager::ImportAsset((*it)["MeshPath"].get<std::string>());
                } else if (it->contains("MeshHandle")) {
                    ism.MeshData = (*it)["MeshHandle"].get<uint64_t>();
                }
                if (it->contains("MaterialPath") && (*it)["MaterialPath"].is_string() && !(*it)["MaterialPath"].get<std::string>().empty()) {
                    ism.Material = AssetManager::ImportAsset((*it)["MaterialPath"].get<std::string>());
                } else if (it->contains("MaterialHandle")) {
                    ism.Material = (*it)["MaterialHandle"].get<uint64_t>();
                }
                ism.ClearInstances();
                if (it->contains("Positions") && (*it)["Positions"].is_array()) {
                    const auto& pa = (*it)["Positions"];
                    const bool hasR = it->contains("Rotations") && (*it)["Rotations"].is_array();
                    const bool hasS = it->contains("Scales") && (*it)["Scales"].is_array();
                    const auto& ra = hasR ? (*it)["Rotations"] : pa;
                    const auto& sa = hasS ? (*it)["Scales"] : pa;
                    const size_t count = pa.size() / 3;
                    ism.Positions.reserve(count);
                    ism.Rotations.reserve(count);
                    ism.Scales.reserve(count);
                    for (size_t i = 0; i < count; ++i) {
                        const size_t b = i * 3;
                        glm::vec3 p(pa[b].get<float>(), pa[b + 1].get<float>(), pa[b + 2].get<float>());
                        glm::vec3 r = (hasR && b + 2 < ra.size()) ? glm::vec3(ra[b].get<float>(), ra[b + 1].get<float>(), ra[b + 2].get<float>()) : glm::vec3(0.0f);
                        glm::vec3 s = (hasS && b + 2 < sa.size()) ? glm::vec3(sa[b].get<float>(), sa[b + 1].get<float>(), sa[b + 2].get<float>()) : glm::vec3(1.0f);
                        ism.AddInstance(p, r, s);
                    }
                }
            }
        }

        if (entity.HasComponent<RoadSplineComponent>()) {
            auto& rs = entity.GetComponent<RoadSplineComponent>();
            if (auto it = inJson.find("RoadSplineComponent"); it != inJson.end()) {
                rs.ControlPoints.clear();
                if (it->contains("ControlPoints") && (*it)["ControlPoints"].is_array()) {
                    const auto& pts = (*it)["ControlPoints"];
                    const size_t n = pts.size() / 3;
                    rs.ControlPoints.reserve(n);
                    for (size_t i = 0; i < n; ++i) {
                        rs.ControlPoints.emplace_back(pts[i * 3].get<float>(), pts[i * 3 + 1].get<float>(), pts[i * 3 + 2].get<float>());
                    }
                }
            }
        }
        if (entity.HasComponent<MeshRendererComponent>()) {
            auto& mrc = entity.GetComponent<MeshRendererComponent>();
            if (auto it = inJson.find("MeshRendererComponent"); it != inJson.end()) {
                if (it->contains("MeshPath") && (*it)["MeshPath"].is_string() && !(*it)["MeshPath"].get<std::string>().empty()) {
                    mrc.MeshData = AssetManager::ImportAsset((*it)["MeshPath"].get<std::string>());
                } else if (it->contains("MeshHandle")) {
                    mrc.MeshData = (*it)["MeshHandle"].get<uint64_t>();
                    // Fallback rescue: If handle is stale/unknown in AssetRegistry or AssetManager, recover from Tag!
                    if (mrc.MeshData != 0 && AssetManager::GetPath(mrc.MeshData).empty()) {
                        if (entity.HasComponent<TagComponent>()) {
                            std::string tag = entity.GetComponent<TagComponent>().Tag;
                            std::string candidatePath = "EngineContent/models/" + tag + ".glb";
                            if (std::filesystem::exists(candidatePath)) {
                                mrc.MeshData = AssetManager::ImportAsset(candidatePath);
                            }
                        }
                    }
                }
                
                if (it->contains("MaterialPath") && (*it)["MaterialPath"].is_string() && !(*it)["MaterialPath"].get<std::string>().empty()) {
                    mrc.Material = AssetManager::ImportAsset((*it)["MaterialPath"].get<std::string>());
                } else if (it->contains("MaterialHandle")) {
                    mrc.Material = (*it)["MaterialHandle"].get<uint64_t>();
                    // Fallback rescue: If material handle is stale/unknown, recover with Default.exmat!
                    if (mrc.Material != 0 && AssetManager::GetPath(mrc.Material).empty()) {
                        mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
                    }
                }

                // Deserialize multi-material slots
                mrc.Materials.clear();
                bool hasValidPath = false;
                if (it->contains("MaterialPaths") && (*it)["MaterialPaths"].is_array() && !(*it)["MaterialPaths"].empty()) {
                    for (const auto& pathVal : (*it)["MaterialPaths"]) {
                        if (pathVal.is_string() && !pathVal.get<std::string>().empty()) {
                            hasValidPath = true;
                            break;
                        }
                    }
                }

                if (hasValidPath) {
                    for (const auto& pathVal : (*it)["MaterialPaths"]) {
                        if (pathVal.is_string() && !pathVal.get<std::string>().empty()) {
                            mrc.Materials.push_back(AssetManager::ImportAsset(pathVal.get<std::string>()));
                        } else {
                            mrc.Materials.push_back(0);
                        }
                    }
                } else if (it->contains("MaterialHandles") && (*it)["MaterialHandles"].is_array()) {
                    for (const auto& hVal : (*it)["MaterialHandles"]) {
                        mrc.Materials.push_back(hVal.get<uint64_t>());
                    }
                }
                if (!mrc.Materials.empty() && mrc.Material == 0) {
                    mrc.Material = mrc.Materials[0];
                } else if (mrc.Materials.empty() && mrc.Material != 0) {
                    mrc.Materials.push_back(mrc.Material);
                }

                // Deserialize LOD handles
                mrc.LODMeshes.clear();
                mrc.LODDistances.clear();
                
                if (it->contains("LODPaths") && (*it)["LODPaths"].is_array() && !(*it)["LODPaths"].empty()) {
                    for (const auto& pathVal : (*it)["LODPaths"]) {
                        if (pathVal.is_string() && !pathVal.get<std::string>().empty()) {
                            mrc.LODMeshes.push_back(AssetManager::ImportAsset(pathVal.get<std::string>()));
                        }
                    }
                } else if (it->contains("LODHandles") && (*it)["LODHandles"].is_array()) {
                    for (const auto& hVal : (*it)["LODHandles"]) {
                        mrc.LODMeshes.push_back(hVal.get<uint64_t>());
                    }
                }

                if (it->contains("LODDistances") && (*it)["LODDistances"].is_array()) {
                    std::vector<float> tempDistances;
                    for (const auto& distVal : (*it)["LODDistances"]) {
                        if (distVal.is_number()) {
                            tempDistances.push_back(distVal.get<float>());
                        }
                    }

                    // Validate LOD distance slot indices relative to LOD meshes count
                    if (!mrc.LODMeshes.empty()) {
                        size_t maxDistances = mrc.LODMeshes.size() - 1;
                        if (tempDistances.size() > maxDistances) {
                            tempDistances.resize(maxDistances);
                        }

                        // Ensure strictly monotonically increasing and positive distances
                        float lastDist = 0.0f;
                        for (size_t i = 0; i < tempDistances.size(); ++i) {
                            if (tempDistances[i] <= lastDist) {
                                tempDistances[i] = lastDist + 1.0f; // Safely enforce order
                            }
                            lastDist = tempDistances[i];
                        }
                        mrc.LODDistances = tempDistances;
                    }
                }
            }
        }

        if (entity.HasComponent<BlueprintComponent>()) {
            auto& bc = entity.GetComponent<BlueprintComponent>();
            if (inJson.contains("BlueprintComponent")) {
                auto& b_json = inJson["BlueprintComponent"];
                if (b_json.contains("BlueprintPath") && b_json["BlueprintPath"].is_string() && !b_json["BlueprintPath"].get<std::string>().empty()) {
                    std::string bpPath = b_json["BlueprintPath"].get<std::string>();
                    std::string chosenPath = bpPath;
                    std::error_code ec;
                    std::string activeRoot = VFS::GetActiveProjectRoot();
                    if (!activeRoot.empty()) {
                        std::filesystem::path rooted = std::filesystem::path(activeRoot) / bpPath;
                        if (std::filesystem::exists(rooted, ec)) {
                            chosenPath = rooted.lexically_normal().generic_string();
                        }
                    }
                    if (!std::filesystem::exists(chosenPath, ec)) {
                        std::string resolvedBpPath = VFS::Resolve(bpPath);
                        if (!resolvedBpPath.empty() && std::filesystem::exists(resolvedBpPath, ec)) {
                            chosenPath = resolvedBpPath;
                        }
                    }
                    bc.BlueprintAsset = AssetManager::ImportAsset(chosenPath);
                } else if (b_json.contains("BlueprintHandle")) {
                    bc.BlueprintAsset = b_json["BlueprintHandle"].get<uint64_t>();
                }

                if (b_json.contains("PropertyOverrides") && b_json["PropertyOverrides"].is_object()) {
                    bc.PropertyOverrides.clear();
                    for (auto it = b_json["PropertyOverrides"].begin(); it != b_json["PropertyOverrides"].end(); ++it) {
                        const std::string& varName = it.key();
                        const auto& entry = it.value();

                        if (entry.is_object() && entry.value("type", "") == "entity") {
                            uint64_t uuid = entry.value("uuid", 0ULL);
                            Entity resolvedEnt;
                            if (uuid != 0ULL && entity.GetScene()) {
                                resolvedEnt = entity.GetScene()->FindEntityByUUID(UUID(uuid));
                            }
                            bc.PropertyOverrides[varName] = resolvedEnt;
                        } else if (entry.is_object() && entry.contains("type") && entry.contains("value")) {
                            const std::string t = entry["type"].get<std::string>();
                            const auto& v = entry["value"];
                            if (t == "float" && v.is_number()) bc.PropertyOverrides[varName] = v.get<float>();
                            else if (t == "int" && v.is_number_integer()) bc.PropertyOverrides[varName] = v.get<int>();
                            else if (t == "bool" && v.is_boolean()) bc.PropertyOverrides[varName] = v.get<bool>();
                            else if (t == "string" && v.is_string()) bc.PropertyOverrides[varName] = v.get<std::string>();
                            else if (t == "vec2" && v.is_array() && v.size() >= 2) bc.PropertyOverrides[varName] = glm::vec2(v[0].get<float>(), v[1].get<float>());
                            else if (t == "vec3" && v.is_array() && v.size() >= 3) bc.PropertyOverrides[varName] = glm::vec3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
                            else if (t == "vec4" && v.is_array() && v.size() >= 4) bc.PropertyOverrides[varName] = glm::vec4(v[0].get<float>(), v[1].get<float>(), v[2].get<float>(), v[3].get<float>());
                        } else if (entry.is_boolean()) {
                            bc.PropertyOverrides[varName] = entry.get<bool>();
                        } else if (entry.is_number_integer()) {
                            bc.PropertyOverrides[varName] = entry.get<int>();
                        } else if (entry.is_number_float()) {
                            bc.PropertyOverrides[varName] = entry.get<float>();
                        } else if (entry.is_string()) {
                            bc.PropertyOverrides[varName] = entry.get<std::string>();
                        } else if (entry.is_array()) {
                            if (entry.size() == 2) bc.PropertyOverrides[varName] = glm::vec2(entry[0].get<float>(), entry[1].get<float>());
                            else if (entry.size() == 3) bc.PropertyOverrides[varName] = glm::vec3(entry[0].get<float>(), entry[1].get<float>(), entry[2].get<float>());
                            else if (entry.size() == 4) bc.PropertyOverrides[varName] = glm::vec4(entry[0].get<float>(), entry[1].get<float>(), entry[2].get<float>(), entry[3].get<float>());
                        }
                    }
                }
            }
        }
    } catch (const std::exception& e) {
        ENG_CORE_ERROR("ComponentSerializer: Exception caught during entity deserialization: {}", e.what());
    } catch (...) {
        ENG_CORE_ERROR("ComponentSerializer: Unknown exception caught during entity deserialization.");
    }
}

} // namespace Engivix
