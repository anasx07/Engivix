#pragma once
#include "Engivix/Core.h"

namespace Engivix {

    class ENG_FOUNDATION_API CrashHandler {
    public:
        /**
         * Initializes the global unhandled exception filter and symbol handler.
         */
        static void Init();
        static void Shutdown();

        /**
         * Release-mode-safe capture: logs error details, generates a crash report, and captures stack.
         */
        [[noreturn]] static void TriggerCrash(const char* message, const char* file, int line);
    };

}
