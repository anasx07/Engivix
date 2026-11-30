#include "EngivixUI/Runtime/Core/Components/WidgetAnimationState.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Animation/Animation.h"

namespace Engivix::UI {

std::shared_ptr<FAnimation> WidgetAnimationState::animateOpacity(SWidget& owner, float targetOpacity, float duration, EEasing easing) {
    float currentOpacity = owner.getOpacity();
    auto self = owner.AsShared();
    
    auto anim = AnimationManager::get().animate(currentOpacity, targetOpacity, duration,
        [self](float value) {
            if (auto widget = self) {
                widget->style(StylePropertyIds::Opacity, value);
                widget->invalidate(SWidget::EInvalidateReason::Paint, false);
            }
        }, easing);
    
    if (isTicking) pendingAnimations.push_back(anim);
    else runningAnimations.push_back(anim);
    
    return anim;
}

std::shared_ptr<FAnimation> WidgetAnimationState::animatePadding(SWidget& owner, const FMargin& targetPadding, float duration, EEasing easing) {
    FMargin currentPadding = owner.getPadding();
    auto self = owner.AsShared();
    
    auto anim = AnimationManager::get().animate(0.0f, 1.0f, duration,
        [self, currentPadding, targetPadding](float t) {
            if (auto widget = self) {
                FMargin interpolated;
                interpolated.Left = currentPadding.Left + (targetPadding.Left - currentPadding.Left) * t;
                interpolated.Top = currentPadding.Top + (targetPadding.Top - currentPadding.Top) * t;
                interpolated.Right = currentPadding.Right + (targetPadding.Right - currentPadding.Right) * t;
                interpolated.Bottom = currentPadding.Bottom + (targetPadding.Bottom - currentPadding.Bottom) * t;
                widget->style(StylePropertyIds::Padding, interpolated);
            }
        }, easing);
    
    if (isTicking) pendingAnimations.push_back(anim);
    else runningAnimations.push_back(anim);
    
    return anim;
}

std::shared_ptr<FAnimation> WidgetAnimationState::animateScale(SWidget& owner, const glm::vec2& targetScale, float duration, EEasing easing) {
    glm::vec2 currentScale = owner.getScale();
    auto self = owner.AsShared();
    
    auto anim = AnimationManager::get().animate(0.0f, 1.0f, duration,
        [self, currentScale, targetScale](float t) {
            if (auto widget = self) {
                glm::vec2 interpolated = currentScale + (targetScale - currentScale) * t;
                widget->style(StylePropertyIds::Transform_Scale, interpolated);
                widget->invalidate(SWidget::EInvalidateReason::Paint, false);
            }
        }, easing);
    
    if (isTicking) pendingAnimations.push_back(anim);
    else runningAnimations.push_back(anim);
    
    return anim;
}

std::shared_ptr<FAnimation> WidgetAnimationState::animateProperty(SWidget& owner, FPropertyId propertyId, float from, float to, float duration, EEasing easing) {
    auto self = owner.AsShared();
    
    auto anim = AnimationManager::get().animate(from, to, duration,
        [self, propertyId](float value) {
            if (auto widget = self) {
                widget->style(propertyId, value);
            }
        }, easing);
    
    if (isTicking) pendingAnimations.push_back(anim);
    else runningAnimations.push_back(anim);
    
    return anim;
}

std::shared_ptr<FAnimation> WidgetAnimationState::fadeIn(SWidget& owner, float duration, EEasing easing) {
    return animateOpacity(owner, 1.0f, duration, easing);
}

std::shared_ptr<FAnimation> WidgetAnimationState::fadeOut(SWidget& owner, float duration, EEasing easing) {
    return animateOpacity(owner, 0.0f, duration, easing);
}

std::shared_ptr<FAnimation> WidgetAnimationState::animatePop(SWidget& owner, float scale, float duration) {
    glm::vec2 currentScale = owner.getScale();
    glm::vec2 popScale = currentScale * scale;
    auto self = owner.AsShared();
    
    auto popUp = AnimationManager::get().animate(0.0f, 1.0f, duration * 0.5f,
        [self, currentScale, popScale](float t) {
            if (auto widget = self) {
                glm::vec2 s = currentScale + (popScale - currentScale) * t;
                widget->style(StylePropertyIds::Transform_Scale, s);
                widget->invalidate(SWidget::EInvalidateReason::Paint, false);
            }
        }, EEasing::EaseOutQuad);
    
    popUp->then([self, popScale, currentScale, duration]() {
        auto popDown = std::make_shared<FAnimation>(0.0f, 1.0f, duration * 0.5f, EEasing::EaseInQuad);
        popDown->onUpdate([self, popScale, currentScale](float t) {
            if (auto widget = self) {
                glm::vec2 s = popScale + (currentScale - popScale) * t;
                widget->style(StylePropertyIds::Transform_Scale, s);
                widget->invalidate(SWidget::EInvalidateReason::Paint, false);
            }
        });
        return popDown;
    });
    
    if (isTicking) pendingAnimations.push_back(popUp);
    else runningAnimations.push_back(popUp);
    
    return popUp;
}

} // namespace Engivix::UI
