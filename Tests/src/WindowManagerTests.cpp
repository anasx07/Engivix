#include <gtest/gtest.h>
#include "Engivix/Core/WindowManager.h"
#include "Engivix/Events.h"

namespace {

    class WMMockWindow : public Engivix::IPlatformWindow {
    public:
        WMMockWindow(const Engivix::WindowProps& props) : m_Width(props.Width), m_Height(props.Height) {}
        ~WMMockWindow() override = default;

        void ProcessEvents() override {}
        void OnUpdate() override {}

        unsigned int GetWidth() const override { return m_Width; }
        unsigned int GetHeight() const override { return m_Height; }

        void SetTitle(const std::string& title) override { m_Title = title; }

        void SetVSync(bool enabled) override { m_VSync = enabled; }
        bool IsVSync() const override { return m_VSync; }

        void Close() override { m_Closed = true; }
        bool IsClosed() const override { return m_Closed; }

        void SetCursor(int cursorType) override {}

        void* GetNativeWindow() const override { return nullptr; }
        
        void MakeContextCurrent() override {
            m_ContextCurrentCount++;
        }

        void SetEventCallback(const EventCallbackFn& callback) override {
            m_Callback = callback;
        }

        // Mock helpers
        void FireEvent(Engivix::Event& event) {
            event.Window = this;
            if (m_Callback) {
                m_Callback(event);
            }
        }

        EventCallbackFn m_Callback;
        unsigned int m_Width = 0;
        unsigned int m_Height = 0;
        std::string m_Title;
        bool m_VSync = false;
        bool m_Closed = false;
        int m_ContextCurrentCount = 0;
    };

} // anonymous namespace

namespace Engivix {

    TEST(WindowManagerTests, SetMainWindowAndSubWindows) {
        WindowManager wm;
        
        auto mainWin = std::make_unique<WMMockWindow>(WindowProps("Main", 100, 100));
        auto* mainWinPtr = mainWin.get();
        wm.SetMainWindow(std::move(mainWin));

        EXPECT_EQ(wm.GetTotalWindowCount(), 1);
        EXPECT_EQ(&wm.GetWindow(), mainWinPtr);

        // Track callback calls
        int eventCount = 0;
        IPlatformWindow* lastEventWindow = nullptr;
        
        wm.SetEventCallback([&](Event& e) {
            eventCount++;
            lastEventWindow = e.Window;
        });

        // Trigger event on main window
        WindowCloseEvent closeEvent;
        mainWinPtr->FireEvent(closeEvent);
        EXPECT_EQ(eventCount, 1);
        EXPECT_EQ(lastEventWindow, mainWinPtr);

        // Register a sub-window manually
        auto subWin1 = std::make_shared<WMMockWindow>(WindowProps("Sub1", 200, 200));
        wm.RegisterSubWindow(subWin1);

        EXPECT_EQ(wm.GetTotalWindowCount(), 2);
        EXPECT_EQ(wm.GetSubWindows().size(), 1);

        // Sub-window should have received the event callback automatically
        WindowCloseEvent subCloseEvent;
        subWin1->FireEvent(subCloseEvent);
        EXPECT_EQ(eventCount, 2);
        EXPECT_EQ(lastEventWindow, subWin1.get());
    }

    TEST(WindowManagerTests, SetEventCallbackPropagatesToExistingSubWindows) {
        WindowManager wm;
        
        auto mainWin = std::make_unique<WMMockWindow>(WindowProps("Main", 100, 100));
        auto* mainWinPtr = mainWin.get();
        wm.SetMainWindow(std::move(mainWin));

        auto subWin = std::make_shared<WMMockWindow>(WindowProps("Sub", 200, 200));
        wm.RegisterSubWindow(subWin);

        // Set callback *after* registration
        int eventCount = 0;
        wm.SetEventCallback([&](Event& e) {
            eventCount++;
        });

        WindowCloseEvent e1;
        mainWinPtr->FireEvent(e1);
        EXPECT_EQ(eventCount, 1);

        WindowCloseEvent e2;
        subWin->FireEvent(e2);
        EXPECT_EQ(eventCount, 2);
    }

    TEST(WindowManagerTests, UnregisterSubWindow) {
        WindowManager wm;
        
        auto mainWin = std::make_unique<WMMockWindow>(WindowProps("Main", 100, 100));
        wm.SetMainWindow(std::move(mainWin));

        auto subWin = std::make_shared<WMMockWindow>(WindowProps("Sub", 200, 200));
        wm.RegisterSubWindow(subWin);
        EXPECT_EQ(wm.GetTotalWindowCount(), 2);

        wm.UnregisterSubWindow(subWin.get());
        EXPECT_EQ(wm.GetTotalWindowCount(), 1);
    }

    TEST(WindowManagerTests, SubWindowMutationDuringProcessAllEvents) {
        WindowManager wm;
        auto mainWin = std::make_unique<WMMockWindow>(WindowProps("Main", 100, 100));
        wm.SetMainWindow(std::move(mainWin));

        auto subWin1 = std::make_shared<WMMockWindow>(WindowProps("Sub1", 200, 200));
        auto subWin2 = std::make_shared<WMMockWindow>(WindowProps("Sub2", 300, 300));
        wm.RegisterSubWindow(subWin1);
        wm.RegisterSubWindow(subWin2);

        // Close subWin1 during lifecycle: ProcessAllEvents cleans it up safely without iterator invalidation
        subWin1->Close();
        EXPECT_NO_THROW(wm.ProcessAllEvents());
        EXPECT_EQ(wm.GetTotalWindowCount(), 2); // mainWin + subWin2
    }

}
