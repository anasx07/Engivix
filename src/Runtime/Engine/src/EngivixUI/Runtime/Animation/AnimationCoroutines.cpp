#if 0
#include "AnimationCoroutines.h"
#include "Widgets/Buttons/SButton.h"

namespace Engivix::UI {

void ClickAwaiter::await_suspend(std::coroutine_handle<> h) {
    if (!button) {
        h.resume();
        return;
    }

    button->addOnClicked([h]() mutable {
        h.resume();
    });
}

} // namespace Engivix::UI
#endif
