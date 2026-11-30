# ==============================================================================
# EngivixUI Build Configuration
# ==============================================================================

# ------------------------------------------------------------------------------
# 1. EngivixUI_Core (Runtime Library)
# ------------------------------------------------------------------------------
# Includes: Core, Renderer, Basic Widgets, Fonts, Resources
# Linked by: Game Runtime AND Editor
# ------------------------------------------------------------------------------

file(GLOB_RECURSE UI_CORE_SOURCES CONFIGURE_DEPENDS
    "Runtime/*.cpp" 
    "Runtime/*.h"
)

# Exclude build directories, Vulkan files, and UIBackend/EngineUIRenderer/NVRHIUIRenderer
list(FILTER UI_CORE_SOURCES EXCLUDE REGEX ".*/build/.*")
list(FILTER UI_CORE_SOURCES EXCLUDE REGEX ".*Vulkan.*")
list(FILTER UI_CORE_SOURCES EXCLUDE REGEX ".*/UIBackend\\..*")
list(FILTER UI_CORE_SOURCES EXCLUDE REGEX ".*/EngineUIRenderer\\..*")
list(FILTER UI_CORE_SOURCES EXCLUDE REGEX ".*/NVRHIUIRenderer\\..*")
list(FILTER UI_CORE_SOURCES EXCLUDE REGEX ".*/DynamicUIAtlas\\..*")

add_library(EngivixUI_Core SHARED ${UI_CORE_SOURCES})

target_include_directories(EngivixUI_Core PUBLIC 
    ${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include
    ${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src
    ${stb_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/include
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core
    # New subdirectories
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core/Base
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core/Interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core/Geometry
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core/Context
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core/Declarative
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Core/Utilities
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Input
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Text
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Animation
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Theming
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Data
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Managers
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/HotReload
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Platform
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Localization
    ${CMAKE_CURRENT_SOURCE_DIR}/Runtime/Undo
    ${yogacore_SOURCE_DIR}
)

# Standard dependencies for Core - now including Engivix.Platform and Engivix.VFS
target_link_libraries(EngivixUI_Core
    PUBLIC
        Engivix.Platform
        Engivix.VFS
        glfw
        glm::glm
        nlohmann_json::nlohmann_json
        # nfd
        yogacore
        spdlog::spdlog
        EnTT::EnTT
    PRIVATE
        freetype
        lunasvg
        msdf-atlas-gen
)

# Add msdf-atlas-gen (Configuration)
set(MSDF_ATLAS_USE_VCPKG OFF CACHE BOOL "Disable Vcpkg" FORCE)
set(MSDFGEN_DISABLE_PNG ON CACHE BOOL "Disable PNG to avoid dependency" FORCE)
set(MSDF_ATLAS_USE_SKIA OFF CACHE BOOL "Disable Skia" FORCE)
set(MSDF_ATLAS_NO_ARTERY_FONT ON CACHE BOOL "Disable Artery Font" FORCE)
set(MSDF_ATLAS_BUILD_STANDALONE OFF CACHE BOOL "No standalone exe" FORCE)

# Alias freetype for msdfgen
if(NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype ALIAS freetype)
endif()

# Force static build for msdf-atlas-gen to avoid DLL allocation/deallocation mismatch with std::vector
set(BUILD_SHARED_LIBS_SAVED ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Force static build" FORCE)
set(MSDF_ATLAS_DYNAMIC_RUNTIME ON CACHE BOOL "Force dynamic runtime" FORCE)

add_subdirectory(libs/msdf-atlas-gen-master)

set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_SAVED} CACHE BOOL "Restore shared libs" FORCE)

target_compile_definitions(EngivixUI_Core PUBLIC 
    _CRT_SECURE_NO_WARNINGS 
    NOMINMAX
    _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

set_target_properties(EngivixUI_Core PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)

if(MSVC)
    # Ensure ABI compatibility with targets that undefine _HAS_EXCEPTIONS (e.g. Jolt consumers)
    target_compile_options(EngivixUI_Core PRIVATE /U_HAS_EXCEPTIONS /FS)
endif()

target_precompile_headers(EngivixUI_Core PRIVATE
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
    <nlohmann/json.hpp>
    <spdlog/spdlog.h>
)



# ------------------------------------------------------------------------------
# Resource Copying
# ------------------------------------------------------------------------------
add_custom_command(TARGET EngivixUI_Core POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/Resources/Fonts"
        "$<TARGET_FILE_DIR:EngivixUI_Core>/Fonts"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/Resources/Icons"
        "$<TARGET_FILE_DIR:EngivixUI_Core>/UIIcons"
    COMMENT "Copying EngivixUI Runtime Resources (Fonts, Icons)"
)

# ------------------------------------------------------------------------------
# 2. EngivixUI_Editor (Tools Library)
# ------------------------------------------------------------------------------
# Includes: Docking, Inspector, Graph Editors, Property Grids
# Linked by: Editor ONLY
# ------------------------------------------------------------------------------

# Option to build editor (Default ON for now, can be toggled by main CMake)
option(BUILD_EDITOR "Build EngivixUI Editor Tools" ON)

if (BUILD_EDITOR)
    message(STATUS "Building EngivixUI Editor Tools...")

    file(GLOB_RECURSE UI_EDITOR_SOURCES 
        "Editor/*.cpp" 
        "Editor/*.h"
    )

    add_library(EngivixUI_Editor SHARED ${UI_EDITOR_SOURCES})

    # Editor depends on Core and Engine
    target_link_libraries(EngivixUI_Editor PUBLIC 
        EngivixUI_Core
        Engine
        Engivix.Renderer
        Engivix.Physics3D
        nlohmann_json::nlohmann_json
    )
    
    # Define globally visible macro for anyone linking against this
    target_compile_definitions(EngivixUI_Editor PUBLIC WITH_EDITOR=1 ENG_EXCLUDE_ENTRY_POINT)
    
    target_include_directories(EngivixUI_Editor PUBLIC 
        ${CMAKE_CURRENT_SOURCE_DIR}/Editor
        ${CMAKE_CURRENT_SOURCE_DIR}/Editor/include
        ${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include
        ${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src
        ${CMAKE_SOURCE_DIR}/src/Editor/src
        ${CMAKE_SOURCE_DIR}/src/Editor/include
    )

    set_target_properties(EngivixUI_Editor PROPERTIES
        WINDOWS_EXPORT_ALL_SYMBOLS OFF
    )

    target_precompile_headers(EngivixUI_Editor PRIVATE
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
        <nlohmann/json.hpp>
        <spdlog/spdlog.h>
    )
endif()
