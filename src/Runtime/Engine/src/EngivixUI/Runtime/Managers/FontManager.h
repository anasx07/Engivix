#pragma once

#include "Engivix/Core.h"

#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <map>
#include <memory>

namespace Engivix::UI {

/**
 * Unified font renderer manager.
 * 
 * Provides a single, consistent access point for all font operations.
 * Backend-agnostic: The actual renderer (e.g. VulkanFontRenderer) must register itself.
 */
class ENG_UI_CORE_API FontManager {
public:
    static FontManager& get();
    
    /// Register the default active font renderer (backward compatibility)
    void setFont(std::shared_ptr<IFontRenderer> font) {
        m_defaultFont = font;
        addFont("default", font);
        addFont("regular", font); 
    }

    /// Register a named font (e.g., "bold", "header")
    void addFont(const std::string& name, std::shared_ptr<IFontRenderer> font) {
        m_fonts[name] = font;
    }
    
    /// Get the default active font renderer
    std::shared_ptr<IFontRenderer> getFont() {
        return m_defaultFont;
    }

    /// Get a named font
    std::shared_ptr<IFontRenderer> getFont(const std::string& name) {
        auto it = m_fonts.find(name);
        if (it != m_fonts.end()) {
            return it->second;
        }
        return nullptr;
    }
    
    /// Get the active font renderer (const version)
    std::shared_ptr<const IFontRenderer> getFont() const {
        return m_defaultFont;
    }
    
    /// Check if a font is available
    bool isInitialized() const {
        return m_defaultFont != nullptr && m_defaultFont->isInitialized();
    }
    
private:
    FontManager() = default;
    ~FontManager() = default;
    
    FontManager(const FontManager&) = delete;
    FontManager& operator=(const FontManager&) = delete;
    
    std::shared_ptr<IFontRenderer> m_defaultFont = nullptr;
    std::map<std::string, std::shared_ptr<IFontRenderer>> m_fonts;
};

} // namespace Engivix::UI


