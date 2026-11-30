# Platform target
project(Engivix.Platform)

add_library(Engivix.Platform SHARED
    src/WindowManager.cpp
    src/InputManager.cpp
    src/ShortcutManager.cpp
    src/WindowsWindow.cpp
    src/Input.cpp
    src/DynamicLibrary.cpp
    src/stb_image_impl.cpp
)

target_include_directories(Engivix.Platform
    PUBLIC include
    PRIVATE src ${stb_SOURCE_DIR}
)

target_link_libraries(Engivix.Platform
    PUBLIC
        Engivix.Foundation
        Engivix.Events
        glfw
        glm
)

target_compile_definitions(Engivix.Platform
    PUBLIC ENG_PLATFORM_WINDOWS GLFW_INCLUDE_NONE
    PRIVATE _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

set_target_properties(Engivix.Platform PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)
