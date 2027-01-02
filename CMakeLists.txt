cmake_minimum_required(VERSION 3.20)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
project(Engivix VERSION 0.1.0 LANGUAGES C CXX)
include(CTest)
enable_testing()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS OFF)

# Global Debug Postfix for MSVC/Windows libraries and DLLs
set(CMAKE_DEBUG_POSTFIX "d" CACHE STRING "Debug postfix for libraries and DLLs" FORCE)

# Global Output Directories for DLLs and EXEs
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# MSVC Runtime Library Linking
# Dynamic CRT (/MD in Release, /MDd in Debug) across all configurations to safely support SHARED DLLs
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    add_compile_options(/MP) # Enable multi-processor parallel compilation across all CPU cores
endif()

add_compile_definitions(
    $<$<CONFIG:Debug>:ENG_BUILD_DEBUG>
    $<$<NOT:$<CONFIG:Debug>>:ENG_BUILD_SHIPPING>
)

# Python Interpreter for Engivix Header Tool (UHT) & Shader Tool
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/engivix_uht.py")
    message(STATUS "Engivix: Found Python interpreter: ${Python3_EXECUTABLE}")
    add_custom_target(EngivixUHT
        COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/engivix_uht.py" --cache "${CMAKE_BINARY_DIR}/uht_cache.json"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Running Engivix Header Tool (UHT)..."
    )
else()
    message(STATUS "Engivix: engivix_uht.py not present; automatic UHT header generation skipped.")
endif()

# Build-time Shader Header Generation (.inc) from EngineContent/Shaders/NVRHI/*.hlsl
set(ENGIVIX_SHADER_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/Tools/EngivixShaderTool/EngivixShaderTool.py")
set(ENGIVIX_SHADER_EMBEDDER "${CMAKE_CURRENT_SOURCE_DIR}/Tools/EngivixShaderTool/ShaderEmbedder.py")

if(Python3_Interpreter_FOUND AND EXISTS "${ENGIVIX_SHADER_TOOL}")
    file(GLOB_RECURSE NVRHI_SHADER_INPUTS 
        "${CMAKE_CURRENT_SOURCE_DIR}/EngineContent/Shaders/NVRHI/*.hlsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/EngineContent/Shaders/NVRHI/*.hlsli"
    )
    set(SHADER_GENERATED_DIR "${CMAKE_BINARY_DIR}/generated/shaders")
    set(SHADER_MASTER_HEADER "${SHADER_GENERATED_DIR}/EmbeddedShaders.h")

    # Initial generation at configure time so headers exist before first compilation
    execute_process(
        COMMAND ${Python3_EXECUTABLE} "${ENGIVIX_SHADER_TOOL}"
            --input-dir "${CMAKE_CURRENT_SOURCE_DIR}/EngineContent/Shaders/NVRHI"
            --output-dir "${SHADER_GENERATED_DIR}"
            --namespace "Engivix::EmbeddedShaders"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE SHADER_TOOL_OUT
        RESULT_VARIABLE SHADER_TOOL_RES
    )
    if(SHADER_TOOL_RES EQUAL 0)
        message(STATUS "Engivix: Initial shader headers generated at configure time via Tools/EngivixShaderTool.")
    endif()

    add_custom_command(
        OUTPUT ${SHADER_MASTER_HEADER}
        COMMAND ${Python3_EXECUTABLE} "${ENGIVIX_SHADER_TOOL}"
            --input-dir "${CMAKE_CURRENT_SOURCE_DIR}/EngineContent/Shaders/NVRHI"
            --output-dir "${SHADER_GENERATED_DIR}"
            --namespace "Engivix::EmbeddedShaders"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/EngineContent/Shaders/NVRHI"
            "${CMAKE_BINARY_DIR}/bin/$<IF:$<BOOL:${CMAKE_CONFIGURATION_TYPES}>,$<CONFIG>,>/EngineContent/Shaders/NVRHI"
        DEPENDS ${NVRHI_SHADER_INPUTS} "${ENGIVIX_SHADER_TOOL}" "${ENGIVIX_SHADER_EMBEDDER}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Generating embedded shader headers and syncing EngineContent/Shaders/NVRHI to bin..."
    )

    add_custom_target(EngivixShaderHeaders
        DEPENDS ${SHADER_MASTER_HEADER}
    )
else()
    message(STATUS "Engivix: EngivixShaderTool.py not found in Tools/EngivixShaderTool; automatic shader header generation skipped.")
endif()

# ThirdParty (NVRHI, Lua, GLAD, DirectX/Vulkan Headers)
add_subdirectory(ThirdParty)

# Third-party dependencies
include(FetchContent)

# Prefer local vendored dependencies in ThirdParty/ (zero downloads when present)
foreach(_dep glfw entt glm nlohmann_json freetype lunasvg yogacore stb spdlog box2d jolt assimp googletest)
    if(EXISTS "${CMAKE_SOURCE_DIR}/ThirdParty/${_dep}")
        string(TOUPPER "${_dep}" _dep_upper)
        set(FETCHCONTENT_SOURCE_DIR_${_dep_upper} "${CMAKE_SOURCE_DIR}/ThirdParty/${_dep}")
    endif()
endforeach()

FetchContent_Declare(
    glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG        3.4
)
# Disable building GLFW tests and examples
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "GLFW lib only")
set(GLFW_BUILD_TESTS OFF CACHE BOOL "GLFW lib only")
set(GLFW_BUILD_DOCS OFF CACHE BOOL "GLFW lib only")
FetchContent_MakeAvailable(glfw)

# EnTT (Entity Component System)
FetchContent_Declare(
    entt
    GIT_REPOSITORY https://github.com/skypjack/entt.git
    GIT_TAG        v3.13.0
)
FetchContent_MakeAvailable(entt)

# GLM (Mathematics)
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG        master
)
FetchContent_MakeAvailable(glm)

# UI Dependencies
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.2
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
    freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-13-2
)
FetchContent_MakeAvailable(freetype)

FetchContent_Declare(
    lunasvg
    GIT_REPOSITORY https://github.com/sammycage/lunasvg.git
    GIT_TAG        v2.3.9
)
FetchContent_MakeAvailable(lunasvg)

FetchContent_Declare(
    yogacore
    GIT_REPOSITORY https://github.com/facebook/yoga.git
    GIT_TAG        v3.0.0
    SOURCE_SUBDIR  yoga
)
FetchContent_MakeAvailable(yogacore)

FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
)
FetchContent_MakeAvailable(stb)

# spdlog (Logging)
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG        v1.13.0
)
FetchContent_MakeAvailable(spdlog)

# Box2D (2D Physics)
FetchContent_Declare(
    box2d
    GIT_REPOSITORY https://github.com/erincatto/box2d.git
    GIT_TAG        v2.4.1
)
set(BOX2D_BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_TESTBED OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(box2d)

# Jolt Physics (3D Physics)
FetchContent_Declare(
    jolt
    GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
    GIT_TAG        master
    SOURCE_SUBDIR  Build
)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(USE_STATIC_CRT OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(jolt)

# Assimp (3D Model Loading)
FetchContent_Declare(
    assimp
    GIT_REPOSITORY https://github.com/assimp/assimp.git
    GIT_TAG        v5.4.3
)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "" FORCE)
set(INJECT_DEBUG_POSTFIX OFF CACHE BOOL "" FORCE)
set(ASSIMP_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(assimp)

# Miniaudio (vendored cross-platform audio playback)
set(MINIAUDIO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(MINIAUDIO_NO_EXTRA_NODES ON CACHE BOOL "" FORCE)
add_subdirectory(ThirdParty/miniaudio EXCLUDE_FROM_ALL)
set_target_properties(miniaudio PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Ensure PDB files/debug symbols are NOT generated for Release Mode
if(MSVC)
    # Remove debug symbol flags from global compiler flags
    string(REPLACE "/Zi" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "/ZI" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "/Z7" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    
    # Remove /DEBUG from global linker flags
    string(REPLACE "/DEBUG" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
    string(REPLACE "/DEBUG" "" CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS}")
    string(REPLACE "/DEBUG" "" CMAKE_MODULE_LINKER_FLAGS "${CMAKE_MODULE_LINKER_FLAGS}")

    # Add them explicitly only to Debug and RelWithDebInfo configurations
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /Zi")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${CMAKE_CXX_FLAGS_RELWITHDEBINFO} /Zi")
    
    set(CMAKE_EXE_LINKER_FLAGS_DEBUG "${CMAKE_EXE_LINKER_FLAGS_DEBUG} /DEBUG")
    set(CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO "${CMAKE_EXE_LINKER_FLAGS_RELWITHDEBINFO} /DEBUG")
    
    set(CMAKE_SHARED_LINKER_FLAGS_DEBUG "${CMAKE_SHARED_LINKER_FLAGS_DEBUG} /DEBUG")
    set(CMAKE_SHARED_LINKER_FLAGS_RELWITHDEBINFO "${CMAKE_SHARED_LINKER_FLAGS_RELWITHDEBINFO} /DEBUG")
    
    set(CMAKE_MODULE_LINKER_FLAGS_DEBUG "${CMAKE_MODULE_LINKER_FLAGS_DEBUG} /DEBUG")
    set(CMAKE_MODULE_LINKER_FLAGS_RELWITHDEBINFO "${CMAKE_MODULE_LINKER_FLAGS_RELWITHDEBINFO} /DEBUG")
endif()

# Add subdirectories
add_subdirectory(src/Runtime)
add_subdirectory(src/Editor)
add_subdirectory(src/Programs)

option(ENGIVIX_BUILD_TOOLS "Build standalone Engivix EXUI desktop tools" ON)
if(ENGIVIX_BUILD_TOOLS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tools/EngivixAssetInspector/CMakeLists.txt")
    add_subdirectory(Tools/EngivixAssetInspector)
endif()
if(ENGIVIX_BUILD_TOOLS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tools/EngivixProfiler/CMakeLists.txt")
    add_subdirectory(Tools/EngivixProfiler)
endif()
if(ENGIVIX_BUILD_TOOLS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tools/EngivixNodeGraphStudio/CMakeLists.txt")
    add_subdirectory(Tools/EngivixNodeGraphStudio)
endif()

# Export Engivix package configuration
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EngivixConfig.cmake"
    "${CMAKE_BINARY_DIR}/EngivixConfig.cmake"
    COPYONLY
)

# Testing Framework (GoogleTest)
include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/heads/main.zip
)
# For Windows: prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

foreach(gtest_target gtest gtest_main gmock gmock_main)
    if(TARGET ${gtest_target})
        set_target_properties(${gtest_target} PROPERTIES
            EXCLUDE_FROM_ALL TRUE
            EXCLUDE_FROM_DEFAULT_BUILD_RELEASE TRUE
            EXCLUDE_FROM_DEFAULT_BUILD_RELWITHDEBINFO TRUE
            EXCLUDE_FROM_DEFAULT_BUILD_MINSIZEREL TRUE
        )
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Tests/CMakeLists.txt")
    add_subdirectory(Tests)
endif()
