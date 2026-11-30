#pragma once

#include <cstdint>
#include <string>

namespace Engivix {

    // Modifier keys (bitflags)
    enum class InputMod : uint8_t {
        None = 0,
        Shift = 1 << 0,
        Control = 1 << 1,
        Alt = 1 << 2,
        Super = 1 << 3,
        CapsLock = 1 << 4,
        NumLock = 1 << 5
    };

    // Bitwise operators for InputMod
    inline InputMod operator|(InputMod lhs, InputMod rhs) {
        return static_cast<InputMod>(static_cast<uint8_t>(lhs) | static_cast<uint8_t>(rhs));
    }

    inline InputMod operator&(InputMod lhs, InputMod rhs) {
        return static_cast<InputMod>(static_cast<uint8_t>(lhs) & static_cast<uint8_t>(rhs));
    }

    inline bool HasMod(InputMod mods, InputMod test) {
        return (static_cast<uint8_t>(mods) & static_cast<uint8_t>(test)) == static_cast<uint8_t>(test);
    }

    // Key codes - mapped to standard layout (inspired by GLFW/Qt)
    enum class KeyCode : int32_t {
        Unknown = -1,
        
        // Mouse
        LeftMouseButton = 0,
        RightMouseButton = 1,
        MiddleMouseButton = 2,
        ThumbMouseButton = 3,
        ThumbMouseButton2 = 4,

        // Keyboard
        Space = 32,
        Apostrophe = 39,  /* ' */
        Comma = 44,       /* , */
        Minus = 45,       /* - */
        Period = 46,      /* . */
        Slash = 47,       /* / */
        
        D0 = 48,
        D1 = 49,
        D2 = 50,
        D3 = 51,
        D4 = 52,
        D5 = 53,
        D6 = 54,
        D7 = 55,
        D8 = 56,
        D9 = 57,
        
        Semicolon = 59,  /* ; */
        Equal = 61,      /* = */
        
        A = 65,
        B = 66,
        C = 67,
        D = 68,
        E = 69,
        F = 70,
        G = 71,
        H = 72,
        I = 73,
        J = 74,
        K = 75,
        L = 76,
        M = 77,
        N = 78,
        O = 79,
        P = 80,
        Q = 81,
        R = 82,
        S = 83,
        T = 84,
        U = 85,
        V = 86,
        W = 87,
        X = 88,
        Y = 89,
        Z = 90,
        
        LeftBracket = 91,  /* [ */
        Backslash = 92,    /* \ */
        RightBracket = 93, /* ] */
        GraveAccent = 96,  /* ` */
        
        Escape = 256,
        Enter = 257,
        Tab = 258,
        Backspace = 259,
        Insert = 260,
        Delete = 261,
        Right = 262,
        Left = 263,
        Down = 264,
        Up = 265,
        PageUp = 266,
        PageDown = 267,
        Home = 268,
        End = 269,
        CapsLock = 280,
        ScrollLock = 281,
        NumLock = 282,
        PrintScreen = 283,
        Pause = 284,
        
        F1 = 290,
        F2 = 291,
        F3 = 292,
        F4 = 293,
        F5 = 294,
        F6 = 295,
        F7 = 296,
        F8 = 297,
        F9 = 298,
        F10 = 299,
        F11 = 300,
        F12 = 301,
        F13 = 302,
        F14 = 303,
        F15 = 304,
        F16 = 305,
        F17 = 306,
        F18 = 307,
        F19 = 308,
        F20 = 309,
        F21 = 310,
        F22 = 311,
        F23 = 312,
        F24 = 313,
        F25 = 314,
        
        Kp0 = 320,
        Kp1 = 321,
        Kp2 = 322,
        Kp3 = 323,
        Kp4 = 324,
        Kp5 = 325,
        Kp6 = 326,
        Kp7 = 327,
        Kp8 = 328,
        Kp9 = 329,
        KpDecimal = 330,
        KpDivide = 331,
        KpMultiply = 332,
        KpSubtract = 333,
        KpAdd = 334,
        KpEnter = 335,
        KpEqual = 336,
        
        LeftShift = 340,
        LeftControl = 341,
        LeftAlt = 342,
        LeftSuper = 343,
        RightShift = 344,
        RightControl = 345,
        RightAlt = 346,
        RightSuper = 347,
        Menu = 348
    };

    // Convenience macros for scripts
    #define ENG_KEY_W ::Engivix::KeyCode::W
    #define ENG_KEY_A ::Engivix::KeyCode::A
    #define ENG_KEY_S ::Engivix::KeyCode::S
    #define ENG_KEY_D ::Engivix::KeyCode::D
    #define ENG_KEY_UP ::Engivix::KeyCode::Up
    #define ENG_KEY_DOWN ::Engivix::KeyCode::Down
    #define ENG_KEY_LEFT ::Engivix::KeyCode::Left
    #define ENG_KEY_RIGHT ::Engivix::KeyCode::Right
    #define ENG_KEY_SPACE ::Engivix::KeyCode::Space
    #define ENG_KEY_ESCAPE ::Engivix::KeyCode::Escape

    enum class GamepadButton : int32_t {
        A = 0,
        B = 1,
        X = 2,
        Y = 3,
        LeftBumper = 4,
        RightBumper = 5,
        Back = 6,
        Start = 7,
        Guide = 8,
        LeftThumb = 9,
        RightThumb = 10,
        DPadUp = 11,
        DPadRight = 12,
        DPadDown = 13,
        DPadLeft = 14,
        Count = 15
    };

    enum class GamepadAxis : int32_t {
        LeftX = 0,
        LeftY = 1,
        RightX = 2,
        RightY = 3,
        LeftTrigger = 4,
        RightTrigger = 5,
        Count = 6
    };

    inline std::string KeyToString(KeyCode key) {
        if (key >= KeyCode::A && key <= KeyCode::Z) {
            return std::string(1, static_cast<char>(key));
        }
        if (key >= KeyCode::D0 && key <= KeyCode::D9) {
            return std::string(1, static_cast<char>(key));
        }
        return "Key_" + std::to_string(static_cast<int>(key));
    }

    using EKeys = KeyCode;
    using EGamepadButtons = GamepadButton;
    using EInputMods = InputMod;

    namespace UI {
        using EKeys = Engivix::KeyCode;
        using EInputMods = Engivix::InputMod;
    }

}
