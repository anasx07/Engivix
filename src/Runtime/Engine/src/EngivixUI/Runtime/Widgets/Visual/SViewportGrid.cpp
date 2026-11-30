#include "SViewportGrid.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
//#include "RHI/IDebugRenderer.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <optional>
#include <algorithm>

namespace Engivix::UI {

    void SViewportGrid::construct(ICamera* camera) {
        m_camera = camera;
    }

    void SViewportGrid::setCamera(ICamera* camera) {
        m_camera = camera;
    }

    glm::vec2 SViewportGrid::computeDesiredSize() const {
        return glm::vec2(100.0f, 100.0f); // Minimal size, but usually fills parent overlay
    }

    void SViewportGrid::onPaint(const PaintContext& context) const {
        // Grid is now submitted to 3D renderer for correct depth occlusion
    }

    void SViewportGrid::submitToRenderer(ICWGDebugRenderer* renderer) {
        // if (!m_camera || !renderer) return;
        // ... (implementation hidden for decoupling)
    }

}



