# Foundation target
project(Engivix.Foundation)

add_library(Engivix.Foundation SHARED
    src/CommandHistory.cpp
    src/CrashHandler.cpp
    src/Log.cpp
    src/Memory.cpp
    src/Profiler.cpp
    src/ServiceRegistry.cpp
    src/UUID.cpp
)

target_include_directories(Engivix.Foundation
    PUBLIC include
)

# On Windows we require dbghelp for the CrashHandler
target_link_libraries(Engivix.Foundation
    PUBLIC spdlog::spdlog glm
    PRIVATE dbghelp
)

target_compile_definitions(Engivix.Foundation
    PUBLIC ENG_PLATFORM_WINDOWS
    PRIVATE _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

set_target_properties(Engivix.Foundation PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)
