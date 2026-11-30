#pragma once

#include "Engivix/Core/Ref.h"
#include <vector>
#include <glm/glm.hpp>

namespace Engivix::UI {

class SWidget;

class IWindowHost {
public:
    virtual ~IWindowHost() = default;

    virtual void addWindow(Ref<SWidget> window) = 0;
    virtual void removeWindow(Ref<SWidget> window) = 0;
    virtual const std::vector<Ref<SWidget>>& getWindows() const = 0;
    virtual Ref<SWidget> getRootWidget() const = 0;
    virtual glm::vec2 getHostWindowSize() const = 0;
    virtual void quit() = 0;
};

} // namespace Engivix::UI
