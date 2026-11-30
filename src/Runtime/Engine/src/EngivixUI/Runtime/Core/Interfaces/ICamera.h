#pragma once

#include <glm/glm.hpp>

namespace Engivix::UI {

/**
 * Interface for camera implementations.
 * Allows UI widgets (like Grids, Gizmos) to interact with the viewport camera
 * without depending on specific Editor or Game implementations.
 */
class ICamera {
public:
    virtual ~ICamera() = default;

    virtual glm::mat4 getViewMatrix() const = 0;
    virtual glm::mat4 getProjectionMatrix(float aspectRatio) const = 0;
    virtual glm::vec3 getPosition() const = 0;
    
    // Optional: Direction vectors for billboards/gizmos
    virtual glm::vec3 getForward() const = 0;
    virtual glm::vec3 getRight() const = 0;
    virtual glm::vec3 getUp() const = 0;
};

}
