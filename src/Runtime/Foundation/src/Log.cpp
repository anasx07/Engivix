#include "Engivix/Core/Log.h"
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <vector>
#include <mutex>
#include <atomic>

namespace Engivix {

    std::shared_ptr<spdlog::logger> Log::s_CoreLogger;
    std::shared_ptr<spdlog::logger> Log::s_ClientLogger;
    std::shared_ptr<spdlog::logger> Log::s_UILogger;

    static std::mutex s_LogMutex;
    static std::atomic<bool> s_Initialized(false);

    void Log::Init()
    {
        std::lock_guard<std::mutex> lock(s_LogMutex);
        if (s_Initialized.load(std::memory_order_relaxed)) return;

        setvbuf(stdout, NULL, _IONBF, 0);
        setvbuf(stderr, NULL, _IONBF, 0);

        spdlog::set_pattern("%^[%T] %n: %v%$");

        // Unified sinks: stdout color console + centralized rotating log file (Engivix.log)
        auto consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
        auto fileSink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>("Engivix.log", 5 * 1024 * 1024, 3);

#if defined(ENG_DEBUG) || defined(_DEBUG) || !defined(NDEBUG)
        consoleSink->set_level(spdlog::level::trace);
        fileSink->set_level(spdlog::level::trace);
        spdlog::level::level_enum globalLevel = spdlog::level::trace;
#else
        // Release / Production (UE5-style):
        // Console terminal only receives warnings & errors to keep output clean and fast.
        // Filerotating sink captures info, warnings, and errors for diagnostics and crash reporting.
        consoleSink->set_level(spdlog::level::warn);
        fileSink->set_level(spdlog::level::info);
        spdlog::level::level_enum globalLevel = spdlog::level::info;
#endif

        std::vector<spdlog::sink_ptr> sharedSinks = { consoleSink, fileSink };

        s_CoreLogger = std::make_shared<spdlog::logger>("ENGIVIX", sharedSinks.begin(), sharedSinks.end());
        s_CoreLogger->set_level(globalLevel);
        s_CoreLogger->flush_on(spdlog::level::err);
        spdlog::register_logger(s_CoreLogger);

        s_ClientLogger = std::make_shared<spdlog::logger>("APP", sharedSinks.begin(), sharedSinks.end());
        s_ClientLogger->set_level(globalLevel);
        s_ClientLogger->flush_on(spdlog::level::err);
        spdlog::register_logger(s_ClientLogger);

        s_UILogger = std::make_shared<spdlog::logger>("UI", sharedSinks.begin(), sharedSinks.end());
        s_UILogger->set_level(globalLevel);
        s_UILogger->flush_on(spdlog::level::err);
        spdlog::register_logger(s_UILogger);

        s_Initialized.store(true, std::memory_order_release);
    }

    void Log::Shutdown()
    {
        std::lock_guard<std::mutex> lock(s_LogMutex);
        if (!s_Initialized.load(std::memory_order_relaxed)) return;

        if (s_CoreLogger) s_CoreLogger->flush();
        if (s_ClientLogger) s_ClientLogger->flush();
        if (s_UILogger) s_UILogger->flush();

        s_CoreLogger.reset();
        s_ClientLogger.reset();
        s_UILogger.reset();
        spdlog::drop_all();

        s_Initialized.store(false, std::memory_order_release);
    }

    std::shared_ptr<spdlog::logger> Log::GetCoreLogger() {
        if (!s_Initialized.load(std::memory_order_acquire)) {
            Init();
        }
        std::lock_guard<std::mutex> lock(s_LogMutex);
        if (!s_CoreLogger) {
            static auto s_DummyCore = spdlog::default_logger();
            return s_DummyCore;
        }
        return s_CoreLogger;
    }

    std::shared_ptr<spdlog::logger> Log::GetClientLogger() {
        if (!s_Initialized.load(std::memory_order_acquire)) {
            Init();
        }
        std::lock_guard<std::mutex> lock(s_LogMutex);
        if (!s_ClientLogger) {
            static auto s_DummyClient = spdlog::default_logger();
            return s_DummyClient;
        }
        return s_ClientLogger;
    }

    std::shared_ptr<spdlog::logger> Log::GetUILogger() {
        if (!s_Initialized.load(std::memory_order_acquire)) {
            Init();
        }
        std::lock_guard<std::mutex> lock(s_LogMutex);
        if (!s_UILogger) {
            static auto s_DummyUI = spdlog::default_logger();
            return s_DummyUI;
        }
        return s_UILogger;
    }

}
