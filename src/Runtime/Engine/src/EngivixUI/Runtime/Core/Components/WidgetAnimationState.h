#pragma once

#include "Engivix/Core.h"

#include <vector>
#include <memory>
#include "EngivixUI/Runtime/Animation/Transition.h"
#include "EngivixUI/Runtime/Core/Geometry/FTransform2D.h" 
#include "Animation/Animation.h"

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

class FAnimation;

/**
 * @brief Encapsulates animation and transition state for a widget.
 */
struct ENG_UI_CORE_API WidgetAnimationState {
    // CSS-like property transitions
    FTransitionManager transitions;

    // Active one-shot animations
    std::vector<std::shared_ptr<FAnimation>> runningAnimations;
    std::vector<std::shared_ptr<FAnimation>> pendingAnimations;
    bool isTicking = false;

    std::shared_ptr<FAnimation> animateOpacity(class SWidget& owner, float target, float duration, EEasing easing = EEasing::Linear);
    std::shared_ptr<FAnimation> animatePadding(class SWidget& owner, const FMargin& targetPadding, float duration, EEasing easing = EEasing::Linear);
    std::shared_ptr<FAnimation> animateScale(class SWidget& owner, const glm::vec2& targetScale, float duration, EEasing easing = EEasing::Linear);
    std::shared_ptr<FAnimation> animateProperty(class SWidget& owner, FPropertyId propertyId, float from, float to, float duration, EEasing easing = EEasing::Linear);
    
    std::shared_ptr<FAnimation> fadeIn(class SWidget& owner, float duration, EEasing easing = EEasing::Linear);
    std::shared_ptr<FAnimation> fadeOut(class SWidget& owner, float duration, EEasing easing = EEasing::Linear);
    std::shared_ptr<FAnimation> animatePop(class SWidget& owner, float scale, float duration);

    bool needsTick() const {
        return !runningAnimations.empty() || !pendingAnimations.empty() || transitions.hasActiveTransitions();
    }

    void tick(float deltaTime) {
        isTicking = true;
        
        // 1. Update Transitions
        transitions.update(deltaTime);

        // 2. Update Animations
        auto it = runningAnimations.begin();
        while (it != runningAnimations.end()) {
            if (!(*it)->tick(deltaTime) && (*it)->isComplete()) {
                it = runningAnimations.erase(it);
            } else {
                ++it;
            }
        }
        
        isTicking = false;
        
        // 3. Flush pending
        if (!pendingAnimations.empty()) {
            for (auto& anim : pendingAnimations) {
                runningAnimations.push_back(std::move(anim));
            }
            pendingAnimations.clear();
        }
    }
};

} // namespace Engivix::UI



