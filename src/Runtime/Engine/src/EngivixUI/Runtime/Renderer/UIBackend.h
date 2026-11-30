// UIBackend.h - EngivixUI Application singleton
//
// Manages the EngivixUI framework: window/widget hierarchy, input routing,
// and UI rendering via NVRHIUIRenderer.
//=============================================================================

#pragma once

#include <cassert>
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include <deque>
#include <nlohmann/json.hpp>
#include <glm/glm.hpp>

#include "EngivixUI/Runtime/Core/Styles/AllStyles.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "EngivixUI/Runtime/Core/Interfaces/IWindowHost.h"
#include "EngivixUI/Runtime/Core/Interfaces/IDockSystemHost.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Engivix/Window.h"
#include "Engivix/Events.h"
#include "Engivix/Core.h"

namespace Engivix { class WindowManager; }

namespace Engivix::UI {

// Forward declarations
class SWidget;
class NVRHIUIRenderer;
class FWindowManager;
class FInputRouter;

// VkCursorType and VkFocusDirection replaced by ECursorType/EFocusDirection in InputTypes.h

//-----------------------------------------------------------------------------
// UIBackend - EngivixUI framework singleton
//-----------------------------------------------------------------------------
class ENGIVIX_API UIBackend : public UIApplication {
public:
    static FStyleTheme& currentTheme() {
        return Theme::get();
    }
    
    ~UIBackend();
    
    //-------------------------------------------------------------------------
    // Initialization
    //-------------------------------------------------------------------------
    
    //-------------------------------------------------------------------------
    // Initialization
    //-------------------------------------------------------------------------
    
    bool init();
    void shutdown();
    bool initFont(const std::string& fontPath, float fontSize);

    void setWindowManager(Engivix::WindowManager* windowManager) { m_engineWindowManager = windowManager; }
    
    //-------------------------------------------------------------------------
    // Widget management
    //-------------------------------------------------------------------------
    
    void setRootWidget(Ref<SWidget> root);
    Ref<SWidget> getRootWidget() const override;
    
    void addWindow(Ref<SWidget> window) override;
    void removeWindow(Ref<SWidget> window) override;
    const std::vector<Ref<SWidget>>& getWindows() const override;
    glm::vec2 getHostWindowSize() const override;
    void quit() override;
    
    // IDockSystemHost implementation
    std::shared_ptr<Engivix::IPlatformWindow> createDockWindow(const std::string& title, int width, int height) override;
    
    // UIApplication native window
    std::shared_ptr<Engivix::IPlatformWindow> createNativeWindow(const std::string& title, int width, int height) override {
        return createDockWindow(title, width, height);
    }
    
    // Native Windows — delegates to engine's WindowManager
    const std::vector<std::shared_ptr<Engivix::IPlatformWindow>>& getNativeWindows() const override;

    // Multi-Viewport Support
    void setViewportRootWidget(Engivix::IPlatformWindow* window, Ref<SWidget> rootWidget) override;
    Ref<SWidget> getViewportRootWidget(Engivix::IPlatformWindow* window) const override;

    // Concrete texture creation factory implementation
    std::shared_ptr<UITexture> createTexture(int width, int height, const unsigned char* data) override;

    void setQuitHandler(std::function<void()> handler) { m_quitHandler = handler; }
    
    //-------------------------------------------------------------------------
    // Per-frame update
    //-------------------------------------------------------------------------
    
    /// Tick the application (updates animations, inputs, layout)
    void tick(float deltaTime);
    
    /// Phase 1: Build UI frame (CPU) - Updates layout and generates draw commands.
    /// Call this BEFORE the render pass.
    void buildFrame(const glm::vec2& screenSize);

    /// Phase 2: Render UI frame (GPU) - Submits draw commands to command buffer.
    /// Call this INSIDE the render pass.
    void renderFrame();

    /// Legacy draw (deprecated)
    void draw(const glm::vec2& screenSize);
    
    /// Prepare textures for rendering (must be called OUTSIDE render pass)
    void prepareTextures();



    // Execute offscreen render passes (call before main render pass)
    void renderOffscreen();

    // Register a custom render pass to execute before the UI pass (e.g. for RTT)
    // Returns a handle ID
    uint32_t addOffscreenPass(std::function<void()> pass);
    void removeOffscreenPass(uint32_t id);
    
    
    //-------------------------------------------------------------------------
    // Input handling
    //-------------------------------------------------------------------------
    
    bool onMouseMove(const glm::vec2& pos, Engivix::IPlatformWindow* activeWindow = nullptr);
    bool onMouseButtonDown(EKeys button, const glm::vec2& pos, EInputMods mods = EInputMods::None, Engivix::IPlatformWindow* activeWindow = nullptr);
    bool onMouseButtonUp(EKeys button, const glm::vec2& pos, EInputMods mods = EInputMods::None, Engivix::IPlatformWindow* activeWindow = nullptr);
    bool onMouseScroll(float delta);
    bool onKeyDown(EKeys key, EInputMods mods);
    bool onKeyUp(EKeys key, EInputMods mods);
    bool onCharInput(unsigned int codepoint);
    
    // --- EventBus Slots ---
    void OnWindowClose(const WindowCloseEvent& e);
    void OnWindowDrop(const WindowDropEvent& e);
    void OnMouseMoved(const MouseMovedEvent& e);
    void OnMouseButtonPressed(const MouseButtonPressedEvent& e);
    void OnMouseButtonReleased(const MouseButtonReleasedEvent& e);
    void OnMouseScrolled(const MouseScrolledEvent& e);
    void OnKeyPressed(const KeyPressedEvent& e);
    void OnKeyReleased(const KeyReleasedEvent& e);
    void OnKeyTyped(const KeyTypedEvent& e);
    
    //-------------------------------------------------------------------------
    // Cursor management
    //-------------------------------------------------------------------------
    
    void requestCursor(ECursorType cursor) override;
    void resetCursor() override;
    void setMousePosition(const glm::vec2& pos) override;
    ECursorType getRequestedCursor() const { return m_requestedCursor; }
    
private:
    // Engivix::UI::EKeys and Engivix::UI::EInputMods are aliases for Engivix::KeyCode / InputMod (see KeyCodes.h)
    
    //-------------------------------------------------------------------------
    // Focus management
    //-------------------------------------------------------------------------
    
    void setFocus(Ref<SWidget> widget);
    void clearFocus();
    Ref<SWidget> getFocusedWidget() const;
    
    void focusNext();
    void focusPrevious();
    void navigateFocus(EFocusDirection direction);

    public:
    //-------------------------------------------------------------------------
    // DPI / High DPI Support
    //-------------------------------------------------------------------------

    // Get the current DPI scale factor (1.0 = 96 DPI / standard)
    // 150% DPI = 1.5, 200% DPI = 2.0, etc.
    float getDPIScaleFactor() const override { return m_dpiScaleFactor; }

    // Update DPI scale factor (called when window DPI changes)
    void updateDPIScaleFactor(float scaleFactor);

    // Enable DPI awareness on Windows (call during init)
    void enableDPIAwareness();

    // --- Tab History ---
    virtual void recordClosedTab(const nlohmann::json& tabState) override;
    virtual void restoreLastClosedTab() override;
    virtual void registerTabRestorer(std::function<void(const nlohmann::json&)> restorer) override;

    // --- Focus Management ---
    virtual void reportNodeFocused(const Ref<SDockNode>& node) override;
    virtual bool isNodeFocused(const class SDockNode* node) const override;

    //-------------------------------------------------------------------------
    // Cursor management
    //-------------------------------------------------------------------------
    
    
public:
    //-------------------------------------------------------------------------
    // Accessors
    //-------------------------------------------------------------------------
    
    std::weak_ptr<IDockSystemHost> getDockHostPtr();
    void* getDevice() const { return nullptr; }
    IUIRenderer* getRenderer() const { return (IUIRenderer*)m_renderer.get(); }
    virtual IUIRenderer* getUIRenderer() const override { return (IUIRenderer*)m_renderer.get(); }
    FInputRouter* getInputRouter() const override { return m_inputRouter.get(); }
    std::shared_ptr<IFontRenderer> getFontRenderer() const override { return m_fontRenderer; }
    bool isInitialized() const { return m_initialized; }
    bool switchToNVRHIRenderer();
    void setUIRenderer(std::unique_ptr<IUIRenderer> renderer);

public:
    UIBackend();
    
    // Non-copyable
    UIBackend(const UIBackend&) = delete;
    UIBackend& operator=(const UIBackend&) = delete;
    
private:
    // Core systems
    std::unique_ptr<IUIRenderer> m_renderer;
    std::unique_ptr<FWindowManager> m_windowManager;
    std::unique_ptr<FInputRouter> m_inputRouter;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;

    // Input System Consumer Handles (Stubbed)
    uint32_t m_keyConsumerHandle = 0;
    uint32_t m_mouseBtnConsumerHandle = 0;
    uint32_t m_mouseMoveConsumerHandle = 0;
    uint32_t m_scrollConsumerHandle = 0;
    uint32_t m_charConsumerHandle = 0;

    // Root widget reference (for DPI updates)
    WeakRef<SWidget> m_rootWidget;
    
    // WeakPtr compatible singleton wrapper for IDockSystemHost
    std::shared_ptr<IDockSystemHost> m_dockHostWrapper;
    
    // Device & Instance reference (Stubbed)
    void* m_instance = nullptr;
    void* m_device = nullptr;
    void* m_renderPass = nullptr;
    
    // State
    bool m_initialized = false;
    ECursorType m_requestedCursor = ECursorType::Arrow;
    glm::vec2 m_lastScreenSize{0, 0};

    // DPI / High DPI support
    float m_dpiScaleFactor = 1.0f;  // Default to standard 96 DPI
    
    std::function<void()> m_quitHandler;
    
    // Offscreen render passes
    struct OffscreenPass {
        uint32_t id;
        std::function<void()> callback;
    };
    std::vector<OffscreenPass> m_offscreenPasses;
    uint32_t m_nextPassId = 1;

    // Hot-reloading
    float m_styleReloadTimer = 0.0f;
    const float STYLE_RELOAD_INTERVAL = 1.0f; // Check every 1 second

    // Tab History
    std::deque<nlohmann::json> m_tabHistory;
    const size_t MAX_HISTORY_SIZE = 20;
    std::function<void(const nlohmann::json&)> m_tabRestorer;

    Ref<SWidget> m_focusedDockNode;

    Engivix::WindowManager* m_engineWindowManager = nullptr;
    std::unordered_map<Engivix::IPlatformWindow*, Ref<SWidget>> m_viewportRootWidgets;
};


} // namespace Engivix::UI






