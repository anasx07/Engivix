#pragma once

#include "Engivix/Core.h"

#include <functional>
#include <vector>
#include <memory>
#include <cmath>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <mutex>
#include <glm/glm.hpp>

namespace Engivix::UI {

// Easing function types
enum class EEasing {
    Linear,
    EaseInQuad, EaseOutQuad, EaseInOutQuad,
    EaseInCubic, EaseOutCubic, EaseInOutCubic,
    EaseInQuart, EaseOutQuart, EaseInOutQuart,
    EaseInExpo, EaseOutExpo, EaseInOutExpo,
    EaseInBack, EaseOutBack, EaseInOutBack,
    EaseInElastic, EaseOutElastic,
    EaseInBounce, EaseOutBounce,
    
    // Legacy aliases
    EaseIn = EaseInQuad,
    EaseOut = EaseOutQuad,
    EaseInOut = EaseInOutQuad
};

// Easing functions
class ENG_UI_CORE_API Easing {
public:
    static float apply(EEasing type, float t);
};

inline void AdvanceScalarSpring(float& current, float target, float& velocity,
                                float stiffness, float damping, float mass, float deltaTime) {
    if (!std::isfinite(deltaTime) || deltaTime <= 0.0f) return;
    if (!std::isfinite(stiffness) || stiffness <= 0.0f || !std::isfinite(mass) || mass <= 0.0f ||
        !std::isfinite(damping) || !std::isfinite(current) || !std::isfinite(target) || !std::isfinite(velocity)) {
        current = target;
        velocity = 0.0f;
        return;
    }

    const float clampedDt = std::min(deltaTime, 0.25f);
    const float invMass = 1.0f / mass;
    const float omega = std::sqrt(stiffness * invMass);
    const float gamma = std::max(0.0f, damping) * invMass;
    const float maxRate = std::max(omega, gamma);
    const float maxSubDt = 0.2f / std::max(1.0f, maxRate);
    const int subSteps = std::clamp(static_cast<int>(std::ceil(clampedDt / maxSubDt)), 1, 256);
    const float subDt = clampedDt / static_cast<float>(subSteps);

    for (int i = 0; i < subSteps; ++i) {
        const float force = -stiffness * (current - target) - damping * velocity;
        velocity += (force * invMass) * subDt;
        current += velocity * subDt;
    }

    if (!std::isfinite(current) || !std::isfinite(velocity)) {
        current = target;
        velocity = 0.0f;
    }
}

// Spring Physics
struct Spring {
    float stiffness = 100.0f;
    float damping = 10.0f;
    float mass = 1.0f;
    float velocity = 0.0f;
    float current = 0.0f;
    float target = 0.0f;
    
    Spring() = default;
    Spring(float k, float d, float m = 1.0f) : stiffness(k), damping(d), mass(m) {}
    
    void reset(float val) {
        current = target = val;
        velocity = 0;
    }
    
    void setTarget(float t) { target = t; }
    
    // Updates physics step. Returns true if settling (moving).
    // Uses substepped semi-implicit Euler integration for stability.
    bool update(float deltaTime) {
        if (deltaTime <= 0.0f) return false;
        
        AdvanceScalarSpring(current, target, velocity, stiffness, damping, mass, deltaTime);
        
        // Snap to target if very close and slow
        if (std::abs(current - target) < 0.001f && std::abs(velocity) < 0.001f) {
            current = target;
            velocity = 0.0f;
            return false;
        }
        return true;
    }
    
    float value() const { return current; }
};

class FAnimation;

// Single animation instance
class ENG_UI_CORE_API FAnimation : public std::enable_shared_from_this<FAnimation> {
public:
    using UpdateCallback = std::function<void(float)>;
    using CompleteCallback = std::function<void()>;
    using AnimationFactory = std::function<std::shared_ptr<FAnimation>()>;
    
    struct AnimationConstants {
        static constexpr float DefaultDuration = 0.3f;
        static constexpr float DefaultSpringSpeed = 10.0f;
        static constexpr float DefaultSpringDampening = 0.8f;
        static constexpr float DefaultSmoothTime = 0.1f;
        static constexpr float DefaultDeltaTime = 0.016f;
    };

    FAnimation(float from, float to, float duration = AnimationConstants::DefaultDuration, EEasing easing = EEasing::EaseOutQuad)
        : m_from(from), m_to(to), m_duration(duration), m_easing(easing) {}
    
    FAnimation& onUpdate(UpdateCallback callback);
    FAnimation& onComplete(CompleteCallback callback);
    FAnimation& delay(float d);
    FAnimation& loop(bool looping);
    FAnimation& pingPong(bool pp);
    FAnimation& then(AnimationFactory nextFactory);
    FAnimation& onCancel(CompleteCallback callback);
    
    std::shared_ptr<FAnimation> getNextAnimation();
    
    void start();
    void stop();
    void cancel();
    void pause();
    void resume();
    
    bool isRunning() const { return m_isRunning && !m_isComplete; }
    bool isComplete() const { return m_isComplete; }
    
    bool tick(float deltaTime);

private:
    float m_from = 0;
    float m_to = 1;
    float m_duration = AnimationConstants::DefaultDuration;
    float m_delay = 0;
    float m_elapsed = 0;
    EEasing m_easing = EEasing::EaseOutQuad;
    
    UpdateCallback m_onUpdate;
    CompleteCallback m_onComplete;
    CompleteCallback m_onCancel;
    AnimationFactory m_nextAnimationFactory;
    
    bool m_isRunning = false;
    bool m_isPaused = false;
    bool m_isComplete = false;
    bool m_loop = false;
    bool m_pingPong = false;
    bool m_forward = true;
};

// Animation Sequence Builder
class ENG_UI_CORE_API AnimationSequence {
public:
    AnimationSequence();
    
    // Add a step: Animate value from 0 to 1 over duration
    AnimationSequence& then(std::function<void(float)> updateFn, float duration, EEasing easing = EEasing::EaseOutQuad);
    
    // Add a parallel animation to the *current* step (must call then() first)
    AnimationSequence& with(std::function<void(float)> updateFn, float duration, EEasing easing = EEasing::EaseOutQuad);
    
    // helper: implicit 'then' for first item?
    
    // Start the sequence
    void start();

private:
    struct Step {
        struct SubAnim {
            std::function<void(float)> update;
            float duration;
            EEasing easing;
        };
        std::vector<SubAnim> animations;
    };
    
    std::vector<Step> m_steps;
    
    static std::shared_ptr<FAnimation> createStepAnim(std::shared_ptr<std::vector<Step>> steps, size_t index);
};

// Animation manager
class ENG_UI_CORE_API AnimationManager {
public:
    static AnimationManager& get();
    
    std::shared_ptr<FAnimation> animate(float from, float to, float duration, 
                                        FAnimation::UpdateCallback onUpdate,
                                        EEasing easing = EEasing::EaseOutQuad);
    
    std::shared_ptr<FAnimation> animateNamed(const std::string& name,
                                              float from, float to, float duration,
                                              FAnimation::UpdateCallback onUpdate,
                                              EEasing easing = EEasing::EaseOutQuad);
    
    void cancelByName(const std::string& name);
    bool isRunning(const std::string& name);
    
    void addAnimation(std::shared_ptr<FAnimation> anim);
    void stopAll();
    void tick(float deltaTime);
    
    size_t activeCount();

private:
    AnimationManager() = default;
    
    std::vector<std::shared_ptr<FAnimation>> m_animations;
    std::unordered_map<std::string, std::shared_ptr<FAnimation>> m_namedAnimations;
    std::mutex m_mutex;
};

// Helper function
inline std::shared_ptr<FAnimation> Animate(float from, float to, float duration,
                                           FAnimation::UpdateCallback onUpdate,
                                           EEasing easing = EEasing::EaseOutQuad) {
    return AnimationManager::get().animate(from, to, duration, onUpdate, easing);
}

// Animate multiple values
struct FAnimatedValue {
    float current = 0;
    float target = 0;
    float velocity = 0;
    
    void setCurrent(float val) { current = val; }
    void setTarget(float val) { target = val; }
    
    bool isAnimating(float threshold = 0.001f) const {
        return std::abs(current - target) > threshold || std::abs(velocity) > threshold;
    }
    
    void springTick(float stiffness, float damping, float deltaTime) {
        AdvanceScalarSpring(current, target, velocity, stiffness, damping, 1.0f, deltaTime);
        
        if (!isAnimating()) {
            current = target;
            velocity = 0;
        }
    }

    void lerpTick(float speed, float deltaTime) {
        float diff = target - current;
        float step = speed * deltaTime;
        if (std::abs(diff) < step) {
            current = target;
        } else {
            current += (diff > 0 ? step : -step);
        }
    }

    operator float() const { return current; }
};

struct FAnimatedColor {
    FAnimatedValue r, g, b, a;
    
    void setTarget(float tr, float tg, float tb, float ta = 1.0f) {
        r.target = tr; g.target = tg; b.target = tb; a.target = ta;
    }
    
    void setTarget(const glm::vec4& color) {
        setTarget(color.r, color.g, color.b, color.a);
    }
    
    void setCurrent(float cr, float cg, float cb, float ca = 1.0f) {
        r.current = cr; g.current = cg; b.current = cb; a.current = ca;
    }
    
    void setCurrent(const glm::vec4& color) {
        setCurrent(color.r, color.g, color.b, color.a);
    }
    
    void springTick(float stiffness, float damping, float deltaTime) {
        r.springTick(stiffness, damping, deltaTime);
        g.springTick(stiffness, damping, deltaTime);
        b.springTick(stiffness, damping, deltaTime);
        a.springTick(stiffness, damping, deltaTime);
    }

    void lerpTick(float speed, float deltaTime) {
        r.lerpTick(speed, deltaTime);
        g.lerpTick(speed, deltaTime);
        b.lerpTick(speed, deltaTime);
        a.lerpTick(speed, deltaTime);
    }
    
    glm::vec4 current() const {
        return {r.current, g.current, b.current, a.current};
    }
    
    bool isAnimating(float threshold = 0.001f) const {
        return r.isAnimating(threshold) || g.isAnimating(threshold) || 
               b.isAnimating(threshold) || a.isAnimating(threshold);
    }
};

using FAnimatedFloat = FAnimatedValue;

struct FAnimatedVector2 {
    FAnimatedValue x, y;
    
    void setTarget(float tx, float ty) { x.target = tx; y.target = ty; }
    void setTarget(const glm::vec2& v) { setTarget(v.x, v.y); }
    
    void setCurrent(float cx, float cy) { x.current = cx; y.current = cy; }
    void setCurrent(const glm::vec2& v) { setCurrent(v.x, v.y); }
    
    void springTick(float stiffness, float damping, float deltaTime) {
        x.springTick(stiffness, damping, deltaTime);
        y.springTick(stiffness, damping, deltaTime);
    }
    
    void lerpTick(float speed, float deltaTime) {
        x.lerpTick(speed, deltaTime);
        y.lerpTick(speed, deltaTime);
    }
    
    glm::vec2 current() const { return {x.current, y.current}; }
    
    bool isAnimating(float threshold = 0.001f) const {
        return x.isAnimating(threshold) || y.isAnimating(threshold);
    }
};

struct FAnimatedVector4 {
    FAnimatedValue x, y, z, w;
    
    void setTarget(float tx, float ty, float tz, float tw) { 
        x.target = tx; y.target = ty; z.target = tz; w.target = tw; 
    }
    void setTarget(const glm::vec4& v) { setTarget(v.x, v.y, v.z, v.w); }
    
    void setCurrent(float cx, float cy, float cz, float cw) { 
        x.current = cx; y.current = cy; z.current = cz; w.current = cw; 
    }
    void setCurrent(const glm::vec4& v) { setCurrent(v.x, v.y, v.z, v.w); }
    
    void springTick(float stiffness, float damping, float deltaTime) {
        x.springTick(stiffness, damping, deltaTime);
        y.springTick(stiffness, damping, deltaTime);
        z.springTick(stiffness, damping, deltaTime);
        w.springTick(stiffness, damping, deltaTime);
    }
    
    void lerpTick(float speed, float deltaTime) {
        x.lerpTick(speed, deltaTime);
        y.lerpTick(speed, deltaTime);
        z.lerpTick(speed, deltaTime);
        w.lerpTick(speed, deltaTime);
    }
    
    glm::vec4 current() const { return {x.current, y.current, z.current, w.current}; }
    
    bool isAnimating(float threshold = 0.001f) const {
        return x.isAnimating(threshold) || y.isAnimating(threshold) || 
               z.isAnimating(threshold) || w.isAnimating(threshold);
    }
};

// ============================================================================
// FRippleEffect - Material Design-style click ripple animation
// ============================================================================
struct FRippleEffect {
    glm::vec2 origin = {0, 0};       // Click origin point
    float radius = 0.0f;              // Current ripple radius
    float maxRadius = 0.0f;           // Target radius (diagonal of widget)
    float alpha = 0.0f;               // Current opacity
    float progress = 0.0f;            // Animation progress 0.0 -> 1.0
    bool active = false;              // Is ripple animating?
    
    // Style
    glm::vec4 color = {1.0f, 1.0f, 1.0f, 0.3f}; // Ripple color with base alpha
    float duration = 0.4f;                       // Animation duration in seconds
    float fadeStartAt = 0.5f;                    // Start fading at this progress
    
    /// Start a new ripple at the given origin point
    void start(const glm::vec2& clickPos, const glm::vec2& widgetSize) {
        origin = clickPos;
        
        // Max radius = distance to farthest corner
        float dx = std::max(clickPos.x, widgetSize.x - clickPos.x);
        float dy = std::max(clickPos.y, widgetSize.y - clickPos.y);
        maxRadius = std::sqrt(dx * dx + dy * dy) * 1.2f; // 20% overshoot
        
        radius = 0.0f;
        alpha = color.a;
        progress = 0.0f;
        active = true;
    }
    
    /// Tick the animation
    void tick(float deltaTime) {
        if (!active) return;
        
        progress += deltaTime / duration;
        
        if (progress >= 1.0f) {
            progress = 1.0f;
            active = false;
            alpha = 0.0f;
            return;
        }
        
        // Ease-out radius expansion
        float easedProgress = 1.0f - std::pow(1.0f - progress, 3.0f); // EaseOutCubic
        radius = maxRadius * easedProgress;
        
        // Fade out after fadeStartAt
        if (progress > fadeStartAt) {
            float fadeProgress = (progress - fadeStartAt) / (1.0f - fadeStartAt);
            alpha = color.a * (1.0f - fadeProgress);
        } else {
            alpha = color.a;
        }
    }
    
    /// Check if ripple is visible
    bool isVisible() const {
        return active && alpha > 0.001f;
    }
    
    /// Get current ripple color with animated alpha
    glm::vec4 getCurrentColor() const {
        return {color.r, color.g, color.b, alpha};
    }
    
    // Fluent setters
    FRippleEffect& rippleColor(const glm::vec4& c) { color = c; return *this; }
    FRippleEffect& rippleDuration(float d) { duration = d; return *this; }
    FRippleEffect& rippleFadeStart(float f) { fadeStartAt = f; return *this; }
    
    // Presets
    static FRippleEffect Light() {
        FRippleEffect r;
        r.color = {1.0f, 1.0f, 1.0f, 0.35f};
        return r;
    }
    
    static FRippleEffect Dark() {
        FRippleEffect r;
        r.color = {0.0f, 0.0f, 0.0f, 0.15f};
        return r;
    }
    
    static FRippleEffect Accent(const glm::vec4& accentColor) {
        FRippleEffect r;
        r.color = {accentColor.r, accentColor.g, accentColor.b, 0.25f};
        return r;
    }
};

} // namespace Engivix::UI
