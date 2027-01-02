project(EngivixAssetInspector)

add_executable(EngivixAssetInspector
    src/AssetDocument.h
    src/AssetDocument.cpp
    src/AssetInspectorApp.h
    src/AssetInspectorApp.cpp
    src/main.cpp
)

target_include_directories(EngivixAssetInspector
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI/Runtime"
        "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/src/EngivixUI/Editor"
)

target_link_libraries(EngivixAssetInspector
    PRIVATE
        Engine
        Engivix.Renderer
        EngivixUI_Core
        EngivixUI_Editor
)

set_target_properties(EngivixAssetInspector PROPERTIES
    OUTPUT_NAME "EngivixAssetInspector"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    FOLDER "Tools"
)

target_compile_definitions(EngivixAssetInspector PRIVATE
    ENG_PLATFORM_WINDOWS
    ENG_EXCLUDE_ENTRY_POINT
)

if(MSVC)
    target_compile_options(EngivixAssetInspector PRIVATE /FS /bigobj)
endif()
