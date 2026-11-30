project(ExCrashHandler)
add_executable(ExCrashHandler Main.cpp)
set_target_properties(ExCrashHandler PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    OUTPUT_NAME "ExCrashHandler"
)
if(MSVC)
    set_target_properties(ExCrashHandler PROPERTIES WIN32_EXECUTABLE TRUE)
    target_compile_options(ExCrashHandler PRIVATE /utf-8)
endif()
target_compile_definitions(ExCrashHandler PRIVATE _WIN32)
