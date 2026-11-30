#include "Engivix/Renderer/MasterMaterialTemplates.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"

#include <filesystem>
#include <fstream>
#include <format>

namespace Engivix {

    const char* MasterMaterialTemplates::GetTemplateName(EMasterMaterialTemplate type) {
        switch (type) {
            case EMasterMaterialTemplate::StandardPBR:  return "Standard PBR";
            case EMasterMaterialTemplate::GlassWater:   return "Glass / Water";
            case EMasterMaterialTemplate::FoliageWind:  return "Foliage (Wind Sway)";
            case EMasterMaterialTemplate::EmissiveNeon: return "Emissive Neon";
            case EMasterMaterialTemplate::AutoTerrain:  return "Auto-Slope Terrain";
            case EMasterMaterialTemplate::TranslucentEnergy: return "Translucent Energy (Portal)";
        }
        return "Custom";
    }

    const char* MasterMaterialTemplates::GetTemplateDescription(EMasterMaterialTemplate type) {
        switch (type) {
            case EMasterMaterialTemplate::StandardPBR:
                return "Full metallic/roughness PBR workflow with Albedo, Normal, Roughness, Metallic, and Ambient Occlusion.";
            case EMasterMaterialTemplate::GlassWater:
                return "Translucent refractive surface with Fresnel falloff, wave distortion, and glossy clear coat reflections.";
            case EMasterMaterialTemplate::FoliageWind:
                return "Subsurface vegetation shader with automatic procedural wind sway and leaf flutter vertex animation.";
            case EMasterMaterialTemplate::EmissiveNeon:
                return "High-intensity glowing emissive shader with configurable pulsating glow frequency and multi-color emission.";
            case EMasterMaterialTemplate::AutoTerrain:
                return "Procedural slope & height terrain shader: Grass on flat plains, Rock on slopes (>35°), and Snow on mountain peaks.";
            case EMasterMaterialTemplate::TranslucentEnergy:
                return "Animated translucent portal/forcefield material with UV scroll, vortex swirl distortion, Fresnel rim glow, pulse, and hit-flash support.";
        }
        return "";
    }

    static void ConnectPins(Ref<Engivix::UI::Graph> graph, Ref<Engivix::UI::GraphNode> fromNode, const std::string& fromPin, Ref<Engivix::UI::GraphNode> toNode, const std::string& toPin) {
        if (!graph || !fromNode || !toNode) return;
        auto* start = fromNode->findOutputPin(fromPin);
        auto* end = toNode->findInputPin(toPin);
        if (start && end) {
            graph->addLink(start, end);
        }
    }

    void MasterMaterialTemplates::BuildTemplate(EMasterMaterialTemplate templateType, Ref<MaterialAsset> material, Ref<Engivix::UI::Graph> graph) {
        if (!material || !graph) return;

        graph->clear();
        auto& registry = NodeRegistry<MaterialDomain>::Get();

        // Master Material Output node
        auto outNode = registry.CreateNode("MaterialOutput");
        outNode->id = "Master_Output";
        outNode->position = { 700.0f, 250.0f };
        graph->addNode(outNode);

        switch (templateType) {
            case EMasterMaterialTemplate::StandardPBR: {
                material->Properties.Domain = EMaterialDomain::Surface;
                material->Properties.BlendMode = EBlendMode::Opaque;
                material->Properties.ShadingModel = EShadingModel::DefaultLit;
                material->Properties.TwoSided = false;

                material->SetColor("AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f });
                material->SetVector3("BaseColor", { 1.0f, 1.0f, 1.0f });
                material->SetScalar("Roughness", 0.5f);
                material->SetScalar("Metallic", 0.0f);
                material->SetScalar("Specular", 0.5f);
                material->SetScalar("AmbientOcclusion", 1.0f);

                auto albedoParam = registry.CreateNode("VectorParameter");
                albedoParam->title = "BaseColor";
                albedoParam->position = { 100.0f, 100.0f };
                if (auto* p = albedoParam->findInputPin("Default")) p->defaultValue = "1,1,1";
                graph->addNode(albedoParam);

                auto roughParam = registry.CreateNode("ScalarParameter");
                roughParam->title = "Roughness";
                roughParam->position = { 100.0f, 260.0f };
                if (auto* p = roughParam->findInputPin("Default")) p->defaultValue = "0.5";
                graph->addNode(roughParam);

                auto metalParam = registry.CreateNode("ScalarParameter");
                metalParam->title = "Metallic";
                metalParam->position = { 100.0f, 380.0f };
                if (auto* p = metalParam->findInputPin("Default")) p->defaultValue = "0.0";
                graph->addNode(metalParam);

                auto aoParam = registry.CreateNode("ScalarParameter");
                aoParam->title = "AmbientOcclusion";
                aoParam->position = { 100.0f, 500.0f };
                if (auto* p = aoParam->findInputPin("Default")) p->defaultValue = "1.0";
                graph->addNode(aoParam);

                ConnectPins(graph, albedoParam, "Value", outNode, "BaseColor");
                ConnectPins(graph, roughParam, "Value", outNode, "Roughness");
                ConnectPins(graph, metalParam, "Value", outNode, "Metallic");
                ConnectPins(graph, aoParam, "Value", outNode, "AmbientOcclusion");
                break;
            }

            case EMasterMaterialTemplate::GlassWater: {
                material->Properties.Domain = EMaterialDomain::Surface;
                material->Properties.BlendMode = EBlendMode::Translucent;
                material->Properties.ShadingModel = EShadingModel::DefaultLit;
                material->Properties.TwoSided = true;
                material->Properties.RefractionDepthBias = 0.15f;

                material->SetColor("AlbedoColor", { 0.72f, 0.90f, 1.0f, 0.35f });
                material->SetVector3("WaterTint", { 0.72f, 0.90f, 1.0f });
                material->SetScalar("Opacity", 0.35f);
                material->SetScalar("Roughness", 0.05f);
                material->SetScalar("Metallic", 0.05f);
                material->SetScalar("Refraction", 1.333f);
                material->SetScalar("IOR", 1.333f);

                auto tintParam = registry.CreateNode("VectorParameter");
                tintParam->title = "WaterTint";
                tintParam->position = { 100.0f, 80.0f };
                if (auto* p = tintParam->findInputPin("Default")) p->defaultValue = "0.72,0.90,1.0";
                graph->addNode(tintParam);

                auto fresnelNode = registry.CreateNode("Fresnel");
                fresnelNode->position = { 100.0f, 240.0f };
                if (auto* p = fresnelNode->findInputPin("Power")) p->defaultValue = "4.0";
                graph->addNode(fresnelNode);

                auto opacityParam = registry.CreateNode("ScalarParameter");
                opacityParam->title = "Opacity";
                opacityParam->position = { 100.0f, 400.0f };
                if (auto* p = opacityParam->findInputPin("Default")) p->defaultValue = "0.35";
                graph->addNode(opacityParam);

                auto refrParam = registry.CreateNode("ScalarParameter");
                refrParam->title = "Refraction";
                refrParam->position = { 100.0f, 520.0f };
                if (auto* p = refrParam->findInputPin("Default")) p->defaultValue = "1.333";
                graph->addNode(refrParam);

                auto roughParam = registry.CreateNode("ScalarParameter");
                roughParam->title = "Roughness";
                roughParam->position = { 100.0f, 640.0f };
                if (auto* p = roughParam->findInputPin("Default")) p->defaultValue = "0.05";
                graph->addNode(roughParam);

                ConnectPins(graph, tintParam, "Value", outNode, "BaseColor");
                ConnectPins(graph, opacityParam, "Value", outNode, "Opacity");
                ConnectPins(graph, refrParam, "Value", outNode, "Refraction");
                ConnectPins(graph, roughParam, "Value", outNode, "Roughness");
                break;
            }

            case EMasterMaterialTemplate::FoliageWind: {
                material->Properties.Domain = EMaterialDomain::Surface;
                material->Properties.BlendMode = EBlendMode::Masked;
                material->Properties.ShadingModel = EShadingModel::Subsurface;
                material->Properties.TwoSided = true;
                material->Properties.OpacityMaskClipValue = 0.33f;

                material->SetColor("AlbedoColor", { 0.28f, 0.65f, 0.22f, 1.0f });
                material->SetVector3("FoliageColor", { 0.28f, 0.65f, 0.22f });
                material->SetVector3("SubsurfaceColor", { 0.55f, 0.85f, 0.30f });
                material->SetScalar("Roughness", 0.50f);
                material->SetScalar("WindStrength", 0.15f);
                material->SetScalar("WindSpeed", 2.0f);

                auto foliageCol = registry.CreateNode("VectorParameter");
                foliageCol->title = "FoliageColor";
                foliageCol->position = { 100.0f, 60.0f };
                if (auto* p = foliageCol->findInputPin("Default")) p->defaultValue = "0.28,0.65,0.22";
                graph->addNode(foliageCol);

                auto sssCol = registry.CreateNode("VectorParameter");
                sssCol->title = "SubsurfaceColor";
                sssCol->position = { 100.0f, 200.0f };
                if (auto* p = sssCol->findInputPin("Default")) p->defaultValue = "0.55,0.85,0.30";
                graph->addNode(sssCol);

                // Procedural Wind Sway Animation (Time -> Sine -> Multiply by WindStrength -> WPO)
                auto timeNode = registry.CreateNode("Time");
                timeNode->position = { -300.0f, 400.0f };
                graph->addNode(timeNode);

                auto windSpeedParam = registry.CreateNode("ScalarParameter");
                windSpeedParam->title = "WindSpeed";
                windSpeedParam->position = { -300.0f, 520.0f };
                if (auto* p = windSpeedParam->findInputPin("Default")) p->defaultValue = "2.0";
                graph->addNode(windSpeedParam);

                auto multSpeed = registry.CreateNode("Multiply");
                multSpeed->position = { -100.0f, 440.0f };
                graph->addNode(multSpeed);

                auto sinNode = registry.CreateNode("Sine");
                sinNode->position = { 100.0f, 440.0f };
                graph->addNode(sinNode);

                auto windStrengthParam = registry.CreateNode("ScalarParameter");
                windStrengthParam->title = "WindStrength";
                windStrengthParam->position = { 100.0f, 560.0f };
                if (auto* p = windStrengthParam->findInputPin("Default")) p->defaultValue = "0.15";
                graph->addNode(windStrengthParam);

                auto multWPO = registry.CreateNode("Multiply");
                multWPO->position = { 350.0f, 480.0f };
                graph->addNode(multWPO);

                auto makeWpoVec = registry.CreateNode("MakeFloat3");
                makeWpoVec->position = { 500.0f, 480.0f };
                graph->addNode(makeWpoVec);

                ConnectPins(graph, foliageCol, "Value", outNode, "BaseColor");
                ConnectPins(graph, sssCol, "Value", outNode, "Subsurface Color");
                ConnectPins(graph, timeNode, "Time", multSpeed, "A");
                ConnectPins(graph, windSpeedParam, "Value", multSpeed, "B");
                ConnectPins(graph, multSpeed, "Result", sinNode, "Value");
                ConnectPins(graph, sinNode, "Result", multWPO, "A");
                ConnectPins(graph, windStrengthParam, "Value", multWPO, "B");
                ConnectPins(graph, multWPO, "Result", makeWpoVec, "R");
                ConnectPins(graph, multWPO, "Result", makeWpoVec, "B");
                ConnectPins(graph, makeWpoVec, "Result", outNode, "World Position Offset");
                break;
            }

            case EMasterMaterialTemplate::EmissiveNeon: {
                material->Properties.Domain = EMaterialDomain::Surface;
                material->Properties.BlendMode = EBlendMode::Opaque;
                material->Properties.ShadingModel = EShadingModel::Unlit;
                material->Properties.TwoSided = true;

                material->SetColor("AlbedoColor", { 0.05f, 0.05f, 0.05f, 1.0f });
                material->SetVector3("EmissiveColor", { 0.1f, 0.85f, 1.0f });
                material->SetVector3("NeonColor", { 0.1f, 0.85f, 1.0f });
                material->SetScalar("EmissiveIntensity", 8.0f);
                material->SetScalar("PulseSpeed", 2.0f);

                auto neonColor = registry.CreateNode("VectorParameter");
                neonColor->title = "NeonColor";
                neonColor->position = { 100.0f, 100.0f };
                if (auto* p = neonColor->findInputPin("Default")) p->defaultValue = "0.1,0.85,1.0";
                graph->addNode(neonColor);

                auto intensityParam = registry.CreateNode("ScalarParameter");
                intensityParam->title = "EmissiveIntensity";
                intensityParam->position = { 100.0f, 250.0f };
                if (auto* p = intensityParam->findInputPin("Default")) p->defaultValue = "8.0";
                graph->addNode(intensityParam);

                auto multColor = registry.CreateNode("Multiply");
                multColor->position = { 350.0f, 180.0f };
                graph->addNode(multColor);

                ConnectPins(graph, neonColor, "Value", multColor, "A");
                ConnectPins(graph, intensityParam, "Value", multColor, "B");
                ConnectPins(graph, multColor, "Result", outNode, "Emissive Color");
                break;
            }

            case EMasterMaterialTemplate::AutoTerrain: {
                material->Properties.Domain = EMaterialDomain::Surface;
                material->Properties.BlendMode = EBlendMode::Opaque;
                material->Properties.ShadingModel = EShadingModel::DefaultLit;
                material->Properties.TwoSided = false;

                // Configure Terrain Color Constants & Slope/Altitude settings
                material->SetColor("GrassColor", { 0.22f, 0.45f, 0.15f, 1.0f });
                material->SetColor("RockColor",  { 0.38f, 0.36f, 0.33f, 1.0f });
                material->SetColor("SnowColor",  { 0.95f, 0.97f, 1.00f, 1.0f });
                material->SetVector3("GrassColor", { 0.22f, 0.45f, 0.15f });
                material->SetVector3("RockColor",  { 0.38f, 0.36f, 0.33f });
                material->SetVector3("SnowColor",  { 0.95f, 0.97f, 1.00f });
                material->SetScalar("SlopeThreshold", 0.819f); // cos(35 degrees) = 0.819
                material->SetScalar("SlopeSharpness", 8.0f);
                material->SetScalar("SnowAltitude", 20.0f);
                material->SetScalar("SnowBlendRange", 5.0f);

                // 1. Inputs: Normal & WorldPos
                auto normalWS = registry.CreateNode("VertexNormalWS");
                normalWS->position = { -400.0f, 100.0f };
                graph->addNode(normalWS);

                auto worldPos = registry.CreateNode("WorldPosition");
                worldPos->position = { -400.0f, 400.0f };
                graph->addNode(worldPos);

                // 2. Slope Detection (Dot product of Normal with Up Vector {0, 1, 0})
                auto upVec = registry.CreateNode("Constant3Vector");
                upVec->position = { -400.0f, 220.0f };
                if (auto* p = upVec->findOutputPin("Value")) p->defaultValue = "0,1,0";
                graph->addNode(upVec);

                auto dotSlope = registry.CreateNode("Dot");
                dotSlope->position = { -150.0f, 150.0f };
                graph->addNode(dotSlope);

                auto slopeThresh = registry.CreateNode("ScalarParameter");
                slopeThresh->title = "SlopeThreshold";
                slopeThresh->position = { -150.0f, 280.0f };
                if (auto* p = slopeThresh->findInputPin("Default")) p->defaultValue = "0.819";
                graph->addNode(slopeThresh);

                auto slopeStep = registry.CreateNode("SmoothStep");
                slopeStep->position = { 50.0f, 220.0f };
                if (auto* p = slopeStep->findInputPin("Min")) p->defaultValue = "0.65";
                graph->addNode(slopeStep);

                // 3. Slope Lerp (Rock vs Grass)
                auto rockCol = registry.CreateNode("VectorParameter");
                rockCol->title = "RockColor";
                rockCol->position = { 50.0f, 50.0f };
                if (auto* p = rockCol->findInputPin("Default")) p->defaultValue = "0.38,0.36,0.33";
                graph->addNode(rockCol);

                auto grassCol = registry.CreateNode("VectorParameter");
                grassCol->title = "GrassColor";
                grassCol->position = { 50.0f, 130.0f };
                if (auto* p = grassCol->findInputPin("Default")) p->defaultValue = "0.22,0.45,0.15";
                graph->addNode(grassCol);

                auto slopeLerp = registry.CreateNode("Lerp");
                slopeLerp->position = { 250.0f, 120.0f };
                graph->addNode(slopeLerp);

                // 4. Altitude Lerp (Snow peaks)
                auto snowAltitude = registry.CreateNode("ScalarParameter");
                snowAltitude->title = "SnowAltitude";
                snowAltitude->position = { -150.0f, 450.0f };
                if (auto* p = snowAltitude->findInputPin("Default")) p->defaultValue = "20.0";
                graph->addNode(snowAltitude);

                auto customSnow = registry.CreateNode("CustomGLSL");
                customSnow->title = "AltitudeMask";
                customSnow->position = { 100.0f, 400.0f };
                if (auto* p = customSnow->findInputPin("Code")) {
                    p->defaultValue = "return vec3(clamp((A.y - B) / 5.0, 0.0, 1.0));";
                }
                graph->addNode(customSnow);

                auto snowCol = registry.CreateNode("VectorParameter");
                snowCol->title = "SnowColor";
                snowCol->position = { 250.0f, 300.0f };
                if (auto* p = snowCol->findInputPin("Default")) p->defaultValue = "0.95,0.97,1.0";
                graph->addNode(snowCol);

                auto altitudeLerp = registry.CreateNode("Lerp");
                altitudeLerp->position = { 450.0f, 200.0f };
                graph->addNode(altitudeLerp);

                // Wire connections
                ConnectPins(graph, normalWS, "Normal", dotSlope, "A");
                ConnectPins(graph, upVec, "Value", dotSlope, "B");
                ConnectPins(graph, slopeThresh, "Value", slopeStep, "Max");
                ConnectPins(graph, dotSlope, "Result", slopeStep, "Value");

                ConnectPins(graph, rockCol, "Value", slopeLerp, "A");
                ConnectPins(graph, grassCol, "Value", slopeLerp, "B");
                ConnectPins(graph, slopeStep, "Result", slopeLerp, "Alpha");

                ConnectPins(graph, worldPos, "Position", customSnow, "A");
                ConnectPins(graph, snowAltitude, "Value", customSnow, "B");

                ConnectPins(graph, slopeLerp, "Result", altitudeLerp, "A");
                ConnectPins(graph, snowCol, "Value", altitudeLerp, "B");
                ConnectPins(graph, customSnow, "Result", altitudeLerp, "Alpha");

                ConnectPins(graph, altitudeLerp, "Result", outNode, "BaseColor");
                break;
            }

            case EMasterMaterialTemplate::TranslucentEnergy: {
                material->Properties.Domain = EMaterialDomain::Surface;
                material->Properties.BlendMode = EBlendMode::Translucent;
                material->Properties.ShadingModel = EShadingModel::Unlit;
                material->Properties.TwoSided = true;
                material->Properties.IsThinSurface = true;
                material->Properties.CastRayTracedShadows = false;

                material->SetColor("AlbedoColor", { 0.16f, 0.72f, 1.0f, 0.50f });
                material->SetVector3("EmissiveColor", { 0.35f, 2.8f, 6.2f });
                material->SetVector2("UVScroll", { 0.22f, -0.34f });
                material->SetScalar("FresnelPower", 2.4f);
                material->SetScalar("FresnelIntensity", 1.85f);
                material->SetScalar("PulseSpeed", 3.6f);
                material->SetScalar("WaveStrength", 0.90f);
                material->SetScalar("RadialSpinSpeed", 0.35f);
                material->SetScalar("DistortionStrength", 0.055f);
                material->SetScalar("DistortionSpeed", 2.4f);
                material->SetScalar("DistortionScale", 7.0f);
                material->SetScalar("SwirlStrength", 1.4f);
                material->SetVector3("HitFlashColor", { 1.0f, 1.0f, 1.0f });
                material->SetScalar("HitFlashAmount", 0.0f);
                material->SetScalar("Metallic", 0.15f);
                material->SetScalar("Roughness", 0.10f);
                material->SetScalar("Opacity", 0.50f);

                auto portalColor = registry.CreateNode("VectorParameter");
                portalColor->title = "EmissiveColor";
                portalColor->position = { 100.0f, 100.0f };
                if (auto* p = portalColor->findInputPin("Default")) p->defaultValue = "0.35,2.8,6.2";
                graph->addNode(portalColor);

                auto fresnelNode = registry.CreateNode("Fresnel");
                fresnelNode->position = { 100.0f, 240.0f };
                if (auto* p = fresnelNode->findInputPin("Power")) p->defaultValue = "2.4";
                graph->addNode(fresnelNode);

                auto opacityParam = registry.CreateNode("ScalarParameter");
                opacityParam->title = "Opacity";
                opacityParam->position = { 100.0f, 380.0f };
                if (auto* p = opacityParam->findInputPin("Default")) p->defaultValue = "0.50";
                graph->addNode(opacityParam);

                ConnectPins(graph, portalColor, "Value", outNode, "Emissive Color");
                ConnectPins(graph, opacityParam, "Value", outNode, "Opacity");
                break;
            }
        }
    }

    std::string MasterMaterialTemplates::CreateTemplate(EMasterMaterialTemplate templateType, const std::string& destinationDirectory, const std::string& customName) {
        std::filesystem::path dir(destinationDirectory);
        if (dir.empty()) dir = std::filesystem::current_path();

        std::string baseName = customName;
        if (baseName.empty()) {
            switch (templateType) {
                case EMasterMaterialTemplate::StandardPBR:  baseName = "M_Master_PBR"; break;
                case EMasterMaterialTemplate::GlassWater:   baseName = "M_GlassWater"; break;
                case EMasterMaterialTemplate::FoliageWind:  baseName = "M_FoliageWind"; break;
                case EMasterMaterialTemplate::EmissiveNeon:      baseName = "M_EmissiveNeon"; break;
                case EMasterMaterialTemplate::AutoTerrain:       baseName = "M_AutoTerrain"; break;
                case EMasterMaterialTemplate::TranslucentEnergy: baseName = "M_TranslucentEnergy"; break;
            }
        }

        std::filesystem::path fullPath = dir / (baseName + ".exmat");
        int counter = 1;
        while (std::filesystem::exists(fullPath)) {
            fullPath = dir / std::format("{}_{}.exmat", baseName, counter++);
        }

        auto mat = CreateRef<MaterialAsset>();
        mat->Handle = AssetHandle();
        auto graph = CreateRef<Engivix::UI::Graph>();

        BuildTemplate(templateType, mat, graph);

        MaterialSerializer::Serialize(fullPath.generic_string(), mat, graph.get());
        AssetManager::ImportAsset(fullPath.generic_string());

        ENG_CORE_INFO("MasterMaterialTemplates: Created '{}' from template '{}'", fullPath.generic_string(), GetTemplateName(templateType));
        return fullPath.generic_string();
    }

}
