project(EngivixApp)

file(GLOB_RECURSE SRC_FILES "src/*.cpp")

add_executable(Engivix ${SRC_FILES})
target_link_libraries(Engivix PRIVATE Engine)

# Set output name and directory
set_target_properties(Engivix PROPERTIES 
    OUTPUT_NAME "Engivix"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# We need to compile as a Windows application for the entry point
target_compile_definitions(Engivix PRIVATE ENG_PLATFORM_WINDOWS)
