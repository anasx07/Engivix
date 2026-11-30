#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/CrashHandler.h"
#include <spdlog/spdlog.h>
#include <spdlog/fmt/ostr.h>

#include <memory>
#include <cassert>

namespace Engivix {

    class ENG_FOUNDATION_API Log {
    public:
        static void Init();
        static void Shutdown();

        static std::shared_ptr<spdlog::logger> GetCoreLogger();
        static std::shared_ptr<spdlog::logger> GetClientLogger();
        static std::shared_ptr<spdlog::logger> GetUILogger();

    private:
        static std::shared_ptr<spdlog::logger> s_CoreLogger;
        static std::shared_ptr<spdlog::logger> s_ClientLogger;
        static std::shared_ptr<spdlog::logger> s_UILogger;
    };

}

#if defined(ENG_DEBUG) || defined(_DEBUG) || !defined(NDEBUG)
// Core log macros (Debug)
#define ENG_CORE_TRACE(...)    ::Engivix::Log::GetCoreLogger()->trace(__VA_ARGS__)
#define ENG_CORE_DEBUG(...)    ::Engivix::Log::GetCoreLogger()->debug(__VA_ARGS__)

// Client log macros (Debug)
#define ENG_TRACE(...)         ::Engivix::Log::GetClientLogger()->trace(__VA_ARGS__)
#define ENG_DEBUG(...)         ::Engivix::Log::GetClientLogger()->debug(__VA_ARGS__)

// UI log macros (Debug)
#define ENG_UI_TRACE(...)      ::Engivix::Log::GetUILogger()->trace(__VA_ARGS__)
#define ENG_UI_DEBUG(...)      ::Engivix::Log::GetUILogger()->debug(__VA_ARGS__)
#else
// Production / Release: Compile-time stripped Trace and Debug macros (zero CPU & binary overhead)
#define ENG_CORE_TRACE(...)    ((void)0)
#define ENG_CORE_DEBUG(...)    ((void)0)

#define ENG_TRACE(...)         ((void)0)
#define ENG_DEBUG(...)         ((void)0)

#define ENG_UI_TRACE(...)      ((void)0)
#define ENG_UI_DEBUG(...)      ((void)0)
#endif

// Essential logs (INFO, WARN, ERROR, FATAL) are compiled in both Debug and Release
#define ENG_CORE_INFO(...)     ::Engivix::Log::GetCoreLogger()->info(__VA_ARGS__)
#define ENG_CORE_WARN(...)     ::Engivix::Log::GetCoreLogger()->warn(__VA_ARGS__)
#define ENG_CORE_ERROR(...)    ::Engivix::Log::GetCoreLogger()->error(__VA_ARGS__)
#define ENG_CORE_FATAL(...)    ::Engivix::Log::GetCoreLogger()->critical(__VA_ARGS__)

#define ENG_INFO(...)          ::Engivix::Log::GetClientLogger()->info(__VA_ARGS__)
#define ENG_WARN(...)          ::Engivix::Log::GetClientLogger()->warn(__VA_ARGS__)
#define ENG_ERROR(...)         ::Engivix::Log::GetClientLogger()->error(__VA_ARGS__)
#define ENG_FATAL(...)         ::Engivix::Log::GetClientLogger()->critical(__VA_ARGS__)

#define ENG_UI_INFO(...)       ::Engivix::Log::GetUILogger()->info(__VA_ARGS__)
#define ENG_UI_WARN(...)       ::Engivix::Log::GetUILogger()->warn(__VA_ARGS__)
#define ENG_UI_ERROR(...)      ::Engivix::Log::GetUILogger()->error(__VA_ARGS__)
#define ENG_UI_FATAL(...)      ::Engivix::Log::GetUILogger()->critical(__VA_ARGS__)

// Assertion/Check macros (engine-level, supersedes ENG_UI_CHECK)
#define ENG_ENSURE(condition, message) \
    do { \
        if (!(condition)) { \
            ENG_CORE_ERROR("[CHECK FAILED] {} ({}:{})", message, __FILE__, __LINE__); \
        } \
    } while(0)

#define ENG_VERIFY(condition, message) \
    do { \
        if (!(condition)) { \
            ::Engivix::CrashHandler::TriggerCrash(message, __FILE__, __LINE__); \
        } \
    } while(0)

#define ENG_CHECK(condition, message) \
    do { \
        const bool engCheckPassed = static_cast<bool>(condition); \
        if (!engCheckPassed) { \
            ENG_CORE_ERROR("[CHECK FAILED] {} ({}:{})", message, __FILE__, __LINE__); \
            assert(engCheckPassed && message); \
        } \
    } while(0)

#define ENG_CHECK_RETURN(condition, message) \
    do { \
        const bool engCheckPassed = static_cast<bool>(condition); \
        if (!engCheckPassed) { \
            ENG_CORE_ERROR("[CHECK FAILED] {} ({}:{})", message, __FILE__, __LINE__); \
            assert(engCheckPassed && message); \
            return; \
        } \
    } while(0)

#define ENG_CHECK_RETURN_VAL(condition, message, retVal) \
    do { \
        const bool engCheckPassed = static_cast<bool>(condition); \
        if (!engCheckPassed) { \
            ENG_CORE_ERROR("[CHECK FAILED] {} ({}:{})", message, __FILE__, __LINE__); \
            assert(engCheckPassed && message); \
            return (retVal); \
        } \
    } while(0)
