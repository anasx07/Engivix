#pragma once

#include "Engivix/Core.h"

#include "Engivix/Core/Ref.h"
#include "Engivix/Core/KeyCodes.h"
#include <glm/glm.hpp>
#include <array>
#include <string>
#include <unordered_map>
#include <vector>
#include <functional>
#include <memory>

namespace Engivix::UI {

// ============================================================================
// EInputDeviceType - Supported input devices for dynamic glyph display
// ============================================================================
enum class EInputDeviceType : uint8_t {
    KeyboardMouse,
    Xbox,
    PlayStation,
    Nintendo,
    GenericGamepad
};

inline const char* ToString(EInputDeviceType dev) {
    switch (dev) {
        case EInputDeviceType::KeyboardMouse:   return "Keyboard & Mouse";
        case EInputDeviceType::Xbox:            return "Xbox Controller";
        case EInputDeviceType::PlayStation:     return "PlayStation Controller";
        case EInputDeviceType::Nintendo:        return "Nintendo Switch Controller";
        case EInputDeviceType::GenericGamepad:  return "Gamepad";
        default: return "Unknown";
    }
}

// ============================================================================
// EGlyphShape - Physical visual appearance of the prompt
// ============================================================================
enum class EGlyphShape : uint8_t {
    Circle,         // Console Face buttons (A, B, X, Y, Cross, Circle, Square, Triangle)
    RoundedKeycap,  // Keyboard keys (E, Space, F, Enter)
    Trigger,        // Analog triggers (RT, LT, R2, L2, ZR, ZL)
    Bumper,         // Shoulder bumpers (RB, LB, R1, L1, R, L)
    Mouse,          // Mouse icon with active button highlighted
    DPad,           // D-Pad direction arrows
    Stick,          // Thumbsticks (LS, RS, L3, R3)
    System          // Start, Select, Options, Share, Menu
};

// ============================================================================
// FGlyphVisual - Visual description of a rendered input glyph
// ============================================================================
struct FGlyphVisual {
    std::string Label;                  // Text fallback / keycap label (e.g. "A", "✕", "E")
    std::string SecondaryLabel;         // Subtext if any (e.g. "HOLD")
    std::string IconId;                 // Named SVG or texture ID if available
    EGlyphShape Shape = EGlyphShape::Circle;

    glm::vec4 AccentColor{1.0f};        // PlayStation blue/pink/green/red or Xbox button color
    glm::vec4 BackgroundColor{0.15f, 0.16f, 0.18f, 1.0f};
    glm::vec4 BorderColor{0.3f, 0.32f, 0.36f, 1.0f};
    glm::vec4 TextColor{1.0f, 1.0f, 1.0f, 1.0f};
    
    float AspectRatio = 1.0f;           // > 1.0 for wide keys like Spacebar, Shift, Tab
    int MouseButtonIndex = -1;          // 0: Left, 1: Right, 2: Middle, -1: Not mouse
};

// ============================================================================
// FActionGlyphMapping - Action to multi-device input binding
// ============================================================================
struct FActionGlyphMapping {
    std::string ActionName;
    KeyCode KbmKey = KeyCode::Unknown;
    GamepadButton XboxButton = GamepadButton::Count;
    GamepadButton PsButton = GamepadButton::Count;
    GamepadButton NintendoButton = GamepadButton::Count;
    GamepadAxis Axis = GamepadAxis::Count;
};

// ============================================================================
// FInputGlyphManager - Central Auto-Glyph Controller
// ============================================================================
class ENG_UI_CORE_API FInputGlyphManager {
public:
    using FOnDeviceChanged = std::function<void(EInputDeviceType oldDev, EInputDeviceType newDev)>;

    static FInputGlyphManager& Get();

    FInputGlyphManager();
    ~FInputGlyphManager() = default;

    // Active Device Access
    EInputDeviceType GetActiveDevice() const { return m_ActiveDevice; }
    void SetActiveDevice(EInputDeviceType device);

    // Auto-detection notifications (called by InputRouter / Engine)
    void NotifyKeyboardMouseInput();
    void NotifyGamepadInput(int gamepadId, const std::string& gamepadName);

    // Frame update for active polling & deadzone filtering
    void Tick(float deltaTime);
    void ResetAutoDetection();

    // Device change listeners
    int RegisterDeviceChangeListener(FOnDeviceChanged callback);
    void UnregisterDeviceChangeListener(int listenerId);

    // Action Registration & Lookups
    void RegisterAction(const FActionGlyphMapping& mapping);
    void RegisterDefaultActions();

    // Query Glyphs
    FGlyphVisual GetGlyphForAction(const std::string& actionName) const;
    FGlyphVisual GetGlyphForAction(const std::string& actionName, EInputDeviceType device) const;
    FGlyphVisual GetGlyphForButton(GamepadButton button, EInputDeviceType device) const;
    FGlyphVisual GetGlyphForKey(KeyCode key) const;

    // Platform Gamepad Name parser
    static EInputDeviceType DetectDeviceFromGamepadName(const std::string& name);

    // Lock device for testing / debugging / forced platform mode
    void SetForcedDevice(bool enable, EInputDeviceType device = EInputDeviceType::Xbox) {
        m_bForcedDevice = enable;
        if (enable) SetActiveDevice(device);
    }
    bool IsDeviceForced() const { return m_bForcedDevice; }

private:
    EInputDeviceType m_ActiveDevice = EInputDeviceType::KeyboardMouse;
    bool m_bForcedDevice = false;

    std::unordered_map<std::string, FActionGlyphMapping> m_ActionMappings;
    std::unordered_map<int, FOnDeviceChanged> m_Listeners;
    int m_NextListenerId = 1;

    // Debouncing to avoid jitter between mouse and stick drift
    float m_DeviceSwitchCooldown = 0.0f;
    static constexpr float SWITCH_COOLDOWN_TIME = 0.15f;

    struct GamepadActivityTracker {
        bool Initialized = false;
        float SettleTimer = 0.0f;
        int ActiveStreak = 0;
        static constexpr float SETTLE_DURATION = 0.25f;
        static constexpr int REQUIRED_ACTIVE_STREAK = 2;
        std::array<float, static_cast<size_t>(GamepadAxis::Count)> InitialAxes{};
        std::array<float, static_cast<size_t>(GamepadAxis::Count)> PrevAxes{};
        std::array<bool, static_cast<size_t>(GamepadButton::Count)> StartupButtons{};
        std::array<bool, static_cast<size_t>(GamepadButton::Count)> PrevButtons{};
    };
    std::array<GamepadActivityTracker, 4> m_GamepadTrackers{};

    void BroadcastDeviceChanged(EInputDeviceType oldDev, EInputDeviceType newDev);
};

} // namespace Engivix::UI
