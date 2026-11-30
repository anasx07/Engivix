# ==============================================================================
# EngivixConfig.cmake
# Engivix Game Engine CMake Configuration Package
# ==============================================================================

if(TARGET Engivix::Engine)
    return()
endif()

# Resolve ENGIVIX_ROOT directory
if(NOT DEFINED ENGIVIX_ROOT)
    if(DEFINED ENV{ENGIVIX_ROOT})
        set(ENGIVIX_ROOT "$ENV{ENGIVIX_ROOT}")
    elseif(DEFINED ENV{ENGIVIX_DIR})
        set(ENGIVIX_ROOT "$ENV{ENGIVIX_DIR}")
    else()
        get_filename_component(_ENGIVIX_CURRENT_DIR "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
        if(EXISTS "${_ENGIVIX_CURRENT_DIR}/../src/Runtime/Engine")
            get_filename_component(ENGIVIX_ROOT "${_ENGIVIX_CURRENT_DIR}/.." ABSOLUTE)
        elseif(EXISTS "${_ENGIVIX_CURRENT_DIR}/src/Runtime/Engine")
            set(ENGIVIX_ROOT "${_ENGIVIX_CURRENT_DIR}")
        else()
            get_filename_component(ENGIVIX_ROOT "${_ENGIVIX_CURRENT_DIR}/.." ABSOLUTE)
        endif()
    endif()
endif()

file(TO_CMAKE_PATH "${ENGIVIX_ROOT}" ENGIVIX_ROOT)

# Locate binary and library directories
if(EXISTS "${ENGIVIX_ROOT}/build/bin")
    set(ENGIVIX_BIN_DIR "${ENGIVIX_ROOT}/build/bin")
    set(ENGIVIX_LIB_DIR "${ENGIVIX_ROOT}/build/lib")
elseif(EXISTS "${ENGIVIX_ROOT}/bin")
    set(ENGIVIX_BIN_DIR "${ENGIVIX_ROOT}/bin")
    set(ENGIVIX_LIB_DIR "${ENGIVIX_ROOT}/lib")
else()
    set(ENGIVIX_BIN_DIR "${ENGIVIX_ROOT}/build/bin")
    set(ENGIVIX_LIB_DIR "${ENGIVIX_ROOT}/build/lib")
endif()

# Find third-party dependency directories (GLM, EnTT, spdlog, Jolt, etc.)
set(ENGIVIX_DEPS_DIR "")
if(EXISTS "${ENGIVIX_ROOT}/build/_deps")
    set(ENGIVIX_DEPS_DIR "${ENGIVIX_ROOT}/build/_deps")
elseif(EXISTS "${ENGIVIX_ROOT}/_deps")
    set(ENGIVIX_DEPS_DIR "${ENGIVIX_ROOT}/_deps")
endif()

# Common include directories for Engivix consumers
set(_ENGIVIX_UI_DIR "${ENGIVIX_ROOT}/src/Runtime/Engine/src/EngivixUI/Runtime")
set(ENGIVIX_INCLUDE_DIRS
    "${ENGIVIX_ROOT}/src/Runtime/Engine/include"
    "${ENGIVIX_ROOT}/src/Runtime/Engine/src"
    "${ENGIVIX_ROOT}/src/Runtime/Foundation/include"
    "${ENGIVIX_ROOT}/src/Runtime/Events/include"
    "${ENGIVIX_ROOT}/src/Runtime/Platform/include"
    "${ENGIVIX_ROOT}/src/Runtime/Platform/vendor/glad/include"
    "${_ENGIVIX_UI_DIR}"
    "${_ENGIVIX_UI_DIR}/include"
    "${_ENGIVIX_UI_DIR}/Core"
    "${_ENGIVIX_UI_DIR}/Core/Base"
    "${_ENGIVIX_UI_DIR}/Core/Interfaces"
    "${_ENGIVIX_UI_DIR}/Core/Geometry"
    "${_ENGIVIX_UI_DIR}/Core/Context"
    "${_ENGIVIX_UI_DIR}/Core/Declarative"
    "${_ENGIVIX_UI_DIR}/Core/Utilities"
    "${_ENGIVIX_UI_DIR}/Input"
    "${_ENGIVIX_UI_DIR}/Text"
    "${_ENGIVIX_UI_DIR}/Animation"
    "${_ENGIVIX_UI_DIR}/Theming"
    "${_ENGIVIX_UI_DIR}/Data"
    "${_ENGIVIX_UI_DIR}/Managers"
    "${_ENGIVIX_UI_DIR}/HotReload"
    "${_ENGIVIX_UI_DIR}/Platform"
    "${_ENGIVIX_UI_DIR}/Localization"
    "${_ENGIVIX_UI_DIR}/Undo"
)

if(ENGIVIX_DEPS_DIR AND EXISTS "${ENGIVIX_DEPS_DIR}")
    list(APPEND ENGIVIX_INCLUDE_DIRS
        "${ENGIVIX_DEPS_DIR}/glm-src"
        "${ENGIVIX_DEPS_DIR}/entt-src/src"
        "${ENGIVIX_DEPS_DIR}/spdlog-src/include"
        "${ENGIVIX_DEPS_DIR}/nlohmann_json-src/include"
        "${ENGIVIX_DEPS_DIR}/jolt-src"
        "${ENGIVIX_DEPS_DIR}/box2d-src/include"
        "${ENGIVIX_DEPS_DIR}/assimp-src/include"
        "${ENGIVIX_DEPS_DIR}/assimp-build/include"
        "${ENGIVIX_DEPS_DIR}/freetype-src/include"
        "${ENGIVIX_DEPS_DIR}/lunasvg-src/include"
        "${ENGIVIX_DEPS_DIR}/yogacore-src"
        "${ENGIVIX_DEPS_DIR}/stb-src"
    )
endif()

# Helper macro to register an imported shared library with Debug and Release configurations
macro(_engivix_register_imported_target TARGET_NAME DLL_BASE_NAME LIB_BASE_NAME)
    if(NOT TARGET ${TARGET_NAME})
        add_library(${TARGET_NAME} SHARED IMPORTED GLOBAL)
        set_target_properties(${TARGET_NAME} PROPERTIES
            IMPORTED_CONFIGURATIONS "Debug;Release;RelWithDebInfo;MinSizeRel"
        )

        # Locate Debug artifacts (check both with and without 'd' postfix)
        set(_DEBUG_DLL "")
        set(_DEBUG_LIB "")
        if(EXISTS "${ENGIVIX_BIN_DIR}/Debug/${DLL_BASE_NAME}.dll" AND EXISTS "${ENGIVIX_LIB_DIR}/Debug/${LIB_BASE_NAME}.lib")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/Debug/${DLL_BASE_NAME}.dll")
            set(_DEBUG_LIB "${ENGIVIX_LIB_DIR}/Debug/${LIB_BASE_NAME}.lib")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/Debug/${DLL_BASE_NAME}d.dll" AND EXISTS "${ENGIVIX_LIB_DIR}/Debug/${LIB_BASE_NAME}d.lib")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/Debug/${DLL_BASE_NAME}d.dll")
            set(_DEBUG_LIB "${ENGIVIX_LIB_DIR}/Debug/${LIB_BASE_NAME}d.lib")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/${DLL_BASE_NAME}d.dll" AND EXISTS "${ENGIVIX_LIB_DIR}/${LIB_BASE_NAME}d.lib")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/${DLL_BASE_NAME}d.dll")
            set(_DEBUG_LIB "${ENGIVIX_LIB_DIR}/${LIB_BASE_NAME}d.lib")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/${DLL_BASE_NAME}.dll" AND EXISTS "${ENGIVIX_LIB_DIR}/${LIB_BASE_NAME}.lib")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/${DLL_BASE_NAME}.dll")
            set(_DEBUG_LIB "${ENGIVIX_LIB_DIR}/${LIB_BASE_NAME}.lib")
        endif()

        # Locate Release artifacts
        set(_RELEASE_DLL "")
        set(_RELEASE_LIB "")
        if(EXISTS "${ENGIVIX_BIN_DIR}/Release/${DLL_BASE_NAME}.dll" AND EXISTS "${ENGIVIX_LIB_DIR}/Release/${LIB_BASE_NAME}.lib")
            set(_RELEASE_DLL "${ENGIVIX_BIN_DIR}/Release/${DLL_BASE_NAME}.dll")
            set(_RELEASE_LIB "${ENGIVIX_LIB_DIR}/Release/${LIB_BASE_NAME}.lib")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/${DLL_BASE_NAME}.dll" AND EXISTS "${ENGIVIX_LIB_DIR}/${LIB_BASE_NAME}.lib")
            set(_RELEASE_DLL "${ENGIVIX_BIN_DIR}/${DLL_BASE_NAME}.dll")
            set(_RELEASE_LIB "${ENGIVIX_LIB_DIR}/${LIB_BASE_NAME}.lib")
        endif()

        # Fallback if only Debug was built
        if(NOT _RELEASE_DLL AND _DEBUG_DLL)
            set(_RELEASE_DLL "${_DEBUG_DLL}")
            set(_RELEASE_LIB "${_DEBUG_LIB}")
        endif()

        # Fallback if only Release was built
        if(NOT _DEBUG_DLL AND _RELEASE_DLL)
            set(_DEBUG_DLL "${_RELEASE_DLL}")
            set(_DEBUG_LIB "${_RELEASE_LIB}")
        endif()

        if(_DEBUG_DLL)
            set_target_properties(${TARGET_NAME} PROPERTIES
                IMPORTED_LOCATION_DEBUG "${_DEBUG_DLL}"
                IMPORTED_IMPLIB_DEBUG   "${_DEBUG_LIB}"
            )
        endif()

        if(_RELEASE_DLL)
            set_target_properties(${TARGET_NAME} PROPERTIES
                IMPORTED_LOCATION_RELEASE        "${_RELEASE_DLL}"
                IMPORTED_IMPLIB_RELEASE          "${_RELEASE_LIB}"
                IMPORTED_LOCATION_RELWITHDEBINFO "${_RELEASE_DLL}"
                IMPORTED_IMPLIB_RELWITHDEBINFO   "${_RELEASE_LIB}"
                IMPORTED_LOCATION_MINSIZEREL     "${_RELEASE_DLL}"
                IMPORTED_IMPLIB_MINSIZEREL       "${_RELEASE_LIB}"
            )
        endif()
    endif()
endmacro()

# Register core runtime imported targets
_engivix_register_imported_target(Engivix::Foundation "Engivix.Foundation" "Engivix.Foundation")
_engivix_register_imported_target(Engivix::Platform   "Engivix.Platform"   "Engivix.Platform")
_engivix_register_imported_target(Engivix::VFS        "Engivix.VFS"        "Engivix.VFS")
_engivix_register_imported_target(Engivix::UI         "EngivixUI_Core"     "EngivixUI_Core")
_engivix_register_imported_target(Engivix::Engine     "Engine"             "Engine")
_engivix_register_imported_target(Engivix::Renderer   "Engivix.Renderer"   "Engivix.Renderer")

# Optional physics targets
_engivix_register_imported_target(Engivix::Physics2D  "Engivix.Physics2D"  "Engivix.Physics2D")
_engivix_register_imported_target(Engivix::Physics3D  "Engivix.Physics3D"  "Engivix.Physics3D")

# Configure target Engivix::Engine interface requirements
set_target_properties(Engivix::Engine PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${ENGIVIX_INCLUDE_DIRS}"
    INTERFACE_COMPILE_DEFINITIONS "ENG_PLATFORM_WINDOWS;GLFW_INCLUDE_NONE"
)

# Link dependent modular runtime DLL import libraries
target_link_libraries(Engivix::Engine INTERFACE
    Engivix::Foundation
    Engivix::Platform
    Engivix::VFS
    Engivix::UI
)

target_link_libraries(Engivix::Renderer INTERFACE
    Engivix::Engine
)

if(MSVC)
    target_compile_options(Engivix::Engine INTERFACE /FS /bigobj /Zc:__cplusplus /permissive-)
    # Ensure dynamic CRT (/MD or /MDd) to match the prebuilt Engine DLLs
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL" CACHE STRING "MSVC Runtime Library" FORCE)
endif()

# Function to copy prebuilt engine DLLs and assets to the game target directory
function(engivix_copy_binaries TARGET_NAME)
    set(_ENGIVIX_DLLS
        "Engine"
        "Engivix.Renderer"
        "Engivix.Foundation"
        "Engivix.Platform"
        "Engivix.VFS"
        "EngivixUI_Core"
        "Engivix.Physics2D"
        "Engivix.Physics3D"
    )

    foreach(_DLL ${_ENGIVIX_DLLS})
        set(_DEBUG_DLL "")
        if(EXISTS "${ENGIVIX_BIN_DIR}/Debug/${_DLL}.dll")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/Debug/${_DLL}.dll")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/Debug/${_DLL}d.dll")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/Debug/${_DLL}d.dll")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/${_DLL}d.dll")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/${_DLL}d.dll")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/${_DLL}.dll")
            set(_DEBUG_DLL "${ENGIVIX_BIN_DIR}/${_DLL}.dll")
        endif()

        set(_RELEASE_DLL "")
        if(EXISTS "${ENGIVIX_BIN_DIR}/Release/${_DLL}.dll")
            set(_RELEASE_DLL "${ENGIVIX_BIN_DIR}/Release/${_DLL}.dll")
        elseif(EXISTS "${ENGIVIX_BIN_DIR}/${_DLL}.dll")
            set(_RELEASE_DLL "${ENGIVIX_BIN_DIR}/${_DLL}.dll")
        endif()

        if(NOT _RELEASE_DLL AND _DEBUG_DLL)
            set(_RELEASE_DLL "${_DEBUG_DLL}")
        endif()
        if(NOT _DEBUG_DLL AND _RELEASE_DLL)
            set(_DEBUG_DLL "${_RELEASE_DLL}")
        endif()

        if(_DEBUG_DLL OR _RELEASE_DLL)
            add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<$<CONFIG:Debug>:${_DEBUG_DLL}>$<$<NOT:$<CONFIG:Debug>>:${_RELEASE_DLL}>"
                    "$<TARGET_FILE_DIR:${TARGET_NAME}>"
                VERBATIM
            )
        endif()
    endforeach()

    # Copy EngineContent directory
    set(_CONTENT_SRC "")
    if(EXISTS "${ENGIVIX_BIN_DIR}/Debug/EngineContent")
        set(_CONTENT_SRC "${ENGIVIX_BIN_DIR}/Debug/EngineContent")
    elseif(EXISTS "${ENGIVIX_BIN_DIR}/Release/EngineContent")
        set(_CONTENT_SRC "${ENGIVIX_BIN_DIR}/Release/EngineContent")
    elseif(EXISTS "${ENGIVIX_ROOT}/src/Runtime/Engine/EngineContent")
        set(_CONTENT_SRC "${ENGIVIX_ROOT}/src/Runtime/Engine/EngineContent")
    endif()

    if(_CONTENT_SRC)
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${_CONTENT_SRC}"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/EngineContent"
            VERBATIM
        )
    endif()

    # Copy assets directory
    set(_ASSETS_SRC "")
    set(_ASSETS_DEST "$<TARGET_FILE_DIR:${TARGET_NAME}>/assets")
    if(EXISTS "${ENGIVIX_BIN_DIR}/Debug/assets")
        set(_ASSETS_SRC "${ENGIVIX_BIN_DIR}/Debug/assets")
    elseif(EXISTS "${ENGIVIX_BIN_DIR}/Release/assets")
        set(_ASSETS_SRC "${ENGIVIX_BIN_DIR}/Release/assets")
    elseif(EXISTS "${ENGIVIX_ROOT}/Shaders")
        set(_ASSETS_SRC "${ENGIVIX_ROOT}/Shaders")
        set(_ASSETS_DEST "$<TARGET_FILE_DIR:${TARGET_NAME}>/assets/shaders")
    endif()

    if(_ASSETS_SRC)
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${_ASSETS_SRC}"
                "${_ASSETS_DEST}"
            VERBATIM
        )
    endif()

    if(EXISTS "${ENGIVIX_ROOT}/Resources/Textures" AND _ASSETS_SRC STREQUAL "${ENGIVIX_ROOT}/Shaders")
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${ENGIVIX_ROOT}/Resources/Textures"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/assets/Textures"
            VERBATIM
        )
    endif()

    # Copy UIIcons directory if present
    set(_ICONS_SRC "")
    if(EXISTS "${ENGIVIX_BIN_DIR}/Debug/UIIcons")
        set(_ICONS_SRC "${ENGIVIX_BIN_DIR}/Debug/UIIcons")
    elseif(EXISTS "${ENGIVIX_BIN_DIR}/Release/UIIcons")
        set(_ICONS_SRC "${ENGIVIX_BIN_DIR}/Release/UIIcons")
    elseif(EXISTS "${ENGIVIX_ROOT}/src/Runtime/Engine/src/EngivixUI/Runtime/Resources/Icons")
        set(_ICONS_SRC "${ENGIVIX_ROOT}/src/Runtime/Engine/src/EngivixUI/Runtime/Resources/Icons")
    endif()

    if(_ICONS_SRC)
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${_ICONS_SRC}"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/UIIcons"
            VERBATIM
        )
    endif()
endfunction()
