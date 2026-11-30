project(EngivixPlayer)

file(GLOB_RECURSE PLAYER_SRC src/*.cpp)
file(GLOB_RECURSE PLAYER_HDR include/*.h)

add_executable(EngivixPlayer ${PLAYER_SRC} ${PLAYER_HDR})

target_include_directories(EngivixPlayer PUBLIC include PRIVATE "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include" "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src")
target_link_libraries(EngivixPlayer PRIVATE Engine Engivix.Renderer Engivix.Physics2D Engivix.Physics3D)

set_target_properties(EngivixPlayer PROPERTIES
    OUTPUT_NAME "EngivixPlayer"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# Runtime player has its own main() — exclude the engine's EntryPoint.h
target_compile_definitions(EngivixPlayer PRIVATE
    ENG_PLATFORM_WINDOWS
    ENG_EXCLUDE_ENTRY_POINT
)

if(MSVC)
    target_compile_options(EngivixPlayer PRIVATE /FS /bigobj)
    target_link_options(EngivixPlayer PRIVATE
        $<$<NOT:$<CONFIG:Debug>>:/SUBSYSTEM:WINDOWS>
        $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>
    )
endif()