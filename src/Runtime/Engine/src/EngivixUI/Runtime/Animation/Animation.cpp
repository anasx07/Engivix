#include "Animation.h"
#include <algorithm>
#include <cmath>

namespace Engivix::UI {

// ============================================================================
// Easing
// ============================================================================

float Easing::apply(EEasing type, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    
    switch (type) {
        case EEasing::Linear:
            return t;
            
        case EEasing::EaseInQuad:
            return t * t;
            
        case EEasing::EaseOutQuad:
            return t * (2 - t);
            
        case EEasing::EaseInOutQuad:
            return t < 0.5f ? 2 * t * t : -1 + (4 - 2 * t) * t;
            
        case EEasing::EaseInCubic:
            return t * t * t;
            
        case EEasing::EaseOutCubic: {
            float f = t - 1;
            return f * f * f + 1;
        }
            
        case EEasing::EaseInOutCubic:
            return t < 0.5f ? 4 * t * t * t : (t - 1) * (2 * t - 2) * (2 * t - 2) + 1;
            
        case EEasing::EaseInQuart:
            return t * t * t * t;
            
        case EEasing::EaseOutQuart: {
            float f = t - 1;
            return 1 - f * f * f * f;
        }
            
        case EEasing::EaseInOutQuart: {
            if (t < 0.5f) return 8 * t * t * t * t;
            float f = t - 1;
            return 1 - 8 * f * f * f * f;
        }
            
        case EEasing::EaseInExpo:
            return t == 0 ? 0 : std::pow(2.0f, 10 * (t - 1));
            
        case EEasing::EaseOutExpo:
            return t == 1 ? 1 : 1 - std::pow(2.0f, -10 * t);
            
        case EEasing::EaseInOutExpo: {
            if (t == 0) return 0;
            if (t == 1) return 1;
            if (t < 0.5f) return std::pow(2.0f, 20 * t - 10) / 2;
            return (2 - std::pow(2.0f, -20 * t + 10)) / 2;
        }
            
        case EEasing::EaseInBack: {
            const float c = 1.70158f;
            return t * t * ((c + 1) * t - c);
        }
            
        case EEasing::EaseOutBack: {
            const float c = 1.70158f;
            float f = t - 1;
            return f * f * ((c + 1) * f + c) + 1;
        }
            
        case EEasing::EaseInOutBack: {
            const float c = 1.70158f * 1.525f;
            if (t < 0.5f) {
                return (4 * t * t * ((c + 1) * 2 * t - c)) / 2;
            }
            float f = 2 * t - 2;
            return (f * f * ((c + 1) * f + c) + 2) / 2;
        }
            
        case EEasing::EaseInElastic: {
            if (t == 0) return 0;
            if (t == 1) return 1;
            return -std::pow(2.0f, 10 * t - 10) * std::sin((t * 10 - 10.75f) * (2 * 3.14159f / 3));
        }
            
        case EEasing::EaseOutElastic: {
            if (t == 0) return 0;
            if (t == 1) return 1;
            return std::pow(2.0f, -10 * t) * std::sin((t * 10 - 0.75f) * (2 * 3.14159f / 3)) + 1;
        }
            
        case EEasing::EaseInBounce:
            return 1 - apply(EEasing::EaseOutBounce, 1 - t);
            
        case EEasing::EaseOutBounce: {
            const float n1 = 7.5625f;
            const float d1 = 2.75f;
            if (t < 1 / d1) {
                return n1 * t * t;
            } else if (t < 2 / d1) {
                t -= 1.5f / d1;
                return n1 * t * t + 0.75f;
            } else if (t < 2.5f / d1) {
                t -= 2.25f / d1;
                return n1 * t * t + 0.9375f;
            } else {
                t -= 2.625f / d1;
                return n1 * t * t + 0.984375f;
            }
        }
            
        default:
            return t;
    }
}

// ============================================================================
// FAnimation
// ============================================================================

FAnimation& FAnimation::onUpdate(UpdateCallback callback) {
    m_onUpdate = callback;
    return *this;
}

FAnimation& FAnimation::onComplete(CompleteCallback callback) {
    m_onComplete = callback;
    return *this;
}

FAnimation& FAnimation::delay(float d) {
    m_delay = d;
    return *this;
}

FAnimation& FAnimation::loop(bool looping) {
    m_loop = looping;
    return *this;
}

FAnimation& FAnimation::pingPong(bool pp) {
    m_pingPong = pp;
    return *this;
}

FAnimation& FAnimation::then(AnimationFactory nextFactory) {
    m_nextAnimationFactory = nextFactory;
    return *this;
}

FAnimation& FAnimation::onCancel(CompleteCallback callback) {
    m_onCancel = callback;
    return *this;
}

std::shared_ptr<FAnimation> FAnimation::getNextAnimation() {
    if (m_nextAnimationFactory) {
        return m_nextAnimationFactory();
    }
    return nullptr;
}

void FAnimation::start() {
    m_elapsed = 0;
    m_isRunning = true;
    m_isComplete = false;
    m_forward = true;
}

void FAnimation::stop() {
    m_isRunning = false;
}

void FAnimation::cancel() {
    m_isRunning = false;
    m_isComplete = true; // Effectively dead
    if (m_onCancel) m_onCancel();
}

void FAnimation::pause() {
    m_isPaused = true;
}

void FAnimation::resume() {
    m_isPaused = false;
}

bool FAnimation::tick(float deltaTime) {
    if (!m_isRunning || m_isPaused) return m_isRunning;
    if (!std::isfinite(deltaTime) || deltaTime < 0.0f) return m_isRunning;
    
    // Handle delay
    if (m_delay > 0) {
        m_delay -= deltaTime;
        return true;
    }
    
    m_elapsed += deltaTime;
    float progress = (m_duration > 0.0f) ? std::min(1.0f, m_elapsed / m_duration) : 1.0f;
    
    // Apply easing and direction
    float easedProgress = m_forward ? 
        Easing::apply(m_easing, progress) : 
        Easing::apply(m_easing, 1.0f - progress);
    
    // Interpolate value
    float value = m_from + (m_to - m_from) * (m_forward ? easedProgress : (1.0f - easedProgress));
    
    // Call update callback
    if (m_onUpdate) {
        m_onUpdate(value);
    }
    
    // Check completion
    if (progress >= 1.0f) {
        if (m_pingPong) {
            m_forward = !m_forward;
            m_elapsed = 0;
            // If checking loop logic:
            // Standard pingpong usually loops infinitely unless specialized logic.
            // Our logic: "pingpong" implies repeat indefinitely but back and forth?
            // "loop" implies repeat indefinitely.
            
            // If pingpong is set but loop is NOT set, does it go A->B->A and stop?
            // Existing logic seemed to imply:
            if (!m_loop && !m_forward) {
                // Completed one full cycle (A->B->A)
                m_isComplete = true;
                m_isRunning = false;
                if (m_onComplete) m_onComplete();
                return false;
            }
        } else if (m_loop) {
            m_elapsed = 0;
        } else {
            m_isComplete = true;
            m_isRunning = false;
            if (m_onComplete) m_onComplete();
            return false;
        }
    }
    
    return true;
}

// ============================================================================
// AnimationSequence
// ============================================================================

AnimationSequence::AnimationSequence() {
    // Add initial empty step to make logic simpler (or just handle empty)
}

AnimationSequence& AnimationSequence::then(std::function<void(float)> updateFn, float duration, EEasing easing) {
    Step step;
    step.animations.push_back({updateFn, duration, easing});
    m_steps.push_back(step);
    return *this;
}

AnimationSequence& AnimationSequence::with(std::function<void(float)> updateFn, float duration, EEasing easing) {
    if (m_steps.empty()) {
        // Fallback: treat as "then" if no previous step, or error?
        // Let's treat as "then"
        return then(updateFn, duration, easing);
    }
    m_steps.back().animations.push_back({updateFn, duration, easing});
    return *this;
}

void AnimationSequence::start() {
    if (m_steps.empty()) return;
    
    // We need to build the chain string backwards or forwards?
    // FAnimation::then() takes a factory.
    // So we can build a chain of factories.
    
    // We need to keep the recursion alive.
    // Let's create a recursive helper function that returns the Factory for Step I.
    
    // Shared pointer to self or state? 
    // AnimationSequence is a builder, typically local. Data needs to survive.
    // We'll capture by value (copy steps) into the lambda.
    
    auto steps = std::make_shared<std::vector<Step>>(m_steps);
    
    std::function<std::shared_ptr<FAnimation>(size_t)> createStep;
    createStep = [steps, &createStep](size_t index) -> std::shared_ptr<FAnimation> {
        if (index >= steps->size()) return nullptr;
        
        const auto& step = (*steps)[index];
        
        // Calculate max duration for this step
        float maxDuration = 0.0f;
        for (const auto& sub : step.animations) {
            maxDuration = std::max(maxDuration, sub.duration);
        }
        
        if (maxDuration <= 0.001f) maxDuration = 0.001f; // Safety
        
        // Master animation for this step
        auto masterAnim = std::make_shared<FAnimation>(0.0f, 1.0f, maxDuration, EEasing::Linear);
        
        // Bind updates
        masterAnim->onUpdate([step, maxDuration](float /*masterProgress*/) { 
            // We need absolute time or re-calculate progress
            // masterProgress is linear 0-1 because we set Linear easing on master logic
            // But FAnimation logic applies its own easing to "value".
            // We passed Linear to constructor, so passed value is linear progress 0-1.
            // Wait, onUpdate receives the INTERPOLATED value.
            // Since we set 0->1 and Linear, the argument IS the normalized time.
            
            // Actually, FAnimation.tick() calculates:
            // progress = elapsed / duration
            // eased = apply(easing, progress)
            // value = Lerp(from, to, eased)
            // So with Linear, value == progress. Correct.
        });
        
        // FAnimation doesn't expose "elapsed time" easily to callback, only "value".
        // But since value is Linear 0-1, Time = Value * maxDuration.
        
        // Capturing 'step' by value is safe (vector of structs).
        masterAnim->onUpdate([step, maxDuration](float linearProgress) {
            float currentTime = linearProgress * maxDuration;
            
            for (const auto& sub : step.animations) {
                if (sub.duration <= 0) continue;
                
                float subProgress = currentTime / sub.duration;
                // Clamp implicitly handled by Easing? No, Easing::apply clamps t.
                // But we should clamp here to avoid restarting or overshooting if sub is shorter than master.
                subProgress = std::clamp(subProgress, 0.0f, 1.0f);
                
                float easedVal = Easing::apply(sub.easing, subProgress);
                if (sub.update) sub.update(easedVal); // Pass 0-1 eased value to user
            }
        });
        
        // Chain next
        if (index + 1 < steps->size()) {
            // Need to capture the lambda itself... tricky with std::function recursion.
            // We can't capture 'createStep' by reference if it goes out of scope.
            // We need a shared_ptr to a struct holding the lambda or similar.
            // Or just valid C++14 generalized capture / Y-combinator pattern.
            // Simplest: The factory needs to just call the next one.
            // We can define the factory *now*.
             
            // We need to break the cycle or manage lifetime.
            // Actually, 'then' takes a std::function. 
            // We can bind the vector and index+1.
            
            // Copy steps shared_ptr into the lambda.
            auto nextIndex = index + 1;
            /*
               Recursion issue: createStep is defined using createStep...
               We can just implement a static helper or a lambda that passes the vector.
            */
            masterAnim->then([steps, nextIndex]() {
                return AnimationSequence::createStepAnim(steps, nextIndex);
            });
        }
        
        return masterAnim;
    };
    
    // Start first step
    // But wait, I need the helper function accessible.
    // I can't put implementation in lambda easily for recursive without a class/static.
    // I'll add a static helper in AnimationSequence.
    
    auto rootAnim = createStepAnim(steps, 0);
    if (rootAnim) {
        AnimationManager::get().addAnimation(rootAnim);
    }
}

// Static helper to break recursion
std::shared_ptr<FAnimation> AnimationSequence::createStepAnim(std::shared_ptr<std::vector<Step>> steps, size_t index) {
    if (index >= steps->size()) return nullptr;
    
    const auto& step = (*steps)[index];
    
    float maxDuration = 0.0f;
    for (const auto& sub : step.animations) {
        maxDuration = std::max(maxDuration, sub.duration);
    }
    if (maxDuration <= 0.001f) maxDuration = 0.001f;
    
    auto masterAnim = std::make_shared<FAnimation>(0.0f, 1.0f, maxDuration, EEasing::Linear);
    
    masterAnim->onUpdate([step, maxDuration](float linearProgress) {
        float currentTime = linearProgress * maxDuration;
        for (const auto& sub : step.animations) {
            float subProgress = (sub.duration > 0.0f) ? std::clamp(currentTime / sub.duration, 0.0f, 1.0f) : 1.0f;
            float easedVal = Easing::apply(sub.easing, subProgress);
            if (sub.update) sub.update(easedVal);
        }
    });
    
    if (index + 1 < steps->size()) {
        auto nextIndex = index + 1;
        masterAnim->then([steps, nextIndex]() {
            return createStepAnim(steps, nextIndex);
        });
    }
    return masterAnim;
}

// ============================================================================
// AnimationManager
// ============================================================================

AnimationManager& AnimationManager::get() {
    static AnimationManager instance;
    return instance;
}

std::shared_ptr<FAnimation> AnimationManager::animate(float from, float to, float duration, 
                                    FAnimation::UpdateCallback onUpdate,
                                    EEasing easing) {
    auto anim = std::make_shared<FAnimation>(from, to, duration, easing);
    anim->onUpdate(onUpdate);
    anim->start();
    
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_animations.push_back(anim);
    }
    return anim;
}

std::shared_ptr<FAnimation> AnimationManager::animateNamed(const std::string& name,
                                          float from, float to, float duration,
                                          FAnimation::UpdateCallback onUpdate,
                                          EEasing easing) {
    // Cancel existing animation with same name
    cancelByName(name);
    
    auto anim = std::make_shared<FAnimation>(from, to, duration, easing);
    anim->onUpdate(onUpdate);
    anim->start();
    
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_animations.push_back(anim);
        m_namedAnimations[name] = anim;
    }
    return anim;
}

void AnimationManager::cancelByName(const std::string& name) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_namedAnimations.find(name);
    if (it != m_namedAnimations.end()) {
        if (it->second) {
            it->second->cancel();
        }
        m_namedAnimations.erase(it);
    }
}

bool AnimationManager::isRunning(const std::string& name) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_namedAnimations.find(name);
    return it != m_namedAnimations.end() && it->second && it->second->isRunning();
}

void AnimationManager::addAnimation(std::shared_ptr<FAnimation> anim) {
    anim->start();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_animations.push_back(anim);
    }
}

void AnimationManager::stopAll() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& anim : m_animations) {
        if (anim) anim->cancel();
    }
    m_animations.clear();
    m_namedAnimations.clear();
}

void AnimationManager::tick(float deltaTime) {
    if (!std::isfinite(deltaTime) || deltaTime < 0.0f) return;

    // Snapshot active animations under lock so callbacks can safely call animate()/cancelByName() without deadlocking
    std::vector<std::shared_ptr<FAnimation>> snapshot;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        snapshot = m_animations;
    }

    std::vector<std::shared_ptr<FAnimation>> completed;
    std::vector<std::shared_ptr<FAnimation>> chainsToStart;

    for (auto& anim : snapshot) {
        if (!anim) continue;
        bool stillRunning = anim->tick(deltaTime);
        if (!stillRunning) {
            if (auto next = anim->getNextAnimation()) {
                chainsToStart.push_back(std::move(next));
            }
            completed.push_back(anim);
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!completed.empty()) {
            std::erase_if(m_animations, [&](const std::shared_ptr<FAnimation>& a) {
                return !a || std::find(completed.begin(), completed.end(), a) != completed.end();
            });
        }

        // Clean up completed named animations
        for (auto namedIt = m_namedAnimations.begin(); namedIt != m_namedAnimations.end();) {
            if (!namedIt->second || namedIt->second->isComplete()) {
                namedIt = m_namedAnimations.erase(namedIt);
            } else {
                ++namedIt;
            }
        }
    }
    
    // Start chained animations (outside lock)
    for (auto& chain : chainsToStart) {
        addAnimation(chain);
    }
}

size_t AnimationManager::activeCount() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_animations.size(); 
}

} // namespace Engivix::UI
