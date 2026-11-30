#include <gtest/gtest.h>
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include <cmath>

namespace Engivix::UI {

TEST(SPopupTests, SlideAnimationsAndStateTransitions) {
    // 1. Constructing a popup and testing initial states
    auto popup = CreateRef<SPopup>();
    popup->slideDirection(EPopupSlideDirection::Up);
    popup->animationSpeed(4.0f); // 0.25s duration

    EXPECT_FALSE(popup->isClosing());
    EXPECT_NEAR(popup->easedProgress(), 0.0f, 0.001f);
    EXPECT_TRUE(popup->needsTick());

    // 2. Open / Show state initialization
    popup->show({100.0f, 200.0f});
    EXPECT_FALSE(popup->isClosing());
    EXPECT_NEAR(popup->easedProgress(), 0.0f, 0.001f);
    EXPECT_TRUE(popup->needsTick());

    // 3. Ticking open transition to completion
    // Frame 1: 0.1s elapsed (ticked in small stable steps)
    for (int i = 0; i < 10; ++i) {
        popup->onTick(0.01f);
    }
    EXPECT_GT(popup->easedProgress(), 0.0f);
    EXPECT_TRUE(popup->needsTick());

    // Frame 2: tick multiple times to allow settling (stable steps)
    for (int i = 0; i < 200; ++i) {
        popup->onTick(0.01f);
    }
    EXPECT_NEAR(popup->easedProgress(), 1.0f, 0.01f);
    EXPECT_FALSE(popup->needsTick());

    // 4. Close / Hide transition start
    popup->hide();
    EXPECT_TRUE(popup->isClosing());
    EXPECT_TRUE(popup->needsTick());

    // 5. Reversing closing transition
    for (int i = 0; i < 5; ++i) {
        popup->onTick(0.01f);
    }
    EXPECT_TRUE(popup->isClosing());
    
    popup->cancelClosing();
    EXPECT_FALSE(popup->isClosing());
    EXPECT_TRUE(popup->needsTick()); // Must tick back up to 1.0

    for (int i = 0; i < 200; ++i) {
        popup->onTick(0.01f);
    }
    EXPECT_FALSE(popup->needsTick());

    // 6. Complete hide dismiss callback trigger
    bool dismissedCalled = false;
    popup->onDismiss([&]() {
        dismissedCalled = true;
    });

    popup->hide();
    EXPECT_TRUE(popup->isClosing());
    EXPECT_TRUE(popup->needsTick());
    
    // Tick all the way down
    for (int i = 0; i < 200; ++i) {
        popup->onTick(0.01f);
    }
    EXPECT_TRUE(dismissedCalled);
    EXPECT_NEAR(popup->easedProgress(), 0.0f, 0.01f);
}

} // namespace Engivix::UI
