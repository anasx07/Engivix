#include "EngivixUI/Runtime/Input/InputGlyphManager.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIInputProvider.h"
#include <algorithm>
#include <cctype>

namespace Engivix::UI {

// Helper: case-insensitive substring search
static bool CaseInsensitiveContains(const std::string& str, const std::string& sub) {
    if (sub.empty()) return true;
    if (str.length() < sub.length()) return false;

    auto it = std::search(
        str.begin(), str.end(),
        sub.begin(), sub.end(),
        [](char ch1, char ch2) { return std::tolower(static_cast<unsigned char>(ch1)) == std::tolower(static_cast<unsigned char>(ch2)); }
    );
    return it != str.end();
}

FInputGlyphManager& FInputGlyphManager::Get() {
    static FInputGlyphManager instance;
    return instance;
}

FInputGlyphManager::FInputGlyphManager() {
    RegisterDefaultActions();
}

void FInputGlyphManager::SetActiveDevice(EInputDeviceType device) {
    if (m_ActiveDevice == device) return;

    EInputDeviceType oldDevice = m_ActiveDevice;
    m_ActiveDevice = device;
    m_DeviceSwitchCooldown = SWITCH_COOLDOWN_TIME;

    UILogger::info("[InputGlyph] Switched active device to: {}", ToString(device));
    BroadcastDeviceChanged(oldDevice, device);
}

void FInputGlyphManager::NotifyKeyboardMouseInput() {
    if (m_bForcedDevice || m_DeviceSwitchCooldown > 0.0f) return;
    if (m_ActiveDevice != EInputDeviceType::KeyboardMouse) {
        SetActiveDevice(EInputDeviceType::KeyboardMouse);
    }
}

void FInputGlyphManager::NotifyGamepadInput(int gamepadId, const std::string& gamepadName) {
    if (m_bForcedDevice || m_DeviceSwitchCooldown > 0.0f) return;

    EInputDeviceType detectedType = DetectDeviceFromGamepadName(gamepadName);
    if (m_ActiveDevice != detectedType) {
        SetActiveDevice(detectedType);
    }
}

EInputDeviceType FInputGlyphManager::DetectDeviceFromGamepadName(const std::string& name) {
    if (name.empty()) return EInputDeviceType::Xbox;

    if (CaseInsensitiveContains(name, "dualsense") ||
        CaseInsensitiveContains(name, "dualshock") ||
        CaseInsensitiveContains(name, "sony") ||
        CaseInsensitiveContains(name, "ps4") ||
        CaseInsensitiveContains(name, "ps5") ||
        CaseInsensitiveContains(name, "playstation") ||
        CaseInsensitiveContains(name, "wireless controller")) {
        return EInputDeviceType::PlayStation;
    }

    if (CaseInsensitiveContains(name, "nintendo") ||
        CaseInsensitiveContains(name, "switch") ||
        CaseInsensitiveContains(name, "joy-con") ||
        CaseInsensitiveContains(name, "pro controller")) {
        return EInputDeviceType::Nintendo;
    }

    // Default PC gamepad standard (XInput / Xbox compatible)
    return EInputDeviceType::Xbox;
}

void FInputGlyphManager::ResetAutoDetection() {
    m_GamepadTrackers.fill({});
    m_DeviceSwitchCooldown = 0.0f;
    m_ActiveDevice = EInputDeviceType::KeyboardMouse;
}

void FInputGlyphManager::Tick(float deltaTime) {
    if (m_DeviceSwitchCooldown > 0.0f) {
        m_DeviceSwitchCooldown = std::max(0.0f, m_DeviceSwitchCooldown - deltaTime);
    }

    if (m_bForcedDevice) return;
    IUIInputProvider& input = GetUIInputProvider();
    if (!input.IsApplicationFocused()) return;

    const bool bKbmActive = input.HasKeyboardMouseActivity();
    bool bGamepadActive = false;
    int activeSlot = -1;
    std::string switchReason;

    constexpr int kMaxSlots = static_cast<int>(m_GamepadTrackers.size());
    constexpr int kNumButtons = static_cast<int>(GamepadButton::Count);
    constexpr int kNumAxes = static_cast<int>(GamepadAxis::Count);

    for (int gp = 0; gp < kMaxSlots; ++gp) {
        auto& tracker = m_GamepadTrackers[gp];
        if (!input.IsGamepadConnected(gp)) {
            tracker.Initialized = false;
            tracker.ActiveStreak = 0;
            continue;
        }

        std::array<bool, static_cast<size_t>(GamepadButton::Count)> curButtons{};
        for (int b = 0; b < kNumButtons; ++b) {
            curButtons[b] = input.IsGamepadButtonPressed(gp, b);
        }

        std::array<float, static_cast<size_t>(GamepadAxis::Count)> curAxes{};
        for (int a = 0; a < kNumAxes; ++a) {
            curAxes[a] = input.GetGamepadAxis(gp, a);
        }

        // Capture initial resting state on first connection so idle triggers (0.0f on some drivers),
        // stuck HID bits, or startup driver wakeup drift never cause false Xbox switches.
        if (!tracker.Initialized) {
            tracker.InitialAxes = curAxes;
            tracker.PrevAxes = curAxes;
            tracker.StartupButtons = curButtons;
            tracker.PrevButtons = curButtons;
            tracker.SettleTimer = 0.0f;
            tracker.ActiveStreak = 0;
            tracker.Initialized = true;
            continue;
        }

        tracker.SettleTimer += std::max(0.0f, deltaTime);
        const bool settled = (tracker.SettleTimer >= GamepadActivityTracker::SETTLE_DURATION);

        bool slotSampleActive = false;
        std::string slotReason;
        if (!settled) {
            // During driver wakeup settle window, continuously baseline both axes and any stuck bits.
            tracker.InitialAxes = curAxes;
            for (int b = 0; b < kNumButtons; ++b) {
                if (curButtons[b]) tracker.StartupButtons[b] = true;
            }
            tracker.ActiveStreak = 0;
        } else {
            for (int b = 0; b < kNumButtons; ++b) {
                if (!curButtons[b]) tracker.StartupButtons[b] = false;
                if (curButtons[b] && !tracker.StartupButtons[b]) {
                    slotSampleActive = true;
                    slotReason = "btn=" + std::to_string(b);
                    break;
                }
            }

            if (!slotSampleActive) {
                for (int a = 0; a < kNumAxes; ++a) {
                    const float axisVal = curAxes[a];
                    const float restVal = tracker.InitialAxes[a];
                    const float prevVal = tracker.PrevAxes[a];
                    const bool isTrigger = (a == static_cast<int>(GamepadAxis::LeftTrigger) ||
                                            a == static_cast<int>(GamepadAxis::RightTrigger));
                    if (isTrigger) {
                        const bool moved = (std::abs(axisVal - restVal) > 0.35f) || (std::abs(axisVal - prevVal) > 0.20f);
                        if (axisVal > 0.10f && moved) {
                            slotSampleActive = true;
                            slotReason = "trigger=" + std::to_string(a) + " rest=" + std::to_string(restVal) + " cur=" + std::to_string(axisVal);
                            break;
                        }
                    } else {
                        const bool moved = (std::abs(axisVal - restVal) > 0.30f) || (std::abs(axisVal - prevVal) > 0.15f);
                        if (std::abs(axisVal) > 0.65f && moved) {
                            slotSampleActive = true;
                            slotReason = "axis=" + std::to_string(a) + " rest=" + std::to_string(restVal) + " cur=" + std::to_string(axisVal);
                            break;
                        }
                    }
                }
            }

            if (slotSampleActive) {
                tracker.ActiveStreak++;
            } else {
                tracker.ActiveStreak = 0;
            }
        }

        tracker.PrevButtons = curButtons;
        tracker.PrevAxes = curAxes;

        if (settled && tracker.ActiveStreak >= GamepadActivityTracker::REQUIRED_ACTIVE_STREAK && activeSlot == -1) {
            activeSlot = gp;
            bGamepadActive = true;
            switchReason = "slot=" + std::to_string(gp) + " " + slotReason + " name='" + input.GetGamepadName(gp) + "'";
        }
    }

    if (bGamepadActive && !bKbmActive) {
        if (!switchReason.empty() && m_ActiveDevice != DetectDeviceFromGamepadName(input.GetGamepadName(activeSlot))) {
            UILogger::info("[InputGlyph] Gamepad activity detected ({})", switchReason);
        }
        NotifyGamepadInput(activeSlot, input.GetGamepadName(activeSlot));
    } else if (bKbmActive && !bGamepadActive) {
        NotifyKeyboardMouseInput();
    }
}

int FInputGlyphManager::RegisterDeviceChangeListener(FOnDeviceChanged callback) {
    int id = m_NextListenerId++;
    m_Listeners[id] = std::move(callback);
    return id;
}

void FInputGlyphManager::UnregisterDeviceChangeListener(int listenerId) {
    m_Listeners.erase(listenerId);
}

void FInputGlyphManager::BroadcastDeviceChanged(EInputDeviceType oldDev, EInputDeviceType newDev) {
    for (const auto& [id, callback] : m_Listeners) {
        if (callback) {
            callback(oldDev, newDev);
        }
    }
}

void FInputGlyphManager::RegisterAction(const FActionGlyphMapping& mapping) {
    m_ActionMappings[mapping.ActionName] = mapping;
}

void FInputGlyphManager::RegisterDefaultActions() {
    // Jump / Accept
    RegisterAction({
        "Jump",
        KeyCode::Space,
        GamepadButton::A,
        GamepadButton::A, // PS Cross
        GamepadButton::B
    });

    // Interact / Action
    RegisterAction({
        "Interact",
        KeyCode::E,
        GamepadButton::X,
        GamepadButton::X, // PS Square
        GamepadButton::Y
    });

    // Cancel / Back
    RegisterAction({
        "Cancel",
        KeyCode::Escape,
        GamepadButton::B,
        GamepadButton::B, // PS Circle
        GamepadButton::A
    });

    // Attack / Fire
    RegisterAction({
        "Fire",
        KeyCode::LeftMouseButton,
        GamepadButton::RightBumper,
        GamepadButton::RightBumper,
        GamepadButton::RightBumper,
        GamepadAxis::RightTrigger
    });

    // Aim / Secondary
    RegisterAction({
        "Aim",
        KeyCode::RightMouseButton,
        GamepadButton::LeftBumper,
        GamepadButton::LeftBumper,
        GamepadButton::LeftBumper,
        GamepadAxis::LeftTrigger
    });

    // Sprint
    RegisterAction({
        "Sprint",
        KeyCode::LeftShift,
        GamepadButton::LeftThumb,
        GamepadButton::LeftThumb,
        GamepadButton::LeftThumb
    });

    // Crouch
    RegisterAction({
        "Crouch",
        KeyCode::LeftControl,
        GamepadButton::B,
        GamepadButton::B,
        GamepadButton::A
    });

    // Pause / Menu
    RegisterAction({
        "Pause",
        KeyCode::Escape,
        GamepadButton::Start,
        GamepadButton::Start,
        GamepadButton::Start
    });
}

FGlyphVisual FInputGlyphManager::GetGlyphForAction(const std::string& actionName) const {
    return GetGlyphForAction(actionName, m_ActiveDevice);
}

FGlyphVisual FInputGlyphManager::GetGlyphForAction(const std::string& actionName, EInputDeviceType device) const {
    // 1. Dynamic lookup from host IUIInputProvider runtime ActionMappings (takes precedence over static defaults)
    IUIInputProvider& input = GetUIInputProvider();
    KeyCode dynKey = KeyCode::Unknown;
    for (KeyCode k : input.GetActionKeys(actionName)) {
        if (k != KeyCode::Unknown) {
            dynKey = k;
            break;
        }
    }

    GamepadButton dynBtn = GamepadButton::Count;
    for (int rawBtn : input.GetActionGamepadButtons(actionName)) {
        if (rawBtn >= 0 && rawBtn < static_cast<int>(GamepadButton::Count)) {
            dynBtn = static_cast<GamepadButton>(rawBtn);
            break;
        }
    }

    auto it = m_ActionMappings.find(actionName);

    auto makeFallback = [&]() {
        FGlyphVisual fallback;
        fallback.Label = actionName;
        fallback.Shape = EGlyphShape::RoundedKeycap;
        fallback.BackgroundColor = glm::vec4(0.18f, 0.20f, 0.24f, 1.0f);
        fallback.BorderColor = glm::vec4(0.35f, 0.38f, 0.44f, 1.0f);
        fallback.TextColor = glm::vec4(0.95f, 0.95f, 0.96f, 1.0f);
        if (actionName.length() > 1) {
            fallback.AspectRatio = std::max(1.2f, 0.65f + 0.35f * static_cast<float>(actionName.length()));
        }
        return fallback;
    };

    if (device == EInputDeviceType::KeyboardMouse) {
        if (dynKey != KeyCode::Unknown) {
            return GetGlyphForKey(dynKey);
        }
        if (it != m_ActionMappings.end() && it->second.KbmKey != KeyCode::Unknown) {
            return GetGlyphForKey(it->second.KbmKey);
        }
        if (dynBtn != GamepadButton::Count) {
            return GetGlyphForButton(dynBtn, EInputDeviceType::Xbox);
        }
        return makeFallback();
    }

    // Console / Gamepad device lookup
    if (dynBtn != GamepadButton::Count) {
        return GetGlyphForButton(dynBtn, device);
    }

    if (it != m_ActionMappings.end()) {
        const auto& mapping = it->second;
        GamepadButton btn = GamepadButton::Count;
        switch (device) {
            case EInputDeviceType::Xbox:
            case EInputDeviceType::GenericGamepad:
                btn = mapping.XboxButton;
                break;
            case EInputDeviceType::PlayStation:
                btn = mapping.PsButton != GamepadButton::Count ? mapping.PsButton : mapping.XboxButton;
                break;
            case EInputDeviceType::Nintendo:
                btn = mapping.NintendoButton != GamepadButton::Count ? mapping.NintendoButton : mapping.XboxButton;
                break;
            default:
                btn = mapping.XboxButton;
                break;
        }
        if (btn != GamepadButton::Count) {
            return GetGlyphForButton(btn, device);
        }
        if (dynKey != KeyCode::Unknown) {
            return GetGlyphForKey(dynKey);
        }
        if (mapping.KbmKey != KeyCode::Unknown) {
            return GetGlyphForKey(mapping.KbmKey);
        }
    } else if (dynKey != KeyCode::Unknown) {
        return GetGlyphForKey(dynKey);
    }

    return makeFallback();
}

FGlyphVisual FInputGlyphManager::GetGlyphForButton(GamepadButton button, EInputDeviceType device) const {
    FGlyphVisual g;
    g.Shape = EGlyphShape::Circle;
    g.BackgroundColor = glm::vec4(0.12f, 0.13f, 0.15f, 1.0f);
    g.TextColor = glm::vec4(1.0f);

    if (device == EInputDeviceType::PlayStation) {
        switch (button) {
            case GamepadButton::A: // Cross (✕)
                g.Label = "✕";
                g.AccentColor = glm::vec4(0.18f, 0.52f, 0.95f, 1.0f); // PS Blue
                g.TextColor = g.AccentColor;
                break;
            case GamepadButton::B: // Circle (○)
                g.Label = "○";
                g.AccentColor = glm::vec4(0.92f, 0.32f, 0.32f, 1.0f); // PS Red
                g.TextColor = g.AccentColor;
                break;
            case GamepadButton::X: // Square (□)
                g.Label = "□";
                g.AccentColor = glm::vec4(0.95f, 0.45f, 0.75f, 1.0f); // PS Pink
                g.TextColor = g.AccentColor;
                break;
            case GamepadButton::Y: // Triangle (△)
                g.Label = "△";
                g.AccentColor = glm::vec4(0.12f, 0.82f, 0.48f, 1.0f); // PS Green
                g.TextColor = g.AccentColor;
                break;
            case GamepadButton::LeftBumper:
                g.Label = "L1";
                g.Shape = EGlyphShape::Bumper;
                g.AspectRatio = 1.35f;
                break;
            case GamepadButton::RightBumper:
                g.Label = "R1";
                g.Shape = EGlyphShape::Bumper;
                g.AspectRatio = 1.35f;
                break;
            case GamepadButton::Back:
                g.Label = "Share";
                g.Shape = EGlyphShape::System;
                g.AspectRatio = 1.5f;
                break;
            case GamepadButton::Start:
                g.Label = "Options";
                g.Shape = EGlyphShape::System;
                g.AspectRatio = 1.6f;
                break;
            case GamepadButton::LeftThumb:
                g.Label = "L3";
                g.Shape = EGlyphShape::Stick;
                break;
            case GamepadButton::RightThumb:
                g.Label = "R3";
                g.Shape = EGlyphShape::Stick;
                break;
            case GamepadButton::DPadUp:    g.Label = "▲"; g.Shape = EGlyphShape::DPad; break;
            case GamepadButton::DPadDown:  g.Label = "▼"; g.Shape = EGlyphShape::DPad; break;
            case GamepadButton::DPadLeft:  g.Label = "◀"; g.Shape = EGlyphShape::DPad; break;
            case GamepadButton::DPadRight: g.Label = "▶"; g.Shape = EGlyphShape::DPad; break;
            default:
                g.Label = "?";
                break;
        }
        return g;
    }

    if (device == EInputDeviceType::Nintendo) {
        switch (button) {
            case GamepadButton::A: g.Label = "B"; break;
            case GamepadButton::B: g.Label = "A"; break;
            case GamepadButton::X: g.Label = "Y"; break;
            case GamepadButton::Y: g.Label = "X"; break;
            case GamepadButton::LeftBumper:  g.Label = "L";  g.Shape = EGlyphShape::Bumper; break;
            case GamepadButton::RightBumper: g.Label = "R";  g.Shape = EGlyphShape::Bumper; break;
            case GamepadButton::Back:        g.Label = "-";  g.Shape = EGlyphShape::System; break;
            case GamepadButton::Start:       g.Label = "+";  g.Shape = EGlyphShape::System; break;
            case GamepadButton::LeftThumb:   g.Label = "LS"; g.Shape = EGlyphShape::Stick;  break;
            case GamepadButton::RightThumb:  g.Label = "RS"; g.Shape = EGlyphShape::Stick;  break;
            case GamepadButton::DPadUp:    g.Label = "▲"; g.Shape = EGlyphShape::DPad; break;
            case GamepadButton::DPadDown:  g.Label = "▼"; g.Shape = EGlyphShape::DPad; break;
            case GamepadButton::DPadLeft:  g.Label = "◀"; g.Shape = EGlyphShape::DPad; break;
            case GamepadButton::DPadRight: g.Label = "▶"; g.Shape = EGlyphShape::DPad; break;
            default: g.Label = "?"; break;
        }
        return g;
    }

    // Default: Xbox / Generic Gamepad
    switch (button) {
        case GamepadButton::A:
            g.Label = "A";
            g.AccentColor = glm::vec4(0.06f, 0.65f, 0.25f, 1.0f); // Xbox Green
            g.BackgroundColor = glm::vec4(0.04f, 0.35f, 0.12f, 1.0f);
            break;
        case GamepadButton::B:
            g.Label = "B";
            g.AccentColor = glm::vec4(0.88f, 0.15f, 0.18f, 1.0f); // Xbox Red
            g.BackgroundColor = glm::vec4(0.45f, 0.08f, 0.10f, 1.0f);
            break;
        case GamepadButton::X:
            g.Label = "X";
            g.AccentColor = glm::vec4(0.12f, 0.52f, 0.88f, 1.0f); // Xbox Blue
            g.BackgroundColor = glm::vec4(0.06f, 0.26f, 0.48f, 1.0f);
            break;
        case GamepadButton::Y:
            g.Label = "Y";
            g.AccentColor = glm::vec4(0.95f, 0.72f, 0.10f, 1.0f); // Xbox Yellow
            g.BackgroundColor = glm::vec4(0.48f, 0.36f, 0.05f, 1.0f);
            break;
        case GamepadButton::LeftBumper:
            g.Label = "LB";
            g.Shape = EGlyphShape::Bumper;
            g.AspectRatio = 1.35f;
            break;
        case GamepadButton::RightBumper:
            g.Label = "RB";
            g.Shape = EGlyphShape::Bumper;
            g.AspectRatio = 1.35f;
            break;
        case GamepadButton::Back:
            g.Label = "View";
            g.Shape = EGlyphShape::System;
            g.AspectRatio = 1.4f;
            break;
        case GamepadButton::Start:
            g.Label = "Menu";
            g.Shape = EGlyphShape::System;
            g.AspectRatio = 1.4f;
            break;
        case GamepadButton::LeftThumb:
            g.Label = "LS";
            g.Shape = EGlyphShape::Stick;
            break;
        case GamepadButton::RightThumb:
            g.Label = "RS";
            g.Shape = EGlyphShape::Stick;
            break;
        case GamepadButton::DPadUp:    g.Label = "▲"; g.Shape = EGlyphShape::DPad; break;
        case GamepadButton::DPadDown:  g.Label = "▼"; g.Shape = EGlyphShape::DPad; break;
        case GamepadButton::DPadLeft:  g.Label = "◀"; g.Shape = EGlyphShape::DPad; break;
        case GamepadButton::DPadRight: g.Label = "▶"; g.Shape = EGlyphShape::DPad; break;
        default:
            g.Label = "?";
            break;
    }
    return g;
}

FGlyphVisual FInputGlyphManager::GetGlyphForKey(KeyCode key) const {
    FGlyphVisual g;
    g.Shape = EGlyphShape::RoundedKeycap;
    g.BackgroundColor = glm::vec4(0.18f, 0.20f, 0.24f, 1.0f);
    g.BorderColor = glm::vec4(0.35f, 0.38f, 0.44f, 1.0f);
    g.TextColor = glm::vec4(0.95f, 0.95f, 0.96f, 1.0f);

    switch (key) {
        case KeyCode::Space:
            g.Label = "SPACE";
            g.AspectRatio = 2.4f;
            break;
        case KeyCode::LeftShift:
        case KeyCode::RightShift:
            g.Label = "SHIFT";
            g.AspectRatio = 1.8f;
            break;
        case KeyCode::LeftControl:
        case KeyCode::RightControl:
            g.Label = "CTRL";
            g.AspectRatio = 1.6f;
            break;
        case KeyCode::LeftAlt:
        case KeyCode::RightAlt:
            g.Label = "ALT";
            g.AspectRatio = 1.5f;
            break;
        case KeyCode::Tab:
            g.Label = "TAB";
            g.AspectRatio = 1.5f;
            break;
        case KeyCode::Enter:
        case KeyCode::KpEnter:
            g.Label = "ENTER";
            g.AspectRatio = 1.8f;
            break;
        case KeyCode::Backspace:
            g.Label = "BKSP";
            g.AspectRatio = 1.6f;
            break;
        case KeyCode::Delete:
            g.Label = "DEL";
            g.AspectRatio = 1.5f;
            break;
        case KeyCode::Escape:
            g.Label = "ESC";
            g.AspectRatio = 1.4f;
            break;
        case KeyCode::LeftMouseButton:
            g.Label = "LMB";
            g.Shape = EGlyphShape::Mouse;
            g.MouseButtonIndex = 0;
            break;
        case KeyCode::RightMouseButton:
            g.Label = "RMB";
            g.Shape = EGlyphShape::Mouse;
            g.MouseButtonIndex = 1;
            break;
        case KeyCode::MiddleMouseButton:
            g.Label = "MMB";
            g.Shape = EGlyphShape::Mouse;
            g.MouseButtonIndex = 2;
            break;
        case KeyCode::Up:    g.Label = "▲"; break;
        case KeyCode::Down:  g.Label = "▼"; break;
        case KeyCode::Left:  g.Label = "◀"; break;
        case KeyCode::Right: g.Label = "▶"; break;
        default:
            g.Label = KeyToString(key);
            break;
    }

    return g;
}

} // namespace Engivix::UI
