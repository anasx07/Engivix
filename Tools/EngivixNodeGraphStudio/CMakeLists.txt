project(EngivixNodeGraphStudio)

add_executable(EngivixNodeGraphStudio
    src/GraphTemplates.h
    src/GraphTemplates.cpp
    src/NodeGraphStudioApp.h
    src/NodeGraphStudioApp.cpp
    src/main.cpp
)

target_include_directories(EngivixNodeGraphStudio
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI/Runtime"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI/Editor"
)

target_link_libraries(EngivixNodeGraphStudio
    PRIVATE
        Engine
        Engivix.Renderer
        EngivixUI_Core
        EngivixUI_Editor
)

set_target_properties(EngivixNodeGraphStudio PROPERTIES
    OUTPUT_NAME "EngivixNodeGraphStudio"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    FOLDER "Tools"
)

target_compile_definitions(EngivixNodeGraphStudio PRIVATE
    ENG_PLATFORM_WINDOWS
    ENG_EXCLUDE_ENTRY_POINT
)

if(MSVC)
    target_compile_options(EngivixNodeGraphStudio PRIVATE /FS /bigobj)
endif()
