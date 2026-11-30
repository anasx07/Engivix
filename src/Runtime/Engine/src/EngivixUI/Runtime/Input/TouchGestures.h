#pragma once

#include <glm/glm.hpp>
#include <functional>
#include <vector>
#include <chrono>
#include <unordered_map>

namespace Engivix::UI {

// ============================================================================
// Touch Gesture Types
// ============================================================================
enum class EGestureType {
    None,
    Tap,
    DoubleTap,
    LongPress,
    Pan,
    Swipe,
    Pinch,
    Rotate
};

enum class ESwipeDirection {
    None,
    Up,
    Down,
    Left,
    Right
};

// ============================================================================
// FGestureEvent - Gesture recognition result
// ============================================================================
struct FGestureEvent {
    EGestureType type = EGestureType::None;
    glm::vec2 position{0, 0};       // Center position
    glm::vec2 startPosition{0, 0};  // Where gesture started
    glm::vec2 delta{0, 0};          // Movement delta (for pan/swipe)
    glm::vec2 velocity{0, 0};       // Velocity (for swipe detection)
    float scale = 1.0f;             // Scale factor (for pinch, 1.0 = no change)
    float rotation = 0.0f;          // Rotation in radians (for rotate)
    ESwipeDirection swipeDirection = ESwipeDirection::None;
    int touchCount = 1;             // Number of touches involved
    bool isActive = false;          // Is the gesture ongoing?
    bool isComplete = false;        // Has the gesture finished?
};

// ============================================================================
// FTouchPoint - Individual touch tracking
// ============================================================================
struct FTouchPoint {
    int id = -1;
    glm::vec2 position{0, 0};
    glm::vec2 startPosition{0, 0};
    glm::vec2 previousPosition{0, 0};
    std::chrono::steady_clock::time_point startTime;
    bool isActive = false;
};

// ============================================================================
// FGestureRecognizer - Recognizes gestures from touch input
// ============================================================================
class FGestureRecognizer {
public:
    // Configuration
    float TapMaxDistance = 10.0f;           // Max movement for a tap
    float TapMaxDuration = 0.3f;            // Max duration for a tap (seconds)
    float DoubleTapMaxInterval = 0.3f;      // Max time between taps for double-tap
    float LongPressDuration = 0.5f;         // Duration for long press
    float SwipeMinVelocity = 200.0f;        // Min velocity for swipe detection
    float SwipeMinDistance = 50.0f;         // Min distance for swipe
    float PinchThreshold = 0.1f;            // Min scale change to trigger pinch
    
    // Touch input (call from platform layer)
    void OnTouchDown(int touchId, const glm::vec2& position) {
        FTouchPoint touch;
        touch.id = touchId;
        touch.position = position;
        touch.startPosition = position;
        touch.previousPosition = position;
        touch.startTime = std::chrono::steady_clock::now();
        touch.isActive = true;
        
        m_touches[touchId] = touch;
        m_touchCount++;
        
        UpdateGestureState();
    }
    
    void OnTouchMove(int touchId, const glm::vec2& position) {
        auto it = m_touches.find(touchId);
        if (it == m_touches.end()) return;
        
        it->second.previousPosition = it->second.position;
        it->second.position = position;
        
        UpdateGestureState();
    }
    
    void OnTouchUp(int touchId, const glm::vec2& position) {
        auto it = m_touches.find(touchId);
        if (it == m_touches.end()) return;
        
        it->second.position = position;
        it->second.isActive = false;
        
        RecognizeGesture(it->second);
        
        m_touches.erase(it);
        m_touchCount--;
        
        UpdateGestureState();
    }
    
    // Update (call once per frame for long press detection)
    void Update(float deltaTime) {
        m_timeSinceLastTap += deltaTime;
        
        // Check for long press
        for (auto& [id, touch] : m_touches) {
            if (!touch.isActive) continue;
            
            auto now = std::chrono::steady_clock::now();
            float duration = std::chrono::duration<float>(now - touch.startTime).count();
            float distance = glm::length(touch.position - touch.startPosition);
            
            if (duration >= LongPressDuration && distance < TapMaxDistance && !m_longPressTriggered) {
                FGestureEvent evt;
                evt.type = EGestureType::LongPress;
                evt.position = touch.position;
                evt.startPosition = touch.startPosition;
                evt.touchCount = 1;
                evt.isComplete = true;
                
                if (OnGesture) OnGesture(evt);
                m_longPressTriggered = true;
            }
        }
        
        // Update ongoing gestures
        if (m_touchCount >= 2) {
            UpdateMultiTouchGesture();
        } else if (m_touchCount == 1) {
            UpdatePanGesture();
        }
    }
    
    // Gesture callback
    std::function<void(const FGestureEvent&)> OnGesture;
    
    // State
    int GetTouchCount() const { return m_touchCount; }
    bool IsGestureActive() const { return m_activeGestureType != EGestureType::None; }
    EGestureType GetActiveGestureType() const { return m_activeGestureType; }

private:
    void UpdateGestureState() {
        if (m_touchCount == 0) {
            m_activeGestureType = EGestureType::None;
            m_longPressTriggered = false;
        }
    }
    
    void RecognizeGesture(const FTouchPoint& touch) {
        auto now = std::chrono::steady_clock::now();
        float duration = std::chrono::duration<float>(now - touch.startTime).count();
        float distance = glm::length(touch.position - touch.startPosition);
        glm::vec2 velocity = (duration > 0) ? (touch.position - touch.startPosition) / duration : glm::vec2(0);
        
        // Skip if long press was triggered
        if (m_longPressTriggered) return;
        
        // Check for swipe
        float speed = glm::length(velocity);
        if (speed >= SwipeMinVelocity && distance >= SwipeMinDistance) {
            FGestureEvent evt;
            evt.type = EGestureType::Swipe;
            evt.position = touch.position;
            evt.startPosition = touch.startPosition;
            evt.delta = touch.position - touch.startPosition;
            evt.velocity = velocity;
            evt.swipeDirection = GetSwipeDirection(velocity);
            evt.touchCount = 1;
            evt.isComplete = true;
            
            if (OnGesture) OnGesture(evt);
            return;
        }
        
        // Check for tap
        if (duration <= TapMaxDuration && distance <= TapMaxDistance) {
            // Check for double-tap
            if (m_timeSinceLastTap <= DoubleTapMaxInterval &&
                glm::length(touch.startPosition - m_lastTapPosition) < TapMaxDistance * 2) {
                
                FGestureEvent evt;
                evt.type = EGestureType::DoubleTap;
                evt.position = touch.position;
                evt.touchCount = 1;
                evt.isComplete = true;
                
                if (OnGesture) OnGesture(evt);
                m_timeSinceLastTap = 1000.0f;  // Reset to prevent triple-tap
            } else {
                FGestureEvent evt;
                evt.type = EGestureType::Tap;
                evt.position = touch.position;
                evt.touchCount = 1;
                evt.isComplete = true;
                
                if (OnGesture) OnGesture(evt);
                m_timeSinceLastTap = 0;
                m_lastTapPosition = touch.position;
            }
        }
    }
    
    void UpdatePanGesture() {
        if (m_touches.empty()) return;
        
        auto& touch = m_touches.begin()->second;
        float distance = glm::length(touch.position - touch.startPosition);
        
        if (distance > TapMaxDistance) {
            m_activeGestureType = EGestureType::Pan;
            
            FGestureEvent evt;
            evt.type = EGestureType::Pan;
            evt.position = touch.position;
            evt.startPosition = touch.startPosition;
            evt.delta = touch.position - touch.previousPosition;
            evt.touchCount = 1;
            evt.isActive = true;
            
            if (OnGesture) OnGesture(evt);
        }
    }
    
    void UpdateMultiTouchGesture() {
        if (m_touches.size() < 2) return;
        
        // Get first two touches
        auto it = m_touches.begin();
        const auto& t1 = it->second;
        ++it;
        const auto& t2 = it->second;
        
        // Current and previous distances
        glm::vec2 currentDelta = t1.position - t2.position;
        glm::vec2 prevDelta = t1.previousPosition - t2.previousPosition;
        
        float currentDist = glm::length(currentDelta);
        float prevDist = glm::length(prevDelta);
        
        if (prevDist > 0 && currentDist > 0) {
            float scale = currentDist / prevDist;
            
            // Pinch gesture
            if (std::abs(scale - 1.0f) > PinchThreshold) {
                m_activeGestureType = EGestureType::Pinch;
                
                FGestureEvent evt;
                evt.type = EGestureType::Pinch;
                evt.position = (t1.position + t2.position) * 0.5f;
                evt.scale = scale;
                evt.touchCount = 2;
                evt.isActive = true;
                
                if (OnGesture) OnGesture(evt);
            }
        }
    }
    
    ESwipeDirection GetSwipeDirection(const glm::vec2& velocity) {
        if (std::abs(velocity.x) > std::abs(velocity.y)) {
            return velocity.x > 0 ? ESwipeDirection::Right : ESwipeDirection::Left;
        } else {
            return velocity.y > 0 ? ESwipeDirection::Down : ESwipeDirection::Up;
        }
    }
    
    std::unordered_map<int, FTouchPoint> m_touches;
    int m_touchCount = 0;
    EGestureType m_activeGestureType = EGestureType::None;
    bool m_longPressTriggered = false;
    
    // Double-tap detection
    float m_timeSinceLastTap = 1000.0f;
    glm::vec2 m_lastTapPosition{0, 0};
};

} // namespace Engivix::UI
