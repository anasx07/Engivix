project(AssetPacker)

add_executable(AssetPacker main.cpp)
target_include_directories(AssetPacker PRIVATE
    "${CMAKE_SOURCE_DIR}/src/Runtime/Engine/include"
    "${assimp_SOURCE_DIR}/contrib/zlib"
    "${assimp_BINARY_DIR}/contrib/zlib"
)
target_link_libraries(AssetPacker PRIVATE zlibstatic)
set_target_properties(AssetPacker PROPERTIES 
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools"
)
