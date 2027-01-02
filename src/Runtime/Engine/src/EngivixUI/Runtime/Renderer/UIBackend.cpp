//=============================================================================
// UIBackend.cpp - Vulkan EngivixUI Application implementation
//=============================================================================

// Windows DPI awareness support
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellscalingapi.h>
#endif

#include <cassert>
#include <algorithm>
#include "UIBackend.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Input.h"
#include "EngineUIRenderer.h"
#include "NVRHIUIRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "MSDFFontRenderer.h"
#include "Engivix/Window.h"
#include "EngivixUI/Runtime/Managers/LayoutManager.h"
#include "Engivix/Core/WindowManager.h"
#include "Engivix/Core/EventBus.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Application.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIFileSystem.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIInputProvider.h"
#include "EngivixUI/Runtime/Input/CursorManager.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "Managers/PopupManager.h"
#include "Managers/WindowManager.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
// #include "VulkanFontRenderer.h"
#include "Widgets/Window/SWindow.h"
#include "EngivixUI/Runtime/Core/Styles/StyleEngine.h"
#include <algorithm>
#include <iostream>
#include <glm/gtc/matrix_transform.hpp>


namespace Engivix::UI {

namespace {
    class EngivixVFSAdapter final : public IUIFileSystem {
    public:
        std::vector<uint8_t> ReadFile(const std::string& path) const override {
            return VFS::ReadFile(path);
        }
        std::string Resolve(const std::string& path) const override {
            return VFS::Resolve(path);
        }
        std::string GetProjectRoot() const override {
            return VFS::GetActiveProjectRoot();
        }
    };

    EngivixVFSAdapter& GetEngivixVFSAdapter() {
        static EngivixVFSAdapter s_Adapter;
        return s_Adapter;
    }

    class EngivixInputAdapter final : public IUIInputProvider {
    public:
        bool IsApplicationFocused() const override { return Input::IsApplicationFocused(); }
        bool HasKeyboardMouseActivity() const override { return Input::HasKeyboardMouseActivity(); }
        bool IsGamepadConnected(int slot) const override { return Input::IsGamepadConnected(slot); }
        bool IsGamepadButtonPressed(int slot, int button) const override { return Input::IsGamepadButtonPressed(slot, button); }
        float GetGamepadAxis(int slot, int axis) const override { return Input::GetGamepadAxis(slot, axis); }
        std::string GetGamepadName(int slot) const override { return Input::GetGamepadName(slot); }
        std::vector<KeyCode> GetActionKeys(const std::string& actionName) const override { return Input::GetActionKeys(actionName); }
        std::vector<int> GetActionGamepadButtons(const std::string& actionName) const override { return Input::GetActionGamepadButtons(actionName); }
        std::string GetClipboardText() const override { return Input::GetClipboardText(); }
        void SetClipboardText(const std::string& text) override { Input::SetClipboardText(text); }
    };

    EngivixInputAdapter& GetEngivixInputAdapter() {
        static EngivixInputAdapter s_Adapter;
        return s_Adapter;
    }
}



//=============================================================================
// UIBackend Implementation
//=============================================================================

UIBackend::UIBackend() {
    m_windowManager = std::make_unique<FWindowManager>();
    m_inputRouter = std::make_unique<FInputRouter>();
}

UIBackend::~UIBackend() {
    shutdown();
}

// Implement DockHost accessor
std::weak_ptr<IDockSystemHost> UIBackend::getDockHostPtr() {
    if (!m_dockHostWrapper) {
        m_dockHostWrapper = std::shared_ptr<IDockSystemHost>(this, [](IDockSystemHost*){});
    }
    return m_dockHostWrapper;
}

bool UIBackend::init() {
    if (m_initialized) return true;

    // Enable DPI awareness before any rendering setup
    enableDPIAwareness();
    UILogger::init(); // Initialize UI logger (subsystem of central Engivix.log)
    UILogger::setMinLevel(UILogLevel::Info); // Enable verbose logging
    UILogger::info("UIBackend::init - EngivixUI System Initializing...");
    
    // Install Engivix::VFS, TaskScheduler, and Engivix::Input adapters so EngivixUI_Core stays decoupled
    SetUIFileSystem(&GetEngivixVFSAdapter());
    SetUIInputProvider(&GetEngivixInputAdapter());
    SetUIAsyncDispatcher([](std::function<void()> task) {
        TaskScheduler::Get().Enqueue(std::move(task));
    });

    // Wire up the base application singleton for the rest of the UI framework
    UIApplication::setInstance(this);

    m_instance = nullptr;
    m_device = nullptr;
    m_renderPass = nullptr; 
    
    Engivix::Application::ReportBootProgress(0.19f, "Compiling Slate UI Shaders (Renderer2D_UI.hlsl)...");
    auto nvrhiRenderer = std::make_unique<NVRHIUIRenderer>();
    if (nvrhiRenderer->Init()) {
        m_renderer = std::move(nvrhiRenderer);
        UILogger::info("UIBackend::init - EngivixUI running on NVRHI (Direct3D 11/12 & Vulkan).");
    } else {
        m_renderer = std::make_unique<EngineUIRenderer>();
        UILogger::info("UIBackend::init - EngivixUI falling back to EngineUIRenderer.");
    }
    m_fontRenderer = std::make_shared<MSDFFontRenderer>();
    FontManager::get().setFont(m_fontRenderer);
    Engivix::Application::ReportBootProgress(0.22f, "Loaded MSDF Font Atlas (Roboto Medium)...");

    // Initialize Icon Library only for the Editor (games use game-specific UI and fonts, avoiding scanning 2000+ editor icons)
    if (Engivix::Application::Get().IsEditor()) {
        Engivix::Application::ReportBootProgress(0.24f, "Scanning 2,800+ UI Icons in Virtual File System...");
        IconLibrary::get().init({20, 32, 128});
    }
    
    m_initialized = true;

    if (Service<EventBus>::IsRegistered()) {
        auto& dispatcher = Service<EventBus>::Get().GetDispatcher();
        dispatcher.sink<WindowCloseEvent>().connect<&UIBackend::OnWindowClose>(this);
        dispatcher.sink<WindowDropEvent>().connect<&UIBackend::OnWindowDrop>(this);
        dispatcher.sink<MouseMovedEvent>().connect<&UIBackend::OnMouseMoved>(this);
        dispatcher.sink<MouseButtonPressedEvent>().connect<&UIBackend::OnMouseButtonPressed>(this);
        dispatcher.sink<MouseButtonReleasedEvent>().connect<&UIBackend::OnMouseButtonReleased>(this);
        dispatcher.sink<MouseScrolledEvent>().connect<&UIBackend::OnMouseScrolled>(this);
        dispatcher.sink<KeyPressedEvent>().connect<&UIBackend::OnKeyPressed>(this);
        dispatcher.sink<KeyReleasedEvent>().connect<&UIBackend::OnKeyReleased>(this);
        dispatcher.sink<KeyTypedEvent>().connect<&UIBackend::OnKeyTyped>(this);
    }

    return true;
}

std::shared_ptr<Engivix::IPlatformWindow> UIBackend::createDockWindow(const std::string& title, int width, int height) {
    if (!m_engineWindowManager) return nullptr;

    Engivix::WindowProps props{title, static_cast<unsigned int>(std::max(1, width)), static_cast<unsigned int>(std::max(1, height))};
    return m_engineWindowManager->CreateSubWindow(props);
}

const std::vector<std::shared_ptr<Engivix::IPlatformWindow>>& UIBackend::getNativeWindows() const {
    if (m_engineWindowManager) return m_engineWindowManager->GetSubWindows();
    static std::vector<std::shared_ptr<Engivix::IPlatformWindow>> empty;
    return empty;
}

void UIBackend::removeWindow(Ref<SWidget> window) {
    if (m_windowManager) m_windowManager->removeWindow(window);
}

const std::vector<Ref<SWidget>>& UIBackend::getWindows() const {
    static const std::vector<Ref<SWidget>> empty;
    return m_windowManager ? m_windowManager->getWindows() : empty;
}

glm::vec2 UIBackend::getHostWindowSize() const {
    if (m_lastScreenSize.x > 0 && m_lastScreenSize.y > 0) {
        return m_lastScreenSize;
    }
    
    // Fallback if buildFrame hasn't run yet
    return {1280.0f, 720.0f}; 
}

void UIBackend::quit() {
    if (m_quitHandler) m_quitHandler();
}

void UIBackend::shutdown() {
    UILogger::info(std::format("UIBackend[ptr={}]::shutdown - Cleaning up...", (void*)this));
    if (!m_initialized) return;
    
    if (Service<EventBus>::IsRegistered()) {
        auto& dispatcher = Service<EventBus>::Get().GetDispatcher();
        dispatcher.sink<WindowCloseEvent>().disconnect(this);
        dispatcher.sink<WindowDropEvent>().disconnect(this);
        dispatcher.sink<MouseMovedEvent>().disconnect(this);
        dispatcher.sink<MouseButtonPressedEvent>().disconnect(this);
        dispatcher.sink<MouseButtonReleasedEvent>().disconnect(this);
        dispatcher.sink<MouseScrolledEvent>().disconnect(this);
        dispatcher.sink<KeyPressedEvent>().disconnect(this);
        dispatcher.sink<KeyReleasedEvent>().disconnect(this);
        dispatcher.sink<KeyTypedEvent>().disconnect(this);
    }

    UIApplication::setInstance(nullptr);
    
    // Clear functional state
    if (m_inputRouter) {
        m_inputRouter->clearFocus();
    }
    
    // Clearing root widget and windows
    if (m_windowManager) {
        m_windowManager->setRootWidget(nullptr);
    }
    
    // Native windows are owned by the engine's WindowManager; no explicit cleanup needed.
    
    if (m_renderer) {
        m_renderer->shutdown();
        m_renderer.reset();
    }
    
    // Clear font manager reference
    FontManager::get().setFont(nullptr);
    
    m_offscreenPasses.clear();
    m_initialized = false;
}

bool UIBackend::initFont(const std::string& fontPath, float fontSize) {
    return false;
}

void UIBackend::setRootWidget(Ref<SWidget> root) {
    // Clear stale input routing state (focus, capture, hover, active drag) from the previous screen
    if (m_rootWidget.lock() != root && m_inputRouter) {
        m_inputRouter->cancelDrag();
        m_inputRouter->releaseMouse();
        m_inputRouter->clearFocus();
        m_inputRouter->clearHover();
    }

    // Track root widget for DPI updates
    m_rootWidget = root;
    if (root) {
        root->setNativeWindowContextOverride(this);
    }

    if (m_windowManager) {
        m_windowManager->setRootWidget(root);
    }

    if (root && m_lastScreenSize.x > 0.0f && m_lastScreenSize.y > 0.0f) {
        Geometry rootGeo = root->getGeometry();
        rootGeo.render.size = m_lastScreenSize;
        rootGeo.render.absolutePosition = {0, 0};
        rootGeo.render.scale = m_dpiScaleFactor;
        rootGeo.render.isValid = true;
        root->setGeometry(rootGeo);
        root->invalidateLayout();
    }
    
    // Clear texture cache to prevent stale descriptor sets from previous screen
    if (m_renderer) {
        m_renderer->clearTextureCache();
    }
}

Ref<SWidget> UIBackend::getRootWidget() const {
    return m_windowManager ? m_windowManager->getRootWidget() : nullptr;
}

void UIBackend::addWindow(Ref<SWidget> window) {
    if (!m_windowManager) return;
    
    // Inject host interface
    if (auto win = dynamic_pointer_cast<SWindow>(window)) {
        win->setHost(this);
    }
    
    m_windowManager->addWindow(window);
}

void UIBackend::tick(float deltaTime) {
    try {
        if (m_windowManager) {
            m_windowManager->tick(deltaTime);
        }

        // Tick subwindow (viewport) root widgets
        for (auto& win : getNativeWindows()) {
            if (win && !win->IsClosed()) {
                auto rootWidget = getViewportRootWidget(win.get());
                if (rootWidget) {
                    rootWidget->tick(deltaTime);
                }
            }
        }
        
        // Native window lifecycle is managed by the engine's WindowManager.

        if (m_inputRouter) {
            m_inputRouter->tick(deltaTime);
        }
        
        // Tick popups for animations/logic
        PopupManager::get().tick(deltaTime);

        // Hot-reloading check
        m_styleReloadTimer += deltaTime;
        if (m_styleReloadTimer >= STYLE_RELOAD_INTERVAL) {
            m_styleReloadTimer = 0.0f;
            
            static uint64_t lastRevision = StyleEngine::get().revision();
            StyleEngine::get().reloadWatchedSheets();
            
            uint64_t currentRevision = StyleEngine::get().revision();
            if (currentRevision != lastRevision) {
                lastRevision = currentRevision;
                // Force full repaint and layout invalidation
                if (m_windowManager) {
                    auto root = m_windowManager->getRootWidget();
                    if (root) {
                        root->invalidateLayout();
                    }
                    
                    if (m_renderer) {
                        m_renderer->InvalidateRegion({0, 0, 10000.0f, 10000.0f});
                    }
                }

                // Native windows in the new architecture don't store widget hierarchies directly
                // within the IWindow interface. The docking system should handle their invalidation.
            }
        }
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during UIBackend::tick: {}", e.what());
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during UIBackend::tick");
    }
}

void UIBackend::buildFrame(const glm::vec2& screenSize) {
    if (!m_initialized || !m_renderer || !m_windowManager) return;

    // Safety: Don't render if screen size is zero
    if (screenSize.x <= 0.001f || screenSize.y <= 0.001f) return;

    m_lastScreenSize = screenSize;

    // 1. Layout Pass
    try {
        m_windowManager->arrange(screenSize, m_dpiScaleFactor);
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during windowManager->arrange: {}", e.what());
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during windowManager->arrange");
    }

    // 2. Setup rendering
    glm::mat4 projection = glm::ortho(0.0f, screenSize.x, screenSize.y, 0.0f, -1.0f, 1.0f);

    m_renderer->setViewport(screenSize.x, screenSize.y);
    m_renderer->setDPIScale(m_dpiScaleFactor);

    // Granular Retained-Mode Dirty Tracking:
    // SWidget::tick() and SWidget::invalidate() push exact per-widget dirty regions
    // (rather than nuking the entire 10000x10000 screen whenever any widget needs ticking).

    try {
        m_renderer->beginFrame(projection);
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during renderer->beginFrame: {}", e.what());
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during renderer->beginFrame");
    }
    
    // 3. Paint Pass
    // Draw Root
    auto root = m_windowManager->getRootWidget();
    if (root) {
        try {
            Geometry rootGeo{{0,0}, screenSize};
            rootGeo.render.scale = m_dpiScaleFactor;
            m_renderer->DrawTree(root, rootGeo);
        } catch (const std::exception& e) {
            UILogger::error("CRITICAL: Exception during DrawTree root: {}", e.what());
        } catch (...) {
            UILogger::error("CRITICAL: Unknown exception during DrawTree root");
        }
    }
    
    // Draw Windows
    const auto& windows = m_windowManager->getWindows();
    for (size_t i = 0; i < windows.size(); ++i) {
        if (windows[i]) {
            try {
                Geometry winGeo{{0,0}, screenSize};
                winGeo.render.scale = m_dpiScaleFactor;
                m_renderer->DrawTree(windows[i], winGeo);
            } catch (const std::exception& e) {
                UILogger::error("CRITICAL: Exception during DrawTree window[{}]: {}", i, e.what());
            } catch (...) {
                UILogger::error("CRITICAL: Unknown exception during DrawTree window[{}]", i);
            }
        }
    }
    
    // Layout and draw popups
    try {
        m_renderer->resetClipping();
        m_renderer->setRenderLayer(RenderLayer::Popup);
        PopupManager::get().layout(screenSize, this);
        PaintContext popupContext{ *m_renderer, Geometry{{0,0}, screenSize} };
        PopupManager::get().drawAll(popupContext, this);
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during popups: {}", e.what());
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during popups");
    }
    
    // Draw drag preview
    if (m_inputRouter && m_inputRouter->isDragging()) {
        try {
            m_renderer->setRenderLayer(RenderLayer::Cursor);
            auto dragOp = m_inputRouter->getActiveDragOperation();
            auto preview = dragOp ? dragOp->getVisualPreview() : nullptr;
            
            if (preview) {
                glm::vec2 mousePos = m_inputRouter->getLastMousePosition();
                glm::vec2 previewSize = preview->getDesiredSize();
                
                Geometry previewGeo;
                previewGeo.render.absolutePosition = mousePos - previewSize * 0.5f;
                previewGeo.render.size = previewSize;
                previewGeo.render.scale = m_dpiScaleFactor;
                preview->arrangeChildren(previewGeo);
                
                PaintContext previewContext{ *m_renderer, previewGeo };
                
                float alpha = m_inputRouter->isValidDropTarget() ? 0.7f : 0.4f;
                m_renderer->setGlobalAlpha(alpha);
                
                preview->onPaint(previewContext);
                
                m_renderer->setGlobalAlpha(1.0f);
            }
        } catch (const std::exception& e) {
            UILogger::error("CRITICAL: Exception during drag preview: {}", e.what());
        } catch (...) {
            UILogger::error("CRITICAL: Unknown exception during drag preview");
        }
    }

    // 4. Finalize - flush all collected geometry to GPU
    try {
        m_renderer->endFrame();
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during renderer->endFrame: {}", e.what());
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during renderer->endFrame");
    }
}

void UIBackend::renderFrame() {
}

void UIBackend::draw(const glm::vec2& screenSize) {
    // 1. Build and render the main window frame
    buildFrame(screenSize);
    renderFrame();

    // 2. Build and render all sub-viewports
    for (auto& win : getNativeWindows()) {
        if (win && !win->IsClosed()) {
            auto rootWidget = getViewportRootWidget(win.get());
            if (rootWidget) {
                // Switch context to this viewport's window
                win->MakeContextCurrent();

                // Clear background of the viewport window
                if (GraphicsAPI::GetImpl()) {
                    RenderCommand::SetClearColor(glm::vec4(0.15f, 0.15f, 0.15f, 1.0f));
                    RenderCommand::Clear();
                }

                glm::vec2 size = { win->GetWidth(), win->GetHeight() };

                // Handle arrangement/layout for this viewport root widget
                Geometry rootGeo = rootWidget->getGeometry();
                if (rootGeo.size() != size || !rootGeo.isRenderValid()) {
                    rootGeo.render.size = size;
                    rootGeo.render.absolutePosition = {0, 0};
                    rootGeo.render.scale = m_dpiScaleFactor;
                    rootGeo.render.isValid = true;
                    rootWidget->setGeometry(rootGeo);
                    rootWidget->invalidateLayout();
                }
                LayoutManager::get().processLayout();

                // Build projection matrix and set viewport
                glm::mat4 projection = glm::ortho(0.0f, size.x, size.y, 0.0f, -1.0f, 1.0f);
                m_renderer->setViewport(size.x, size.y);
                m_renderer->setDPIScale(m_dpiScaleFactor);
                m_renderer->beginFrame(projection);

                // Draw the widget tree for this viewport
                Geometry viewGeo{{0,0}, size};
                viewGeo.render.scale = m_dpiScaleFactor;
                m_renderer->DrawTree(rootWidget, viewGeo);

                // Flush and swap buffers for the sub-viewport
                m_renderer->endFrame();
            }
        }
    }

    // 3. Restore Main Window OpenGL Context
    if (m_engineWindowManager) {
        m_engineWindowManager->GetWindow().MakeContextCurrent();
    }
}

void UIBackend::prepareTextures() {
}



//-----------------------------------------------------------------------------
// Input handling (Delegation)
//-----------------------------------------------------------------------------

bool UIBackend::onMouseMove(const glm::vec2& pos, Engivix::IPlatformWindow* activeWindow) {
    try {
        if (Engivix::Input::IsCursorLocked()) {
            if (m_inputRouter) {
                m_inputRouter->onMouseMove(pos, nullptr);
            }
            return false;
        }

        Ref<SWidget> hovered = nullptr;
        bool isMainWindow = true;
        if (m_engineWindowManager && activeWindow) {
            isMainWindow = (activeWindow == &m_engineWindowManager->GetWindow());
        }

        if (!isMainWindow && activeWindow) {
            auto rootWidget = getViewportRootWidget(activeWindow);
            if (rootWidget) {
                hovered = rootWidget->hitTestChildren(pos);
            }
        } else {
            // Check Popups first (Reverse Z-Order Input)
            hovered = PopupManager::get().hitTest(pos);
            
            if (!hovered && m_windowManager) {
                hovered = m_windowManager->hitTest(pos);
            }
        }
        
        bool handled = false;
        if (m_inputRouter) {
            handled = m_inputRouter->onMouseMove(pos, hovered);
        }

        // --- Cursor update - sync widget cursor request to application state ---
        // This allows main loop to pick up the cursor change during updateCursor()
        Ref<SWidget> cursorWidget = hovered;
        if (m_inputRouter) {
            if (auto captured = m_inputRouter->getCapturedWidget()) {
                cursorWidget = captured;
            }
        }

        if (cursorWidget) {
            requestCursor(cursorWidget->getEffectiveCursor());
        } else {
            resetCursor();
        }
        
        return handled;
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during UIBackend::onMouseMove: {}", e.what());
        throw;
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during UIBackend::onMouseMove");
        throw;
    }
}

bool UIBackend::onMouseButtonDown(EKeys button, const glm::vec2& pos, EInputMods mods, Engivix::IPlatformWindow* activeWindow) {
    if (Engivix::Input::IsCursorLocked()) {
        return false;
    }
    Ref<SWidget> clickedWidget = nullptr;
        bool isMainWindow = true;
        if (m_engineWindowManager && activeWindow) {
            isMainWindow = (activeWindow == &m_engineWindowManager->GetWindow());
        }

        if (!isMainWindow && activeWindow) {
            auto rootWidget = getViewportRootWidget(activeWindow);
            if (rootWidget) {
                clickedWidget = rootWidget->hitTestChildren(pos);
            }
        } else {
            clickedWidget = PopupManager::get().hitTest(pos);
            if (!clickedWidget && m_windowManager) {
                clickedWidget = m_windowManager->hitTest(pos);
            }
        }
        
        // Bring clicked window to front (Z-order)
        if (clickedWidget && m_windowManager) {
            Ref<SWidget> current = clickedWidget;
            while (current) {
                const auto& windows = m_windowManager->getWindows();
                auto it = std::find(windows.begin(), windows.end(), current);
                if (it != windows.end()) {
                    m_windowManager->bringToFront(current);
                    break;
                }
                current = current->getParent();
            }
        }
        
        // Always dismiss open popups based on the resolved clicked widget
        PopupManager::get().dismissOpenPopups(clickedWidget);
        
        Ref<SWidget> hovered = clickedWidget;
        if (m_inputRouter) {
            return m_inputRouter->onMouseButtonDown(button, pos, hovered, mods);
        }
        return false;
}

bool UIBackend::onMouseButtonUp(EKeys button, const glm::vec2& pos, EInputMods mods, Engivix::IPlatformWindow* activeWindow) {
    if (Engivix::Input::IsCursorLocked()) {
        return false;
    }
    if (m_inputRouter) {
        return m_inputRouter->onMouseButtonUp(button, pos, mods);
    }
    return false;
}

bool UIBackend::onMouseScroll(float delta) {
    try {
        if (Engivix::Input::IsCursorLocked()) {
            return false;
        }
        if (m_inputRouter) {
            return m_inputRouter->onMouseScroll(delta);
        }
        return false;
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during UIBackend::onMouseScroll: {}", e.what());
        throw;
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during UIBackend::onMouseScroll");
        throw;
    }
}

bool UIBackend::onKeyDown(EKeys key, EInputMods mods) {
    try {
        if (Engivix::Input::IsCursorLocked() && (!m_inputRouter || !m_inputRouter->isConsumingTextInput())) {
            return false;
        }
        if (m_inputRouter) {
            return m_inputRouter->onKeyDown(key, mods);
        }
        return false;
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during UIBackend::onKeyDown: {}", e.what());
        throw;
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during UIBackend::onKeyDown");
        throw;
    }
}

bool UIBackend::onKeyUp(EKeys key, EInputMods mods) {
    try {
        if (Engivix::Input::IsCursorLocked() && (!m_inputRouter || !m_inputRouter->isConsumingTextInput())) {
            return false;
        }
        if (m_inputRouter) {
            return m_inputRouter->onKeyUp(key, mods);
        }
        return false;
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during UIBackend::onKeyUp: {}", e.what());
        throw;
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during UIBackend::onKeyUp");
        throw;
    }
}

// ----------------------------------------------------------------------------
// Input Mapping
// ----------------------------------------------------------------------------

// Input handling is now delegated to InputMapper static calls in onKeyDown/onKeyUp
// Helper methods removed in favor of Input/InputMapper.h

bool UIBackend::onCharInput(unsigned int codepoint) {
    try {
        if (m_inputRouter) {
            return m_inputRouter->onCharInput(codepoint);
        }
        return false;
    } catch (const std::exception& e) {
        UILogger::error("CRITICAL: Exception during UIBackend::onCharInput: {}", e.what());
        throw;
    } catch (...) {
        UILogger::error("CRITICAL: Unknown exception during UIBackend::onCharInput");
        throw;
    }
}

//-----------------------------------------------------------------------------
// Focus management
//-----------------------------------------------------------------------------

void UIBackend::setFocus(Ref<SWidget> widget) {
    if (m_inputRouter) {
        m_inputRouter->setFocus(widget);
    }
}

void UIBackend::clearFocus() {
    if (m_inputRouter) {
        m_inputRouter->clearFocus();
    }
}

Ref<SWidget> UIBackend::getFocusedWidget() const {
    return m_inputRouter ? m_inputRouter->getFocusedWidget() : nullptr;
}

void UIBackend::focusNext() {
    if (m_inputRouter && m_windowManager) {
        m_inputRouter->focusNext(m_windowManager->getRootWidget());
    }
}

void UIBackend::focusPrevious() {
    if (m_inputRouter && m_windowManager) {
        m_inputRouter->focusPrevious(m_windowManager->getRootWidget());
    }
}

void UIBackend::navigateFocus(EFocusDirection direction) {
    if (direction == EFocusDirection::Down || direction == EFocusDirection::Right) {
        focusNext();
    } else {
        focusPrevious();
    }
}

//=============================================================================
// DPI / High DPI Support Implementation
//=============================================================================

void UIBackend::enableDPIAwareness() {
#ifdef _WIN32
    static bool s_dpiInitialized = false;
    if (s_dpiInitialized) return;
    s_dpiInitialized = true;

    // Enable Per-Monitor DPI Awareness V2 for Windows 10 1703+
    // This allows the application to handle DPI changes dynamically
    // and render crisply on high-DPI displays (150%, 200%, etc.)

    // Try Per-Monitor V2 first (best for Windows 10+)
    HMODULE shcore = LoadLibraryA("shcore.dll");
    if (shcore) {
        typedef HRESULT(WINAPI* SetProcessDpiAwarenessFunc)(PROCESS_DPI_AWARENESS);
        SetProcessDpiAwarenessFunc SetProcessDpiAwarenessPtr =
            (SetProcessDpiAwarenessFunc)GetProcAddress(shcore, "SetProcessDpiAwareness");

        if (SetProcessDpiAwarenessPtr) {
            // Per-Monitor Aware V2 is the best option for mixed-DPI scenarios
            // PROCESS_PER_MONITOR_DPI_AWARE = 2
            SetProcessDpiAwarenessPtr((PROCESS_DPI_AWARENESS)2);
        }
        FreeLibrary(shcore);
    }

    // Fallback for older Windows versions
    // This sets the process as DPI-aware (system-wide, not per-monitor)
    // Note: SetProcessDPIAware is deprecated but still works as fallback
#endif

    UILogger::info("DPI Awareness enabled for High DPI display support");
}

void UIBackend::updateDPIScaleFactor(float scaleFactor) {
    if (scaleFactor <= 0.0f) {
        UILogger::warn("Invalid DPI scale factor: {:.2f}. Using default 1.0", scaleFactor);
        scaleFactor = 1.0f;
    }

    float oldScale = m_dpiScaleFactor;
    m_dpiScaleFactor = scaleFactor;

    // If scale factor changed significantly, trigger font reload
    if (std::abs(oldScale - scaleFactor) > 0.01f) {
        UILogger::info("DPI scale factor changed: {:.2f} -> {:.2f} ({}% DPI)",
            oldScale, scaleFactor, static_cast<int>(scaleFactor * 100));

        // Trigger layout invalidation for all widgets
        auto root = m_rootWidget.lock();
        if (root) {
            root->invalidateLayout();
        }

        // Note: Font sizes will need to be re-initialized with the new scale
        // The application should reload fonts after DPI change
    }
}

void UIBackend::renderOffscreen() {
    if (!m_initialized) return;
    
    if (m_offscreenPasses.empty()) {
        static uint32_t emptyHeartbeat = 0;
        if (emptyHeartbeat++ % 1000 == 0) {
             UILogger::info("UIBackend::renderOffscreen - Heartbeat (Passes empty)");
        }
        return;
    }

    static uint32_t lastPassCount = 0;
    if (m_offscreenPasses.size() != lastPassCount) {
        UILogger::info(std::format("UIBackend::renderOffscreen - Pass count changed: {} -> {}", lastPassCount, m_offscreenPasses.size()));
        lastPassCount = (uint32_t)m_offscreenPasses.size();
    }

    // Execute registered offscreen passes
    // IMPORTANT: This must be called OUTSIDE of any active render pass
    for (const auto& pass : m_offscreenPasses) {
        if (pass.callback) {
            static uint32_t execHeartbeat = 0;
            if (execHeartbeat++ % 1000 == 0) {
                 UILogger::info("UIBackend::renderOffscreen - Executing pass callback");
            }
            pass.callback();
        }
    }
}

uint32_t UIBackend::addOffscreenPass(std::function<void()> pass) {
    uint32_t id = m_nextPassId++;
    m_offscreenPasses.push_back({id, pass});
    UILogger::info("UIBackend::addOffscreenPass - Registered pass ID");
    return id;
}

void UIBackend::removeOffscreenPass(uint32_t id) {
    UILogger::info("UIBackend::removeOffscreenPass - Removing pass ID");
    m_offscreenPasses.erase(
        std::remove_if(m_offscreenPasses.begin(), m_offscreenPasses.end(),
            [id](const OffscreenPass& p) { return p.id == id; }),
        m_offscreenPasses.end());
}

    void UIBackend::recordClosedTab(const nlohmann::json& tabState) {
        m_tabHistory.push_front(tabState);
        if (m_tabHistory.size() > MAX_HISTORY_SIZE) {
            m_tabHistory.pop_back();
        }
    }

    void UIBackend::restoreLastClosedTab() {
        if (m_tabHistory.empty()) return;

        if (m_tabRestorer) {
            nlohmann::json latest = m_tabHistory.front();
            m_tabHistory.pop_front();
            m_tabRestorer(latest);
        }
    }

    void UIBackend::registerTabRestorer(std::function<void(const nlohmann::json&)> restorer) {
        m_tabRestorer = restorer;
    }
    
    void UIBackend::reportNodeFocused(const Ref<SDockNode>& node) {
        m_focusedDockNode = node;
    }

    bool UIBackend::isNodeFocused(const class SDockNode* node) const {
        return m_focusedDockNode.get() == (const SWidget*)node;
    }

    void UIBackend::setViewportRootWidget(Engivix::IPlatformWindow* window, Ref<SWidget> rootWidget) {
        if (window) {
            m_viewportRootWidgets[window] = rootWidget;
            if (rootWidget) {
                rootWidget->setParent(nullptr); // Viewport roots are independent top-level trees
            }
        }
    }

    Ref<SWidget> UIBackend::getViewportRootWidget(Engivix::IPlatformWindow* window) const {
        if (!window) return nullptr;
        auto it = m_viewportRootWidgets.find(window);
        if (it != m_viewportRootWidgets.end()) {
            return it->second;
        }
        return nullptr;
    }

    void UIBackend::requestCursor(ECursorType cursor) { 
        m_requestedCursor = cursor; 
        CursorManager::get().requestCursor(cursor);
    }
    
    void UIBackend::resetCursor() { 
        m_requestedCursor = ECursorType::Arrow; 
        CursorManager::get().resetCursor();
    }

    void UIBackend::setMousePosition(const glm::vec2& pos) {
        if (m_engineWindowManager) {
            m_engineWindowManager->GetWindow().SetCursorPosition(pos);
        } else if (Application::HasInstance()) {
            Application::Get().GetWindow().SetCursorPosition(pos);
        }
    }

    void UIBackend::OnWindowClose(const WindowCloseEvent& e) {
        if (e.Window) {
            m_viewportRootWidgets.erase(e.Window);
        }
    }
    
    void UIBackend::OnWindowDrop(const WindowDropEvent& e) {}
    
    static glm::vec2 GetScaledMousePositionForWindow(Engivix::IPlatformWindow* window, float rawX, float rawY) {
        if (!window) return { rawX, rawY };
        return window->GetScaledMousePosition(rawX, rawY);
    }

    static glm::vec2 GetCurrentScaledMousePositionForWindow(Engivix::IPlatformWindow* window) {
        if (!window && Service<WindowManager>::IsRegistered()) {
            window = &Service<WindowManager>::Get().GetWindow();
        }
        return window ? window->GetCurrentScaledMousePosition() : glm::vec2{ 0.0f, 0.0f };
    }

    void UIBackend::OnMouseMoved(const MouseMovedEvent& e) {
        if (m_initialized) {
            onMouseMove(GetScaledMousePositionForWindow(e.Window, e.X, e.Y), e.Window);
        }
    }
    
    void UIBackend::OnMouseButtonPressed(const MouseButtonPressedEvent& e) {
        if (m_initialized) {
            glm::vec2 mousePos{ 0.0f, 0.0f };
            if (e.Window && e.Window->GetNativeWindow()) {
                mousePos = GetCurrentScaledMousePositionForWindow(e.Window);
                onMouseMove(mousePos, e.Window);
            } else if (m_inputRouter) {
                mousePos = m_inputRouter->getLastMousePosition();
            } else {
                mousePos = GetCurrentScaledMousePositionForWindow(e.Window);
            }
            onMouseButtonDown(e.Button, mousePos, e.Mods, e.Window);
        }
    }
    
    void UIBackend::OnMouseButtonReleased(const MouseButtonReleasedEvent& e) {
        if (m_initialized) {
            glm::vec2 mousePos{ 0.0f, 0.0f };
            if (e.Window && e.Window->GetNativeWindow()) {
                mousePos = GetCurrentScaledMousePositionForWindow(e.Window);
            } else if (m_inputRouter) {
                mousePos = m_inputRouter->getLastMousePosition();
            } else {
                mousePos = GetCurrentScaledMousePositionForWindow(e.Window);
            }
            onMouseButtonUp(e.Button, mousePos, e.Mods, e.Window);
        }
    }
    
    void UIBackend::OnMouseScrolled(const MouseScrolledEvent& e) {
        if (m_initialized) {
            onMouseScroll(e.YOffset);
        }
    }
    
    void UIBackend::OnKeyPressed(const KeyPressedEvent& e) {
        if (m_initialized) {
            onKeyDown(e.Code, e.Mods);
        }
    }
    
    void UIBackend::OnKeyReleased(const KeyReleasedEvent& e) {
        if (m_initialized) {
            onKeyUp(e.Code, e.Mods);
        }
    }
    
    void UIBackend::OnKeyTyped(const KeyTypedEvent& e) {
        if (m_initialized) {
            onCharInput(e.Character);
        }
    }

    std::shared_ptr<UITexture> UIBackend::createTexture(int width, int height, const unsigned char* data) {
        auto uiTex = std::make_shared<UITexture>();
        uiTex->Width = width;
        uiTex->Height = height;

        static std::atomic<uint64_t> s_NextUITextureKey{0x20000000ULL};
        uint64_t handleVal = 0;

        if (!Engivix::NVRHIDeviceManager::Get().IsInitialized()) {
            auto tex2D = std::make_shared<Engivix::Texture2D>(width, height, const_cast<void*>(static_cast<const void*>(data)), 4);
            uiTex->Resource = tex2D;
            handleVal = static_cast<uint64_t>(tex2D->GetRendererID());
        }

        // If running under NVRHI (or OpenGL texture ID is 0), generate a unique virtual handle
        if (handleVal == 0) {
            handleVal = s_NextUITextureKey.fetch_add(1);
        }

        uiTex->TextureHandle = reinterpret_cast<void*>(static_cast<uintptr_t>(handleVal));

        // Dynamic packing atlas for icons and asset thumbnails in NVRHI
        if (m_renderer) {
            if (auto* atlas = m_renderer->GetDynamicAtlas()) {
                if (data && width > 0 && height > 0 && width <= 2048 && height <= 2048) {
                    auto alloc = atlas->AllocateAndWrite(
                        handleVal,
                        width, height, data, 2
                    );
                    if (alloc.isValid) {
                        uiTex->UVRect = alloc.uvRect;
                        uiTex->IsAtlasPacked = true;
                    }
                }
            }
        }

        // If not packed into the dynamic atlas (e.g. exceeded atlas capacity or > 2048),
        // create a standalone NVRHI texture resource
        if (!uiTex->IsAtlasPacked && Engivix::NVRHIDeviceManager::Get().IsInitialized()) {
            auto dev = Engivix::NVRHIContext::GetDevice();
            if (dev && data && width > 0 && height > 0) {
                nvrhi::TextureDesc desc;
                desc.width = static_cast<uint32_t>(width);
                desc.height = static_cast<uint32_t>(height);
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "UITexture_Standalone";
                nvrhi::TextureHandle standaloneTex = dev->createTexture(desc);
                if (standaloneTex) {
                    Engivix::NVRHIDeviceManager::Get().EnsureCommandListOpen();
                    auto cl = Engivix::NVRHIContext::GetCommandList();
                    if (cl) {
                        cl->writeTexture(standaloneTex.Get(), 0, 0, data, static_cast<size_t>(width) * 4);
                    }
                    uiTex->Resource = std::make_shared<nvrhi::TextureHandle>(standaloneTex);
                    uiTex->TextureHandle = reinterpret_cast<void*>(standaloneTex.Get());
                }
            }
        }

        return uiTex;
    }

    bool UIBackend::switchToNVRHIRenderer() {
        if (!Engivix::NVRHIDeviceManager::Get().IsInitialized()) return false;
        auto nvrhiRenderer = std::make_unique<NVRHIUIRenderer>();
        if (nvrhiRenderer->Init()) {
            if (m_renderer) {
                m_renderer->shutdown();
            }
            m_renderer = std::move(nvrhiRenderer);
            UILogger::info("[UIBackend] Successfully switched active UI renderer to NVRHIUIRenderer.");
            return true;
        }
        return false;
    }

    void UIBackend::setUIRenderer(std::unique_ptr<IUIRenderer> renderer) {
        if (m_renderer) {
            m_renderer->shutdown();
        }
        m_renderer = std::move(renderer);
    }

} // namespace Engivix::UI






