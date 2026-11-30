#pragma once

#include <string>
#include <unordered_map>
#include <functional>

namespace Engivix::UI {

// ============================================================================
// FTextKey - Localized text key that resolves at runtime
// ============================================================================
struct FTextKey {
    std::string key;          // Key for lookup (e.g., "ui.button.submit")
    std::string defaultText;  // Fallback if key not found
    
    FTextKey() = default;
    FTextKey(const std::string& k, const std::string& def = "") 
        : key(k), defaultText(def) {}
    
    // Implicit conversion from const char* for convenience
    FTextKey(const char* k) : key(k), defaultText(k) {}
    
    // Resolve the text using current locale
    std::string resolve() const;
    
    // Check if this is a valid key
    bool isValid() const { return !key.empty(); }
    
    // For use in maps
    bool operator==(const FTextKey& other) const { return key == other.key; }
};

// ============================================================================
// FLocale - Language/region data
// ============================================================================
struct FLocale {
    std::string code;         // e.g., "en-US", "fr-FR", "de-DE"
    std::string language;     // e.g., "English", "French", "German"
    std::string region;       // e.g., "United States", "France", "Germany"
    bool isRTL = false;       // Right-to-left languages
    
    FLocale() = default;
    FLocale(const std::string& c, const std::string& lang, const std::string& reg = "", bool rtl = false)
        : code(c), language(lang), region(reg), isRTL(rtl) {}
};

// ============================================================================
// FLocalizationManager - Manages translations and current locale
// ============================================================================
class FLocalizationManager {
public:
    static FLocalizationManager& get() {
        static FLocalizationManager instance;
        return instance;
    }
    
    // Set current locale
    void setLocale(const std::string& localeCode) {
        m_currentLocale = localeCode;
        if (m_onLocaleChanged) {
            m_onLocaleChanged(localeCode);
        }
    }
    
    const std::string& getCurrentLocale() const { return m_currentLocale; }
    
    // Register a locale
    void registerLocale(const FLocale& locale) {
        m_locales[locale.code] = locale;
    }
    
    // Get locale info
    const FLocale* getLocale(const std::string& code) const {
        auto it = m_locales.find(code);
        return (it != m_locales.end()) ? &it->second : nullptr;
    }
    
    // Add translation for a key in a specific locale
    void addTranslation(const std::string& localeCode, const std::string& key, const std::string& text) {
        m_translations[localeCode][key] = text;
    }
    
    // Add multiple translations at once
    void addTranslations(const std::string& localeCode, const std::unordered_map<std::string, std::string>& translations) {
        for (const auto& [key, text] : translations) {
            m_translations[localeCode][key] = text;
        }
    }
    
    // Get translated text for a key
    std::string getText(const std::string& key, const std::string& defaultText = "") const {
        // Try current locale
        auto localeIt = m_translations.find(m_currentLocale);
        if (localeIt != m_translations.end()) {
            auto textIt = localeIt->second.find(key);
            if (textIt != localeIt->second.end()) {
                return textIt->second;
            }
        }
        
        // Try fallback locale
        if (!m_fallbackLocale.empty() && m_fallbackLocale != m_currentLocale) {
            localeIt = m_translations.find(m_fallbackLocale);
            if (localeIt != m_translations.end()) {
                auto textIt = localeIt->second.find(key);
                if (textIt != localeIt->second.end()) {
                    return textIt->second;
                }
            }
        }
        
        // Return default if provided
        return defaultText.empty() ? key : defaultText;
    }
    
    // Set fallback locale when translation not found
    void setFallbackLocale(const std::string& code) {
        m_fallbackLocale = code;
    }
    
    // Callback when locale changes
    void onLocaleChanged(std::function<void(const std::string&)> callback) {
        m_onLocaleChanged = callback;
    }
    
    // Get all registered locale codes
    std::vector<std::string> getAvailableLocales() const {
        std::vector<std::string> result;
        for (const auto& [code, _] : m_locales) {
            result.push_back(code);
        }
        return result;
    }
    
    // Check if locale is RTL
    bool isCurrentLocaleRTL() const {
        auto locale = getLocale(m_currentLocale);
        return locale ? locale->isRTL : false;
    }

private:
    FLocalizationManager() {
        // Register common locales
        registerLocale({"en-US", "English", "United States"});
        registerLocale({"en-GB", "English", "United Kingdom"});
        registerLocale({"fr-FR", "French", "France"});
        registerLocale({"de-DE", "German", "Germany"});
        registerLocale({"es-ES", "Spanish", "Spain"});
        registerLocale({"it-IT", "Italian", "Italy"});
        registerLocale({"pt-BR", "Portuguese", "Brazil"});
        registerLocale({"ja-JP", "Japanese", "Japan"});
        registerLocale({"zh-CN", "Chinese", "China"});
        registerLocale({"ko-KR", "Korean", "Korea"});
        registerLocale({"ar-SA", "Arabic", "Saudi Arabia", true}); // RTL
        registerLocale({"he-IL", "Hebrew", "Israel", true});       // RTL
        
        m_currentLocale = "en-US";
        m_fallbackLocale = "en-US";
    }
    
    std::string m_currentLocale;
    std::string m_fallbackLocale;
    std::unordered_map<std::string, FLocale> m_locales;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> m_translations;
    std::function<void(const std::string&)> m_onLocaleChanged;
};

// ============================================================================
// FTextKey::resolve implementation
// ============================================================================
inline std::string FTextKey::resolve() const {
    return FLocalizationManager::get().getText(key, defaultText);
}

// ============================================================================
// Helper macros for common usage
// ============================================================================
#define LOCTEXT(key, defaultText) Engivix::UI::FTextKey(key, defaultText)
#define LOC(key) Engivix::UI::FLocalizationManager::get().getText(key)

} // namespace Engivix::UI
