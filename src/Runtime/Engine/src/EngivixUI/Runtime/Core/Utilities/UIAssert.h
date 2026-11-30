#pragma once

#include <cassert>
#include <thread>
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

    inline bool IsMainThread() {
        static std::thread::id mainThreadId = std::this_thread::get_id();
        return std::this_thread::get_id() == mainThreadId;
    }

#ifdef NDEBUG
    #define ENG_UI_ASSERT(expr, msg) ((void)0)
    #define ENG_UI_ASSERT_MAIN_THREAD() ((void)0)
#else
    #define ENG_UI_ASSERT(expr, msg) ENG_CHECK(expr, msg)
    #define ENG_UI_ASSERT_MAIN_THREAD() \
        do { \
            if (!IsMainThread()) { \
                ENG_CORE_ERROR("[THREAD VIOLATION] This method must only be called on the main thread! ({}:{})", __FILE__, __LINE__); \
                assert(false && "Thread Violation"); \
            } \
        } while(0)
#endif

// ENG_UI_CHECK macros are defined in UILogger.h
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

} // namespace Engivix::UI




