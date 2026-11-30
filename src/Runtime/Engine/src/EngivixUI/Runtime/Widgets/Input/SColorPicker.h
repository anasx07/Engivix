#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "Data/Property.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <functional>
#include <cmath>
#include <sstream>
#include <iomanip>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// ============================================================================
// Color Conversion Helpers
// ============================================================================
struct FColorHSV {
    float h = 0.0f;  // Hue: 0-360
    float s = 0.0f;  // Saturation: 0-1
    float v = 0.0f;  // Value: 0-1
    float a = 1.0f;  // Alpha: 0-1
};

inline FColorHSV rgbToHsv(const glm::vec4& rgb) {
    FColorHSV hsv;
    hsv.a = rgb.a;
    
    float r = rgb.r, g = rgb.g, b = rgb.b;
    float maxC = std::max({r, g, b});
    float minC = std::min({r, g, b});
    float delta = maxC - minC;
    
    hsv.v = maxC;
    
    if (maxC > 0.0001f) {
        hsv.s = delta / maxC;
    } else {
        hsv.s = 0.0f;
        hsv.h = 0.0f;
        return hsv;
    }
    
    if (delta < 0.0001f) {
        hsv.h = 0.0f;
    } else if (maxC == r) {
        hsv.h = 60.0f * std::fmod((g - b) / delta + 6.0f, 6.0f);
    } else if (maxC == g) {
        hsv.h = 60.0f * ((b - r) / delta + 2.0f);
    } else {
        hsv.h = 60.0f * ((r - g) / delta + 4.0f);
    }
    
    return hsv;
};

inline glm::vec4 hsvToRgb(const FColorHSV& hsv) {
    float h = hsv.h, s = hsv.s, v = hsv.v;
    float c = v * s;
    float x = c * (1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    
    float r, g, b;
    if (h < 60) { r = c; g = x; b = 0; }
    else if (h < 120) { r = x; g = c; b = 0; }
    else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; }
    else if (h < 300) { r = x; g = 0; b = c; }
    else { r = c; g = 0; b = x; }
    
    return {r + m, g + m, b + m, hsv.a};
};

inline std::string rgbToHex(const glm::vec4& rgb, bool includeAlpha = false) {
    int r = std::clamp(static_cast<int>(std::round(rgb.r * 255.0f)), 0, 255);
    int g = std::clamp(static_cast<int>(std::round(rgb.g * 255.0f)), 0, 255);
    int b = std::clamp(static_cast<int>(std::round(rgb.b * 255.0f)), 0, 255);
    int a = std::clamp(static_cast<int>(std::round(rgb.a * 255.0f)), 0, 255);
    
    std::stringstream ss;
    ss << "#" << std::hex << std::uppercase << std::setfill('0')
       << std::setw(2) << r << std::setw(2) << g << std::setw(2) << b;
    if (includeAlpha) {
        ss << std::setw(2) << a;
    }
    return ss.str();
}

inline glm::vec4 hexToRgb(const std::string& hex) {
    std::string h = hex;
    while (!h.empty() && std::isspace(static_cast<unsigned char>(h.front()))) h.erase(h.begin());
    while (!h.empty() && std::isspace(static_cast<unsigned char>(h.back()))) h.pop_back();

    if (!h.empty() && h[0] == '#') h = h.substr(1);
    
    if (h.length() == 3) {
        std::string expanded;
        for (char c : h) { expanded += c; expanded += c; }
        h = expanded;
    } else if (h.length() == 4) {
        std::string expanded;
        for (char c : h) { expanded += c; expanded += c; }
        h = expanded;
    }

    if (h.length() < 6) return {0, 0, 0, 1};

    try {
        int r = std::stoi(h.substr(0, 2), nullptr, 16);
        int g = std::stoi(h.substr(2, 2), nullptr, 16);
        int b = std::stoi(h.substr(4, 2), nullptr, 16);
        float a = 1.0f;
        if (h.length() >= 8) {
            int aInt = std::stoi(h.substr(6, 2), nullptr, 16);
            a = aInt / 255.0f;
        }
        return {r / 255.0f, g / 255.0f, b / 255.0f, a};
    } catch (...) {
        return {0, 0, 0, 1};
    }
};

// ============================================================================
// SColorPicker - Color selection widget
// ============================================================================
class ENG_UI_CORE_API SColorPicker : public SCompoundWidget {
public:
    SColorPicker& style(const FColorPickerStyle& s);
    
    // Set color (RGB)
    SColorPicker& color(const glm::vec4& rgb);
    
    // Set color via Hex string (#RGB, #RGBA, #RRGGBB, #RRGGBBAA)
    SColorPicker& setColorHex(const std::string& hex) {
        return color(hexToRgb(hex));
    }
    
    // Get color
    const glm::vec4& getColor() const { return m_color; }
    FColorHSV getColorHSV() const { return m_hsv; }
    std::string getColorHex(bool includeAlpha = false) const { return rgbToHex(m_color, includeAlpha); }

    // HDR Color Support
    SColorPicker& useHDR(bool b) { m_useHDR = b; return *this; }
    bool isHDR() const { return m_useHDR; }
    SColorPicker& setHDRMultiplier(float multiplier) {
        m_hdrMultiplier = std::max(0.0f, multiplier);
        if (m_onColorChanged) m_onColorChanged(getHDRColor());
        return *this;
    }
    float getHDRMultiplier() const { return m_hdrMultiplier; }
    glm::vec4 getHDRColor() const {
        return {m_color.r * m_hdrMultiplier, m_color.g * m_hdrMultiplier, m_color.b * m_hdrMultiplier, m_color.a};
    }
    SColorPicker& setHDRColor(const glm::vec4& hdr) {
        float maxComponent = std::max({hdr.r, hdr.g, hdr.b});
        if (maxComponent > 1.0f) {
            m_hdrMultiplier = maxComponent;
            color(glm::vec4(hdr.r / maxComponent, hdr.g / maxComponent, hdr.b / maxComponent, hdr.a));
        } else {
            m_hdrMultiplier = 1.0f;
            color(hdr);
        }
        return *this;
    }
    
    // Size
    SColorPicker& size(float w, float h);
    
    // Show/hide components
    SColorPicker& showAlpha(bool show);
    SColorPicker& showHex(bool show);
    SColorPicker& showPreview(bool show);
    
    // Callback
    SColorPicker& onColorChanged(std::function<void(const glm::vec4&)> callback);
    
    // Style


    // Font
    SColorPicker& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    // Two-way binding to TProperty<glm::vec4>
    SColorPicker& bindColor(TProperty<glm::vec4>& property);
    
    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override;
    
    // --- Mouse Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onDrag(const glm::vec2& pos) override; // onDrag signature unchanged in SWidget
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseCaptureLost() override;
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;

private:
    enum class EDragTarget { None, SV, Hue, Alpha };
    
    void updateDragTarget(const glm::vec2& pos);
    void updateColorFromMouse(const glm::vec2& pos);
    bool containsPoint(const glm::vec2& point) const;
    
    void drawSVSquare(const PaintContext& context, const glm::vec4& rect) const;
    void drawHueBar(const PaintContext& context, const glm::vec4& rect) const;
    void drawAlphaBar(const PaintContext& context, const glm::vec4& rect) const;
    void drawCheckerboard(const PaintContext& context, const glm::vec4& rect) const;
    void drawSelector(const PaintContext& context, const glm::vec2& pos) const;
    void drawHueSelector(const PaintContext& context, const glm::vec2& pos) const;
    void drawAlphaSelector(const PaintContext& context, const glm::vec2& pos) const;

    glm::vec4 m_color = {1, 0, 0, 1};
    FColorHSV m_hsv = {0, 1, 1, 1};
    
    float m_width = 200.0f;
    float m_height = 150.0f;
    
    bool m_showAlpha = true;
    bool m_showHex = true;
    bool m_showPreview = true;
    bool m_useHDR = false;
    float m_hdrMultiplier = 1.0f;
    
    FColorPickerStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    
    EDragTarget m_dragTarget = EDragTarget::None;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    std::function<void(const glm::vec4&)> m_onColorChanged;
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    TProperty<glm::vec4>* m_boundProperty = nullptr;
    
    static inline FColorPickerStyle s_defaultStyle;
};

} // namespace Engivix::UI






