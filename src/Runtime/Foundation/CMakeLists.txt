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

target_link_libraries(Engivix.Foundation
    PUBLIC spdlog::spdlog glm
)

target_compile_definitions(Engivix.Foundation
    PRIVATE _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

if(WIN32)
    target_compile_definitions(Engivix.Foundation PUBLIC ENG_PLATFORM_WINDOWS)
    target_link_libraries(Engivix.Foundation PRIVATE dbghelp)
endif()

set_target_properties(Engivix.Foundation PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)
