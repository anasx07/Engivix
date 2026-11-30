#pragma once

#include "Engivix/Core.h"

#include "Engivix/Core/Ref.h"
#include <glm/glm.hpp>
#include <memory> 
#include <string>
#include <vector>
#include "IWindowHost.h"
#include "EngivixUI/Runtime/Core/Interfaces/IDockSystemHost.h"

namespace Engivix { class IPlatformWindow; }

namespace Engivix::UI {

struct UITexture {
    std::shared_ptr<void> Resource = nullptr; // backend-specific texture object/handle wrapper
    void* TextureHandle = nullptr;            // ImGui-compatible texture ID / raw pointer
    int Width = 0;
    int Height = 0;
    glm::vec4 UVRect = { 0.0f, 0.0f, 1.0f, 1.0f };
    bool IsAtlasPacked = false;
};

class FInputRouter;
class IFontRenderer;
class IUIRenderer;
class FStyleTheme;
enum class ECursorType;
class SWidget;

// ============================================================================
// UIApplication - Abstract interface for the application host
// ============================================================================
// Decouples widgets from the specific backend implementation (e.g. Vulkan)
// ============================================================================
class ENG_UI_CORE_API UIApplication : public IWindowHost, public IDockSystemHost {
public:
    virtual ~UIApplication() = default;

    // Singleton access
    static UIApplication& get();
    static bool isSet();
    
    // IDockSystemHost Interface
    virtual std::shared_ptr<Engivix::IPlatformWindow> createDockWindow(const std::string& title, int width, int height) override {
        return createNativeWindow(title, width, height);
    }
    
    // Internal use only - set the active implementation
    static void setInstance(UIApplication* instance);
    
    static FStyleTheme& currentTheme();
    
    // Window Management
    virtual void addWindow(Ref<SWidget> window) override = 0;
    virtual void removeWindow(Ref<SWidget> window) override = 0;
    virtual const std::vector<Ref<SWidget>>& getWindows() const override = 0;
    virtual glm::vec2 getHostWindowSize() const override = 0;
    virtual void quit() override {}
    
    // Core Access
    virtual void requestCursor(ECursorType cursor) = 0;
    virtual void resetCursor() = 0;
    virtual void setMousePosition(const glm::vec2& pos) {}
    virtual std::shared_ptr<IFontRenderer> getFontRenderer() const = 0;
    virtual IUIRenderer* getUIRenderer() const = 0;
    virtual FInputRouter* getInputRouter() const = 0;
    virtual float getDPIScaleFactor() const = 0;

    // Texture creation factory
    virtual std::shared_ptr<UITexture> createTexture(int width, int height, const unsigned char* data) = 0;

    // Native Window Management (Phase 22)
    virtual std::shared_ptr<Engivix::IPlatformWindow> createNativeWindow(const std::string& title, int width, int height) = 0;
    virtual const std::vector<std::shared_ptr<Engivix::IPlatformWindow>>& getNativeWindows() const = 0;

    // Multi-Viewport Support
    virtual void setViewportRootWidget(Engivix::IPlatformWindow* window, Ref<SWidget> rootWidget) = 0;
    virtual Ref<SWidget> getViewportRootWidget(Engivix::IPlatformWindow* window) const = 0;
protected:
    // Implementation moved to .cpp for DLL safety
};

} // namespace Engivix::UI





