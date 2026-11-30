cmake_minimum_required(VERSION 3.20)
project(EngivixThirdParty)

# -------------------------------------------------------------
# 1. Lua
# -------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/lua/CMakeLists.txt")
    add_subdirectory(lua)
endif()

# -------------------------------------------------------------
# 3. DirectX-Headers & Vulkan-Headers (Required by NVRHI)
# -------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Vulkan-Headers/CMakeLists.txt")
    set(VULKAN_HEADERS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
    set(VULKAN_HEADERS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    add_subdirectory(Vulkan-Headers EXCLUDE_FROM_ALL)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/DirectX-Headers/CMakeLists.txt")
    set(DXHEADERS_BUILD_TEST OFF CACHE BOOL "" FORCE)
    set(DXHEADERS_BUILD_GOOGLE_TEST OFF CACHE BOOL "" FORCE)
    add_subdirectory(DirectX-Headers EXCLUDE_FROM_ALL)
endif()

# -------------------------------------------------------------
# 4. NVIDIA NVRHI (Rendering Hardware Interface)
# -------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/nvrhi/CMakeLists.txt")
    set(NVRHI_FETCH_VULKAN_HEADERS OFF CACHE BOOL "" FORCE)
    set(NVRHI_FETCH_DIRECTX_HEADERS OFF CACHE BOOL "" FORCE)
    set(NVRHI_WITH_DX11 ON CACHE BOOL "" FORCE)
    set(NVRHI_WITH_DX12 ON CACHE BOOL "" FORCE)
    set(NVRHI_WITH_VULKAN ON CACHE BOOL "" FORCE)
    set(NVRHI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(NVRHI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    set(NVRHI_INSTALL OFF CACHE BOOL "" FORCE)

    add_subdirectory(nvrhi)
endif()

# -------------------------------------------------------------
# 5. Python 3 (Embedded CPython) & Pybind11
# -------------------------------------------------------------
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Python3/include/Python.h")
    add_library(engivix_python INTERFACE)
    target_include_directories(engivix_python INTERFACE 
        "${CMAKE_CURRENT_SOURCE_DIR}/Python3/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/pybind11/include"
    )
    
    if(WIN32)
        target_link_libraries(engivix_python INTERFACE 
            "${CMAKE_CURRENT_SOURCE_DIR}/Python3/libs/python312.lib"
        )
    endif()
endif()
