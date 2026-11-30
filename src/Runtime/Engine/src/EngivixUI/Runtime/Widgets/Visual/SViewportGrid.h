#pragma once

#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Interfaces/ICamera.h"
#include <memory>

class ICWGDebugRenderer;

namespace Engivix::UI {

    //=============================================================================
    // SViewportGrid
    //
    // A shared Infinite Grid widget that renders a 3D perspective grid.
    // 
    // Features:
    // - Infinite scrolling ("Treadmill" effect)
    // - Robust Clipping (Cohen-Sutherland + Near Plane)
    // - Generic ICamera integration
    //=============================================================================
    class ENG_UI_CORE_API SViewportGrid : public SLeafWidget {
    public:
        void construct(ICamera* camera = nullptr);
        
        // Update the camera reference (safe to be null)
        void setCamera(ICamera* camera);
        
        // Deprecated: Use setCamera(ICamera*)
        // void setView(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& pos);

        void submitToRenderer(ICWGDebugRenderer* renderer);

        virtual void onPaint(const PaintContext& context) const override;
        virtual glm::vec2 computeDesiredSize() const override;

    private:
        ICamera* m_camera = nullptr; // Non-owning pointer
    };

} // namespace Engivix::UI





