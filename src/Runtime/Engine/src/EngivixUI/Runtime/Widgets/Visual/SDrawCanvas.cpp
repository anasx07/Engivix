//=============================================================================
// SDrawCanvas.cpp - Canvas Drawing Widget Implementation
//=============================================================================

#include "SDrawCanvas.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"

namespace Engivix::UI {

//=============================================================================
// onPaint - Execute Drawing Commands
//=============================================================================
void SDrawCanvas::onPaint(const PaintContext& context) const {
    //=========================================================================
    // Canvas Rendering Pipeline
    //=========================================================================
    // 1. If a callback is registered, invoke it
    // 2. Otherwise, execute recorded drawing commands
    //
    // All drawing is done through the renderer using absolute coordinates
    // derived from our geometry.
    //=========================================================================

    if (m_drawCallback) {
        // Callback-based drawing (flexible, user-defined)
        m_drawCallback(context, m_geometry);
    } else {
        // Command-based drawing (retained mode)
        for (const auto& command : m_commands) {
            command(context, m_geometry);
        }
    }
}

} // namespace Engivix::UI



