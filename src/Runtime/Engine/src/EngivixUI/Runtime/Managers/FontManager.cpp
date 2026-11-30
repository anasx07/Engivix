#include "EngivixUI/Runtime/Managers/FontManager.h"

namespace Engivix::UI {

FontManager& FontManager::get() {
    static FontManager instance;
    return instance;
}

} // namespace Engivix::UI



