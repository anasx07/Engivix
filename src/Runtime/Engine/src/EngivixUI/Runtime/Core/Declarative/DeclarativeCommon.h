#pragma once

#include <glm/glm.hpp>
#include <string>
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "ColorUtils.h"

namespace Engivix::UI {
namespace Set {
    
    struct Color {
        glm::vec4 Value;
        Color(const glm::vec4& v) : Value(v) {}
        Color(float r, float g, float b, float a = 1.0f) : Value(r, g, b, a) {}
        Color(const char* hex) : Value(Engivix::UI::hex(hex)) {}
        Color(const std::string& hex) : Value(Engivix::UI::hex(hex)) {}
    };

    struct Padding {
        FMargin Value;
        Padding(float uniform) : Value(uniform) {}
        Padding(float horizontal, float vertical) : Value(horizontal, vertical) {}
        Padding(float l, float t, float r, float b) : Value(l, t, r, b) {}
        Padding(const FMargin& m) : Value(m) {}
    };

    struct Scale {
        glm::vec2 Value;
        Scale(float uniform) : Value(uniform, uniform) {}
        Scale(float x, float y) : Value(x, y) {}
        Scale(const glm::vec2& v) : Value(v) {}
    };

}
} // namespace Engivix::UI
