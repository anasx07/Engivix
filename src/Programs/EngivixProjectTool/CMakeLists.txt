project(EngivixProjectTool)

add_executable(EngivixProjectTool main.cpp)

target_include_directories(EngivixProjectTool PRIVATE
    "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include"
    "${CMAKE_SOURCE_DIR}/src/Editor/include"
)

target_link_libraries(EngivixProjectTool PRIVATE Engine EngivixEditorSupport Engivix.Physics2D Engivix.Physics3D)

set_target_properties(EngivixProjectTool PROPERTIES
    OUTPUT_NAME "EngivixProjectTool"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

target_compile_definitions(EngivixProjectTool PRIVATE
    ENG_PLATFORM_WINDOWS
    ENG_EXCLUDE_ENTRY_POINT
)

if(MSVC)
    target_compile_options(EngivixProjectTool PRIVATE /FS /bigobj)
endif()
