//=============================================================================
// CursorManager.h - Cursor management abstraction
//
// Decouples widgets from VulkanApplication singleton, allowing for:
// - Easier testing (mock cursor manager)
// - Platform independence (different cursor implementations)
// - Better separation of concerns
//=============================================================================

#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Input/InputTypes.h"
#include <functional>
#include <memory>

namespace Engivix::UI {

//=============================================================================
// ICursorManager - Abstract interface for cursor management
//=============================================================================
// Widgets should use this interface instead of directly calling
// VulkanApplication::get().requestCursor(). This allows for:
// - Custom cursor implementations
// - Testing with mock cursor managers
// - Platform-specific cursor behavior
//=============================================================================
class ICursorManager {
public:
    virtual ~ICursorManager() = default;

    /// Request a specific cursor type to be displayed
    virtual void requestCursor(ECursorType cursor) = 0;

    /// Reset cursor to default (Arrow)
    virtual void resetCursor() = 0;

    /// Get the currently requested cursor type
    virtual ECursorType getRequestedCursor() const = 0;
};

//=============================================================================
// DefaultCursorManager - Default implementation using VulkanApplication
//=============================================================================
// This bridges the new interface to the existing VulkanApplication
// singleton, maintaining backward compatibility while providing
// the abstraction layer.
//=============================================================================
class ENG_UI_CORE_API DefaultCursorManager : public ICursorManager {
public:
    void requestCursor(ECursorType cursor) override;
    void resetCursor() override;
    ECursorType getRequestedCursor() const override;

private:
    ECursorType m_requestedCursor = ECursorType::Arrow;
};

//=============================================================================
// CursorManager - Global accessor for cursor management
//=============================================================================
// Provides a singleton-like access to the cursor manager with the
// ability to override the implementation for testing or custom behavior.
//
// Usage:
//   CursorManager::get().requestCursor(ECursorType::IBeam);
//   CursorManager::get().resetCursor();
//
// Custom implementation:
//   CursorManager::setInstance(std::make_unique<MyCursorManager>());
//=============================================================================
class ENG_UI_CORE_API CursorManager {
public:
    /// Get the global cursor manager instance
    static ICursorManager& get();

    /// Set a custom cursor manager (for testing or custom behavior)
    static void setInstance(std::unique_ptr<ICursorManager> manager);

    /// Reset to default implementation
    static void resetToDefault();

private:
    CursorManager() = default;

    static std::unique_ptr<ICursorManager> s_instance;
    static DefaultCursorManager s_defaultInstance;
};

//=============================================================================
// Inline helper for widgets - provides fluent cursor setting
//=============================================================================
// Example usage in widget onMouseEnter:
//   setCursor(ECursorType::IBeam);
//=============================================================================
inline void setCursor(ECursorType cursor) {
    CursorManager::get().requestCursor(cursor);
}

//=============================================================================
// RAII Cursor Scope - Automatic cursor restoration
//=============================================================================
// Temporarily changes cursor and restores it when scope exits.
//
// Example:
//   {
//       CursorScope scope(ECursorType::Wait);
//       // ... do work ...
//       // Cursor automatically restored when scope exits
//   }
//=============================================================================
class CursorScope {
public:
    explicit CursorScope(ECursorType cursor)
        : m_manager(CursorManager::get())
        , m_previous(m_manager.getRequestedCursor()) {
        m_manager.requestCursor(cursor);
    }

    ~CursorScope() {
        m_manager.requestCursor(m_previous);
    }

private:
    ICursorManager& m_manager;
    ECursorType m_previous;
};

} // namespace Engivix::UI


