#include <Engivix.h>

class Sandbox : public Engivix::Application
{
public:
    Sandbox() : Engivix::Application(Engivix::EngineMode::Mode2D)
    {
        ENG_INFO("Sandbox Application Created!");
    }

    void OnUpdate(float deltaTime) override
    {
    }
};

Engivix::Application* Engivix::CreateApplication(Engivix::CommandLineArgs args)
{
    return new Sandbox();
}
