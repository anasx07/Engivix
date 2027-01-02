#include "GraphTemplates.h"

#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"

#include <atomic>
#include <string>

namespace Engivix::Tools {

    using namespace Engivix::UI;

    namespace {
        std::atomic<uint64_t> s_NextNodeId{ 100 };

        std::string NextId(const std::string& prefix) {
            return prefix + "_" + std::to_string(s_NextNodeId.fetch_add(1));
        }

        Ref<GraphNode> MakeNode(const std::string& id,
                                const std::string& title,
                                const std::string& type,
                                const glm::vec2& pos,
                                const glm::vec4& headerColor,
                                bool isPure = false) {
            auto n = CreateRef<GraphNode>(id, title);
            n->withNodeType(type)
              .withPosition(pos)
              .withColor(headerColor);
            n->isPure = isPure;
            return n;
        }
    }

    const char* GraphTemplateBuilder::GetModeName(GraphMode mode) {
        switch (mode) {
            case GraphMode::Blueprint: return "Blueprint";
            case GraphMode::Shader:    return "Shader / PBR";
            case GraphMode::AudioFlow: return "Audio DSP";
        }
        return "Blueprint";
    }

    const char* GraphTemplateBuilder::GetWatermarkText(GraphMode mode) {
        switch (mode) {
            case GraphMode::Blueprint: return "BLUEPRINT";
            case GraphMode::Shader:    return "MATERIAL";
            case GraphMode::AudioFlow: return "AUDIO FLOW";
        }
        return "GRAPH";
    }

    glm::vec4 GraphTemplateBuilder::GetWatermarkColor(GraphMode mode) {
        switch (mode) {
            case GraphMode::Blueprint: return { 0.35f, 0.65f, 1.00f, 0.045f };
            case GraphMode::Shader:    return { 0.30f, 0.90f, 0.56f, 0.045f };
            case GraphMode::AudioFlow: return { 0.85f, 0.52f, 1.00f, 0.045f };
        }
        return { 1.0f, 1.0f, 1.0f, 0.04f };
    }

    Ref<Graph> GraphTemplateBuilder::BuildTemplate(GraphMode mode) {
        auto g = CreateRef<Graph>();

        if (mode == GraphMode::Blueprint) {
            auto evBegin = MakeNode(NextId("bp_ev"), "Event BeginPlay", "BP.Event.BeginPlay", { 60, 140 }, { 0.62f, 0.16f, 0.18f, 1.0f });
            auto* evOut = evBegin->addOutputPin("Exec", PinType::Execution);

            auto getPlayer = MakeNode(NextId("bp_getp"), "Get Player Entity", "BP.Player.Get", { 60, 320 }, { 0.18f, 0.44f, 0.30f, 1.0f }, true);
            auto* playerOut = getPlayer->addOutputPin("Entity", PinType::Object);
            auto* staminaOut = getPlayer->addOutputPin("Stamina", PinType::Float);

            auto mult = MakeNode(NextId("bp_mul"), "Multiply (Float)", "Math.Multiply", { 340, 340 }, { 0.18f, 0.44f, 0.30f, 1.0f }, true);
            auto* multA = mult->addInputPin("A", PinType::Float);
            mult->addInputPin("B", PinType::Float);
            auto* multOut = mult->addOutputPin("Result", PinType::Float);

            auto gt = MakeNode(NextId("bp_gt"), "Greater Than", "Math.Greater", { 580, 320 }, { 0.18f, 0.44f, 0.30f, 1.0f }, true);
            auto* gtA = gt->addInputPin("A", PinType::Float);
            gt->addInputPin("B", PinType::Float);
            auto* gtOut = gt->addOutputPin("Cond", PinType::Boolean);

            auto branch = MakeNode(NextId("bp_branch"), "Branch", "BP.Flow.Branch", { 360, 130 }, { 0.32f, 0.34f, 0.40f, 1.0f });
            auto* brExecIn = branch->addInputPin("Exec", PinType::Execution);
            auto* brCond = branch->addInputPin("Condition", PinType::Boolean);
            auto* brTrue = branch->addOutputPin("True", PinType::Execution);
            auto* brFalse = branch->addOutputPin("False", PinType::Execution);

            auto dash = MakeNode(NextId("bp_dash"), "Activate Dash VFX", "BP.VFX.Spawn", { 680, 90 }, { 0.18f, 0.40f, 0.72f, 1.0f });
            auto* dashExec = dash->addInputPin("Exec", PinType::Execution);
            auto* dashTarget = dash->addInputPin("Target", PinType::Object);
            dash->addOutputPin("Exec", PinType::Execution);

            auto printFail = MakeNode(NextId("bp_print"), "Print String", "BP.Debug.Print", { 680, 240 }, { 0.18f, 0.40f, 0.72f, 1.0f });
            auto* pfExec = printFail->addInputPin("Exec", PinType::Execution);
            printFail->addInputPin("Text", PinType::String);

            g->addNode(evBegin);
            g->addNode(getPlayer);
            g->addNode(mult);
            g->addNode(gt);
            g->addNode(branch);
            g->addNode(dash);
            g->addNode(printFail);

            g->addLink(evOut, brExecIn);
            g->addLink(staminaOut, multA);
            g->addLink(multOut, gtA);
            g->addLink(gtOut, brCond);
            g->addLink(brTrue, dashExec);
            g->addLink(brFalse, pfExec);
            g->addLink(playerOut, dashTarget);
        } else if (mode == GraphMode::Shader) {
            auto uv = MakeNode(NextId("mat_uv"), "TexCoord (UV0)", "Shader.UV", { 60, 120 }, { 0.56f, 0.24f, 0.20f, 1.0f }, true);
            auto* uvOut = uv->addOutputPin("UV", PinType::Vector2);

            auto tex = MakeNode(NextId("mat_tex"), "Sample Texture2D", "Shader.TextureSample", { 300, 90 }, { 0.16f, 0.44f, 0.58f, 1.0f }, true);
            auto* texUV = tex->addInputPin("UV", PinType::Vector2);
            auto* texRgb = tex->addOutputPin("RGB", PinType::Color);
            auto* texA = tex->addOutputPin("Alpha", PinType::Float);

            auto tint = MakeNode(NextId("mat_tint"), "Albedo Tint", "Shader.ColorParam", { 300, 290 }, { 0.58f, 0.42f, 0.16f, 1.0f }, true);
            auto* tintOut = tint->addOutputPin("Color", PinType::Color);

            auto mul = MakeNode(NextId("mat_mul"), "Multiply (Color)", "Shader.Multiply", { 560, 130 }, { 0.24f, 0.46f, 0.30f, 1.0f }, true);
            auto* mulA = mul->addInputPin("A", PinType::Color);
            auto* mulB = mul->addInputPin("B", PinType::Color);
            auto* mulOut = mul->addOutputPin("Result", PinType::Color);

            auto fresnel = MakeNode(NextId("mat_fres"), "Fresnel Rim Glow", "Shader.Fresnel", { 560, 310 }, { 0.24f, 0.46f, 0.30f, 1.0f }, true);
            fresnel->addInputPin("Power", PinType::Float);
            auto* fresOut = fresnel->addOutputPin("Mask", PinType::Float);

            auto master = MakeNode(NextId("mat_out"), "PBR Master Output", "Shader.MasterPBR", { 840, 150 }, { 0.20f, 0.22f, 0.26f, 1.0f });
            auto* mBase = master->addInputPin("Base Color", PinType::Color);
            auto* mRough = master->addInputPin("Roughness", PinType::Float);
            master->addInputPin("Metallic", PinType::Float);
            auto* mEmis = master->addInputPin("Emissive", PinType::Float);
            master->addInputPin("Normal", PinType::Vector3);

            g->addNode(uv);
            g->addNode(tex);
            g->addNode(tint);
            g->addNode(mul);
            g->addNode(fresnel);
            g->addNode(master);

            g->addLink(uvOut, texUV);
            g->addLink(texRgb, mulA);
            g->addLink(tintOut, mulB);
            g->addLink(mulOut, mBase);
            g->addLink(texA, mRough);
            g->addLink(fresOut, mEmis);
        } else {
            auto player = MakeNode(NextId("aud_src"), "Wave Player", "Audio.WavePlayer", { 60, 170 }, { 0.42f, 0.22f, 0.62f, 1.0f });
            auto* srcOut = player->addOutputPin("Signal", PinType::Float);

            auto pitch = MakeNode(NextId("aud_pitch"), "Pitch Modulator", "Audio.Pitch", { 310, 120 }, { 0.30f, 0.32f, 0.56f, 1.0f });
            auto* pIn = pitch->addInputPin("In", PinType::Float);
            pitch->addInputPin("Semitones", PinType::Float);
            auto* pOut = pitch->addOutputPin("Out", PinType::Float);

            auto lpf = MakeNode(NextId("aud_lpf"), "Low-Pass Filter", "Audio.LPF", { 550, 120 }, { 0.18f, 0.44f, 0.56f, 1.0f });
            auto* lIn = lpf->addInputPin("In", PinType::Float);
            lpf->addInputPin("Cutoff Hz", PinType::Float);
            auto* lOut = lpf->addOutputPin("Out", PinType::Float);

            auto reverb = MakeNode(NextId("aud_rev"), "Convolution Reverb", "Audio.Reverb", { 550, 290 }, { 0.54f, 0.30f, 0.20f, 1.0f });
            auto* rIn = reverb->addInputPin("Send", PinType::Float);
            auto* rOut = reverb->addOutputPin("Wet", PinType::Float);

            auto master = MakeNode(NextId("aud_out"), "Audio Master Out", "Audio.MasterOut", { 830, 160 }, { 0.20f, 0.22f, 0.26f, 1.0f });
            auto* mDry = master->addInputPin("Dry Bus", PinType::Float);
            auto* mWet = master->addInputPin("Wet Bus", PinType::Float);
            master->addInputPin("Gain", PinType::Float);

            g->addNode(player);
            g->addNode(pitch);
            g->addNode(lpf);
            g->addNode(reverb);
            g->addNode(master);

            g->addLink(srcOut, pIn);
            g->addLink(pOut, lIn);
            g->addLink(lOut, mDry);
            g->addLink(pOut, rIn);
            g->addLink(rOut, mWet);
        }

        return g;
    }

    void GraphTemplateBuilder::AppendStressGrid(Ref<Graph> graph, int cols, int rows) {
        if (!graph) return;
        const float startX = 80.0f;
        const float startY = 520.0f;
        const float spacingX = 240.0f;
        const float spacingY = 130.0f;

        std::vector<std::vector<GraphNode*>> grid(rows, std::vector<GraphNode*>(cols, nullptr));
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                const glm::vec4 col = ((r + c) % 2 == 0)
                    ? glm::vec4(0.18f, 0.40f, 0.66f, 1.0f)
                    : glm::vec4(0.20f, 0.46f, 0.34f, 1.0f);
                auto n = MakeNode(
                    NextId("stress"),
                    "Node " + std::to_string(r * cols + c + 1),
                    "Math.Multiply",
                    { startX + c * spacingX, startY + r * spacingY },
                    col,
                    true
                );
                n->addInputPin("In", PinType::Float);
                n->addOutputPin("Out", PinType::Float);
                grid[r][c] = graph->addNode(n);
            }
        }

        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c + 1 < cols; ++c) {
                auto* a = grid[r][c];
                auto* b = grid[r][c + 1];
                if (a && b && !a->outputPins.empty() && !b->inputPins.empty()) {
                    graph->addLink(a->outputPins[0].get(), b->inputPins[0].get());
                }
            }
        }
    }

    std::vector<FGraphAction> GraphTemplateBuilder::GetAvailableActions(GraphMode mode) {
        std::vector<FGraphAction> actions;
        auto add = [&](const std::string& id, const std::string& cat, const std::string& label, const std::string& tooltip) {
            FGraphAction a;
            a.id = id;
            a.category = cat;
            a.label = label;
            a.displayName = label;
            a.tooltip = tooltip;
            actions.push_back(std::move(a));
        };

        if (mode == GraphMode::Blueprint) {
            add("BP.Event.BeginPlay", "Events",       "Event BeginPlay",   "Fires once when the actor spawns");
            add("BP.Flow.Branch",     "Flow Control", "Branch",            "If/Else execution branch");
            add("BP.Player.Get",      "Gameplay",     "Get Player Entity", "Returns active player reference");
            add("BP.VFX.Spawn",       "VFX",          "Spawn VFX",         "Triggers GPU particle effect");
            add("BP.Debug.Print",     "Utility",      "Print String",      "Logs debug text to console");
        } else if (mode == GraphMode::Shader) {
            add("Shader.UV",            "Coordinates", "TexCoord (UV0)",    "Mesh UV channel 0");
            add("Shader.TextureSample", "Textures",    "Sample Texture2D",  "PBR texture lookup");
            add("Shader.ColorParam",    "Parameters",  "Color Parameter",   "Editable material tint");
            add("Shader.Multiply",      "Math",        "Multiply (Color)",  "Component-wise multiply");
            add("Shader.Fresnel",       "Lighting",    "Fresnel Rim Glow",  "View-angle falloff");
            add("Shader.MasterPBR",     "Output",      "PBR Master Output", "Final surface shader output");
        } else {
            add("Audio.WavePlayer", "Sources", "Wave Player",        "Plays a sound asset or cue");
            add("Audio.Pitch",      "DSP",     "Pitch Modulator",    "Shifts pitch in semitones");
            add("Audio.LPF",        "DSP",     "Low-Pass Filter",    "Attenuates frequencies above cutoff");
            add("Audio.Reverb",     "Effects", "Convolution Reverb", "Spatial room impulse response");
            add("Audio.MasterOut",  "Output",  "Audio Master Out",   "Routes mix to output device");
        }

        add("Math.Multiply", "Math",    "Multiply (Float)", "A * B");
        add("Math.Greater",  "Math",    "Greater Than",     "A > B");
        add("Common.Comment","Utility", "Comment Box",      "Organize related nodes");
        return actions;
    }

    Ref<GraphNode> GraphTemplateBuilder::CreateNodeByType(const std::string& typeId, const glm::vec2& pos) {
        if (typeId == "BP.Event.BeginPlay") {
            auto n = MakeNode(NextId("bp_ev"), "Event BeginPlay", typeId, pos, { 0.62f, 0.16f, 0.18f, 1.0f });
            n->addOutputPin("Exec", PinType::Execution);
            return n;
        }
        if (typeId == "BP.Flow.Branch") {
            auto n = MakeNode(NextId("bp_br"), "Branch", typeId, pos, { 0.32f, 0.34f, 0.40f, 1.0f });
            n->addInputPin("Exec", PinType::Execution);
            n->addInputPin("Condition", PinType::Boolean);
            n->addOutputPin("True", PinType::Execution);
            n->addOutputPin("False", PinType::Execution);
            return n;
        }
        if (typeId == "BP.Player.Get") {
            auto n = MakeNode(NextId("bp_getp"), "Get Player Entity", typeId, pos, { 0.18f, 0.44f, 0.30f, 1.0f }, true);
            n->addOutputPin("Entity", PinType::Object);
            n->addOutputPin("Stamina", PinType::Float);
            return n;
        }
        if (typeId == "BP.VFX.Spawn") {
            auto n = MakeNode(NextId("bp_vfx"), "Spawn VFX", typeId, pos, { 0.18f, 0.40f, 0.72f, 1.0f });
            n->addInputPin("Exec", PinType::Execution);
            n->addInputPin("Target", PinType::Object);
            n->addOutputPin("Exec", PinType::Execution);
            return n;
        }
        if (typeId == "BP.Debug.Print") {
            auto n = MakeNode(NextId("bp_prt"), "Print String", typeId, pos, { 0.18f, 0.40f, 0.72f, 1.0f });
            n->addInputPin("Exec", PinType::Execution);
            n->addInputPin("Text", PinType::String);
            return n;
        }
        if (typeId == "Shader.UV") {
            auto n = MakeNode(NextId("mat_uv"), "TexCoord (UV0)", typeId, pos, { 0.56f, 0.24f, 0.20f, 1.0f }, true);
            n->addOutputPin("UV", PinType::Vector2);
            return n;
        }
        if (typeId == "Shader.TextureSample") {
            auto n = MakeNode(NextId("mat_tex"), "Sample Texture2D", typeId, pos, { 0.16f, 0.44f, 0.58f, 1.0f }, true);
            n->addInputPin("UV", PinType::Vector2);
            n->addOutputPin("RGB", PinType::Color);
            n->addOutputPin("Alpha", PinType::Float);
            return n;
        }
        if (typeId == "Shader.ColorParam") {
            auto n = MakeNode(NextId("mat_col"), "Color Parameter", typeId, pos, { 0.58f, 0.42f, 0.16f, 1.0f }, true);
            n->addOutputPin("Color", PinType::Color);
            return n;
        }
        if (typeId == "Shader.Multiply") {
            auto n = MakeNode(NextId("mat_mul"), "Multiply (Color)", typeId, pos, { 0.24f, 0.46f, 0.30f, 1.0f }, true);
            n->addInputPin("A", PinType::Color);
            n->addInputPin("B", PinType::Color);
            n->addOutputPin("Result", PinType::Color);
            return n;
        }
        if (typeId == "Shader.Fresnel") {
            auto n = MakeNode(NextId("mat_fr"), "Fresnel Rim Glow", typeId, pos, { 0.24f, 0.46f, 0.30f, 1.0f }, true);
            n->addInputPin("Power", PinType::Float);
            n->addOutputPin("Mask", PinType::Float);
            return n;
        }
        if (typeId == "Shader.MasterPBR") {
            auto n = MakeNode(NextId("mat_out"), "PBR Master Output", typeId, pos, { 0.20f, 0.22f, 0.26f, 1.0f });
            n->addInputPin("Base Color", PinType::Color);
            n->addInputPin("Roughness", PinType::Float);
            n->addInputPin("Metallic", PinType::Float);
            n->addInputPin("Emissive", PinType::Float);
            n->addInputPin("Normal", PinType::Vector3);
            return n;
        }
        if (typeId == "Audio.WavePlayer") {
            auto n = MakeNode(NextId("aud_src"), "Wave Player", typeId, pos, { 0.42f, 0.22f, 0.62f, 1.0f });
            n->addOutputPin("Signal", PinType::Float);
            return n;
        }
        if (typeId == "Audio.Pitch") {
            auto n = MakeNode(NextId("aud_pt"), "Pitch Modulator", typeId, pos, { 0.30f, 0.32f, 0.56f, 1.0f });
            n->addInputPin("In", PinType::Float);
            n->addInputPin("Semitones", PinType::Float);
            n->addOutputPin("Out", PinType::Float);
            return n;
        }
        if (typeId == "Audio.LPF") {
            auto n = MakeNode(NextId("aud_lpf"), "Low-Pass Filter", typeId, pos, { 0.18f, 0.44f, 0.56f, 1.0f });
            n->addInputPin("In", PinType::Float);
            n->addInputPin("Cutoff Hz", PinType::Float);
            n->addOutputPin("Out", PinType::Float);
            return n;
        }
        if (typeId == "Audio.Reverb") {
            auto n = MakeNode(NextId("aud_rev"), "Convolution Reverb", typeId, pos, { 0.54f, 0.30f, 0.20f, 1.0f });
            n->addInputPin("Send", PinType::Float);
            n->addOutputPin("Wet", PinType::Float);
            return n;
        }
        if (typeId == "Audio.MasterOut") {
            auto n = MakeNode(NextId("aud_out"), "Audio Master Out", typeId, pos, { 0.20f, 0.22f, 0.26f, 1.0f });
            n->addInputPin("Dry Bus", PinType::Float);
            n->addInputPin("Wet Bus", PinType::Float);
            n->addInputPin("Gain", PinType::Float);
            return n;
        }
        if (typeId == "Math.Greater") {
            auto n = MakeNode(NextId("m_gt"), "Greater Than", typeId, pos, { 0.18f, 0.44f, 0.30f, 1.0f }, true);
            n->addInputPin("A", PinType::Float);
            n->addInputPin("B", PinType::Float);
            n->addOutputPin("Cond", PinType::Boolean);
            return n;
        }
        if (typeId == "Common.Comment") {
            auto n = MakeNode(NextId("cmt"), "Comment", typeId, pos, { 0.30f, 0.32f, 0.38f, 0.65f });
            n->asComment(true);
            n->size = { 320.0f, 180.0f };
            return n;
        }
        auto n = MakeNode(NextId("m_mul"), "Multiply (Float)", "Math.Multiply", pos, { 0.18f, 0.44f, 0.30f, 1.0f }, true);
        n->addInputPin("A", PinType::Float);
        n->addInputPin("B", PinType::Float);
        n->addOutputPin("Result", PinType::Float);
        return n;
    }

} // namespace Engivix::Tools
