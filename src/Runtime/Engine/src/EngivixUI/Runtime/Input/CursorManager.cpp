#include "CursorManager.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix::UI {

//=============================================================================
// DefaultCursorManager Implementation
//=============================================================================

void DefaultCursorManager::requestCursor(ECursorType cursor) {
    m_requestedCursor = cursor;
    // Note: In a full implementation, this would communicate with
    // the window system to actually change the cursor.
    // For now, we just store the request and VulkanApplication
    // reads it during its update loop.
    //
    // To integrate with existing VulkanApplication:
    // VulkanApplication::get().requestCursor(cursor);
}

void DefaultCursorManager::resetCursor() {
    m_requestedCursor = ECursorType::Arrow;
}

ECursorType DefaultCursorManager::getRequestedCursor() const {
    return m_requestedCursor;
}

//=============================================================================
// CursorManager Global Instance
//=============================================================================

// Static member initialization
std::unique_ptr<ICursorManager> CursorManager::s_instance = nullptr;
DefaultCursorManager CursorManager::s_defaultInstance;

ICursorManager& CursorManager::get() {
    if (!s_instance) {
        // Use default instance if none set
        return s_defaultInstance;
    }
    return *s_instance;
}

void CursorManager::setInstance(std::unique_ptr<ICursorManager> manager) {
    s_instance = std::move(manager);
}

void CursorManager::resetToDefault() {
    s_instance.reset();
}

} // namespace Engivix::UI
