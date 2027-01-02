project(EngivixProfiler)

add_executable(EngivixProfiler
    src/ProfilerModel.h
    src/ProfilerModel.cpp
    src/ProfilerApp.h
    src/ProfilerApp.cpp
    src/main.cpp
)

target_include_directories(EngivixProfiler
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI/Runtime"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI/Editor"
)

target_link_libraries(EngivixProfiler
    PRIVATE
        Engine
        Engivix.Renderer
        EngivixUI_Core
        EngivixUI_Editor
)

set_target_properties(EngivixProfiler PROPERTIES
    OUTPUT_NAME "EngivixProfiler"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    FOLDER "Tools"
)

target_compile_definitions(EngivixProfiler PRIVATE
    ENG_PLATFORM_WINDOWS
    ENG_EXCLUDE_ENTRY_POINT
)

if(MSVC)
    target_compile_options(EngivixProfiler PRIVATE /FS /bigobj)
endif()
