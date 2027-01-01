#include "RuntimeApp.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include <Engivix/Core/VFS.h>
#include <Engivix/Core/AssetRegistry.h>
#include <Engivix/Physics/PhysicsWorld2D.h>
#include <Engivix/Physics/PhysicsWorld3D.h>
#include <Engivix/Scripting/ScriptEngine.h>
#include <Engivix/UI/UIEngine.h>
#include <Engivix/Audio/AudioMixer.h>
#include <Engivix/Renderer/Framebuffer.h>
#include <Engivix/Renderer/NVRHI/NVRHIDeviceManager.h>
#include <Engivix/Renderer/NVRHI/NVRHIPipelineCache.h>
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>
#include <filesystem>
#include <vector>

namespace Engivix {

RuntimeApp::RuntimeApp(const std::string& projectPath, int maxFrames, CommandLineArgs args)
    : Engivix::Application(EngineMode::Mode3D, args, false)
    , m_ProjectPath(projectPath)
    , m_MaxFrames(maxFrames)
{
    ENG_INFO("Runtime Player Created");

    if (!LoadProjectFile(projectPath))
    {
        ENG_CORE_ERROR("RuntimeApp: Failed to load project '{}'. Shutting down.", projectPath);
        m_Running = false;
        return;
    }

    m_ProjectDir = std::filesystem::path(projectPath).parent_path().string();
    m_ProjectName = std::filesystem::path(projectPath).stem().string();

    std::string mode = m_ProjectJson.value("Mode", "3D");
    m_Mode = (mode == "3D") ? EngineMode::Mode3D : EngineMode::Mode2D;

    std::string windowTitle = m_ProjectJson.value("Name", m_ProjectName);
    if (windowTitle.empty())
        windowTitle = "Engivix Runtime";
    GetWindowManager().SetTitle(windowTitle);

    MountProjectVFS();
    PhysicsWorld2D::Init();
    PhysicsWorld3D::Init();
    LoadScriptModule();

    std::string startupLevel = ResolveStartupLevel();
    if (!startupLevel.empty())
    {
        ENG_CORE_INFO("RuntimeApp: Loading startup level '{}'", startupLevel);
        LoadScene(startupLevel);
    }
    else
    {
        ENG_CORE_WARN("RuntimeApp: No startup level found. Creating default scene.");
        NewSceneOptions options;
        options.Name = "Default";
        options.Is2D = (m_Mode == EngineMode::Mode2D);
        NewScene(options);
    }

    GetSceneManager().OnScenePlay();
    InitRuntimeRendering();
    ENG_CORE_INFO("RuntimeApp: Scene is now playing.");
}

RuntimeApp::~RuntimeApp()
{
    if (Service<RenderPipeline>::IsRegistered())
    {
        Service<RenderPipeline>::Get().Shutdown();
    }
    PhysicsWorld::Shutdown();

    m_UiOverlay.Reset();
    m_MsgOverlay.Reset();
    m_SceneImage.Reset();
    m_LastSyncedScene.reset();

    if (m_SceneRenderer)
    {
        m_SceneRenderer->Shutdown();
        m_SceneRenderer.reset();
    }
    m_SceneViewport.reset();
    NVRHISceneRenderer::ShutdownStaticResources();

    if (auto* uiBackend = GetUIBackend())
    {
        uiBackend->setRootWidget(nullptr);
        uiBackend->shutdown();
    }

    if (NVRHIDeviceManager::Get().IsInitialized())
    {
        NVRHIDeviceManager::Get().Shutdown();
    }
}

void RuntimeApp::InitRuntimeRendering()
{
    using namespace Engivix::UI;

    uint32_t vpW = std::max(1u, GetWindowManager().GetWidth());
    uint32_t vpH = std::max(1u, GetWindowManager().GetHeight());

    m_SceneImage = SNew(SImage).stretch().widget;
    m_SceneImage->allowNullTexture(true);
    m_SceneImage->setVisibility(EVisibility::HitTestInvisible);

    m_UiOverlay = SNew(SBox).hFill().vFill().widget;
    m_MsgOverlay = SNew(SVerticalBox).spacing(4.0f).widget;

    auto rootOverlay = SNew(SOverlay)
        + oSlot().hFill().vFill()[ m_SceneImage ]
        + oSlot().hFill().vFill()[ m_UiOverlay ]
        + oSlot().hLeft().vTop().padding(12.0f)[ m_MsgOverlay ];

    if (auto* uiBackend = GetUIBackend())
    {
        uiBackend->setRootWidget(rootOverlay.widget);
    }

    if (NVRHIDeviceManager::Get().IsInitialized())
    {
        NVRHIPipelineCache::Get().Init(std::filesystem::path(m_ProjectDir) / "Saved" / "ShaderCache" / "NVRHI");
        m_SceneViewport = std::make_shared<NVRHIViewport>(vpW, vpH);
        m_SceneRenderer = std::make_shared<NVRHISceneRenderer>();
        m_SceneRenderer->Init();
        m_SceneRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
        m_SceneRenderer->SetEnableEditorOverlays(false);
        m_SceneRenderer->SetShowGrid(false);

        NVRHISceneRenderer::EditorLightParams elp;
        elp.Enabled = false;
        m_SceneRenderer->SetEditorLight(elp);
        m_SceneRenderer->PrewarmSceneMaterials(GetSceneManager().GetActiveScene());

        m_SceneImage->texture(reinterpret_cast<Engivix::UI::TextureHandle>(m_SceneViewport->GetColorTexture()));
        m_SceneImage->uvRect({ 0.0f, 0.0f, 1.0f, 1.0f });
    }
    else if (m_MainFramebuffer)
    {
        m_SceneImage->texture(m_MainFramebuffer->GetColorAttachmentRendererID());
        m_SceneImage->uvRect({ 0.0f, 1.0f, 1.0f, -1.0f });
    }
}

void RuntimeApp::SyncSceneOverlays(const std::shared_ptr<Scene>& scene)
{
    using namespace Engivix::UI;
    if (!m_UiOverlay || !m_MsgOverlay)
        return;

    if (!scene)
    {
        if (m_UiOverlay->getContentWidget())
            m_UiOverlay->setContent(nullptr);
        m_MsgOverlay->clearSlots();
        return;
    }

    auto view = scene->GetRegistry().view<UIComponent>();
    Ref<SWidget> activeUiWidget = nullptr;
    for (auto entity : view)
    {
        auto& ui = view.get<UIComponent>(entity);
        if (ui.Space == EUISpace::WorldSpace)
            continue;
        activeUiWidget = UIEngine::ResolveRootWidget(ui);
        if (activeUiWidget)
            break;
    }

    if (m_UiOverlay->getContentWidget() != activeUiWidget)
    {
        m_UiOverlay->setContent(activeUiWidget);
    }

    const auto& msgs = scene->GetScreenMessages();
    auto children = m_MsgOverlay->getChildren();
    bool messagesChanged = (children.size() != msgs.size());
    while (children.size() > msgs.size())
    {
        m_MsgOverlay->removeChild(children.back());
        children.pop_back();
    }

    for (size_t i = 0; i < msgs.size(); ++i)
    {
        if (i < children.size())
        {
            if (auto* textBlock = dynamic_cast<STextBlock*>(children[i].get()))
            {
                if (textBlock->getText() != msgs[i].Text || textBlock->getColor() != msgs[i].Color)
                {
                    textBlock->text(msgs[i].Text);
                    textBlock->color(msgs[i].Color);
                    messagesChanged = true;
                }
            }
        }
        else
        {
            m_MsgOverlay->addSlot()
                .content(SNew(STextBlock)
                    .text(msgs[i].Text)
                    .color(msgs[i].Color)
                    .widget);
            messagesChanged = true;
        }
    }
    if (messagesChanged)
    {
        m_MsgOverlay->invalidate(SWidget::EInvalidateReason::Layout);
    }
}

void RuntimeApp::OnUpdate(float deltaTime)
{
    auto activeScene = GetSceneManager().GetActiveScene();
    if (activeScene != m_LastSyncedScene)
    {
        if (m_UiOverlay && m_UiOverlay->getContentWidget())
        {
            m_UiOverlay->setContent(nullptr);
        }
        if (m_MsgOverlay)
        {
            m_MsgOverlay->clearSlots();
        }
        if (m_SceneRenderer)
        {
            m_SceneRenderer->ResetTemporalHistory();
        }
        if (auto* router = Engivix::UI::FInputRouter::get())
        {
            router->cancelDrag();
            router->releaseMouse();
            router->clearFocus();
        }
        m_LastSyncedScene = activeScene;
    }

    if (activeScene)
    {
        if (GetSceneManager().GetState() == SceneState::Play)
        {
            activeScene->UpdateRuntime(deltaTime);
        }

        uint32_t vpW = std::max(1u, GetWindowManager().GetWidth());
        uint32_t vpH = std::max(1u, GetWindowManager().GetHeight());

        if (activeScene->GetViewportWidth() != vpW || activeScene->GetViewportHeight() != vpH)
        {
            activeScene->OnViewportResize(vpW, vpH);
        }
        activeScene->UpdateCameras();

        if (NVRHIDeviceManager::Get().IsInitialized() && m_SceneRenderer && m_SceneViewport)
        {
            if (m_SceneViewport->GetWidth() != vpW || m_SceneViewport->GetHeight() != vpH)
            {
                m_SceneViewport->Resize(vpW, vpH);
                if (auto* uiBackend = GetUIBackend())
                {
                    if (auto* uiRenderer = uiBackend->getUIRenderer())
                    {
                        uiRenderer->clearTextureCache();
                    }
                }
            }

            glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 3.0f, 6.0f), glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            glm::mat4 proj = glm::perspective(glm::radians(45.0f), static_cast<float>(vpW) / static_cast<float>(vpH), 0.1f, 1000.0f);

            if (activeScene->HasPrimaryCamera())
            {
                view = activeScene->GetViewMatrix();
                proj = activeScene->GetProjectionMatrix();
            }
            else
            {
                auto camView = activeScene->GetRegistry().view<TransformComponent, CameraComponent>();
                for (auto e : camView)
                {
                    auto& tc = camView.get<TransformComponent>(e);
                    auto& cam = camView.get<CameraComponent>(e);
                    glm::mat4 world = activeScene->GetWorldTransform(e);
                    view = glm::inverse(world);
                    proj = cam.GetProjection();
                    break;
                }
            }

            m_SceneRenderer->RenderScene(activeScene, view, proj, m_SceneViewport.get(), deltaTime);

            if (m_SceneImage)
            {
                m_SceneImage->texture(reinterpret_cast<Engivix::UI::TextureHandle>(m_SceneViewport->GetColorTexture()));
                m_SceneImage->uvRect({ 0.0f, 0.0f, 1.0f, 1.0f });
            }
        }
        else if (m_MainFramebuffer && m_SceneImage)
        {
            m_SceneImage->texture(m_MainFramebuffer->GetColorAttachmentRendererID());
            m_SceneImage->uvRect({ 0.0f, 1.0f, 1.0f, -1.0f });
        }

        SyncSceneOverlays(activeScene);
    }

    if (m_MaxFrames > 0)
    {
        m_FrameCount++;
        if (m_FrameCount >= m_MaxFrames)
        {
            Close();
        }
    }
}

void RuntimeApp::OnWindowClose(const WindowCloseEvent& e)
{
    Application::OnWindowClose(e);
}

void RuntimeApp::OnKeyPressed(const KeyPressedEvent& e)
{
    Application::OnKeyPressed(e);
}

bool RuntimeApp::LoadProjectFile(const std::string& path)
{
    if (!std::filesystem::exists(path))
    {
        ENG_CORE_ERROR("RuntimeApp: Project file does not exist: '{}'", path);
        return false;
    }

    std::ifstream file(path);
    if (!file.is_open())
    {
        ENG_CORE_ERROR("RuntimeApp: Cannot open project file: '{}'", path);
        return false;
    }

    try
    {
        file >> m_ProjectJson;
    }
    catch (const std::exception& e)
    {
        ENG_CORE_ERROR("RuntimeApp: Failed to parse project JSON '{}': {}", path, e.what());
        return false;
    }

    ENG_CORE_INFO("RuntimeApp: Loaded project '{}'", path);
    return true;
}

std::string RuntimeApp::ResolveStartupLevel()
{
    std::string startupLevelName = m_ProjectJson.value("StartupLevel", "");
    if (startupLevelName.empty())
        return "";

    std::string normStartup = startupLevelName;
    std::replace(normStartup.begin(), normStartup.end(), '\\', '/');

    std::error_code ec;
    std::filesystem::path directRel = std::filesystem::path(m_ProjectDir) / startupLevelName;
    if (std::filesystem::exists(directRel, ec) && std::filesystem::is_regular_file(directRel, ec))
        return directRel.lexically_normal().generic_string();

    std::string vfsResolved = VFS::Resolve(startupLevelName);
    if (!vfsResolved.empty() && std::filesystem::exists(vfsResolved, ec) && std::filesystem::is_regular_file(vfsResolved, ec))
        return std::filesystem::path(vfsResolved).lexically_normal().generic_string();

    if (VFS::Exists(normStartup))
        return normStartup;
    if (VFS::Exists("Content/" + normStartup))
        return "Content/" + normStartup;
    if (VFS::Exists("Content/Levels/" + normStartup))
        return "Content/Levels/" + normStartup;

    // Search inside mounted Content.pak / Content VFS if only a filename or partial path was specified
    std::string targetFilename = std::filesystem::path(normStartup).filename().generic_string();
    std::transform(targetFilename.begin(), targetFilename.end(), targetFilename.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const std::string& ext : { std::string(".exlvl"), std::string(".scene") })
    {
        for (const auto& candidate : VFS::ListFiles("Content", ext))
        {
            std::string candFile = std::filesystem::path(candidate).filename().generic_string();
            std::transform(candFile.begin(), candFile.end(), candFile.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (candFile == targetFilename)
                return candidate;
        }
    }

    try
    {
        if (std::filesystem::exists(m_ProjectDir, ec))
        {
            for (const auto& entry : std::filesystem::recursive_directory_iterator(m_ProjectDir))
            {
                if (entry.is_regular_file() && entry.path().filename().string() == startupLevelName)
                {
                    return entry.path().string();
                }
            }
        }
    }
    catch (...) {}

    std::string directPath = m_ProjectDir + "/Content/Levels/" + startupLevelName;
    if (std::filesystem::exists(directPath))
        return directPath;

    ENG_CORE_WARN("RuntimeApp: Startup level '{}' not found in project directory or .pak archives.", startupLevelName);
    return "";
}

void RuntimeApp::LoadScriptModule()
{
    std::string language = m_ProjectJson.value("Language", "Lua");

    if (language == "C++")
    {
        std::vector<std::string> searchPaths = {
            m_ProjectDir + "/build/bin/Debug/" + m_ProjectName + ".dll",
            m_ProjectDir + "/build/bin/Release/" + m_ProjectName + ".dll",
            m_ProjectDir + "/bin/Debug/" + m_ProjectName + ".dll",
            m_ProjectDir + "/bin/Release/" + m_ProjectName + ".dll",
            m_ProjectDir + "/" + m_ProjectName + ".dll"
        };

        for (const auto& dllPath : searchPaths)
        {
            if (std::filesystem::exists(dllPath))
            {
                ScriptEngine::LoadAppBinary(dllPath);
                ENG_CORE_INFO("RuntimeApp: Loaded script module '{}'", dllPath);
                return;
            }
        }

        ENG_CORE_WARN("RuntimeApp: No script module found for project '{}'. Searched:", m_ProjectName);
        for (const auto& p : searchPaths)
            ENG_CORE_WARN("  {}", p);
    }
}

void RuntimeApp::MountProjectVFS()
{
    VFS::SetActiveProjectRoot(m_ProjectDir);
    AudioMixer::Get().LoadUserSettings(m_ProjectDir);
    VFS::Mount("Project", m_ProjectDir);
    VFS::Mount("project", m_ProjectDir);

    std::string contentPak = m_ProjectDir + "/Content.pak";
    if (std::filesystem::exists(contentPak))
    {
        VFS::MountPak("project_content", contentPak);
        VFS::MountPak("Content", contentPak);
        ENG_CORE_INFO("RuntimeApp: Mounted Content.pak -> '{}'", contentPak);
    }

    std::string contentDir = m_ProjectDir + "/Content";
    if (std::filesystem::exists(contentDir))
    {
        VFS::Mount("project_content", contentDir);
        VFS::Mount("Content", contentDir);
        ENG_CORE_INFO("RuntimeApp: Mounted VFS 'project_content' and 'Content' -> '{}'", contentDir);
    }

    // Index AssetHandles from mounted Content / Content.pak (.meta and native .exmat/.exbp/.exprefab)
    // so Material Instances and handle-referenced textures resolve in Shipping builds.
    AssetRegistry::ScanVFSDirectory("Content");

    std::string scriptsPak = m_ProjectDir + "/Scripts.pak";
    if (std::filesystem::exists(scriptsPak))
    {
        VFS::MountPak("project_scripts", scriptsPak);
        VFS::MountPak("Scripts", scriptsPak);
        ENG_CORE_INFO("RuntimeApp: Mounted Scripts.pak -> '{}'", scriptsPak);
    }

    std::string luaScriptsDir = m_ProjectDir + "/Scripts";
    if (std::filesystem::exists(luaScriptsDir))
    {
        VFS::Mount("project_scripts", luaScriptsDir);
        VFS::Mount("Scripts", luaScriptsDir);
        ENG_CORE_INFO("RuntimeApp: Mounted VFS 'Scripts' -> '{}'", luaScriptsDir);
    }

    std::string scriptsDir = m_ProjectDir + "/src";
    if (std::filesystem::exists(scriptsDir))
    {
        VFS::Mount("project_scripts", scriptsDir);
        ENG_CORE_INFO("RuntimeApp: Mounted VFS 'project_scripts' -> '{}'", scriptsDir);
    }
}

}

int main(int argc, char** argv)
{
    // Determine project path from command-line args or default
    std::string projectPath;
    int maxFrames = 0;

    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if ((arg == "--project" || arg == "-p") && i + 1 < argc)
        {
            projectPath = argv[++i];
        }
        else if ((arg == "--exit-after-frames" || arg == "--max-frames") && i + 1 < argc)
        {
            try { maxFrames = std::stoi(argv[++i]); } catch (...) {}
        }
        else if (arg == "--help" || arg == "-h")
        {
            printf("Engivix Runtime Player\n");
            printf("Usage: EngivixPlayer --project <path.exproj>\n");
            printf("       EngivixPlayer <path.exproj>\n");
            printf("\nOptions:\n");
            printf("  --project, -p              Path to .exproj project file\n");
            printf("  --exit-after-frames <N>    Exit cleanly after rendering N frames\n");
            printf("  --help, -h                 Show this help message\n");
            return 0;
        }
        else if (arg.find(".exproj") != std::string::npos)
        {
            projectPath = arg;
        }
    }

    std::filesystem::path exePath = std::filesystem::path(argv[0]).parent_path();

    if (projectPath.empty())
    {
        std::filesystem::path exeStem = std::filesystem::path(argv[0]).stem();
        if (std::filesystem::exists(exePath / (exeStem.string() + ".exproj")))
        {
            projectPath = (exePath / (exeStem.string() + ".exproj")).string();
        }
        else if (std::filesystem::exists(exePath / "game.exproj"))
        {
            projectPath = (exePath / "game.exproj").string();
        }
        else
        {
            try
            {
                for (const auto& entry : std::filesystem::directory_iterator(exePath))
                {
                    if (entry.is_regular_file() && entry.path().extension() == ".exproj")
                    {
                        projectPath = entry.path().string();
                        break;
                    }
                }
            }
            catch (...) {}
        }

        if (projectPath.empty())
            projectPath = "game.exproj";
    }

    // Convert to absolute path
    if (!std::filesystem::path(projectPath).is_absolute())
    {
        projectPath = std::filesystem::absolute(projectPath).string();
    }

    Engivix::VFS::Init();

    Engivix::VFS::Mount("assets", (exePath / "assets").string());
    Engivix::VFS::Mount("EngineContent", (exePath / "EngineContent").string());
    Engivix::VFS::Mount("Fonts", (exePath / "Fonts").string());

    if (std::filesystem::exists(exePath / "UIIcons"))
    {
        Engivix::VFS::Mount("UIIcons", (exePath / "UIIcons").string());
    }

    std::filesystem::path engineContentPak = exePath / "EngineContent.pak";
    if (std::filesystem::exists(engineContentPak))
    {
        Engivix::VFS::MountPak("EngineContent", engineContentPak.string());
    }

    std::filesystem::path shadersPak = exePath / "assets" / "shaders.pak";
    if (std::filesystem::exists(shadersPak))
    {
        Engivix::VFS::MountPak("assets/shaders", shadersPak.string());
    }

    // Resolve effective RHI before Application constructs NVRHIDeviceManager:
    // Priority (UE5 pattern): CLI flag > Saved GameUserSettings.json (filtered by TargetedRHIs) > .exproj RHIBackend > D3D12
    std::vector<std::string> effectiveArgsStorage;
    bool cliHasRhiFlag = false;
    for (int i = 0; i < argc; ++i)
    {
        std::string arg = argv[i];
        effectiveArgsStorage.push_back(arg);
        if (arg == "--dx12" || arg == "--d3d12" || arg == "-dx12" ||
            arg == "--vulkan" || arg == "--vk" || arg == "-vulkan" ||
            arg == "--dx11" || arg == "--d3d11" || arg == "-dx11" ||
            arg == "--opengl" || arg == "--gl" || arg == "-opengl")
        {
            cliHasRhiFlag = true;
        }
    }

    if (!cliHasRhiFlag && std::filesystem::exists(projectPath))
    {
        std::string defaultRhi = "Direct3D 12";
        std::vector<std::string> targetedRhis;
        try
        {
            std::ifstream pf(projectPath);
            if (pf.is_open())
            {
                nlohmann::json pj;
                pf >> pj;
                defaultRhi = pj.value("RHIBackend", "Direct3D 12");
                if (pj.contains("TargetedRHIs") && pj["TargetedRHIs"].is_array())
                {
                    for (const auto& item : pj["TargetedRHIs"])
                    {
                        if (item.is_string() && !item.get<std::string>().empty())
                            targetedRhis.push_back(item.get<std::string>());
                    }
                }
            }
        }
        catch (...) {}

        std::string chosenRhi = defaultRhi;
        std::filesystem::path userSettingsPath = std::filesystem::path(projectPath).parent_path() / "Saved" / "Config" / "GameUserSettings.json";
        if (std::filesystem::exists(userSettingsPath))
        {
            try
            {
                std::ifstream uf(userSettingsPath);
                if (uf.is_open())
                {
                    nlohmann::json uj;
                    uf >> uj;
                    std::string userRhi = uj.value("RHIBackend", "");
                    if (!userRhi.empty())
                    {
                        bool allowed = targetedRhis.empty() ||
                            std::find(targetedRhis.begin(), targetedRhis.end(), userRhi) != targetedRhis.end();
                        if (allowed)
                            chosenRhi = userRhi;
                    }
                }
            }
            catch (...) {}
        }

        if (chosenRhi == "Vulkan") effectiveArgsStorage.push_back("--vulkan");
        else if (chosenRhi == "Direct3D 11") effectiveArgsStorage.push_back("--dx11");
        else if (chosenRhi == "OpenGL") effectiveArgsStorage.push_back("--opengl");
        else effectiveArgsStorage.push_back("--dx12");
    }

    std::vector<char*> effectiveArgPtrs;
    effectiveArgPtrs.reserve(effectiveArgsStorage.size());
    for (auto& s : effectiveArgsStorage)
        effectiveArgPtrs.push_back(s.data());

    Engivix::CommandLineArgs runtimeArgs;
    runtimeArgs.Count = static_cast<int>(effectiveArgPtrs.size());
    runtimeArgs.Args = effectiveArgPtrs.data();

    auto app = std::make_unique<Engivix::RuntimeApp>(projectPath, maxFrames, runtimeArgs);
    app->Run();

    return 0;
}
