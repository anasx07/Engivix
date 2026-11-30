#pragma once

#include <Engivix.h>
#include <Engivix/Core/Ref.h>
#include <Engivix/Renderer/NVRHI/NVRHISceneRenderer.h>
#include <Engivix/Renderer/NVRHI/NVRHIViewport.h>
#include <nlohmann/json.hpp>
#include <memory>
#include <string>

namespace Engivix::UI {
class SImage;
class SBox;
class SVerticalBox;
}

namespace Engivix {

class Scene;

class RuntimeApp : public Engivix::Application
{
public:
    explicit RuntimeApp(const std::string& projectPath, int maxFrames = 0, CommandLineArgs args = CommandLineArgs());
    ~RuntimeApp() override;

    void OnUpdate(float deltaTime) override;
    void OnWindowClose(const WindowCloseEvent& e) override;
    void OnKeyPressed(const KeyPressedEvent& e) override;

private:
    std::string m_ProjectPath;
    std::string m_ProjectDir;
    std::string m_ProjectName;
    nlohmann::json m_ProjectJson;
    int m_MaxFrames = 0;
    int m_FrameCount = 0;

    std::shared_ptr<NVRHISceneRenderer> m_SceneRenderer;
    std::shared_ptr<NVRHIViewport> m_SceneViewport;
    Engivix::Ref<Engivix::UI::SImage> m_SceneImage;
    Engivix::Ref<Engivix::UI::SBox> m_UiOverlay;
    Engivix::Ref<Engivix::UI::SVerticalBox> m_MsgOverlay;
    std::shared_ptr<Scene> m_LastSyncedScene;

    bool LoadProjectFile(const std::string& path);
    std::string ResolveStartupLevel();
    void LoadScriptModule();
    void MountProjectVFS();
    void InitRuntimeRendering();
    void SyncSceneOverlays(const std::shared_ptr<Scene>& scene);
};

}
