#include <gtest/gtest.h>
#include "Engivix/Input.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/InputManager.h"
#include "Engivix/Core/WindowManager.h"
#include "Engivix/Window.h"
#include <GLFW/glfw3.h>

namespace Engivix {

    class MockWindow : public IPlatformWindow {
    public:
        void ProcessEvents() override {}
        void OnUpdate() override {}
        unsigned int GetWidth() const override { return 1280; }
        unsigned int GetHeight() const override { return 720; }
        void SetTitle(const std::string&) override {}
        void SetVSync(bool) override {}
        bool IsVSync() const override { return false; }
        void Close() override {}
        bool IsClosed() const override { return false; }
        void SetCursor(int) override {}
        void* GetNativeWindow() const override { return nullptr; }
        void MakeContextCurrent() override {}
        void SetEventCallback(const EventCallbackFn&) override {}
    };

    class MockWindowWithNative : public MockWindow {
    public:
        MockWindowWithNative(void* native) : m_Native(native) {}
        void* GetNativeWindow() const override { return m_Native; }
    private:
        void* m_Native = nullptr;
    };

    TEST(InputMappingTests, ActionBindingStarted) {
        ServiceRegistry registry;
        MockWindow window;
        InputManager inputManager(window);
        registry.SetInstance(inputManager);

        bool triggered = false;

        // Register action binding
        Input::BindAction("Jump", ETriggerState::Started)
            .Key(EKeys::Space)
            .Callback([&triggered]() {
                triggered = true;
            });

        // Set key to not pressed, update
        inputManager.GetState().SetKeyState(EKeys::Space, false);
        Input::UpdateBindings();
        EXPECT_FALSE(triggered);

        // Press key, update (transition from false to true -> Started)
        inputManager.GetState().SetKeyState(EKeys::Space, true);
        Input::UpdateBindings();
        EXPECT_TRUE(triggered);

        // Reset trigger flag, update again (holding -> not Started)
        triggered = false;
        Input::UpdateBindings();
        EXPECT_FALSE(triggered);

        Input::ClearAllBindings();
        registry.ShutdownAll();
    }

    TEST(InputMappingTests, ActionBindingOngoing) {
        ServiceRegistry registry;
        MockWindow window;
        InputManager inputManager(window);
        registry.SetInstance(inputManager);

        int triggerCount = 0;

        Input::BindAction("Run", ETriggerState::Ongoing)
            .Key(EKeys::LeftShift)
            .Callback([&triggerCount]() {
                triggerCount++;
            });

        // Key not pressed
        inputManager.GetState().SetKeyState(EKeys::LeftShift, false);
        Input::UpdateBindings();
        EXPECT_EQ(triggerCount, 0);

        // Press key
        inputManager.GetState().SetKeyState(EKeys::LeftShift, true);
        Input::UpdateBindings();
        EXPECT_EQ(triggerCount, 1);

        // Keep holding key
        Input::UpdateBindings();
        EXPECT_EQ(triggerCount, 2);

        Input::ClearAllBindings();
        registry.ShutdownAll();
    }

    TEST(InputMappingTests, ActionBindingCompleted) {
        ServiceRegistry registry;
        MockWindow window;
        InputManager inputManager(window);
        registry.SetInstance(inputManager);

        bool triggered = false;

        Input::BindAction("Shoot", ETriggerState::Completed)
            .Key(EKeys::LeftMouseButton)
            .Callback([&triggered]() {
                triggered = true;
            });

        // Press mouse button
        inputManager.GetState().SetKeyState(EKeys::LeftMouseButton, true);
        Input::UpdateBindings();
        EXPECT_FALSE(triggered);

        // Release mouse button (transition from true to false -> Completed)
        inputManager.GetState().SetKeyState(EKeys::LeftMouseButton, false);
        Input::UpdateBindings();
        EXPECT_TRUE(triggered);

        Input::ClearAllBindings();
        registry.ShutdownAll();
    }

    TEST(InputMappingTests, AxisBinding) {
        ServiceRegistry registry;
        MockWindow window;
        InputManager inputManager(window);
        registry.SetInstance(inputManager);

        float moveValue = 0.0f;

        Input::BindAxis("MoveForward")
            .Key(EKeys::W, 1.0f)
            .Key(EKeys::S, -1.0f)
            .Callback([&moveValue](float val) {
                moveValue = val;
            });

        // No keys pressed
        inputManager.GetState().SetKeyState(EKeys::W, false);
        inputManager.GetState().SetKeyState(EKeys::S, false);
        Input::UpdateBindings();
        EXPECT_NEAR(moveValue, 0.0f, 0.001f);

        // Press W (positive scale)
        inputManager.GetState().SetKeyState(EKeys::W, true);
        Input::UpdateBindings();
        EXPECT_NEAR(moveValue, 1.0f, 0.001f);

        // Press S (negative scale) while holding W (results in cancellation -> 0.0f)
        inputManager.GetState().SetKeyState(EKeys::S, true);
        Input::UpdateBindings();
        EXPECT_NEAR(moveValue, 0.0f, 0.001f);

        // Release W, only hold S (-1.0f)
        inputManager.GetState().SetKeyState(EKeys::W, false);
        Input::UpdateBindings();
        EXPECT_NEAR(moveValue, -1.0f, 0.001f);

        Input::ClearAllBindings();
        registry.ShutdownAll();
    }

    TEST(InputMappingTests, BackgroundUnfocusedWindowSuppressesInput) {
        if (!glfwInit()) return;

        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
        GLFWwindow* win = glfwCreateWindow(100, 100, "UnfocusedWin", nullptr, nullptr);
        if (!win) return;

        ServiceRegistry registry;
        MockWindowWithNative window(win);
        InputManager inputManager(window);
        registry.SetInstance(inputManager);

        // Even if InputState has key pressed:
        inputManager.GetState().SetKeyState(EKeys::Space, true);
        inputManager.GetState().SetMouseButtonState(KeyCode::LeftMouseButton, true);

        // Because the window is not focused:
        EXPECT_EQ(glfwGetWindowAttrib(win, GLFW_FOCUSED), 0);
        EXPECT_FALSE(Input::IsKeyPressed(EKeys::Space));
        EXPECT_FALSE(Input::IsMouseButtonPressed(KeyCode::LeftMouseButton));
        EXPECT_FALSE(Input::IsKeyJustPressed(EKeys::Space));
        EXPECT_FALSE(Input::IsMouseButtonJustPressed(KeyCode::LeftMouseButton));

        registry.ShutdownAll();
        glfwDestroyWindow(win);
    }
}
