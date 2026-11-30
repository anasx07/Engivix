#pragma once

#include <string>
#include <unordered_map>
#include <functional>
#include <cmath>
#include <glm/glm.hpp>

#include "Animation.h"

namespace Engivix::UI {

// ============================================================================
// FPropertyId - Efficient identifier for widget properties
// ============================================================================
struct FPropertyId {
    uint32_t id;

    constexpr FPropertyId() : id(0) {}
    constexpr FPropertyId(uint32_t inId) : id(inId) {}

    // Compile-time FNV-1a hash for string literals
    static constexpr uint32_t HashString(const char* str) {
        uint32_t hash = 2166136261u;
        while (*str) {
            hash ^= static_cast<uint32_t>(*str++);
            hash *= 16777619u;
        }
        return hash;
    }

    bool operator==(const FPropertyId& other) const { return id == other.id; }
    bool operator!=(const FPropertyId& other) const { return id != other.id; }
    bool operator<(const FPropertyId& other) const { return id < other.id; }
};

} // namespace Engivix::UI

// Custom hash for FPropertyId to use in unordered_map
namespace std {
    template <>
    struct hash<Engivix::UI::FPropertyId> {
        size_t operator()(const Engivix::UI::FPropertyId& p) const {
            return static_cast<size_t>(p.id);
        }
    };
}

namespace Engivix::UI {

// String literal operator for easy property ID creation: "opacity"_prop
inline constexpr FPropertyId operator ""_prop(const char* str, size_t) {
    return FPropertyId(FPropertyId::HashString(str));
}

namespace PropertyIds {
    inline constexpr FPropertyId Opacity = "opacity"_prop;
    inline constexpr FPropertyId Visibility = "visibility"_prop;
    inline constexpr FPropertyId Background = "background"_prop;
    inline constexpr FPropertyId Color = "color"_prop;
    inline constexpr FPropertyId Tint = "tint"_prop;
    inline constexpr FPropertyId Scale = "scale"_prop;
    inline constexpr FPropertyId Rotation = "rotation"_prop;
    inline constexpr FPropertyId Offset = "offset"_prop;
}

// ============================================================================
// Easing Functions
// ============================================================================

// EEasing is now defined in Animation.h to avoid duplication
inline float applyEasing(EEasing easing, float t) {
    return Easing::apply(easing, t);
}

// ============================================================================
// FTransition - Defines a property transition
// ============================================================================
struct FTransition {
    FPropertyId property;       // Property ID
    float duration = 0.2f;      // Duration in seconds
    EEasing easing = EEasing::EaseInOut;
    float delay = 0.0f;         // Delay before starting
    
    FTransition() = default;
    FTransition(FPropertyId prop, float dur, EEasing ease = EEasing::EaseInOut, float del = 0.0f)
        : property(prop), duration(dur), easing(ease), delay(del) {}

    // Legacy support for string-based creation (hashes internally)
    FTransition(const std::string& prop, float dur, EEasing ease = EEasing::EaseInOut, float del = 0.0f)
        : property(FPropertyId::HashString(prop.c_str())), duration(dur), easing(ease), delay(del) {}
};

// ============================================================================
// FTransitionState - Active transition for a property
// ============================================================================
struct FTransitionState {
    float startTime = 0.0f;     // When transition started
    float elapsed = 0.0f;       // Current elapsed time
    float progress = 0.0f;      // 0-1 progress (after easing)
    bool active = false;
    
    // For color transitions
    glm::vec4 startColor{0};
    glm::vec4 targetColor{0};
    glm::vec4 currentColor{0};
    
    // For float transitions
    float startValue = 0.0f;
    float targetValue = 0.0f;
    float currentValue = 0.0f;
    
    void reset() {
        elapsed = 0.0f;
        progress = 0.0f;
        active = false;
    }
};

// ============================================================================
// Transition Manager - Manages transitions for a widget
// ============================================================================
class FTransitionManager {
public:
    // Add a transition definition for a property
    void addTransition(const FTransition& transition) {
        m_transitions[transition.property] = transition;
    }
    
    // Start a color transition
    void startColorTransition(FPropertyId property, const glm::vec4& target) {
        auto it = m_transitions.find(property);
        if (it == m_transitions.end()) return;
        
        auto& state = m_states[property];
        if (!state.active) {
            state.startColor = state.currentColor;
        }
        state.targetColor = target;
        state.elapsed = 0.0f;
        state.active = true;
    }

    void startColorTransition(const std::string& property, const glm::vec4& target) {
        startColorTransition(FPropertyId(FPropertyId::HashString(property.c_str())), target);
    }
    
    // Start a float transition
    void startFloatTransition(FPropertyId property, float target) {
        auto it = m_transitions.find(property);
        if (it == m_transitions.end()) return;
        
        auto& state = m_states[property];
        if (!state.active) {
            state.startValue = state.currentValue;
        }
        state.targetValue = target;
        state.elapsed = 0.0f;
        state.active = true;
    }

    void startFloatTransition(const std::string& property, float target) {
        startFloatTransition(FPropertyId(FPropertyId::HashString(property.c_str())), target);
    }
    
    // Update all transitions
    void update(float deltaTime) {
        for (auto& [propertyId, state] : m_states) {
            if (!state.active) continue;
            
            auto it = m_transitions.find(propertyId);
            if (it == m_transitions.end()) continue;
            
            const auto& transition = it->second;
            
            // Handle delay
            if (state.elapsed < transition.delay) {
                state.elapsed += deltaTime;
                continue;
            }
            
            // Calculate progress
            float timeInTransition = state.elapsed - transition.delay;
            float rawProgress = std::min(timeInTransition / transition.duration, 1.0f);
            state.progress = applyEasing(transition.easing, rawProgress);
            
            // Interpolate color
            state.currentColor = glm::mix(state.startColor, state.targetColor, state.progress);
            
            // Interpolate float
            state.currentValue = state.startValue + (state.targetValue - state.startValue) * state.progress;
            
            state.elapsed += deltaTime;
            
            // Check if complete
            if (rawProgress >= 1.0f) {
                state.active = false;
                state.currentColor = state.targetColor;
                state.currentValue = state.targetValue;
            }
        }
    }
    
    // Get current interpolated color
    glm::vec4 getColor(FPropertyId property, const glm::vec4& defaultValue) const {
        auto it = m_states.find(property);
        if (it != m_states.end()) {
            return it->second.currentColor;
        }
        return defaultValue;
    }

    glm::vec4 getColor(const std::string& property, const glm::vec4& defaultValue) const {
        return getColor(FPropertyId(FPropertyId::HashString(property.c_str())), defaultValue);
    }
    
    // Get current interpolated float
    float getFloat(FPropertyId property, float defaultValue) const {
        auto it = m_states.find(property);
        if (it != m_states.end()) {
            return it->second.currentValue;
        }
        return defaultValue;
    }

    float getFloat(const std::string& property, float defaultValue) const {
        return getFloat(FPropertyId(FPropertyId::HashString(property.c_str())), defaultValue);
    }
    
    // Set initial color (without transition)
    void setColor(FPropertyId property, const glm::vec4& color) {
        auto& state = m_states[property];
        state.currentColor = color;
        state.targetColor = color;
        state.startColor = color;
    }

    void setColor(const std::string& property, const glm::vec4& color) {
        setColor(FPropertyId(FPropertyId::HashString(property.c_str())), color);
    }
    
    // Set initial float (without transition)
    void setFloat(FPropertyId property, float value) {
        auto& state = m_states[property];
        state.currentValue = value;
        state.targetValue = value;
        state.startValue = value;
    }

    void setFloat(const std::string& property, float value) {
        setFloat(FPropertyId(FPropertyId::HashString(property.c_str())), value);
    }
    
    // Check if any transition is active
    bool hasActiveTransitions() const {
        for (const auto& [_, state] : m_states) {
            if (state.active) return true;
        }
        return false;
    }
    
private:
    std::unordered_map<FPropertyId, FTransition> m_transitions;
    std::unordered_map<FPropertyId, FTransitionState> m_states;
};

} // namespace Engivix::UI
