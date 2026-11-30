#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "Engivix/Core/Log.h"

namespace Engivix::UI {

void FAssetTracker::PrintErrors() const {
    for (const auto& error : m_errors) {
        ENG_CORE_ERROR("{}", error.Format());
    }
}

void FAssetTracker::AddError(const FAssetError& error) {
    // Avoid duplicate errors
    for (const auto& e : m_errors) {
        if (e.type == error.type && e.path == error.path && e.message == error.message) {
            return;
        }
    }
    
    m_errors.push_back(error);
    
    // Trim if over limit
    while (m_errors.size() > m_maxErrors) {
        m_errors.erase(m_errors.begin());
    }
    
    // Notify callback
    if (OnError) OnError(error);
    
    // Log to console
    if (m_logToConsole) {
        ENG_CORE_ERROR("{}", error.Format());
    }
}

} // namespace Engivix::UI
