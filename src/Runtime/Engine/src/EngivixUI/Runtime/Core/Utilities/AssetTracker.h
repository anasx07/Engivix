#pragma once

#include "Engivix/Core.h"

#include <string>
#include <vector>
#include <functional>
#include <iostream>
#include <memory>


namespace Engivix::UI {

// ============================================================================
// Asset Types
// ============================================================================
enum class EAssetType {
    Font,
    Texture,
    Shader,
    Sound,
    Other
};

inline const char* AssetTypeToString(EAssetType type) {
    switch (type) {
        case EAssetType::Font: return "Font";
        case EAssetType::Texture: return "Texture";
        case EAssetType::Shader: return "Shader";
        case EAssetType::Sound: return "Sound";
        default: return "Asset";
    }
}

// ============================================================================
// Asset Error Information
// ============================================================================
struct FAssetError {
    EAssetType type;
    std::string path;
    std::string message;
    std::string sourceFile;
    int sourceLine = 0;
    
    std::string Format() const {
        std::string result = "[EngivixUI] " + std::string(AssetTypeToString(type)) + " Error: " + message;
        if (!path.empty()) result += " (Path: " + path + ")";
        if (!sourceFile.empty()) result += " at " + sourceFile + ":" + std::to_string(sourceLine);
        return result;
    }
};

// ============================================================================
// FAssetTracker - Tracks and reports asset errors
// ============================================================================
class ENG_UI_CORE_API FAssetTracker {
public:
    static FAssetTracker& Get() {
        static FAssetTracker instance;
        return instance;
    }
    
    // Report missing asset
    void ReportMissing(EAssetType type, const std::string& path, const char* file = nullptr, int line = 0) {
        FAssetError error;
        error.type = type;
        error.path = path;
        error.message = "Asset not found";
        if (file) error.sourceFile = file;
        error.sourceLine = line;
        
        AddError(error);
    }
    
    // Report load failure
    void ReportLoadFailed(EAssetType type, const std::string& path, const std::string& reason,
                          const char* file = nullptr, int line = 0) {
        FAssetError error;
        error.type = type;
        error.path = path;
        error.message = "Failed to load: " + reason;
        if (file) error.sourceFile = file;
        error.sourceLine = line;
        
        AddError(error);
    }
    
    // Report null/invalid asset usage
    void ReportInvalid(EAssetType type, const std::string& context, const char* file = nullptr, int line = 0) {
        FAssetError error;
        error.type = type;
        error.message = "Invalid or null asset used in: " + context;
        if (file) error.sourceFile = file;
        error.sourceLine = line;
        
        AddError(error);
    }
    
    // Error access
    bool HasErrors() const { return !m_errors.empty(); }
    size_t ErrorCount() const { return m_errors.size(); }
    const std::vector<FAssetError>& GetErrors() const { return m_errors; }
    
    void ClearErrors() { m_errors.clear(); }
    
    // Get formatted error summary
    std::string GetErrorSummary() const {
        std::string summary;
        for (const auto& error : m_errors) {
            summary += error.Format() + "\n";
        }
        return summary;
    }
    
    // Print errors to console
    void PrintErrors() const;
    
    // Callback for real-time error handling
    std::function<void(const FAssetError&)> OnError;
    
    // Configuration
    void SetLogToConsole(bool enabled) { m_logToConsole = enabled; }
    void SetMaxErrors(size_t max) { m_maxErrors = max; }

private:
    FAssetTracker() = default;
    
    void AddError(const FAssetError& error);
    
    std::vector<FAssetError> m_errors;
    bool m_logToConsole = true;
    size_t m_maxErrors = 100;

public:

};

// ============================================================================
// Convenience Macros
// ============================================================================
#define ENG_UI_ASSET_MISSING(type, path) \
    Engivix::UI::FAssetTracker::Get().ReportMissing(type, path, __FILE__, __LINE__)

#define ENG_UI_ASSET_FAILED(type, path, reason) \
    Engivix::UI::FAssetTracker::Get().ReportLoadFailed(type, path, reason, __FILE__, __LINE__)

#define ENG_UI_ASSET_INVALID(type, context) \
    Engivix::UI::FAssetTracker::Get().ReportInvalid(type, context, __FILE__, __LINE__)

// Assertion-style check with automatic error reporting
#define ENG_UI_REQUIRE_FONT(ptr, context) \
    do { if (!(ptr)) ENG_UI_ASSET_INVALID(Engivix::UI::EAssetType::Font, context); } while(0)

#define ENG_UI_REQUIRE_TEXTURE(id, context) \
    do { if ((id) == 0) ENG_UI_ASSET_INVALID(Engivix::UI::EAssetType::Texture, context); } while(0)

} // namespace Engivix::UI
