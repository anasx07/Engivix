# Engivix Testing Suites (Runtime vs Editor separation)
project(EngivixTests)

file(GLOB RUNTIME_TEST_SOURCES CONFIGURE_DEPENDS src/*.cpp)
file(GLOB EDITOR_TEST_SOURCES CONFIGURE_DEPENDS src/Editor/*.cpp)

# ------------------------------------------------------------------------------
# 1. EngivixRuntimeTests (Pure Engine + Renderer + Physics; NO Editor DLLs)
# ------------------------------------------------------------------------------
add_executable(EngivixRuntimeTests ${RUNTIME_TEST_SOURCES})

target_link_libraries(EngivixRuntimeTests
    PRIVATE
    Engine
    Engivix.Renderer
    GTest::gtest_main
    Engivix.Physics2D
    Engivix.Physics3D
)

target_include_directories(EngivixRuntimeTests PRIVATE
    src
    "${CMAKE_BINARY_DIR}/generated/shaders"
)

if (WIN32)
    target_compile_definitions(EngivixRuntimeTests PRIVATE ENG_PLATFORM_WINDOWS)
endif()

if (MSVC)
    target_compile_options(EngivixRuntimeTests PRIVATE /FS /bigobj)
endif()

target_precompile_headers(EngivixRuntimeTests PRIVATE
    <gtest/gtest.h>
    <algorithm>
    <cmath>
    <filesystem>
    <fstream>
    <memory>
    <string>
    <vector>
    <glm/glm.hpp>
    <entt/entt.hpp>
    <nlohmann/json.hpp>
)

# ------------------------------------------------------------------------------
# 2. EngivixEditorTests (Editor UI, Blueprint/Material Graphs, Viewport, Python)
# ------------------------------------------------------------------------------
add_executable(EngivixEditorTests
    src/Main.cpp
    ${EDITOR_TEST_SOURCES}
)

target_link_libraries(EngivixEditorTests
    PRIVATE
    Engine
    Engivix.Renderer
    EngivixUI_Editor
    EngivixEditorCore
    GTest::gtest_main
    Engivix.Physics2D
    Engivix.Physics3D
)

if(TARGET engivix_python)
    target_link_libraries(EngivixEditorTests PRIVATE engivix_python)
    target_compile_definitions(EngivixEditorTests PRIVATE ENG_ENABLE_PYTHON)
endif()

target_include_directories(EngivixEditorTests PRIVATE
    src
    "${CMAKE_SOURCE_DIR}/src/Editor/src"
    "${CMAKE_BINARY_DIR}/generated/shaders"
)

if (WIN32)
    target_compile_definitions(EngivixEditorTests PRIVATE ENG_PLATFORM_WINDOWS)
endif()

if (MSVC)
    target_compile_options(EngivixEditorTests PRIVATE /FS /bigobj)
endif()

target_precompile_headers(EngivixEditorTests PRIVATE
    <gtest/gtest.h>
    <algorithm>
    <cmath>
    <filesystem>
    <fstream>
    <memory>
    <string>
    <vector>
    <glm/glm.hpp>
    <entt/entt.hpp>
    <nlohmann/json.hpp>
)

# Exclude test targets from Release and default ALL_BUILD
set_target_properties(EngivixRuntimeTests EngivixEditorTests PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_RELEASE TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_RELWITHDEBINFO TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_MINSIZEREL TRUE
)

# Umbrella convenience target to build both test binaries
add_custom_target(EngivixTests DEPENDS EngivixRuntimeTests EngivixEditorTests)
set_target_properties(EngivixTests PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_RELEASE TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_RELWITHDEBINFO TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_MINSIZEREL TRUE
)

# Discover tests and add to CTest
include(GoogleTest)
gtest_discover_tests(EngivixRuntimeTests
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
gtest_discover_tests(EngivixEditorTests
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
