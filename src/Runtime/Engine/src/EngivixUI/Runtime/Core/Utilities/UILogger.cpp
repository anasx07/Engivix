#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

#include "Engivix/Core/Log.h"

namespace Engivix::UI {

void UILogger::init() {
#if defined(ENG_DEBUG) || defined(_DEBUG) || !defined(NDEBUG)
    Engivix::Log::GetUILogger()->set_level(spdlog::level::trace);
#else
    Engivix::Log::GetUILogger()->set_level(spdlog::level::info);
#endif
}

void UILogger::init(const std::string& filename) {
    init();
}

void UILogger::log(UILogLevel level, const std::string& message) {
    switch (level) {
        case UILogLevel::Info:    ENG_UI_INFO(message); break;
        case UILogLevel::Warning: ENG_UI_WARN(message); break;
        case UILogLevel::Error:   ENG_UI_ERROR(message); break;
    }
}

void UILogger::info(const std::string& message) {
    ENG_UI_INFO(message);
}

void UILogger::warn(const std::string& message) {
    ENG_UI_WARN(message);
}

void UILogger::error(const std::string& message) {
    ENG_UI_ERROR(message);
}

} // namespace Engivix::UI
