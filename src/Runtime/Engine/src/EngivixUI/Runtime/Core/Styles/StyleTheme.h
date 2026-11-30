#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"
#include <string>
#include <unordered_map>
#include <memory>
#include <variant>
#include <any>
#include <format>
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

/**
 * @brief FStyleTheme - A registry for style resources (Brushes, Colors, Fonts, WidgetStyles).
 * Equivalent to FSlateStyleSet in Unreal Engine.
 * 
 * Provides a central place to define and retrieve reusable style assets.
 * Supports inheritance (mixins) and semantic palette usage.
 */
class FStyleTheme : public std::enable_shared_from_this<FStyleTheme> {
public:
    FStyleTheme(const std::string& name) : m_name(name) {}
    virtual ~FStyleTheme() = default;

    const std::string& getName() const { return m_name; }

    // ========================================================================
    // Palette Management
    // ========================================================================
    
    // Set the semantic color palette for this theme
    void setPalette(const FGlobalTheme& palette) { m_palette = palette; }
    
    // Get the semantic color palette
    const FGlobalTheme& getPalette() const { return m_palette; }
    
    // ========================================================================
    // Resource Registry - Setters
    // ========================================================================

    // Register a Brush
    void set(const std::string& key, const FBrush& brush) {
        m_brushes[key] = brush;
    }

    // Register a Color
    void set(const std::string& key, const glm::vec4& color) {
        m_colors[key] = color;
    }

    // Register a Float (Metrics)
    void set(const std::string& key, float value) {
        m_floats[key] = value;
    }

    // Register a specialized Widget Style (e.g. FButtonStyle)
    // Uses type erasure via generic storage or specific maps for common types?
    // For type safety and simplicity, we'll store them in a variant map or separate maps.
    // Given the fixed set of styles in StyleBase/Theme, separate template-based storage is complex in C++.
    // Let's use a heterogenous map of shared_ptrs to void* or base struct? 
    // Or better: `std::any` (C++17) or `std::variant`.
    // Since we know the types, let's stick to specific maps for core types, 
    // and maybe a generic "WidgetStyle" map if we have a common base.
    // For now, let's implement specific maps for common styles to ensure type safety without casting.
    
    // Generic Setter for Widget Styles (requires explicit instantiation or any-storage)
    // To mimic FSlateStyleSet::Set("StyleName", FButtonStyle(...))
    // we need to store arbitrary structs.
    // Solution: Store basic types in maps, and complex styles in a `std::unordered_map<string, std::any>`?
    // We are on C++20, so `std::any` is available.
    // BUT `StyleBase.h` structs don't inherit from a common `FSlateWidgetStyle`.
    // Let's use `std::any` for extensibility.
    template<typename T>
    void setStyle(const std::string& key, const T& style) {
        // We might want to store copies.
        m_widgetStyles[key] = style; // std::any assignment
    }

    // ========================================================================
    // Resource Registry - Getters
    // ========================================================================

    const FBrush* getBrush(const std::string& key) const {
        auto it = m_brushes.find(key);
        if (it != m_brushes.end()) return &it->second;
        return nullptr; // Return MissingBrush?
    }

    const glm::vec4* getColor(const std::string& key) const {
        auto it = m_colors.find(key);
        if (it != m_colors.end()) return &it->second;
        // Fallback to palette properties if key matches? 
        // E.g. "Primary" -> Palette.Primary? 
        // For now, explicit registry only.
        return nullptr;
    }

    float getFloat(const std::string& key, float defaultValue = 0.0f) const {
        auto it = m_floats.find(key);
        if (it != m_floats.end()) return it->second;
        return defaultValue;
    }

    template<typename T>
    const T* getStyle(const std::string& key) const {
        auto it = m_widgetStyles.find(key);
        if (it != m_widgetStyles.end()) {
            const T* ptr = std::any_cast<T>(&it->second);
            if (!ptr) {
                Engivix::UI::UILogger::warn("FStyleTheme: Wrong style type requested for key '{}'", key);
            }
            return ptr;
        }
        return nullptr;
    }
    
    // Safe getter references (return default if missing)
    template<typename T>
    const T& getStyleValid(const std::string& key) const {
        static T s_default;
        const T* ptr = getStyle<T>(key);
        return ptr ? *ptr : s_default;
    }

    // ========================================================================
    // Mixins / Inheritance
    // ========================================================================
    
    // Copy all resources from another theme into this one
    void mixin(const std::shared_ptr<FStyleTheme>& other) {
        if (!other) return;
        // Copy maps (overwrite existing)
        m_brushes.insert(other->m_brushes.begin(), other->m_brushes.end());
        m_colors.insert(other->m_colors.begin(), other->m_colors.end());
        m_floats.insert(other->m_floats.begin(), other->m_floats.end());
        m_widgetStyles.insert(other->m_widgetStyles.begin(), other->m_widgetStyles.end());
        // Do not overwrite name. Palette? Maybe.
        // m_palette = other->m_palette; // Optional, usually mixin assumes same palette or mixin is just resources
    }

private:
    std::string m_name;
    FGlobalTheme m_palette;
    
    std::unordered_map<std::string, FBrush> m_brushes;
    std::unordered_map<std::string, glm::vec4> m_colors;
    std::unordered_map<std::string, float> m_floats;
    
    // C++17 std::any for arbitrary widget styles (FButtonStyle, FSliderStyle, etc.)
    std::unordered_map<std::string, std::any> m_widgetStyles;
};

} // namespace Engivix::UI





