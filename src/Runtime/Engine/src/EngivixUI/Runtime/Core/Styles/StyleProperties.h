#pragma once

#include <string>
#include <vector>
#include <variant>
#include <unordered_map>
#include <optional>

#include <glm/glm.hpp>

#include "EngivixUI/Runtime/Animation/Transition.h"
#include "EngivixUI/Runtime/Core/Geometry/FTransform2D.h"
#include "Core/Utilities/ColorUtils.h"
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

enum class EShadowDirection {
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
    Top,
    Bottom,
    Left,
    Right,
    Center
};

// ============================================================================
// Shadow Builder API (Core)
// ============================================================================
struct FShadowBuilder {
    struct Config {
        float m_Blur = 15.0f;
        glm::vec4 m_Color{0, 0, 0, 0.5f};
        glm::vec2 m_Offset{0, 0};
        float m_Distance = 6.0f;
        EShadowDirection m_Direction = EShadowDirection::Center;

        Config& Blur(float b) { m_Blur = b; return *this; }
        Config& Color(const glm::vec4& c) { m_Color = c; return *this; }
        Config& Color(const char* hexStr) { m_Color = Engivix::UI::hex(hexStr); return *this; }
        Config& Color(const std::string& hexStr) { m_Color = Engivix::UI::hex(hexStr); return *this; }
        
        Config& Dist(float d) { 
            m_Distance = d; 
            updateOffset();
            return *this; 
        }

        void updateOffset() {
            switch (m_Direction) {
                case EShadowDirection::TopLeft:     m_Offset = {-m_Distance, -m_Distance}; break;
                case EShadowDirection::TopRight:    m_Offset = { m_Distance, -m_Distance}; break;
                case EShadowDirection::BottomLeft:  m_Offset = {-m_Distance,  m_Distance}; break;
                case EShadowDirection::BottomRight: m_Offset = { m_Distance,  m_Distance}; break;
                case EShadowDirection::Top:         m_Offset = { 0, -m_Distance}; break;
                case EShadowDirection::Bottom:      m_Offset = { 0,  m_Distance}; break;
                case EShadowDirection::Left:        m_Offset = {-m_Distance, 0}; break;
                case EShadowDirection::Right:       m_Offset = { m_Distance, 0}; break;
                case EShadowDirection::Center:      m_Offset = {0, 0}; break;
            }
        }
    };

    static Config BottomLeft() { Config b; b.m_Direction = EShadowDirection::BottomLeft; b.updateOffset(); return b; }
    static Config BottomRight() { Config b; b.m_Direction = EShadowDirection::BottomRight; b.updateOffset(); return b; }
    static Config TopLeft() { Config b; b.m_Direction = EShadowDirection::TopLeft; b.updateOffset(); return b; }
    static Config TopRight() { Config b; b.m_Direction = EShadowDirection::TopRight; b.updateOffset(); return b; }
    static Config Top() { Config b; b.m_Direction = EShadowDirection::Top; b.updateOffset(); return b; }
    static Config Bottom() { Config b; b.m_Direction = EShadowDirection::Bottom; b.updateOffset(); return b; }
    static Config Left() { Config b; b.m_Direction = EShadowDirection::Left; b.updateOffset(); return b; }
    static Config Right() { Config b; b.m_Direction = EShadowDirection::Right; b.updateOffset(); return b; }
    static Config Center() { Config b; b.m_Direction = EShadowDirection::Center; b.updateOffset(); return b; }

    // Shorthands
    static Config BL() { return BottomLeft(); }
    static Config BR() { return BottomRight(); }
    static Config TL() { return TopLeft(); }
    static Config TR() { return TopRight(); }
    static Config T()  { return Top(); }
    static Config B()  { return Bottom(); }
    static Config L()  { return Left(); }
    static Config R()  { return Right(); }
    static Config C()  { return Center(); }
};

using Shadow = FShadowBuilder;

struct FGradientStop {
    float position = 0.0f;
    glm::vec4 color{0, 0, 0, 1};
};

struct FLinearGradient {
    glm::vec2 start{0, 0};
    glm::vec2 end{1, 0};
    std::vector<FGradientStop> stops;
};

struct FBlurFill {
    glm::vec4 color{0, 0, 0, 0};
    float strength = 0.0f;
};

using FBackgroundFill = std::variant<std::monostate, FBrush, FLinearGradient, FBlurFill>;

struct FShadowStop {
    glm::vec2 offset{0, 0};
    float blur = 0.0f;
    float spread = 0.0f;
    glm::vec4 color{0, 0, 0, 0};
};

using FShadow = std::vector<FShadowStop>;

struct FStyleTransform2D {
    glm::vec2 translate{0, 0};
    float rotateRadians = 0.0f;
    glm::vec2 scale{1, 1};
};

using StyleValue = std::variant<
    std::monostate,
    bool,
    int,
    float,
    glm::vec2,
    glm::vec4,
    std::string,
    FMargin,
    CornerSpec,
    FBrush,
    FBackgroundFill,
    FShadow,
    FFocusRingStyle,
    FStyleTransform2D
>;

class StyleSet {
public:
    void set(FPropertyId property, StyleValue value) {
        m_values[property] = std::move(value);
    }

    void clear(FPropertyId property) {
        m_values.erase(property);
    }

    bool has(FPropertyId property) const {
        return m_values.find(property) != m_values.end();
    }

    const StyleValue* tryGet(FPropertyId property) const {
        auto it = m_values.find(property);
        return it != m_values.end() ? &it->second : nullptr;
    }

    template<typename T>
    std::optional<T> tryGetAs(FPropertyId property) const {
        auto it = m_values.find(property);
        if (it == m_values.end()) return std::nullopt;
        if (const auto* v = std::get_if<T>(&it->second)) return *v;
        return std::nullopt;
    }

    const std::unordered_map<FPropertyId, StyleValue>& values() const {
        return m_values;
    }

private:
    std::unordered_map<FPropertyId, StyleValue> m_values;
};

namespace StylePropertyIds {
    inline constexpr FPropertyId Background_Fill = "background.fill"_prop;
    inline constexpr FPropertyId Background_Color = "background.color"_prop;
    inline constexpr FPropertyId Background_Image = "background.image"_prop;
    inline constexpr FPropertyId Background_Blur = "background.blur"_prop;

    inline constexpr FPropertyId Border_Color = "border.color"_prop;
    inline constexpr FPropertyId Border_Width = "border.width"_prop;
    inline constexpr FPropertyId Border_Radius = "border.radius"_prop;
    inline constexpr FPropertyId Border_CornerSpec = "border.cornerSpec"_prop;

    inline constexpr FPropertyId ShadowID = "shadow"_prop;

    inline constexpr FPropertyId Padding = "padding"_prop;
    inline constexpr FPropertyId Margin = "margin"_prop;

    inline constexpr FPropertyId Opacity = "opacity"_prop;

    inline constexpr FPropertyId Text_Color = "text.color"_prop;
    inline constexpr FPropertyId Text_Size = "text.size"_prop;
    inline constexpr FPropertyId Font_Family = "font.family"_prop;

    inline constexpr FPropertyId Outline_Color = "outline.color"_prop;
    inline constexpr FPropertyId Outline_Width = "outline.width"_prop;

    inline constexpr FPropertyId FocusRing = "focus_ring"_prop;

    inline constexpr FPropertyId HorizontalAlignment = "layout.hAlign"_prop;
    inline constexpr FPropertyId VerticalAlignment = "layout.vAlign"_prop;

    inline constexpr FPropertyId Transform = "transform"_prop;
    inline constexpr FPropertyId Transform_Translate = "transform.translate"_prop;
    inline constexpr FPropertyId Transform_Rotate = "transform.rotate"_prop;
    inline constexpr FPropertyId Transform_Scale = "transform.scale"_prop;
}

} // namespace Engivix::UI




