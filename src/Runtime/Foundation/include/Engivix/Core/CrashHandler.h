#pragma once
#include "Engivix/Core.h"

namespace Engivix {

    class ENG_FOUNDATION_API CrashHandler {
    public:
        using EmergencyCallback = void(*)();

        /**
         * Initializes the global unhandled exception filter and symbol handler.
         */
        static void Init();
        static void Shutdown();

        /**
         * Sets an emergency crash callback invoked right before crash reporting and exit.
         */
        static void SetEmergencyCrashCallback(EmergencyCallback callback);

        /**
         * Release-mode-safe capture: logs error details, generates a crash report, and captures stack.
         */
        [[noreturn]] static void TriggerCrash(const char* message, const char* file, int line);
    };

}
