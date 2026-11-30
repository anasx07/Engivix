#pragma once

#include "Engivix/Core.h"

#include <string>
#include <format>

#include "Engivix/Core/Log.h"

namespace Engivix::UI {

enum class UILogLevel {
    Info,
    Warning,
    Error
};

class ENG_UI_CORE_API UILogger {
public:
    static void init();
    static void init(const std::string& filename);

    static void setMinLevel(UILogLevel level) {
        switch (level) {
            case UILogLevel::Info:    Engivix::Log::GetUILogger()->set_level(spdlog::level::info); break;
            case UILogLevel::Warning: Engivix::Log::GetUILogger()->set_level(spdlog::level::warn); break;
            case UILogLevel::Error:   Engivix::Log::GetUILogger()->set_level(spdlog::level::err); break;
        }
    }

    static UILogLevel getMinLevel() {
        auto lvl = Engivix::Log::GetUILogger()->level();
        if (lvl <= spdlog::level::info) return UILogLevel::Info;
        if (lvl <= spdlog::level::warn) return UILogLevel::Warning;
        return UILogLevel::Error;
    }

    static void log(UILogLevel level, const std::string& message);

    static void info(const std::string& message);
    static void warn(const std::string& message);
    static void error(const std::string& message);

    template<typename... Args>
    static void info(std::string_view fmt, Args&&... args) {
        ENG_UI_INFO(std::vformat(fmt, std::make_format_args(args...)));
    }

    template<typename... Args>
    static void warn(std::string_view fmt, Args&&... args) {
        ENG_UI_WARN(std::vformat(fmt, std::make_format_args(args...)));
    }

    template<typename... Args>
    static void error(std::string_view fmt, Args&&... args) {
        ENG_UI_ERROR(std::vformat(fmt, std::make_format_args(args...)));
    }

    template<typename T>
    requires (!std::convertible_to<T, std::string_view>)
    static void info(const T& msg) {
        info(std::to_string(msg));
    }
};

} // namespace Engivix::UI

// EngivixUI assertion macros (delegate to engine macros)
#define ENG_UI_CHECK(condition, message)              ENG_CHECK(condition, message)
#define ENG_UI_CHECK_RETURN(condition, message)       ENG_CHECK_RETURN(condition, message)
#define ENG_UI_CHECK_RETURN_VAL(condition, message, val) ENG_CHECK_RETURN_VAL(condition, message, val)
