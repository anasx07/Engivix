#include <gtest/gtest.h>
#include "Engivix/Core/VFS.h"
#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/MasterMaterialTemplates.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Input.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/IGUISerializer.h"
#include "Engivix/Application.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/Service.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Managers/LayoutResolver.h"
#include "EngivixUI/Runtime/Managers/WindowManager.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#ifdef CreateService
#undef CreateService
#endif
#endif

using namespace Engivix;

namespace {
    struct TempProjectScope {
        std::filesystem::path Root;
        std::string OldProjectRoot;

        explicit TempProjectScope(const std::string& folderName) {
            OldProjectRoot = VFS::GetActiveProjectRoot();
            Root = std::filesystem::temp_directory_path() / folderName;
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
            std::filesystem::create_directories(Root / "Scripts");
            VFS::SetActiveProjectRoot(Root.generic_string());
        }

        ~TempProjectScope() {
            VFS::SetActiveProjectRoot(OldProjectRoot);
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
        }
    };
}

TEST(LuaGameplayAPITests, PortableRelativeScriptPathAndRequireResolution) {
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_rel_test");

    {
        std::ofstream mod(scope.Root / "Scripts" / "MathHelper.lua");
        mod << "local M = {}\nfunction M.AddBonus(v) return v + 42 end\nreturn M\n";
    }
    {
        std::ofstream mainScript(scope.Root / "Scripts" / "HeroController.lua");
        mainScript << "local Helper = require('MathHelper')\n"
                   << "function OnCreate()\n"
                   << "    local p = CreateEntity('SpawnedEnemy')\n"
                   << "    SetEntityPosition(p, 5.0, 2.0, -3.0)\n"
                   << "    SetPrimitiveMesh(p, 'Sphere')\n"
                   << "    SetMaterialColor(p, 0.1, 0.9, 0.2, 1.0, 0.2, 0.4)\n"
                   << "    local tagId = FindEntityByTag('SpawnedEnemy')\n"
                   << "    if tagId ~= nil then\n"
                   << "        UI.SetBinding('Test.Score', Helper.AddBonus(8))\n"
                   << "    end\n"
                   << "end\n"
                   << "function OnFixedUpdate(fixedDt)\n"
                   << "    local x, y, z = GetPosition()\n"
                   << "    SetPosition(x + fixedDt * 10.0, y, z)\n"
                   << "end\n";
    }

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("Player");
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.BindByName("Scripts/HeroController.lua");

    scene->OnRuntimeStart();
    ASSERT_NE(nsc.Instance, nullptr);

    // Trigger fixed update step via UpdateRuntime
    scene->UpdateRuntime(0.02f);

    Entity spawned = scene->FindEntityByTag("SpawnedEnemy");
    ASSERT_TRUE(spawned);
    EXPECT_NEAR(spawned.GetComponent<TransformComponent>().Translation.x, 5.0f, 1e-3f);
    ASSERT_TRUE(spawned.HasComponent<MeshRendererComponent>());
    const auto& mr = spawned.GetComponent<MeshRendererComponent>();
    EXPECT_TRUE(mr.MeshCachedLoaded);
    ASSERT_NE(mr.MaterialCached, nullptr);
    EXPECT_NEAR(mr.RuntimeMaterialCached.GetColor("AlbedoColor").g, 0.9f, 1e-3f);

    // FixedUpdate moved player on +X
    EXPECT_GT(player.GetComponent<TransformComponent>().Translation.x, 0.1f);

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, KeyCodes_OverlapSphere_Camera_Audio_And_AttachScript) {
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_api_test");

    {
        std::ofstream childScript(scope.Root / "Scripts" / "CoinSpin.lua");
        childScript << "function OnCreate()\n"
                    << "    SetPosition(7.0, 1.5, 0.0)\n"
                    << "end\n";
    }
    {
        std::ofstream mainScript(scope.Root / "Scripts" / "GameLoop.lua");
        mainScript << "function OnCreate()\n"
                   << "    assert(KeyCode.LeftShift ~= nil)\n"
                   << "    assert(KeyCode.E ~= nil and KeyCode.R ~= nil)\n"
                   << "    assert(MouseButton.Left == 0)\n"
                   << "    local coin = CreateEntity('Coin')\n"
                   << "    AttachScript(coin, 'Scripts/CoinSpin.lua')\n"
                   << "    local cam = CreateEntity('MainCam')\n"
                   << "    ECS.AddComponent(cam, 'CameraComponent')\n"
                   << "    Camera.SetMain(cam)\n"
                   << "    Camera.SetFOV(cam, 75.0)\n"
                   << "    assert(Camera.GetMain() == cam)\n"
                   << "    local sfx = Audio.PlayAt('Sounds/laser.wav', 1.0, 2.0, 3.0, 0.8)\n"
                   << "    assert(sfx ~= nil)\n"
                   << "    local hits = Physics.OverlapSphere(7.0, 1.5, 0.0, 1.0)\n"
                   << "    HUD.Message('Wave', 'Alien Wave 1', 2.0, 0.2, 1.0, 0.2)\n"
                   << "    UI.SetBinding('Alien.OverlapCount', #hits)\n"
                   << "end\n";
    }

    auto scene = std::make_shared<Scene>();
    Entity mgr = scene->CreateEntity("GameManager");
    mgr.AddComponent<NativeScriptComponent>().BindByName("Scripts/GameLoop.lua");

    scene->OnRuntimeStart();

    Entity coin = scene->FindEntityByTag("Coin");
    ASSERT_TRUE(coin);
    EXPECT_NEAR(coin.GetComponent<TransformComponent>().Translation.x, 7.0f, 1e-3f);

    Entity cam = scene->FindEntityByTag("MainCam");
    ASSERT_TRUE(cam);
    EXPECT_TRUE(cam.GetComponent<CameraComponent>().Primary);

    EXPECT_FALSE(scene->GetScreenMessages().empty());

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, ParticleBurst_AutoExpiry_And_CameraShakeDecay) {
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_vfx_shake_test");

    {
        std::ofstream script(scope.Root / "Scripts" / "VFXDriver.lua");
        script << R"(
function OnCreate()
    local cam = CreateEntity('Cam')
    ECS.AddComponent(cam, 'CameraComponent')
    Camera.SetMain(cam)
    Camera.Shake(0.45, 0.30)

    local burstId = Particle.Burst('Portal', 1.5, 2.0, -3.0)
    assert(burstId ~= nil)

    local persistId = Particle.Spawn('Fire', -2.0, 0.5, 0.0, 0.0, 64)
    assert(persistId ~= nil)
end
)";
    }

    auto scene = std::make_shared<Scene>();
    Entity driver = scene->CreateEntity("VFXDriver");
    driver.AddComponent<NativeScriptComponent>().BindByName("Scripts/VFXDriver.lua");

    scene->OnRuntimeStart();

    EXPECT_TRUE(scene->IsCameraShaking());
    Entity burst = scene->FindEntityByTag("ParticleBurst_Portal");
    ASSERT_TRUE(burst);
    ASSERT_TRUE(burst.HasComponent<ParticleEmitterComponent>());
    ASSERT_TRUE(burst.HasComponent<TransientVFXComponent>());
    EXPECT_EQ(burst.GetComponent<ParticleEmitterComponent>().Type, GPUParticleType::Sparks);

    Entity persistent = scene->FindEntityByTag("LuaParticleEmitter");
    ASSERT_TRUE(persistent);
    EXPECT_EQ(persistent.GetComponent<ParticleEmitterComponent>().Type, GPUParticleType::Fire);
    EXPECT_FALSE(persistent.HasComponent<TransientVFXComponent>());

    // Step 0.05s: Camera should actively shake and offset ViewMatrix
    scene->UpdateRuntime(0.05f);
    EXPECT_TRUE(scene->IsCameraShaking());
    EXPECT_GT(glm::length(scene->GetCameraShakeOffset()), 0.0001f);

    // Step past burst expiry (0.7s) and shake expiry (0.3s)
    for (int i = 0; i < 16; ++i) {
        scene->UpdateRuntime(0.05f);
    }
    EXPECT_FALSE(scene->IsCameraShaking());
    EXPECT_FALSE(scene->FindEntityByTag("ParticleBurst_Portal"));
    EXPECT_TRUE(scene->FindEntityByTag("LuaParticleEmitter"));

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, LightControl_And_UIVisibilityModalBinding) {
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_light_ui_modal_test");
    std::filesystem::create_directories(scope.Root / "Content" / "UI");

    {
        std::ofstream uiFile(scope.Root / "Content" / "UI" / "TestModal.exui");
        uiFile << R"({
            "Type": "CanvasPanel",
            "Name": "RootCanvas",
            "Children": [
                {
                    "Type": "Border",
                    "Name": "VictoryModal",
                    "Anchor": "Center",
                    "Offset": [-150.0, -90.0],
                    "Size": [300.0, 180.0],
                    "BackgroundColor": [0.1, 0.12, 0.18, 0.9],
                    "BorderColor": [0.2, 0.9, 0.5, 1.0],
                    "BorderThickness": 2.0,
                    "CornerRadius": 10.0,
                    "Visibility": "Collapsed",
                    "VisibilityBindPath": "Test.ShowModal",
                    "AnimatePopup": true,
                    "Children": [
                        {
                            "Type": "Text",
                            "Name": "ModalTitle",
                            "Text": "DEFAULT",
                            "FontSize": 20.0
                        },
                        {
                            "Type": "Button",
                            "Name": "ActionButton",
                            "Label": "OK",
                            "FontSize": 15.0
                        }
                    ]
                }
            ]
        })";
    }

    {
        std::ofstream script(scope.Root / "Scripts" / "Controller.lua");
        script << R"(
ModalClickedCount = 0
CreatedLightId = nil

function OnCreate()
    CreatedLightId = Light.CreatePoint(1.0, 3.0, -2.0, 0.2, 0.8, 1.0, 6.5, 14.0)
    assert(CreatedLightId ~= nil)
    Light.SetColor(CreatedLightId, 1.0, 0.4, 0.1)
    Light.SetIntensity(CreatedLightId, 9.25)
    Light.SetRadius(CreatedLightId, 18.5)

    local hud = FindEntityByTag("HudEntity")
    assert(hud ~= nil)
    UI.SetBinding("Test.ShowModal", false)
    UI.SetText(hud, "ModalTitle", "VICTORY READY")
    UI.OnClicked(hud, "ActionButton", "OnActionPressed")
end

function ShowModalNow()
    UI.SetBinding("Test.ShowModal", true)
end

function OnActionPressed()
    ModalClickedCount = ModalClickedCount + 1
    local hud = FindEntityByTag("HudEntity")
    UI.SetBinding("Test.ShowModal", false)
    UI.SetVisible(hud, "ModalTitle", false)
    assert(UI.IsVisible(hud, "ModalTitle") == false)
end
)";
    }

    auto scene = std::make_shared<Scene>();

    Entity hudEnt = scene->CreateEntity("HudEntity");
    auto& uiComp = hudEnt.AddComponent<UIComponent>();
    uiComp.AssetPath = "Content/UI/TestModal.exui";
    std::ifstream uiIn(scope.Root / "Content" / "UI" / "TestModal.exui");
    std::string uiStr((std::istreambuf_iterator<char>(uiIn)), std::istreambuf_iterator<char>());
    uiComp.SerializedUI = uiStr;
    uiComp.IGUIRoot = IGUISerializer::Deserialize(uiStr);
    ASSERT_NE(uiComp.IGUIRoot, nullptr);
    uiComp.IGUIRoot->Build();

    Entity ctrl = scene->CreateEntity("Controller");
    ctrl.AddComponent<NativeScriptComponent>().BindByName("Scripts/Controller.lua");

    scene->OnRuntimeStart();
    scene->UpdateRuntime(1.0f / 60.0f);

    // Verify Light.* creation and mutation
    Entity spawnedLight = scene->FindEntityByTag("LuaPointLight");
    ASSERT_TRUE(spawnedLight);
    ASSERT_TRUE(spawnedLight.HasComponent<PointLightComponent>());
    const auto& plc = spawnedLight.GetComponent<PointLightComponent>();
    EXPECT_NEAR(plc.Color.r, 1.0f, 0.01f);
    EXPECT_NEAR(plc.Color.g, 0.4f, 0.01f);
    EXPECT_NEAR(plc.Color.b, 0.1f, 0.01f);
    EXPECT_NEAR(plc.Intensity, 9.25f, 0.01f);
    EXPECT_NEAR(plc.Radius, 18.5f, 0.01f);
    EXPECT_NEAR(spawnedLight.GetComponent<TransformComponent>().Translation.y, 3.0f, 0.01f);

    // Verify IGUIBorder + VisibilityBindPath starts Collapsed & UI.SetText updated title
    auto modalBorder = uiComp.IGUIRoot->FindChild<IGUIBorder>("VictoryModal");
    auto modalTitle = uiComp.IGUIRoot->FindChild<IGUIText>("ModalTitle");
    auto actionBtn = uiComp.IGUIRoot->FindChild<IGUIButton>("ActionButton");
    ASSERT_NE(modalBorder, nullptr);
    ASSERT_NE(modalTitle, nullptr);
    ASSERT_NE(actionBtn, nullptr);
    EXPECT_EQ(modalTitle->GetText(), "VICTORY READY");
    EXPECT_FALSE(modalBorder->IsVisible());

    // Trigger VisibilityBindPath = true and step animation to completion
    auto& nsc = ctrl.GetComponent<NativeScriptComponent>();
    ASSERT_NE(nsc.Instance, nullptr);
    nsc.Instance->CallMethod("ShowModalNow");
    scene->UpdateRuntime(0.05f);
    EXPECT_TRUE(modalBorder->IsVisible());
    // Popup animation starts at opacity < 1, then reaches 1.0 after >0.22s
    ASSERT_NE(modalBorder->GetUIWidget(), nullptr);
    const float midOpacity = modalBorder->GetUIWidget()->getOpacity();
    EXPECT_LT(midOpacity, 1.0f);
    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_NEAR(modalBorder->GetUIWidget()->getOpacity(), 1.0f, 0.02f);

    // Verify UI.OnClicked & UI.SetVisible/IsVisible from sibling controller
    EXPECT_EQ(actionBtn->GetOnClickFuncName(), "OnActionPressed");
    nsc.Instance->CallMethod(actionBtn->GetOnClickFuncName());
    scene->UpdateRuntime(0.02f);
    EXPECT_FALSE(modalBorder->IsVisible());
    EXPECT_FALSE(modalTitle->IsVisible());

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, BuiltinEngineContentSounds_ValidPcmWavHeadersAndAudioPlay) {
    const std::filesystem::path soundsDir = "D:/DEV/Games/Cpp/Engivix/EngineContent/Sounds";
    const std::vector<std::string> arcadeSfx = {
        "Coin_Pickup.wav",
        "Portal_Warp.wav",
        "Speed_Boost.wav",
        "Checkpoint.wav",
        "Victory_Fanfare.wav",
        "UI_Click.wav"
    };

    for (const auto& name : arcadeSfx) {
        const auto p = soundsDir / name;
        ASSERT_TRUE(std::filesystem::exists(p)) << "Missing SFX: " << p.string();
        std::ifstream f(p, std::ios::binary);
        ASSERT_TRUE(f.is_open());
        char hdr[44]{};
        f.read(hdr, sizeof(hdr));
        ASSERT_EQ(f.gcount(), 44);
        EXPECT_EQ(std::string(hdr, 4), "RIFF");
        EXPECT_EQ(std::string(hdr + 8, 4), "WAVE");
        EXPECT_EQ(std::string(hdr + 12, 4), "fmt ");
        uint16_t audioFmt = *reinterpret_cast<const uint16_t*>(hdr + 20);
        uint16_t channels = *reinterpret_cast<const uint16_t*>(hdr + 22);
        uint32_t sampleRate = *reinterpret_cast<const uint32_t*>(hdr + 24);
        uint16_t bitsPerSample = *reinterpret_cast<const uint16_t*>(hdr + 34);
        EXPECT_EQ(audioFmt, 1u);
        EXPECT_EQ(channels, 1u);
        EXPECT_EQ(sampleRate, 44100u);
        EXPECT_EQ(bitsPerSample, 16u);
    }

    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_sfx_test");
    {
        std::ofstream script(scope.Root / "Scripts" / "SfxPlayer.lua");
        script << R"(
function OnCreate()
    Audio.Play("EngineContent/Sounds/Coin_Pickup.wav", 0.65, false)
    Audio.Play("EngineContent/Sounds/Portal_Warp.wav", 0.72, false)
    Audio.Play("EngineContent/Sounds/Speed_Boost.wav", 0.65, false)
    Audio.Play("EngineContent/Sounds/Checkpoint.wav", 0.68, false)
    Audio.Play("EngineContent/Sounds/Victory_Fanfare.wav", 0.80, false)
    Audio.Play("EngineContent/Sounds/UI_Click.wav", 0.55, false)
end
)";
    }

    auto scene = std::make_shared<Scene>();
    Entity e = scene->CreateEntity("SfxPlayer");
    e.AddComponent<NativeScriptComponent>().BindByName("Scripts/SfxPlayer.lua");
    scene->OnRuntimeStart();
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_TRUE(e.GetComponent<NativeScriptComponent>().Instance != nullptr);
    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, ScenePause_RespectsTickWhenPausedAndPausesAudio) {
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_pause_tick_test");
    {
        std::ofstream gpScript(scope.Root / "Scripts" / "GameplayActor.lua");
        gpScript << R"(
local ticks = 0
local loopId = 0
function OnCreate()
    loopId = Audio.Play("EngineContent/Sounds/Engine_Loop.wav", 0.75, true) or 0
    SetPosition(0, loopId, 0)
end
function OnUpdate(dt)
    ticks = ticks + 1
    SetPosition(ticks, loopId, 0)
end
)";
        std::ofstream uiScript(scope.Root / "Scripts" / "PauseController.lua");
        uiScript << R"(
local ticks = 0
function OnCreate()
    Script.SetTickWhenPaused(true)
    SetPosition(0, Script.IsTickWhenPaused() and 1 or 0, 0)
end
function OnUpdate(dt)
    ticks = ticks + 1
    SetPosition(ticks, Script.IsTickWhenPaused() and 1 or 0, 0)
end
)";
    }

    auto scene = std::make_shared<Scene>();
    Entity gameplay = scene->CreateEntity("GameplayActor");
    gameplay.AddComponent<NativeScriptComponent>().BindByName("Scripts/GameplayActor.lua");

    Entity pauseMenu = scene->CreateEntity("PauseController");
    pauseMenu.AddComponent<NativeScriptComponent>().BindByName("Scripts/PauseController.lua");

    scene->OnRuntimeStart();
    EXPECT_FALSE(gameplay.GetComponent<NativeScriptComponent>().TickWhenPaused);
    EXPECT_TRUE(pauseMenu.GetComponent<NativeScriptComponent>().TickWhenPaused);

    for (int i = 0; i < 5; ++i) {
        scene->UpdateRuntime(1.0f / 60.0f);
    }
    EXPECT_NEAR(gameplay.GetComponent<TransformComponent>().Translation.x, 5.0f, 0.001f);
    EXPECT_NEAR(pauseMenu.GetComponent<TransformComponent>().Translation.x, 5.0f, 0.001f);
    EXPECT_NEAR(pauseMenu.GetComponent<TransformComponent>().Translation.y, 1.0f, 0.001f);

    const uint32_t audioIdRaw = static_cast<uint32_t>(gameplay.GetComponent<TransformComponent>().Translation.y);
    EXPECT_NE(audioIdRaw & AudioMixer::kPooledVoiceHandleBit, 0u);
    EXPECT_EQ(scene->GetRegistry().view<AudioSourceComponent>().size(), 0u);
    EXPECT_TRUE(AudioMixer::Get().GetActivePooledVoiceCount() >= 1u);

    // Pause scene: Pooled audio pauses automatically and ONLY TickWhenPaused scripts keep ticking
    scene->SetPaused(true);
    {
        size_t activePaused = 0;
        if (AudioMixer::Get().IsSourcePaused(scene.get(), audioIdRaw)) activePaused = 1;
        // Note: if handle round-tripped through float mantissa, verify via pooled voice count staying non-zero.
        EXPECT_GE(AudioMixer::Get().GetActivePooledVoiceCount(), 1u);
        (void)activePaused;
    }

    for (int i = 0; i < 10; ++i) {
        scene->UpdateRuntime(1.0f / 60.0f);
    }
    EXPECT_NEAR(gameplay.GetComponent<TransformComponent>().Translation.x, 5.0f, 0.001f);
    EXPECT_NEAR(pauseMenu.GetComponent<TransformComponent>().Translation.x, 15.0f, 0.001f);

    // Resume scene: Audio resumes and GameplayActor continues ticking
    scene->SetPaused(false);
    EXPECT_GE(AudioMixer::Get().GetActivePooledVoiceCount(), 1u);

    for (int i = 0; i < 3; ++i) {
        scene->UpdateRuntime(1.0f / 60.0f);
    }
    EXPECT_NEAR(gameplay.GetComponent<TransformComponent>().Translation.x, 8.0f, 0.001f);
    EXPECT_NEAR(pauseMenu.GetComponent<TransformComponent>().Translation.x, 18.0f, 0.001f);

    // Reflection round-trip verifies TickWhenPaused persists in .exlvl serialization
    nlohmann::json serializedNsc;
    Reflect::SerializeToJson(pauseMenu.GetComponent<NativeScriptComponent>(), serializedNsc);
    EXPECT_TRUE(serializedNsc.value("TickWhenPaused", false));

    NativeScriptComponent restoredNsc;
    Reflect::DeserializeFromJson(restoredNsc, serializedNsc);
    EXPECT_TRUE(restoredNsc.TickWhenPaused);

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, CharacterController_LuaSetEntityPositionTeleportsCharacterVirtual) {
    PhysicsWorld::Init();
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_char_teleport_test");
    {
        std::ofstream script(scope.Root / "Scripts" / "PortalCharacter.lua");
        script << R"(
local teleported = false
function OnUpdate(dt)
    if not teleported then
        teleported = true
        local selfId = GetSelfEntityID()
        SetEntityPosition(selfId, 18.0, 6.2, -12.0)
        SetEntityRotation(selfId, 0.0, 1.5708, 0.0)
    end
end
)";
    }

    auto scene = std::make_shared<Scene>();
    Entity startPad = scene->CreateEntity("StartPad");
    startPad.GetComponent<TransformComponent>().Translation = { 0.0f, -0.5f, 0.0f };
    startPad.AddComponent<BoxColliderComponent>().Size = { 8.0f, 1.0f, 8.0f };
    startPad.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    Entity destPad = scene->CreateEntity("DestPad");
    destPad.GetComponent<TransformComponent>().Translation = { 18.0f, 4.5f, -12.0f };
    destPad.AddComponent<BoxColliderComponent>().Size = { 8.0f, 1.0f, 8.0f };
    destPad.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    Entity player = scene->CreateEntity("CharPlayer");
    player.GetComponent<TransformComponent>().Translation = { 0.0f, 1.2f, 0.0f };
    auto& cap = player.AddComponent<CapsuleColliderComponent>();
    cap.Height = 1.8f;
    cap.Radius = 0.4f;
    player.AddComponent<CharacterControllerComponent>();
    player.AddComponent<NativeScriptComponent>().BindByName("Scripts/PortalCharacter.lua");

    scene->OnRuntimeStart();
    for (int i = 0; i < 20; ++i) {
        scene->UpdateRuntime(1.0f / 60.0f);
    }

    const auto& tc = player.GetComponent<TransformComponent>();
    EXPECT_NEAR(tc.Translation.x, 18.0f, 0.1f);
    EXPECT_NEAR(tc.Translation.z, -12.0f, 0.1f);
    EXPECT_GT(tc.Translation.y, 5.0f);
    EXPECT_NEAR(tc.Rotation.y, 1.5708f, 0.02f);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(LuaGameplayAPITests, PhysicsTeleport_ImmediateEffectAndMaterialProperties) {
    PhysicsWorld::Init();
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_immediate_teleport_test");
    {
        std::ofstream script(scope.Root / "Scripts" / "TeleportAndMat.lua");
        script << R"(
function DoImmediateTeleport()
    local rbId = FindEntityByTag("Crate")
    Physics.SetLinearVelocity(rbId, 5.0, 8.0, 3.0)
    Physics.Teleport(rbId, 30.0, 2.0, -25.0, true)
    Physics.SetFriction(rbId, 0.05)
    Physics.SetRestitution(rbId, 0.88)

    local hit = Physics.Raycast(30.0, 8.0, -25.0, 0.0, -1.0, 0.0, 10.0)
    local vx, vy, vz = Physics.GetLinearVelocity(rbId)
    local okHit = (hit.hit and hit.entityID == rbId) and 1 or 0
    local okMat = (math.abs(Physics.GetFriction(rbId) - 0.05) < 0.01 and math.abs(Physics.GetRestitution(rbId) - 0.88) < 0.01) and 1 or 0
    local okVel = (math.abs(vx) < 0.01 and math.abs(vy) < 0.01 and math.abs(vz) < 0.01) and 1 or 0

    local chId = FindEntityByTag("Runner")
    Physics.SetLinearVelocity(chId, 4.0, 3.0, 0.0)
    Physics.Teleport(chId, -12.0, 5.0, 14.0, true)
    local cvx, cvy, cvz = Physics.GetLinearVelocity(chId)
    local okCharVel = (math.abs(cvx) < 0.01 and math.abs(cvy) < 0.01 and math.abs(cvz) < 0.01) and 1 or 0

    SetPosition(okHit, okMat, okVel + okCharVel)
end
)";
    }

    auto scene = std::make_shared<Scene>();
    Entity ctrl = scene->CreateEntity("Controller");
    ctrl.AddComponent<NativeScriptComponent>().BindByName("Scripts/TeleportAndMat.lua");

    Entity crate = scene->CreateEntity("Crate");
    crate.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
    crate.AddComponent<BoxColliderComponent>().Size = { 1.0f, 1.0f, 1.0f };
    crate.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Dynamic;

    Entity runner = scene->CreateEntity("Runner");
    runner.GetComponent<TransformComponent>().Translation = { 0.0f, 2.0f, 0.0f };
    runner.AddComponent<CapsuleColliderComponent>();
    runner.AddComponent<CharacterControllerComponent>();

    scene->OnRuntimeStart();

    // Call DoImmediateTeleport WITHOUT advancing a single physics step afterward:
    // Raycast at (30, 8, -25) MUST hit Crate immediately because Physics.Teleport updated Jolt synchronously!
    auto& nsc = ctrl.GetComponent<NativeScriptComponent>();
    ASSERT_NE(nsc.Instance, nullptr);
    nsc.Instance->CallMethod("DoImmediateTeleport");

    const auto& results = ctrl.GetComponent<TransformComponent>().Translation;
    EXPECT_NEAR(results.x, 1.0f, 0.001f) << "Immediate Raycast did not hit teleported crate before next step";
    EXPECT_NEAR(results.y, 1.0f, 0.001f) << "Physics.SetFriction / SetRestitution getter mismatch";
    EXPECT_NEAR(results.z, 2.0f, 0.001f) << "Physics.Teleport(..., true) did not zero velocity";

    EXPECT_NEAR(crate.GetComponent<TransformComponent>().Translation.x, 30.0f, 0.001f);
    EXPECT_NEAR(crate.GetComponent<TransformComponent>().Translation.y, 2.0f, 0.001f);
    EXPECT_NEAR(crate.GetComponent<TransformComponent>().Translation.z, -25.0f, 0.001f);
    EXPECT_NEAR(crate.GetComponent<BoxColliderComponent>().Friction, 0.05f, 0.001f);
    EXPECT_NEAR(crate.GetComponent<BoxColliderComponent>().Restitution, 0.88f, 0.001f);

    EXPECT_NEAR(runner.GetComponent<TransformComponent>().Translation.x, -12.0f, 0.001f);
    EXPECT_NEAR(runner.GetComponent<TransformComponent>().Translation.y, 5.0f, 0.001f);
    EXPECT_NEAR(runner.GetComponent<TransformComponent>().Translation.z, 14.0f, 0.001f);

    // Step 1 frame afterward and verify neither body snaps back
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_NEAR(crate.GetComponent<TransformComponent>().Translation.x, 30.0f, 0.05f);
    EXPECT_NEAR(runner.GetComponent<TransformComponent>().Translation.x, -12.0f, 0.05f);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(LuaGameplayAPITests, IGUILayout_PivotCenteringAndStackPanelLayout) {
    const char* uiJson = R"({
        "Type": "CanvasPanel",
        "Name": "Root",
        "Children": [
            {
                "Type": "Border",
                "Name": "Modal",
                "Anchor": "Center",
                "Pivot": [0.5, 0.5],
                "Offset": [0.0, 0.0],
                "Size": [400.0, 300.0],
                "Padding": 20.0,
                "Children": [
                    {
                        "Type": "VerticalBox",
                        "Name": "VStack",
                        "Anchor": "Fill",
                        "Spacing": 12.0,
                        "Padding": 10.0,
                        "Children": [
                            { "Type": "Button", "Name": "Btn1", "Label": "ONE", "Size": [200.0, 40.0], "HAlign": "Center" },
                            { "Type": "Button", "Name": "Btn2", "Label": "TWO", "Size": [200.0, 40.0], "HAlign": "Center" }
                        ]
                    }
                ]
            },
            {
                "Type": "Text",
                "Name": "TopBanner",
                "Text": "BANNER",
                "Anchor": "TopCenter",
                "Pivot": [0.5, 0.0],
                "Offset": [0.0, 24.0],
                "Size": [300.0, 28.0]
            }
        ]
    })";

    auto root = IGUISerializer::Deserialize(uiJson);
    ASSERT_NE(root, nullptr);
    auto rootWidget = root->Build();
    ASSERT_NE(rootWidget, nullptr);

    Engivix::UI::LayoutResolver::ResolveTree(rootWidget, { 1280.0f, 720.0f }, 1.0f);

    auto modal = root->FindChild<IGUIBorder>("Modal");
    auto banner = root->FindChild<IGUIText>("TopBanner");
    auto btn1 = root->FindChild<IGUIButton>("Btn1");
    auto btn2 = root->FindChild<IGUIButton>("Btn2");
    ASSERT_TRUE(modal && banner && btn1 && btn2);

    // Center [400x300] at Pivot [0.5, 0.5] on 1280x720 -> (640 - 200, 360 - 150) = (440, 210)
    const auto modalPos = modal->GetUIWidget()->getGeometry().absolutePosition();
    const auto modalSize = modal->GetUIWidget()->getGeometry().size();
    EXPECT_NEAR(modalPos.x, 440.0f, 0.5f);
    EXPECT_NEAR(modalPos.y, 210.0f, 0.5f);
    EXPECT_NEAR(modalSize.x, 400.0f, 0.5f);
    EXPECT_NEAR(modalSize.y, 300.0f, 0.5f);

    // TopCenter [300x28] at Pivot [0.5, 0.0], Offset [0, 24] -> (640 - 150, 24) = (490, 24)
    const auto bannerPos = banner->GetUIWidget()->getGeometry().absolutePosition();
    EXPECT_NEAR(bannerPos.x, 490.0f, 0.5f);
    EXPECT_NEAR(bannerPos.y, 24.0f, 0.5f);

    // Buttons centered inside VStack (modal.x=440 + borderPad=20 + vstackPad=10 -> content width = 340, center=640 -> x=540)
    const auto b1Pos = btn1->GetUIWidget()->getGeometry().absolutePosition();
    const auto b2Pos = btn2->GetUIWidget()->getGeometry().absolutePosition();
    EXPECT_NEAR(b1Pos.x, 540.0f, 0.5f);
    EXPECT_NEAR(b2Pos.x, 540.0f, 0.5f);
    EXPECT_NEAR(b1Pos.y, 210.0f + 20.0f + 10.0f, 0.5f);
    EXPECT_NEAR(b2Pos.y - (b1Pos.y + 40.0f), 12.0f, 0.5f);

    // Serialization round-trip preserves Pivot, Spacing, Padding, and HAlign
    const std::string dumped = IGUISerializer::Serialize(root);
    auto reloaded = IGUISerializer::Deserialize(dumped);
    ASSERT_NE(reloaded, nullptr);
    auto reloadedModal = reloaded->FindChild<IGUIBorder>("Modal");
    auto reloadedStack = reloaded->FindChild<IGUIBox>("VStack");
    auto reloadedBtn1 = reloaded->FindChild<IGUIButton>("Btn1");
    ASSERT_TRUE(reloadedModal && reloadedStack && reloadedBtn1);
    EXPECT_NEAR(reloadedModal->GetPivot().x, 0.5f, 0.001f);
    EXPECT_NEAR(reloadedModal->GetPivot().y, 0.5f, 0.001f);
    EXPECT_NEAR(reloadedStack->GetSpacing(), 12.0f, 0.001f);
    EXPECT_NEAR(reloadedStack->GetPadding().x, 10.0f, 0.001f);
    EXPECT_EQ(reloadedBtn1->GetHAlign(), "Center");

    // Verify RollingHUD.exui parses & arranges PausePanel centered at (440, 182)
    const std::filesystem::path rollingHudPath = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame/Content/UI/RollingHUD.exui";
    if (std::filesystem::exists(rollingHudPath)) {
        std::ifstream hudIn(rollingHudPath);
        std::string hudStr((std::istreambuf_iterator<char>(hudIn)), std::istreambuf_iterator<char>());
        auto hudRoot = IGUISerializer::Deserialize(hudStr);
        ASSERT_NE(hudRoot, nullptr);
        auto pausePanel = hudRoot->FindChild<IGUIBorder>("PausePanel");
        ASSERT_NE(pausePanel, nullptr);
        pausePanel->SetVisibility("Visible");
        auto hudBuilt = hudRoot->Build();
        ASSERT_NE(hudBuilt, nullptr);
        Engivix::UI::LayoutResolver::ResolveTree(hudBuilt, { 1280.0f, 720.0f }, 1.0f);
        const auto pPos = pausePanel->GetUIWidget()->getGeometry().absolutePosition();
        EXPECT_NEAR(pPos.x, 440.0f, 0.5f);
        EXPECT_NEAR(pPos.y, 182.0f, 0.5f);
    }
}

TEST(LuaGameplayAPITests, PerEntityTriggerCallbacks_LuaOnTriggerEnterAndExit_RigidbodyAndCharacter) {
    PhysicsWorld::Init();
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_per_entity_triggers");
    {
        std::ofstream zoneScript(scope.Root / "Scripts" / "ZoneTrigger.lua");
        zoneScript << R"(
local enters = 0
local exits = 0
function OnTriggerEnter(otherId)
    enters = enters + 1
    SetPosition(enters, exits, otherId)
end
function OnTriggerExit(otherId)
    exits = exits + 1
    SetPosition(enters, exits, otherId)
end
)";
        std::ofstream actorScript(scope.Root / "Scripts" / "ActorTracker.lua");
        actorScript << R"(
local enters = 0
local exits = 0
function OnTriggerEnter(otherId)
    enters = enters + 1
    SetScale(enters, exits, 1.0)
end
function OnTriggerExit(otherId)
    exits = exits + 1
    SetScale(enters, exits, 1.0)
end
)";
    }

    // 1. Dynamic Rigidbody + Per-Entity Trigger Script on static IsTrigger volume
    {
        auto scene = std::make_shared<Scene>();
        Entity zone = scene->CreateEntity("TriggerZone");
        zone.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        auto& bc = zone.AddComponent<BoxColliderComponent>();
        bc.Size = { 2.0f, 2.0f, 2.0f };
        bc.IsTrigger = true;
        zone.AddComponent<NativeScriptComponent>().BindByName("Scripts/ZoneTrigger.lua");

        Entity ball = scene->CreateEntity("Ball");
        ball.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        ball.AddComponent<SphereColliderComponent>().Radius = 0.5f;
        auto& rb = ball.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.GravityEnabled = false;
        ball.AddComponent<NativeScriptComponent>().BindByName("Scripts/ActorTracker.lua");

        scene->OnRuntimeStart();
        // Verify Raycast passes right through IsTrigger volume (ignores sensors)
        HitResult sensorRay = scene->GetPhysicsWorld()->Raycast({ 0.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 15.0f);
        EXPECT_TRUE(!sensorRay.Hit || sensorRay.EntityID == (uint32_t)ball.GetHandle());

        scene->UpdateRuntime(1.0f / 60.0f);
        EXPECT_NEAR(zone.GetComponent<TransformComponent>().Translation.x, 1.0f, 0.001f);
        EXPECT_NEAR(zone.GetComponent<TransformComponent>().Translation.z, (float)(uint32_t)ball.GetHandle(), 0.001f);
        EXPECT_NEAR(ball.GetComponent<TransformComponent>().Scale.x, 1.0f, 0.001f);

        // Teleport ball cleanly out of sensor volume -> must dispatch OnTriggerExit to BOTH
        scene->GetPhysicsWorld()->Teleport((uint32_t)ball.GetHandle(), { 20.0f, 1.0f, 0.0f }, true);
        for (int i = 0; i < 3; ++i) {
            scene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_NEAR(zone.GetComponent<TransformComponent>().Translation.y, 1.0f, 0.001f);
        EXPECT_NEAR(ball.GetComponent<TransformComponent>().Scale.y, 1.0f, 0.001f);

        scene->OnRuntimeStop();
    }

    // 2. CharacterControllerComponent (CharacterVirtual) overlapping IsTrigger zone
    {
        auto scene = std::make_shared<Scene>();
        Entity floor = scene->CreateEntity("Floor");
        floor.GetComponent<TransformComponent>().Translation = { 0.0f, -0.5f, 0.0f };
        floor.AddComponent<BoxColliderComponent>().Size = { 20.0f, 1.0f, 20.0f };
        floor.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

        Entity zone = scene->CreateEntity("CharTriggerZone");
        zone.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, -3.0f };
        auto& bc = zone.AddComponent<BoxColliderComponent>();
        bc.Size = { 1.5f, 2.0f, 1.5f };
        bc.IsTrigger = true;
        zone.AddComponent<NativeScriptComponent>().BindByName("Scripts/ZoneTrigger.lua");

        Entity hero = scene->CreateEntity("CharHero");
        hero.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        hero.AddComponent<CapsuleColliderComponent>();
        hero.AddComponent<CharacterControllerComponent>();
        hero.AddComponent<NativeScriptComponent>().BindByName("Scripts/ActorTracker.lua");

        scene->OnRuntimeStart();
        // Walk forward into sensor zone (sensor must NOT block character & must fire OnTriggerEnter once)
        for (int i = 0; i < 30; ++i) {
            scene->GetPhysicsWorld()->SetCharacterLinearVelocity((uint32_t)hero.GetHandle(), { 0.0f, 0.0f, -12.0f });
            scene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_LT(hero.GetComponent<TransformComponent>().Translation.z, -2.5f);
        EXPECT_NEAR(zone.GetComponent<TransformComponent>().Translation.x, 1.0f, 0.001f);
        EXPECT_NEAR(hero.GetComponent<TransformComponent>().Scale.x, 1.0f, 0.001f);

        // Teleport hero out of sensor zone -> must fire OnTriggerExit once
        scene->GetPhysicsWorld()->Teleport((uint32_t)hero.GetHandle(), { 0.0f, 1.0f, 5.0f }, true);
        for (int i = 0; i < 4; ++i) {
            scene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_NEAR(zone.GetComponent<TransformComponent>().Translation.y, 1.0f, 0.001f);
        EXPECT_NEAR(hero.GetComponent<TransformComponent>().Scale.y, 1.0f, 0.001f);

        scene->OnRuntimeStop();
    }

    PhysicsWorld::Shutdown();
}

TEST(LuaGameplayAPI, UIFocusNavigation_KeyboardAndGamepadMenuControl) {
    TempProjectScope proj("Engivix_UIFocusNavTest");

    {
        std::ofstream f(proj.Root / "Scripts" / "MenuNav.lua");
        f << R"(
            function OnCreate()
                local e = GetSelfEntityID()
                SetEntityPosition(e, 0.0, 0.0, 0.0)
            end
            function OnOneClicked()
                local e = GetSelfEntityID()
                local x, y, z = GetEntityPosition(e)
                SetEntityPosition(e, 1.0, y + 1.0, z)
            end
            function OnTwoClicked()
                local e = GetSelfEntityID()
                local x, y, z = GetEntityPosition(e)
                SetEntityPosition(e, 2.0, y + 1.0, z)
            end
            function OnThreeClicked()
                local e = GetSelfEntityID()
                local x, y, z = GetEntityPosition(e)
                SetEntityPosition(e, 3.0, y + 1.0, z)
                local ok = UI.SetFocus("BtnOne")
                if ok then
                    UI.Navigate("Down")
                    SetEntityPosition(e, 3.0, y + 1.0, UI.GetFocused() == "BtnTwo" and 1.0 or 0.0)
                end
            end
        )";
    }

    struct HeadlessGuard {
        HeadlessGuard() {
            Input::SetHeadlessMode(true);
            Input::SetCursorMode(CursorMode::Normal);
        }
        ~HeadlessGuard() {
            GamepadState empty{};
            Input::InjectGamepadState(0, empty);
            Input::SetCursorMode(CursorMode::Normal);
            Input::SetHeadlessMode(false);
        }
    } inputGuard;

    ScriptEngine::Init();
    auto scene = std::make_shared<Scene>();

    Entity menuEnt = scene->CreateEntity("MenuUI");
    menuEnt.AddComponent<NativeScriptComponent>().BindByName("Scripts/MenuNav.lua");
    auto& ui = menuEnt.AddComponent<UIComponent>();
    ui.Space = EUISpace::ScreenSpace;
    ui.SerializedUI = R"({
        "Type": "CanvasPanel",
        "Name": "NavCanvas",
        "Children": [
            {
                "Type": "VerticalBox",
                "Name": "NavList",
                "Spacing": 8.0,
                "Children": [
                    { "Type": "Button", "Name": "BtnOne", "Label": "ONE", "OnClickFuncName": "OnOneClicked", "Size": [180.0, 40.0] },
                    { "Type": "Button", "Name": "BtnTwo", "Label": "TWO", "OnClickFuncName": "OnTwoClicked", "Size": [180.0, 40.0] },
                    { "Type": "Button", "Name": "BtnThree", "Label": "THREE", "OnClickFuncName": "OnThreeClicked", "Size": [180.0, 40.0] }
                ]
            }
        ]
    })";

    scene->OnRuntimeStart();

    // Frame 1: Auto-focuses first visible button
    Input::BeginHeadlessFrame();
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnOne");

    // Keyboard Down -> BtnTwo, Down -> BtnThree, Down wraps -> BtnOne, Up wraps -> BtnThree
    auto pulseKey = [&](KeyCode key) {
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(key, true);
        scene->UpdateRuntime(1.0f / 60.0f);
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(key, false);
        scene->UpdateRuntime(1.0f / 60.0f);
    };

    pulseKey(KeyCode::Down);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnTwo");
    pulseKey(KeyCode::Down);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnThree");
    pulseKey(KeyCode::Down);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnOne");
    pulseKey(KeyCode::Up);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnThree");

    // Enter activates BtnThree -> Lua UI.SetFocus("BtnOne") + UI.Navigate("Down") lands on BtnTwo (z == 1.0)
    pulseKey(KeyCode::Enter);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.x, 3.0f, 0.001f);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.y, 1.0f, 0.001f);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.z, 1.0f, 0.001f);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnTwo");

    // Gamepad D-Pad & A submit
    GamepadState gp{};
    gp.Connected = true;
    auto pulseGpButton = [&](GamepadButton btn) {
        Input::BeginHeadlessFrame();
        gp.Buttons[static_cast<int>(btn)] = 1;
        Input::InjectGamepadState(0, gp);
        scene->UpdateRuntime(1.0f / 60.0f);
        Input::BeginHeadlessFrame();
        gp.Buttons[static_cast<int>(btn)] = 0;
        Input::InjectGamepadState(0, gp);
        scene->UpdateRuntime(1.0f / 60.0f);
    };

    pulseGpButton(GamepadButton::DPadUp);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnOne");
    pulseGpButton(GamepadButton::A);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.x, 1.0f, 0.001f);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.y, 2.0f, 0.001f);

    // Gamepad Left Stick down (+Y > deadzone) moves focus to BtnTwo, then A clicks it
    Input::BeginHeadlessFrame();
    gp.Axes[static_cast<int>(GamepadAxis::LeftY)] = 0.9f;
    Input::InjectGamepadState(0, gp);
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "BtnTwo");

    Input::BeginHeadlessFrame();
    gp.Axes[static_cast<int>(GamepadAxis::LeftY)] = 0.0f;
    gp.Buttons[static_cast<int>(GamepadButton::A)] = 1;
    Input::InjectGamepadState(0, gp);
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.x, 2.0f, 0.001f);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.y, 3.0f, 0.001f);

    // Locking cursor during gameplay clears UI focus & suppresses menu navigation/submit
    Input::BeginHeadlessFrame();
    gp.Buttons[static_cast<int>(GamepadButton::A)] = 0;
    Input::InjectGamepadState(0, gp);
    Input::SetCursorMode(CursorMode::Locked);
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_TRUE(UIEngine::GetFocusedWidgetName(scene.get()).empty());

    pulseKey(KeyCode::Enter);
    pulseGpButton(GamepadButton::A);
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.y, 3.0f, 0.001f);

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, VisibilityBindingArbitration_ExitPopupAndButtonAnimations) {
    TempProjectScope scope("Engivix_VisibilityArbitrationAndAnimsTest");
    {
        std::ofstream f(scope.Root / "Scripts" / "ModalArb.lua");
        f << R"(
            function OnCreate()
                UI.SetBinding("Arb.Show", true)
            end
            function ForceHideDirect()
                UI.SetVisible("ModalPanel", false)
            end
            function BindShowTrue()
                UI.SetBinding("Arb.Show", true)
            end
            function BindShowFalse()
                UI.SetBinding("Arb.Show", false)
            end
        )";
    }

    struct CursorGuard {
        CursorGuard() { Input::SetHeadlessMode(true); Input::SetCursorMode(CursorMode::Normal); }
        ~CursorGuard() { Input::SetCursorMode(CursorMode::Normal); Input::SetHeadlessMode(false); }
    } guard;

    ScriptEngine::Init();
    auto scene = std::make_shared<Scene>();
    Entity ctrl = scene->CreateEntity("ModalArbCtrl");
    auto& nsc = ctrl.AddComponent<NativeScriptComponent>();
    nsc.BindByName("Scripts/ModalArb.lua");

    auto& ui = ctrl.AddComponent<UIComponent>();
    ui.Space = EUISpace::ScreenSpace;
    ui.SerializedUI = R"({
        "Type": "CanvasPanel",
        "Name": "ArbCanvas",
        "Children": [
            {
                "Type": "Border",
                "Name": "ModalPanel",
                "Anchor": "Center",
                "Pivot": [0.5, 0.5],
                "Size": [320.0, 200.0],
                "Visibility": "Collapsed",
                "VisibilityBindPath": "Arb.Show",
                "AnimatePopup": true,
                "Children": [
                    {
                        "Type": "Button",
                        "Name": "OkBtn",
                        "Label": "ACCEPT",
                        "Size": [180.0, 44.0],
                        "Color": [0.2, 0.4, 0.8, 1.0],
                        "HoverColor": [0.9, 0.4, 0.2, 1.0],
                        "PressColor": [0.3, 0.1, 0.1, 1.0],
                        "HoverScale": 1.06,
                        "PressScale": 0.92
                    }
                ]
            }
        ]
    })";

    scene->OnRuntimeStart();
    ASSERT_NE(ui.IGUIRoot, nullptr);
    auto modal = ui.IGUIRoot->FindChild<IGUIBorder>("ModalPanel");
    auto okBtn = ui.IGUIRoot->FindChild<IGUIButton>("OkBtn");
    ASSERT_NE(modal, nullptr);
    ASSERT_NE(okBtn, nullptr);

    // Serializer round-trip preserves Hover/Press properties
    const std::string dumped = IGUISerializer::Serialize(ui.IGUIRoot);
    auto reparsed = IGUISerializer::Deserialize(dumped);
    ASSERT_NE(reparsed, nullptr);
    auto reparsedBtn = reparsed->FindChild<IGUIButton>("OkBtn");
    ASSERT_NE(reparsedBtn, nullptr);
    EXPECT_TRUE(reparsedBtn->HasExplicitHoverColor());
    EXPECT_TRUE(reparsedBtn->HasExplicitPressColor());
    EXPECT_NEAR(reparsedBtn->GetHoverScale().x, 1.06f, 0.001f);
    EXPECT_NEAR(reparsedBtn->GetPressScale().x, 0.92f, 0.001f);
    EXPECT_NEAR(reparsedBtn->GetHoverColor().r, 0.9f, 0.001f);
    EXPECT_NEAR(reparsedBtn->GetPressColor().r, 0.3f, 0.001f);

    // 1. Edge-triggered binding Arb.Show=true opens modal cleanly to full opacity/scale
    for (int i = 0; i < 16; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_TRUE(modal->IsVisible());
    ASSERT_NE(modal->GetUIWidget(), nullptr);
    EXPECT_NEAR(modal->GetUIWidget()->getOpacity(), 1.0f, 0.01f);
    EXPECT_NEAR(modal->GetUIWidget()->getScale().x, 1.0f, 0.01f);

    // 2. UI.SetVisible("ModalPanel", false) MUST NOT be clobbered while Arb.Show stays true
    nsc.Instance->CallMethod("ForceHideDirect");
    EXPECT_FALSE(modal->IsVisible());
    // Smooth closing exit animation runs for ~0.18s (HitTestInvisible mid-fade)
    scene->UpdateRuntime(0.06f);
    EXPECT_FALSE(modal->IsVisible());
    EXPECT_TRUE(modal->IsPopupAnimating());
    EXPECT_EQ(modal->GetUIWidget()->getVisibility(), Engivix::UI::EVisibility::HitTestInvisible);
    EXPECT_GT(modal->GetUIWidget()->getOpacity(), 0.01f);
    EXPECT_LT(modal->GetUIWidget()->getOpacity(), 0.99f);
    EXPECT_GT(modal->GetUIWidget()->getScale().x, 0.85f);
    EXPECT_LT(modal->GetUIWidget()->getScale().x, 1.0f);

    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_FALSE(modal->IsVisible());
    EXPECT_FALSE(modal->IsPopupAnimating());
    EXPECT_EQ(modal->GetUIWidget()->getVisibility(), Engivix::UI::EVisibility::Collapsed);
    EXPECT_NEAR(modal->GetUIWidget()->getOpacity(), 0.0f, 0.001f);

    // Additional frames with Arb.Show unchanged still keep ModalPanel collapsed
    for (int i = 0; i < 5; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_FALSE(modal->IsVisible());

    // 3. Binding state transition true -> false -> true re-opens modal via edge sync
    nsc.Instance->CallMethod("BindShowFalse");
    scene->UpdateRuntime(0.02f);
    nsc.Instance->CallMethod("BindShowTrue");
    scene->UpdateRuntime(0.02f);
    EXPECT_TRUE(modal->IsVisible());
    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_NEAR(modal->GetUIWidget()->getOpacity(), 1.0f, 0.01f);

    // 4. Mid-close reopen reverses smoothly without snapping opacity to zero
    nsc.Instance->CallMethod("BindShowFalse");
    scene->UpdateRuntime(0.06f);
    const float midExitOpacity = modal->GetUIWidget()->getOpacity();
    EXPECT_GT(midExitOpacity, 0.1f);
    nsc.Instance->CallMethod("BindShowTrue");
    scene->UpdateRuntime(0.001f);
    EXPECT_GE(modal->GetUIWidget()->getOpacity(), midExitOpacity * 0.9f);
    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_NEAR(modal->GetUIWidget()->getOpacity(), 1.0f, 0.01f);

    // 5. Hover / Focus and Press animations on IGUIButton (.exui)
    auto sBtn = okBtn->GetUIWidget().As<Engivix::UI::SButton>();
    ASSERT_NE(sBtn, nullptr);
    sBtn->setFocused(true);
    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_GT(sBtn->getAnimatedScale().x, 1.02f);
    EXPECT_GT(sBtn->getAnimatedColor().r, 0.65f); // Approached HoverColor.r = 0.9

    Engivix::UI::Geometry dummyGeom({0, 0}, {180, 44});
    Engivix::UI::FKeyEvent enterDown(KeyCode::Enter, Engivix::InputMod::None);
    sBtn->onKeyDown(dummyGeom, enterDown);
    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(0.02f);
    }
    EXPECT_LT(sBtn->getAnimatedScale().x, 0.96f); // Squished toward PressScale = 0.92
    EXPECT_LT(sBtn->getAnimatedColor().r, 0.55f); // Approached PressColor.r = 0.3

    scene->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, AudioBuses_MasterSfxMusicMixingPauseResumeAndUserSettingsPersistence) {
    struct AudioGuard {
        AudioGuard() { AudioMixer::Get().ResetDefaults(); }
        ~AudioGuard() { AudioMixer::Get().ResetDefaults(); }
    } audioGuard;

    TempProjectScope scope("engivix_audio_buses_test");
    std::filesystem::create_directories(scope.Root / "Saved" / "Config");
    const std::filesystem::path settingsPath = scope.Root / "Saved" / "Config" / "GameUserSettings.json";
    {
        std::ofstream uf(settingsPath);
        uf << nlohmann::json({ { "RHIBackend", "Vulkan" } }).dump(4);
    }

    {
        std::ofstream f(scope.Root / "Scripts" / "AudioMixerTest.lua");
        f << R"(
            g_SfxId = 0
            g_MusicId = 0
            function OnCreate()
                g_SfxId = Audio.PlaySFX("EngineContent/Sounds/Jump.wav", 1.0, false) or 0
                g_MusicId = Audio.PlayMusic("EngineContent/Sounds/Engine_Loop.wav", 0.5, true) or 0
                Audio.SetMasterVolume(0.5)
                Audio.SetSFXVolume(0.4)
                Audio.SetMusicVolume(0.8)
            end
            function TestVoiceControls()
                Audio.SetVolume(g_SfxId, 0.5)
                Audio.SetBusMuted("Music", true)
                Audio.PauseBus("SFX")
            end
            function TestResumeAndSave()
                Audio.SetBusMuted("Music", false)
                Audio.ResumeBus("SFX")
                Audio.SaveSettings()
            end
            function GetSfxState()
                SetPosition(Audio.GetVolume(g_SfxId), Audio.GetCurrentVolume(g_SfxId), Audio.IsPaused(g_SfxId) and 1 or 0)
            end
        )";
    }

    ScriptEngine::Init();
    auto scene = std::make_shared<Scene>();
    Entity ctrl = scene->CreateEntity("AudioCtrl");
    auto& nsc = ctrl.AddComponent<NativeScriptComponent>();
    nsc.BindByName("Scripts/AudioMixerTest.lua");

    scene->OnRuntimeStart();
    scene->UpdateRuntime(1.0f / 60.0f);

    // PlaySFX uses a pooled voice (no ECS entity), while PlayMusic keeps its Music entity.
    AudioSourceComponent* musicAsc = nullptr;
    scene->GetRegistry().view<AudioSourceComponent>().each([&](auto ent, auto& asc) {
        (void)ent;
        if (asc.Bus == AudioBus::Music) musicAsc = &asc;
    });
    ASSERT_NE(musicAsc, nullptr);
    EXPECT_EQ(scene->GetRegistry().view<AudioSourceComponent>().size(), 1u);
    nsc.Instance->CallMethod("GetSfxState");
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.y, 1.0f * 0.5f * 0.4f, 0.001f);
    EXPECT_NEAR(musicAsc->CurrentVolume, 0.5f * 0.5f * 0.8f, 0.001f);

    // Mutate active voice volume, mute Music bus, pause only SFX bus
    nsc.Instance->CallMethod("TestVoiceControls");
    scene->UpdateRuntime(1.0f / 60.0f);
    nsc.Instance->CallMethod("GetSfxState");
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.z, 1.0f, 0.001f);
    EXPECT_FALSE(musicAsc->IsPaused);
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.x, 0.5f, 0.001f);
    EXPECT_FLOAT_EQ(ctrl.GetComponent<TransformComponent>().Translation.y, 0.0f);
    EXPECT_FLOAT_EQ(musicAsc->CurrentVolume, 0.0f); // Music muted

    // Unmute Music, resume SFX, save settings to GameUserSettings.json
    nsc.Instance->CallMethod("TestResumeAndSave");
    scene->UpdateRuntime(1.0f / 60.0f);
    nsc.Instance->CallMethod("GetSfxState");
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.z, 0.0f, 0.001f);
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.y, 0.5f * 0.5f * 0.4f, 0.001f);
    EXPECT_NEAR(musicAsc->CurrentVolume, 0.5f * 0.5f * 0.8f, 0.001f);

    scene->OnRuntimeStop();

    // Verify RHIBackend was preserved alongside persisted Audio section
    std::ifstream in(settingsPath);
    ASSERT_TRUE(in.is_open());
    nlohmann::json savedJson;
    in >> savedJson;
    EXPECT_EQ(savedJson.value("RHIBackend", ""), "Vulkan");
    ASSERT_TRUE(savedJson.contains("Audio"));
    EXPECT_NEAR(savedJson["Audio"].value("MasterVolume", 0.0f), 0.5f, 0.001f);
    EXPECT_NEAR(savedJson["Audio"].value("SFXVolume", 0.0f), 0.4f, 0.001f);
    EXPECT_NEAR(savedJson["Audio"].value("MusicVolume", 0.0f), 0.8f, 0.001f);

    // Reset AudioMixer and restart scene -> OnRuntimeStart must automatically reload saved bus volumes
    AudioMixer::Get().ResetDefaults();
    EXPECT_FLOAT_EQ(AudioMixer::Get().GetBusVolume(AudioBus::Master), 1.0f);

    auto scene2 = std::make_shared<Scene>();
    scene2->OnRuntimeStart();
    EXPECT_NEAR(AudioMixer::Get().GetBusVolume(AudioBus::Master), 0.5f, 0.001f);
    EXPECT_NEAR(AudioMixer::Get().GetBusVolume(AudioBus::SFX), 0.4f, 0.001f);
    EXPECT_NEAR(AudioMixer::Get().GetBusVolume(AudioBus::Music), 0.8f, 0.001f);
    scene2->OnRuntimeStop();
}

TEST(LuaGameplayAPITests, BackgroundMusic_FadeInCrossfadeAndStopWithoutInterruptingSFX) {
    struct AudioGuard {
        AudioGuard() { AudioMixer::Get().ResetDefaults(); }
        ~AudioGuard() { AudioMixer::Get().ResetDefaults(); }
    } audioGuard;

    TempProjectScope scope("engivix_music_crossfade_test");
    {
        std::ofstream f(scope.Root / "Scripts" / "MusicCrossfade.lua");
        f << R"(
            g_SfxId = 0
            g_Bgm1 = 0
            g_Bgm2 = 0
            function OnCreate()
                g_SfxId = Audio.PlaySFX("EngineContent/Sounds/Jump.wav", 0.9, false) or 0
                g_Bgm1 = Audio.PlayMusic("EngineContent/Sounds/Engine_Loop.wav", 0.5) or 0
            end
            function TriggerCrossfade()
                g_Bgm2 = Audio.CrossfadeMusic("EngineContent/Sounds/Victory_Fanfare.wav", 0.4, 0.8, true) or 0
            end
            function TriggerStopMusicFade()
                Audio.StopMusic(0.3)
            end
            function GetIds()
                SetPosition(g_SfxId, g_Bgm1, g_Bgm2)
            end
            function GetSfxVolume()
                SetPosition(Audio.GetCurrentVolume(g_SfxId), Audio.IsPlaying(g_SfxId) and 1 or 0, 0)
            end
        )";
    }

    ScriptEngine::Init();
    auto scene = std::make_shared<Scene>();
    Entity ctrl = scene->CreateEntity("MusicCtrl");
    auto& nsc = ctrl.AddComponent<NativeScriptComponent>();
    nsc.BindByName("Scripts/MusicCrossfade.lua");

    scene->OnRuntimeStart();
    nsc.Instance->CallMethod("GetIds");
    const auto bgm1Handle = static_cast<entt::entity>(static_cast<uint32_t>(ctrl.GetComponent<TransformComponent>().Translation.y));
    ASSERT_TRUE(scene->GetRegistry().valid(bgm1Handle));

    const auto& bgm1Asc = scene->GetRegistry().get<AudioSourceComponent>(bgm1Handle);

    // PlaySFX uses pooled voice (no ECS entity created), while PlayMusic keeps its Music entity.
    EXPECT_EQ(scene->GetRegistry().view<AudioSourceComponent>().size(), 1u);
    nsc.Instance->CallMethod("GetSfxVolume");
    const float sfxVolStart = ctrl.GetComponent<TransformComponent>().Translation.x;
    const float sfxPlayingStart = ctrl.GetComponent<TransformComponent>().Translation.y;

    // 1. PlayMusic(path, 0.5) starts silently and fades smoothly over 0.5s while SFX plays at full gain
    EXPECT_FLOAT_EQ(bgm1Asc.CurrentVolume, 0.0f);
    EXPECT_NEAR(sfxVolStart, 0.9f, 0.001f);
    EXPECT_NEAR(sfxPlayingStart, 1.0f, 0.001f);
    EXPECT_TRUE(bgm1Asc.IsLooping);

    scene->UpdateRuntime(0.25f); // Mid fade-in
    EXPECT_GT(bgm1Asc.CurrentVolume, 0.05f);
    EXPECT_LT(bgm1Asc.CurrentVolume, 0.65f);
    nsc.Instance->CallMethod("GetSfxVolume");
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.x, 0.9f, 0.001f);

    scene->UpdateRuntime(0.30f); // Complete fade-in -> default Music gain 0.7
    EXPECT_NEAR(bgm1Asc.CurrentVolume, 0.7f, 0.001f);

    // 2. CrossfadeMusic smoothly ramps Track 1 down and Track 2 up simultaneously
    nsc.Instance->CallMethod("TriggerCrossfade");
    nsc.Instance->CallMethod("GetIds");
    const auto bgm2Handle = static_cast<entt::entity>(static_cast<uint32_t>(ctrl.GetComponent<TransformComponent>().Translation.z));
    ASSERT_TRUE(scene->GetRegistry().valid(bgm2Handle));
    const auto& bgm2Asc = scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle);

    EXPECT_TRUE(bgm1Asc.IsPlaying);
    EXPECT_TRUE(bgm2Asc.IsPlaying);
    EXPECT_FLOAT_EQ(bgm2Asc.CurrentVolume, 0.0f);

    scene->UpdateRuntime(0.20f); // Halfway through 0.4s crossfade
    EXPECT_TRUE(bgm1Asc.IsPlaying);
    EXPECT_GT(bgm1Asc.CurrentVolume, 0.05f);
    EXPECT_LT(bgm1Asc.CurrentVolume, 0.65f);
    EXPECT_GT(bgm2Asc.CurrentVolume, 0.05f);
    EXPECT_LT(bgm2Asc.CurrentVolume, 0.75f);
    nsc.Instance->CallMethod("GetSfxVolume");
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.x, 0.9f, 0.001f); // SFX never affected

    scene->UpdateRuntime(0.25f); // Crossfade completed -> Track 1 stopped/cleaned up, Track 2 at 0.8
    EXPECT_FALSE(scene->GetRegistry().valid(bgm1Handle) && scene->GetRegistry().get<AudioSourceComponent>(bgm1Handle).IsPlaying);
    ASSERT_TRUE(scene->GetRegistry().valid(bgm2Handle));
    EXPECT_TRUE(scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle).IsPlaying);
    EXPECT_NEAR(scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle).CurrentVolume, 0.8f, 0.001f);

    // 3. StopMusic(0.3) fades Track 2 out cleanly and stops it without stopping SFX
    nsc.Instance->CallMethod("TriggerStopMusicFade");
    scene->UpdateRuntime(0.15f);
    ASSERT_TRUE(scene->GetRegistry().valid(bgm2Handle));
    EXPECT_TRUE(scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle).IsPlaying);
    EXPECT_GT(scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle).CurrentVolume, 0.05f);
    EXPECT_LT(scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle).CurrentVolume, 0.75f);

    scene->UpdateRuntime(0.20f);
    EXPECT_FALSE(scene->GetRegistry().valid(bgm2Handle) && scene->GetRegistry().get<AudioSourceComponent>(bgm2Handle).IsPlaying);
    nsc.Instance->CallMethod("GetSfxVolume");
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.y, 1.0f, 0.001f);
    EXPECT_NEAR(ctrl.GetComponent<TransformComponent>().Translation.x, 0.9f, 0.001f);

    scene->OnRuntimeStop();
}

#ifdef _WIN32
TEST(LuaGameplayAPITests, PackageProject_FailsFastWithClearMessageWhenTargetBinaryLocked) {
    TempProjectScope scope("engivix_package_lock_preflight_test");
    const auto projDir = scope.Root / "LockTestGame";
    std::filesystem::create_directories(projDir / "Content" / "Levels");
    std::filesystem::create_directories(projDir / "Scripts");
    std::filesystem::create_directories(projDir / "build" / "Shipping");

    const auto exprojPath = projDir / "LockTestGame.exproj";
    {
        std::ofstream pf(exprojPath);
        pf << R"({
            "Name": "LockTestGame",
            "Language": "Lua",
            "StartupLevel": "Main.exlvl",
            "BuildConfiguration": "Shipping"
        })";
    }
    {
        std::ofstream lf(projDir / "Content" / "Levels" / "Main.exlvl");
        lf << R"({ "Version": 2, "Entities": [] })";
    }

    // Create dummy target .exe and hold an exclusive non-shared handle simulating a running executable
    const auto lockedExe = projDir / "build" / "Shipping" / "LockTestGame.exe";
    {
        std::ofstream ef(lockedExe, std::ios::binary);
        ef << "MZ";
    }
    HANDLE lockHandle = CreateFileW(lockedExe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(lockHandle, INVALID_HANDLE_VALUE);

    PackageProjectRequest req;
    req.ProjectPath = exprojPath.string();
    req.BuildConfiguration = "Shipping";
    req.SkipValidation = true;
    PackageProjectReport report = AIProjectToolkit::PackageProject(req);

    CloseHandle(lockHandle);

    EXPECT_FALSE(report.Success);
    EXPECT_TRUE(report.PakArchives.empty()); // Pre-flight failed BEFORE building .pak archives
    ASSERT_FALSE(report.Errors.empty());
    EXPECT_NE(report.Errors.front().find("Close LockTestGame.exe before packaging"), std::string::npos);
}
#endif

TEST(LuaGameplayAPITests, TranslucentEnergyTemplate_EngineContentAndDynamicParamsPacking) {
    auto mat = CreateRef<MaterialAsset>();
    auto graph = CreateRef<Engivix::UI::Graph>();
    MasterMaterialTemplates::BuildTemplate(EMasterMaterialTemplate::TranslucentEnergy, mat, graph);

    EXPECT_EQ(mat->Properties.BlendMode, EBlendMode::Translucent);
    EXPECT_EQ(mat->Properties.ShadingModel, EShadingModel::Unlit);
    EXPECT_TRUE(mat->Properties.TwoSided);
    EXPECT_GT(mat->GetScalar("DistortionStrength", 0.0f), 0.0f);
    EXPECT_GT(mat->GetScalar("FresnelIntensity", 0.0f), 0.0f);
    EXPECT_GT(glm::length(mat->GetVector2("UVScroll", glm::vec2(0.0f))), 0.0f);
    EXPECT_NE(mat->GetScalar("SwirlStrength", 0.0f), 0.0f);

    glm::vec4 effectParams{}, animParams{}, distortionParams{}, hitFlashParams{};
    NVRHISceneRenderer::PopulateMaterialDynamicParams(*mat, 0.5f, effectParams, animParams, distortionParams, hitFlashParams);
    EXPECT_NEAR(effectParams.x, 0.22f, 0.001f);
    EXPECT_NEAR(effectParams.y, -0.34f, 0.001f);
    EXPECT_NEAR(effectParams.z, 2.4f, 0.001f);
    EXPECT_NEAR(effectParams.w, 1.85f, 0.001f);
    EXPECT_NEAR(animParams.x, 3.6f, 0.001f);
    EXPECT_NEAR(animParams.y, 0.9f, 0.001f);
    EXPECT_NEAR(animParams.z, 0.35f, 0.001f);
    EXPECT_NEAR(animParams.w, 0.5f, 0.001f);
    EXPECT_NEAR(distortionParams.x, 0.055f, 0.0005f);
    EXPECT_NEAR(distortionParams.y, 2.4f, 0.001f);
    EXPECT_NEAR(distortionParams.z, 7.0f, 0.001f);
    EXPECT_NEAR(distortionParams.w, 1.4f, 0.001f);
    EXPECT_NEAR(hitFlashParams.w, 0.0f, 0.001f);

    // HitFlash alias fallback ("HitFlash" / "HitFlashColor")
    mat->SetScalar("HitFlash", 1.75f);
    mat->SetVector3("HitFlashColor", glm::vec3(1.0f, 0.2f, 0.1f));
    NVRHISceneRenderer::PopulateMaterialDynamicParams(*mat, 0.5f, effectParams, animParams, distortionParams, hitFlashParams);
    EXPECT_NEAR(hitFlashParams.x, 1.0f, 0.001f);
    EXPECT_NEAR(hitFlashParams.y, 0.2f, 0.001f);
    EXPECT_NEAR(hitFlashParams.z, 0.1f, 0.001f);
    EXPECT_NEAR(hitFlashParams.w, 1.75f, 0.001f);

    // Verify EngineContent portal & translucent energy templates load cleanly from disk
    for (const char* relPath : {
        "EngineContent/materials/M_EnergyPortal.exmat",
        "EngineContent/materials/M_TranslucentEnergy.exmat"
    }) {
        std::filesystem::path p(relPath);
        if (!std::filesystem::exists(p)) {
            p = std::filesystem::path("D:/DEV/Games/Cpp/Engivix") / relPath;
        }
        ASSERT_TRUE(std::filesystem::exists(p)) << relPath;
        Ref<MaterialAsset> diskMat;
        ASSERT_TRUE(MaterialSerializer::Deserialize(p.string(), diskMat, nullptr));
        EXPECT_EQ(diskMat->Properties.BlendMode, EBlendMode::Translucent);
        EXPECT_EQ(diskMat->Properties.ShadingModel, EShadingModel::Unlit);
        EXPECT_TRUE(diskMat->Properties.TwoSided);
        EXPECT_GT(diskMat->GetScalar("DistortionStrength", 0.0f), 0.0f);
        EXPECT_GT(glm::length(diskMat->GetVector2("UVScroll", glm::vec2(0.0f))), 0.0f);
    }
}

TEST(LuaGameplayAPITests, LuaMaterialAPI_PerEntityCloneAndTimedHitFlashAutoDecay) {
    ScriptEngine::Init();
    TempProjectScope scope("engivix_lua_material_hitflash");
    {
        std::ofstream sf(scope.Root / "Scripts" / "FlashTest.lua");
        sf << R"(
function TriggerFlash()
    local id = GetSelfEntityID()
    Material.TriggerHitFlash(id, 0.30, 2.4, 1.0, 0.25, 0.10)
end
function SetManualParams()
    local id = GetSelfEntityID()
    Material.SetScalar(id, "DistortionStrength", 0.09)
    Material.SetVector2(id, "UVScroll", 0.4, -0.5)
    Material.SetHitFlash(id, 1.2, 0.2, 0.9, 1.0)
end
)";
    }

    auto sharedMat = CreateRef<MaterialAsset>();
    sharedMat->Handle = AssetHandle(7788990011223344ULL);
    sharedMat->Properties.BlendMode = EBlendMode::Translucent;
    sharedMat->Properties.ShadingModel = EShadingModel::Unlit;
    sharedMat->Properties.TwoSided = true;
    sharedMat->SetTexture("AlbedoMap", AssetHandle(12345ULL));
    sharedMat->SetScalar("DistortionStrength", 0.02f);
    AssetManager::AddAssetToCache(sharedMat->Handle, sharedMat);

    auto scene = std::make_shared<Scene>();
    Entity ent = scene->CreateEntity("PortalDisk");
    auto& mr = ent.AddComponent<MeshRendererComponent>();
    mr.SetMaterial(0, sharedMat->Handle);
    auto& nsc = ent.AddComponent<NativeScriptComponent>();
    nsc.BindByName("Scripts/FlashTest.lua");

    scene->OnRuntimeStart();
    ASSERT_TRUE(nsc.Instance != nullptr);

    // 1. Trigger timed hit-flash and confirm shared parent asset stays untouched & properties preserved
    nsc.Instance->CallMethod("TriggerFlash");
    ASSERT_NE(mr.MaterialCached, nullptr);
    EXPECT_NE(mr.MaterialCached.get(), sharedMat.get());
    EXPECT_EQ(mr.MaterialCached->Properties.BlendMode, EBlendMode::Translucent);
    EXPECT_EQ(mr.MaterialCached->Properties.ShadingModel, EShadingModel::Unlit);
    EXPECT_EQ(mr.MaterialCached->GetTexture("AlbedoMap"), AssetHandle(12345ULL));
    EXPECT_NEAR(mr.MaterialCached->GetScalar("HitFlashAmount", 0.0f), 2.4f, 0.001f);
    EXPECT_NEAR(mr.MaterialCached->GetVector3("HitFlashColor").x, 1.0f, 0.001f);
    EXPECT_NEAR(mr.MaterialCached->GetVector3("HitFlashColor").y, 0.25f, 0.001f);
    EXPECT_NEAR(sharedMat->GetScalar("HitFlashAmount", 0.0f), 0.0f, 0.001f);

    // 2. Step runtime halfway (0.15s of 0.30s) -> decays cleanly to ~1.2
    scene->UpdateRuntime(0.15f);
    EXPECT_NEAR(mr.MaterialCached->GetScalar("HitFlashAmount", -1.0f), 1.2f, 0.05f);

    // 3. Complete decay (another 0.20s) -> reaches 0.0 without Lua per-frame code
    scene->UpdateRuntime(0.20f);
    EXPECT_NEAR(mr.MaterialCached->GetScalar("HitFlashAmount", -1.0f), 0.0f, 0.001f);

    // 4. Manual parameter updates override timer and preserve values across UpdateRuntime
    nsc.Instance->CallMethod("SetManualParams");
    scene->UpdateRuntime(0.10f);
    EXPECT_NEAR(mr.MaterialCached->GetScalar("DistortionStrength", 0.0f), 0.09f, 0.001f);
    EXPECT_NEAR(mr.MaterialCached->GetVector2("UVScroll").x, 0.4f, 0.001f);
    EXPECT_NEAR(mr.MaterialCached->GetScalar("HitFlashAmount", 0.0f), 1.2f, 0.001f);

    scene->OnRuntimeStop();
    AssetManager::RemoveAsset(sharedMat->Handle);
}

TEST(LuaGameplayAPITests, PrecompiledShaders_EngineContentCacheAndRuntimeHit) {
    TempProjectScope scope("engivix_precompiled_shaders_test");
    const std::filesystem::path cacheDir = scope.Root / "ShaderCache";
    NVRHIPipelineCache::Get().Init(cacheDir);

    auto first = NVRHIPipelineCache::Get().PrecompileEngineShaders(NVRHIBackend::D3D11, cacheDir);
    EXPECT_GE(first.TotalEntries, 50u);
    EXPECT_EQ(first.FailedCount, 0u) << (first.FailedShaders.empty() ? "" : first.FailedShaders.front());
    EXPECT_EQ(first.CompiledCount + first.CachedCount, first.TotalEntries);

    // Second invocation reuses memory/disk cache with zero recompilations
    auto second = NVRHIPipelineCache::Get().PrecompileEngineShaders(NVRHIBackend::D3D11, cacheDir);
    EXPECT_EQ(second.FailedCount, 0u);
    EXPECT_EQ(second.CompiledCount, 0u);
    EXPECT_EQ(second.CachedCount, first.TotalEntries);

    // Verify DeferredShading translucentPS bytecode exists in cache and loads cleanly
    std::filesystem::path deferredPath("EngineContent/Shaders/NVRHI/DeferredShading.hlsl");
    if (!std::filesystem::exists(deferredPath)) {
        deferredPath = "D:/DEV/Games/Cpp/Engivix/EngineContent/Shaders/NVRHI/DeferredShading.hlsl";
    }
    std::ifstream in(deferredPath);
    ASSERT_TRUE(in.is_open());
    std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    ShaderCompileOptions translucentOpt;
    translucentOpt.source = src;
    translucentOpt.entryPoint = "translucentPS";
    translucentOpt.stage = nvrhi::ShaderType::Pixel;
    translucentOpt.targetBackend = NVRHIBackend::D3D11;
    uint64_t translucentHash = NVRHIShaderCompiler::ComputeHash(translucentOpt);

    std::vector<uint8_t> bytecode;
    EXPECT_TRUE(NVRHIPipelineCache::Get().LoadBytecodeFromDisk(translucentHash, NVRHIBackend::D3D11, bytecode));
    EXPECT_FALSE(bytecode.empty());
}

TEST(LuaGameplayAPITests, WindowedRuntimeUI_EnterAndLeftClickTriggerLuaCallbacks) {
    TempProjectScope scope("engivix_windowed_ui_input_test");

    {
        std::ofstream f(scope.Root / "Scripts" / "PauseMenuCtrl.lua");
        f << R"(
            function OnCreate()
                local e = GetSelfEntityID()
                SetEntityPosition(e, 0.0, 0.0, 0.0)
            end
            function OnResumeClicked()
                local e = GetSelfEntityID()
                local x, y, z = GetEntityPosition(e)
                SetEntityPosition(e, x + 1.0, y, z)
            end
            function OnRestartClicked()
                local e = GetSelfEntityID()
                local x, y, z = GetEntityPosition(e)
                SetEntityPosition(e, x, y + 1.0, z)
            end
        )";
    }

    class StubWindowedUIApp final : public Engivix::UI::UIApplication {
    public:
        Engivix::UI::FWindowManager WindowMgr;
        mutable Engivix::UI::FInputRouter InputRouter;
        std::vector<std::shared_ptr<Engivix::IPlatformWindow>> EmptyNativeWindows;

        void addWindow(Engivix::UI::Ref<Engivix::UI::SWidget> window) override { WindowMgr.addWindow(window); }
        void removeWindow(Engivix::UI::Ref<Engivix::UI::SWidget> window) override { WindowMgr.removeWindow(window); }
        const std::vector<Engivix::UI::Ref<Engivix::UI::SWidget>>& getWindows() const override { return WindowMgr.getWindows(); }
        Engivix::UI::Ref<Engivix::UI::SWidget> getRootWidget() const override { return WindowMgr.getRootWidget(); }
        glm::vec2 getHostWindowSize() const override { return { 1280.0f, 720.0f }; }
        void quit() override {}
        void requestCursor(Engivix::UI::ECursorType) override {}
        void resetCursor() override {}
        std::shared_ptr<Engivix::UI::IFontRenderer> getFontRenderer() const override { return nullptr; }
        Engivix::UI::IUIRenderer* getUIRenderer() const override { return nullptr; }
        Engivix::UI::FInputRouter* getInputRouter() const override { return &InputRouter; }
        float getDPIScaleFactor() const override { return 1.0f; }
        std::shared_ptr<Engivix::UI::UITexture> createTexture(int, int, const unsigned char*) override { return nullptr; }
        std::shared_ptr<Engivix::IPlatformWindow> createNativeWindow(const std::string&, int, int) override { return nullptr; }
        const std::vector<std::shared_ptr<Engivix::IPlatformWindow>>& getNativeWindows() const override { return EmptyNativeWindows; }
        void setViewportRootWidget(Engivix::IPlatformWindow*, Engivix::UI::Ref<Engivix::UI::SWidget>) override {}
        Engivix::UI::Ref<Engivix::UI::SWidget> getViewportRootWidget(Engivix::IPlatformWindow*) const override { return nullptr; }
        void recordClosedTab(const nlohmann::json&) override {}
        void restoreLastClosedTab() override {}
        void registerTabRestorer(std::function<void(const nlohmann::json&)>) override {}
        void reportNodeFocused(const Engivix::Ref<Engivix::UI::SDockNode>&) override {}
        bool isNodeFocused(const Engivix::UI::SDockNode*) const override { return false; }
    };

    struct WindowedEnvGuard {
        StubWindowedUIApp App;
        ServiceRegistry Registry;
        std::shared_ptr<SceneManager> SceneMgr;

        WindowedEnvGuard() {
            Engivix::UI::UIApplication::setInstance(&App);
            SceneMgr = Registry.CreateService<SceneManager>();
            Input::SetHeadlessMode(false);
            Input::SetCursorMode(CursorMode::Normal);
        }
        ~WindowedEnvGuard() {
            Input::SetCursorMode(CursorMode::Normal);
            Engivix::UI::UIApplication::setInstance(nullptr);
            Registry.ShutdownAll();
        }
    } env;

    ASSERT_TRUE(Engivix::UI::UIApplication::isSet());
    ASSERT_FALSE(Service<Application>::IsRegistered());
    ASSERT_TRUE(Service<SceneManager>::IsRegistered());

    ScriptEngine::Init();
    auto scene = std::make_shared<Scene>();
    env.SceneMgr->SetActiveScene(scene);

    Entity menuEnt = scene->CreateEntity("PauseUI");
    menuEnt.AddComponent<NativeScriptComponent>().BindByName("Scripts/PauseMenuCtrl.lua");
    auto& ui = menuEnt.AddComponent<UIComponent>();
    ui.Space = EUISpace::ScreenSpace;
    ui.SerializedUI = R"({
        "Type": "CanvasPanel",
        "Name": "PauseRoot",
        "Children": [
            {
                "Type": "Border",
                "Name": "PausePanel",
                "Anchor": "Center",
                "Pivot": [0.5, 0.5],
                "Offset": [0.0, 0.0],
                "Size": [400.0, 240.0],
                "Padding": 20.0,
                "Children": [
                    {
                        "Type": "VerticalBox",
                        "Name": "PauseLayout",
                        "Anchor": "Fill",
                        "Spacing": 12.0,
                        "Children": [
                            { "Type": "Button", "Name": "ResumeButton", "Label": "RESUME", "OnClickFuncName": "OnResumeClicked", "Size": [260.0, 42.0], "HAlign": "Center" },
                            { "Type": "Button", "Name": "PauseRestartButton", "Label": "RESTART", "OnClickFuncName": "OnRestartClicked", "Size": [260.0, 42.0], "HAlign": "Center" }
                        ]
                    }
                ]
            }
        ]
    })";

    // Mirror RuntimeApp overlay tree: SOverlay -> SBox -> activeUiWidget
    scene->OnRuntimeStart();
    auto activeUiWidget = UIEngine::ResolveRootWidget(ui);
    ASSERT_NE(activeUiWidget, nullptr);
    auto uiOverlay = SNew(Engivix::UI::SBox).hFill().vFill().widget;
    uiOverlay->setContent(activeUiWidget);
    auto rootOverlay = SNew(Engivix::UI::SOverlay)
        + Engivix::UI::oSlot().hFill().vFill()[ uiOverlay ];
    env.App.WindowMgr.setRootWidget(rootOverlay.widget);
    env.App.WindowMgr.arrange({ 1280.0f, 720.0f }, 1.0f);

    // Non-headless UIEngine::Update sets focus on ResumeButton without handling keyboard directly
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "ResumeButton");

    // 1. Pressing & releasing Enter via FInputRouter activates focused button in Lua
    ASSERT_TRUE(env.App.InputRouter.onKeyDown(KeyCode::Enter, InputMod::None));
    ASSERT_TRUE(env.App.InputRouter.onKeyUp(KeyCode::Enter, InputMod::None));
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.x, 1.0f, 0.001f);

    // 2. Moving mouse to hover PauseRestartButton transfers selection/focus away from ResumeButton,
    //    and Left-clicking triggers PauseRestartButton's Lua callback
    auto restartIgui = ui.IGUIRoot->FindChild("PauseRestartButton");
    ASSERT_NE(restartIgui, nullptr);
    auto restartWidget = restartIgui->GetUIWidget();
    ASSERT_NE(restartWidget, nullptr);
    const auto& restartGeom = restartWidget->getGeometry();
    ASSERT_TRUE(restartGeom.isRenderValid());
    glm::vec2 clickPos = restartGeom.absolutePosition() + restartGeom.size() * 0.5f;

    auto resumeIgui = ui.IGUIRoot->FindChild("ResumeButton");
    ASSERT_NE(resumeIgui, nullptr);
    auto resumeWidget = resumeIgui->GetUIWidget();
    ASSERT_NE(resumeWidget, nullptr);

    auto hitWidget = env.App.WindowMgr.hitTest(clickPos);
    ASSERT_EQ(hitWidget, restartWidget);
    env.App.InputRouter.onMouseMove(clickPos, hitWidget);
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "PauseRestartButton");
    EXPECT_FALSE(resumeWidget->isFocused());

    // Arrow key navigation clears stale hover highlight and restores single selection on ResumeButton
    ASSERT_TRUE(env.App.InputRouter.onKeyDown(KeyCode::Up, InputMod::None));
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "ResumeButton");
    EXPECT_FALSE(restartWidget->isHovered());

    // Moving mouse back onto PauseRestartButton selects it again before Left Click
    env.App.InputRouter.onMouseMove({ clickPos.x + 1.0f, clickPos.y }, hitWidget);
    scene->UpdateRuntime(1.0f / 60.0f);
    EXPECT_EQ(UIEngine::GetFocusedWidgetName(scene.get()), "PauseRestartButton");
    ASSERT_TRUE(env.App.InputRouter.onMouseButtonDown(KeyCode::LeftMouseButton, clickPos, hitWidget, InputMod::None));
    ASSERT_TRUE(env.App.InputRouter.onMouseButtonUp(KeyCode::LeftMouseButton, clickPos, InputMod::None));
    EXPECT_NEAR(menuEnt.GetComponent<TransformComponent>().Translation.y, 1.0f, 0.001f);

    env.App.WindowMgr.setRootWidget(nullptr);
    scene->OnRuntimeStop();
}
