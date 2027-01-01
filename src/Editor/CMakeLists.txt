project(EngivixEditor)

file(GLOB_RECURSE EDITOR_SRC CONFIGURE_DEPENDS src/*.cpp)
file(GLOB_RECURSE EDITOR_HDR CONFIGURE_DEPENDS include/*.h src/*.h)

# ------------------------------------------------------------------------------
# 1. EngivixEditorCore (Consolidated Shared Library DLL for All Editor Panels & Logic)
# ------------------------------------------------------------------------------
set(EDITOR_CORE_SRC ${EDITOR_SRC})

# Exclude bootstrap launcher from editor core DLL
list(FILTER EDITOR_CORE_SRC EXCLUDE REGEX ".*/Main\\.cpp")
list(REMOVE_DUPLICATES EDITOR_CORE_SRC)

add_library(EngivixEditorSupport SHARED
    Support/AIProjectToolkit.cpp
    Support/SmartAssetPipeline.cpp
    Support/SmartBuildStripper.cpp
    Support/AutoSaveManager.cpp
)
target_include_directories(EngivixEditorSupport
    PUBLIC include
)
target_link_libraries(EngivixEditorSupport
    PUBLIC Engine
    PRIVATE lua_lib
)
target_compile_definitions(EngivixEditorSupport PRIVATE ENG_PLATFORM_WINDOWS ENG_EXCLUDE_ENTRY_POINT)
set_target_properties(EngivixEditorSupport PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    OUTPUT_NAME "EngivixEditorSupport"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
if(MSVC)
    target_compile_options(EngivixEditorSupport PRIVATE /FS /bigobj /utf-8)
endif()

add_library(EngivixEditorCore SHARED ${EDITOR_CORE_SRC} ${EDITOR_HDR})
target_include_directories(EngivixEditorCore PUBLIC include include/Editor src PRIVATE "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include")
target_link_libraries(EngivixEditorCore PRIVATE
    Engine
    EngivixEditorSupport
    Engivix.Renderer
    EngivixUI_Editor
)
target_compile_definitions(EngivixEditorCore PRIVATE ENG_PLATFORM_WINDOWS ENG_EXCLUDE_ENTRY_POINT)

set_target_properties(EngivixEditorCore PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    OUTPUT_NAME "EngivixEditorCore"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

if(MSVC)
    target_compile_options(EngivixEditorCore PRIVATE /FS /bigobj /utf-8)
endif()

target_precompile_headers(EngivixEditorCore PRIVATE
    <algorithm>
    <array>
    <cmath>
    <cstdint>
    <filesystem>
    <functional>
    <memory>
    <optional>
    <sstream>
    <string>
    <unordered_map>
    <unordered_set>
    <vector>
    <glm/glm.hpp>
    <entt/entt.hpp>
    <nlohmann/json.hpp>
    <spdlog/spdlog.h>
)


# ------------------------------------------------------------------------------
# 2. EngivixEditor (Bootstrap Launcher Executable - Less than 1 MB!)
# ------------------------------------------------------------------------------
add_executable(EngivixEditor
    src/Main.cpp
    src/EngivixEditor.rc
)

target_include_directories(EngivixEditor PUBLIC include include/Editor src PRIVATE "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include")
target_link_libraries(EngivixEditor PRIVATE
    Engine
    EngivixEditorSupport
    Engivix.Renderer
    EngivixUI_Editor
    EngivixEditorCore
    Engivix.Physics2D
    Engivix.Physics3D
)

set_target_properties(EngivixEditor PROPERTIES 
    OUTPUT_NAME "EngivixEditor"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

target_compile_definitions(EngivixEditor PRIVATE ENG_PLATFORM_WINDOWS)

if(MSVC)
    target_compile_options(EngivixEditor PRIVATE /FS /bigobj)
endif()

add_custom_command(TARGET EngivixEditor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/Resources/Branding"
        "$<TARGET_FILE_DIR:EngivixEditor>/Resources/Branding"
    COMMENT "Copying Branding & SplashScreen assets to binary output directory"
)

if(TARGET engivix_python)
    target_link_libraries(EngivixEditorCore PRIVATE engivix_python)
    target_compile_definitions(EngivixEditorCore PRIVATE ENG_ENABLE_PYTHON)

    target_link_libraries(EngivixEditor PRIVATE engivix_python)
    target_compile_definitions(EngivixEditor PRIVATE ENG_ENABLE_PYTHON)

    add_custom_command(TARGET EngivixEditor POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/ThirdParty/Python3/bin/python312.dll"
            "$<TARGET_FILE_DIR:EngivixEditor>/python312.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/ThirdParty/Python3/bin/python3.dll"
            "$<TARGET_FILE_DIR:EngivixEditor>/python3.dll"
        COMMENT "Copying Embedded Python3 DLLs to output directory"
    )
endif()
