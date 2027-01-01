# Engivix Testing Suites (Runtime vs Editor separation)
project(EngivixTests)

file(GLOB RUNTIME_TEST_SOURCES CONFIGURE_DEPENDS src/*.cpp)
file(GLOB EDITOR_TEST_SOURCES CONFIGURE_DEPENDS src/Editor/*.cpp)
set(EDITOR_SUPPORT_TESTS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AIProjectToolkitTests.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/AutoSaveRecoveryTests.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/LuaGameplayAPITests.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Phase4PackageAndMCPTests.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SmartAssetPipelineTests.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/SmartBuildStripperTests.cpp"
)
list(FILTER RUNTIME_TEST_SOURCES EXCLUDE REGEX ".*/(AIProjectToolkitTests|AutoSaveRecoveryTests|LuaGameplayAPITests|Phase4PackageAndMCPTests|SmartAssetPipelineTests|SmartBuildStripperTests)\\.cpp$")
list(APPEND EDITOR_TEST_SOURCES ${EDITOR_SUPPORT_TESTS})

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
    EngivixEditorSupport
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
    "${CMAKE_SOURCE_DIR}/src/Editor/include"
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

# Include test targets in default Debug builds so ctest works out of the box;
# keep them excluded from Release/RelWithDebInfo/MinSizeRel shipping builds.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_ENG_TESTS_EXCLUDE FALSE)
else()
    set(_ENG_TESTS_EXCLUDE TRUE)
endif()

set_target_properties(EngivixRuntimeTests EngivixEditorTests PROPERTIES
    EXCLUDE_FROM_ALL ${_ENG_TESTS_EXCLUDE}
    EXCLUDE_FROM_DEFAULT_BUILD_RELEASE TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_RELWITHDEBINFO TRUE
    EXCLUDE_FROM_DEFAULT_BUILD_MINSIZEREL TRUE
)

# Umbrella convenience target to build both test binaries
add_custom_target(EngivixTests DEPENDS EngivixRuntimeTests EngivixEditorTests)
set_target_properties(EngivixTests PROPERTIES
    EXCLUDE_FROM_ALL ${_ENG_TESTS_EXCLUDE}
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
