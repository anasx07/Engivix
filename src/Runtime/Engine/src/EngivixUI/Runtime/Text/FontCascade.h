#pragma once
#include <vector>
#include <memory>
#include <cstdint>

namespace Engivix::UI {

class IFontRenderer;

// Manages a list of fonts - Fallbacks removed as per request
class FontCascade {
public:
    FontCascade(std::shared_ptr<IFontRenderer> primary) : m_primary(std::move(primary)) {}

    void addFallback(std::shared_ptr<IFontRenderer> font) {
        // Fallbacks disabled
    }

    std::shared_ptr<IFontRenderer> getPrimary() const { return m_primary; }

    // Find the best font for a specific unicode codepoint
    std::shared_ptr<IFontRenderer> findFontForChar(uint32_t codepoint) const {
        return m_primary; 
    }

private:
    std::shared_ptr<IFontRenderer> m_primary;
};

}
