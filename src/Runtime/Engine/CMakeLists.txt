# Engine CMake configuration - Updated for Editor UI (v2)
project(Engine)

# ------------------------------------------------------------------------------
# 1. Engivix.VFS (Virtual File System, Directory Watching, Task Scheduling DLL)
# ------------------------------------------------------------------------------
add_library(Engivix.VFS SHARED
    src/Core/VFS.cpp
    src/Core/FileWatcher.cpp
    src/Core/Archive.cpp
    src/Core/TaskScheduler.cpp
)

target_include_directories(Engivix.VFS 
    PUBLIC include
    PRIVATE src
        "${assimp_SOURCE_DIR}/contrib/zlib"
        "${assimp_BINARY_DIR}/contrib/zlib"
)

target_link_libraries(Engivix.VFS PUBLIC
    Engivix.Foundation
    Engivix.Events
    Engivix.Platform
    nlohmann_json::nlohmann_json
    zlibstatic
)

target_compile_definitions(Engivix.VFS PRIVATE 
    ENG_PLATFORM_WINDOWS 
    _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

set_target_properties(Engivix.VFS PROPERTIES 
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

if(MSVC)
    target_compile_options(Engivix.VFS PRIVATE /FS /bigobj)
endif()

# ------------------------------------------------------------------------------
# 2. Engine (Main High-Level Engine Orchestration DLL)
# ------------------------------------------------------------------------------
set(SRC_FILES
    # Core Subsystems
    src/Application.cpp
    src/Audio/AudioMixer.cpp
    src/Audio/AudioCue.cpp
    src/Audio/VehicleEngineAudio.cpp
    src/Core/CollaborativeSyncManager.cpp
    src/Core/GameplayHotReload.cpp
    src/Core/BlueprintIR.cpp
    src/Core/BlueprintFiber.cpp
    src/Core/GraphNodeRegistry.cpp
    src/Core/BlueprintSerializer.cpp
    src/Core/BlueprintCodeGenerator.cpp
    src/Core/RenderPipeline.cpp
    src/Core/AssetManager.cpp
    src/Core/DerivedDataCache.cpp
    src/Core/AssetRegistry.cpp
    src/Core/GraphSerialization.cpp
    src/Core/GraphProcessor.cpp
    src/Core/PluginManager.cpp
    src/Core/SceneManager.cpp
    src/Core/PerformanceDiagnosticsManager.cpp
    src/Core/EnvironmentAtmosphereManager.cpp
    src/Core/ScalabilityManager.cpp
    src/Core/GameplayPhysicsAutomations.cpp
    src/Gameplay/CharacterMovementComponent.cpp
    src/Gameplay/GameplayRuntimeHelpers.cpp
    src/Gameplay/HurtboxComponent.cpp
    src/Gameplay/MeleeWeaponTracerComponent.cpp
    src/Gameplay/CombatComponent.cpp
    src/Gameplay/CombatSystem.cpp
    src/Gameplay/ThirdPersonCharacterScript.cpp
    src/Gameplay/FirstPersonRigScript.cpp
    src/Gameplay/VehicleRigScript.cpp
    src/Gameplay/TargetDummyScript.cpp
    src/Gameplay/MovingPlatformScript.cpp
    
    # Mass AI & Crowd Simulation Engine
    src/Crowd/SpatialHashGrid.cpp
    src/Crowd/ORCASolver.cpp
    src/Crowd/CrowdSimulationSystem.cpp
    src/Crowd/VATAnimationData.cpp
    src/VFX/RibbonTrail.cpp
    src/Animation/SkeletalAnimation.cpp
    src/Animation/InverseKinematics.cpp
    src/Animation/FootIKSystem.cpp
    src/Animation/BlendSpace2D.cpp
    src/Animation/MotionMatching.cpp
    src/Animation/PhysicalHitReaction.cpp
    src/Navigation/NavMesh.cpp
    src/Navigation/NavMeshManager.cpp
    
    # UI Core Integration
    src/UI/UIEngine.cpp
    src/UI/IGUISerializer.cpp
    src/UI/IGUI.cpp
    
    # Scripting & VM Backends
    src/Scripting/ScriptEngine.cpp
    src/Scripting/BlueprintScriptBackend.cpp
    src/Scripting/BlueprintScriptInstance.cpp
    src/Scripting/LuaScript.cpp
    src/Scripting/LuaGameplayBindings.cpp
    src/Scripting/Cpp/CppScriptBinary.cpp
    src/Scripting/Cpp/CppScriptBackend.cpp
    
    # Physics Orchestrator & Materials
    src/Physics/PhysicsWorld.cpp
    src/Physics/PhysicalMaterial.cpp
    
    # Scene Graph / ECS
    src/Scene/Scene.cpp
    src/Scene/Entity.cpp
    src/Scene/ScriptableEntity.cpp
    src/Scene/SceneSerializer.cpp
    src/Scene/PrefabSerializer.cpp
    src/Scene/PrefabManager.cpp
    src/Scene/ComponentSerializer.cpp
    src/Scene/StaticMeshMerger.cpp
    src/Scene/Components.cpp
    
    # Gameplay Tags & GAS 2.0
    src/GameplayTags/GameplayTagsManager.cpp
    src/GAS/CurveTable.cpp
    src/GAS/AttributeAggregator.cpp
    src/GAS/GameplayCueManager.cpp
    src/GAS/AbilityTask.cpp
    
    # Rendering & Materials
    src/Renderer/GraphicsAPI.cpp
    src/Renderer/RenderCommand.cpp
    src/Renderer/Shader.cpp
    src/Renderer/ShaderCache.cpp
    src/Renderer/Texture.cpp
    src/Renderer/TextureCompression.cpp
    src/Renderer/ProceduralTextureGenerator.cpp
    src/Renderer/Framebuffer.cpp
    src/Renderer/Mesh.cpp
    src/Renderer/Meshlet.cpp
    src/Renderer/MeshLODGenerator.cpp
    src/Renderer/MeshLODAutomation.cpp
    src/Renderer/ShaderPreprocessor.cpp
    src/Renderer/Frustum.cpp
    src/Renderer/OcclusionCuller.cpp
    src/Renderer/RenderGraph.cpp
    src/Renderer/Renderer.cpp
    src/Renderer/Renderer2D.cpp
    src/Renderer/Renderer3D.cpp
    src/Renderer/PostProcess.cpp
    src/Renderer/AutoExposure.cpp
    src/Renderer/MaterialGraph.cpp
    src/Renderer/MaterialGraphCompilerCommonNodes.cpp
    src/Renderer/MaterialGraphCompilerGLSL.cpp
    src/Renderer/MaterialGraphCompilerHLSL.cpp
    src/Renderer/MaterialGraphCompilerEXSH.cpp
    src/Renderer/MaterialSerializer.cpp
    src/Renderer/MasterMaterialTemplates.cpp
    src/Renderer/GPUProfiler.cpp
    src/Renderer/NVRHI/NVRHIDeviceManager.cpp
    src/Renderer/NVRHI/NVRHIContext.cpp
    src/Renderer/NVRHI/NVRHIShaderSources.cpp
    src/Renderer/NVRHI/NVRHIShaderCompiler.cpp
    src/Renderer/NVRHI/NVRHIPipelineCache.cpp
    src/Renderer/NVRHI/NVRHIBindlessHeap.cpp

    # UI Rendering
    src/EngivixUI/Runtime/Renderer/UIBackend.cpp
    src/EngivixUI/Runtime/Renderer/EngineUIRenderer.cpp
    src/EngivixUI/Runtime/Renderer/NVRHIUIRenderer.cpp
    src/EngivixUI/Runtime/Renderer/DynamicUIAtlas.cpp
)

file(GLOB_RECURSE HEADER_FILES CONFIGURE_DEPENDS include/*.h)

add_library(Engine SHARED ${SRC_FILES} ${HEADER_FILES})

if(TARGET EngivixUHT)
    add_dependencies(Engine EngivixUHT)
endif()

if(TARGET EngivixShaderHeaders)
    add_dependencies(Engine EngivixShaderHeaders)
endif()

target_include_directories(Engine 
    PUBLIC 
        include
        ${CMAKE_SOURCE_DIR}/ThirdParty/nvrhi/include
        ${CMAKE_SOURCE_DIR}/ThirdParty/Vulkan-Headers/include
        ${CMAKE_BINARY_DIR}/generated/shaders
    PRIVATE 
        src 
        ${stb_SOURCE_DIR}
)

target_link_libraries(Engine
    PUBLIC
        # Internals
        Engivix.Foundation
        Engivix.Events
        Engivix.Platform
        Engivix.VFS

        # Shared public API types
        glfw
        glm
        spdlog::spdlog
        nlohmann_json::nlohmann_json
        EnTT::EnTT
        EngivixUI_Core
        nvrhi
    PRIVATE
        # Implementation-only third-party & RHI backends
        assimp
        lua_lib
        miniaudio
        miniaudio_common_options
)

if(WIN32)
    target_link_libraries(Engine PRIVATE
        nvrhi_d3d11
        nvrhi_d3d12
        nvrhi_vk
        dxgi
        d3d11
        d3d12
    )
endif()

target_precompile_headers(Engine PRIVATE
    <algorithm>
    <array>
    <cmath>
    <cstdint>
    <filesystem>
    <functional>
    <memory>
    <mutex>
    <optional>
    <sstream>
    <string>
    <unordered_map>
    <unordered_set>
    <vector>
    <glm/glm.hpp>
    <glm/gtc/matrix_transform.hpp>
    <entt/entt.hpp>
    <nlohmann/json.hpp>
    <spdlog/spdlog.h>
)

set_target_properties(Engine PROPERTIES 
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

# Optional: define macros for DLL export/import
target_compile_definitions(Engine PRIVATE 
    ENG_PLATFORM_WINDOWS 
    GLFW_INCLUDE_NONE
    _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

if(MSVC)
    target_compile_options(Engine PRIVATE /FS /bigobj)
endif()

add_custom_command(TARGET Engine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/Resources/Textures"
        "$<TARGET_FILE_DIR:Engine>/assets/Textures"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/EngineContent"
        "$<TARGET_FILE_DIR:Engine>/EngineContent"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/Resources/AISkills"
        "$<TARGET_FILE_DIR:Engine>/Resources/AISkills"
    COMMENT "Copying Engine Textures, EngineContent, and AI Skills to bin directory"
)

# ------------------------------------------------------------------------------
# 2. Engivix.Renderer (High-Level NVRHI Scene Renderer, VSM, DDGI, TSR, GPUScene, NRG)
# ------------------------------------------------------------------------------
add_library(Engivix.Renderer SHARED
    src/Renderer/NVRHI/NVRHIViewport.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_Shadows.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_RayTracing.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_Subsurface.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_PostProcess.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_ScreenSpace.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_Atmosphere.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_GPUDriven.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_Deferred.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_Overlay.cpp
    src/Renderer/NVRHI/NVRHISceneRenderer_Accessors.cpp
    src/Renderer/NVRHI/NVRHIRenderGraph.cpp
    src/Renderer/NVRHI/GPUScene.cpp
    src/Renderer/NVRHI/VirtualShadowMap.cpp
    src/Renderer/NVRHI/GPUOcclusionCulling.cpp
    src/Renderer/NVRHI/DDGIVolume.cpp
    src/Renderer/NVRHI/TemporalSuperResolution.cpp
    src/Renderer/NVRHI/NeDOClothSolver.cpp
)

if(TARGET EngivixUHT)
    add_dependencies(Engivix.Renderer EngivixUHT)
endif()

if(TARGET EngivixShaderHeaders)
    add_dependencies(Engivix.Renderer EngivixShaderHeaders)
endif()

target_include_directories(Engivix.Renderer
    PUBLIC
        include
        ${CMAKE_SOURCE_DIR}/ThirdParty/nvrhi/include
        ${CMAKE_SOURCE_DIR}/ThirdParty/Vulkan-Headers/include
        ${CMAKE_BINARY_DIR}/generated/shaders
    PRIVATE
        src
        ${stb_SOURCE_DIR}
)

target_link_libraries(Engivix.Renderer PUBLIC
    Engine
)

target_precompile_headers(Engivix.Renderer PRIVATE
    <algorithm>
    <array>
    <cmath>
    <cstdint>
    <filesystem>
    <functional>
    <memory>
    <mutex>
    <optional>
    <sstream>
    <string>
    <unordered_map>
    <unordered_set>
    <vector>
    <glm/glm.hpp>
    <glm/gtc/matrix_transform.hpp>
    <entt/entt.hpp>
    <nlohmann/json.hpp>
    <nvrhi/nvrhi.h>
    <spdlog/spdlog.h>
)

set_target_properties(Engivix.Renderer PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

target_compile_definitions(Engivix.Renderer PRIVATE
    ENG_PLATFORM_WINDOWS
    GLFW_INCLUDE_NONE
    _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

if(MSVC)
    target_compile_options(Engivix.Renderer PRIVATE /FS /bigobj)
endif()

# Add EngivixUI module (after Engine and Engivix.Renderer are defined)
add_subdirectory(src/EngivixUI)

# ------------------------------------------------------------------------------
# 3. Engivix.Physics2D (Specialized Box2D 2D Physics World DLL)
# ------------------------------------------------------------------------------
add_library(Engivix.Physics2D SHARED
    src/Physics/PhysicsWorld2D.cpp
)

target_include_directories(Engivix.Physics2D 
    PUBLIC include
    PRIVATE src
)

target_link_libraries(Engivix.Physics2D PUBLIC
    Engine
    box2d
)

target_compile_definitions(Engivix.Physics2D PRIVATE 
    ENG_PLATFORM_WINDOWS 
    _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

set_target_properties(Engivix.Physics2D PROPERTIES 
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

if(MSVC)
    target_compile_options(Engivix.Physics2D PRIVATE /FS /bigobj)
endif()

# ------------------------------------------------------------------------------
# 4. Engivix.Physics3D (Specialized Jolt 3D Physics World DLL)
# ------------------------------------------------------------------------------
add_library(Engivix.Physics3D SHARED
    src/Physics/PhysicsWorld3D.cpp
)

target_include_directories(Engivix.Physics3D 
    PUBLIC include
    PRIVATE src
)

target_link_libraries(Engivix.Physics3D PUBLIC
    Engine
    Jolt
)

target_compile_definitions(Engivix.Physics3D PRIVATE 
    ENG_PLATFORM_WINDOWS 
    _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
)

set_target_properties(Engivix.Physics3D PROPERTIES 
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

if(MSVC)
    target_compile_options(Engivix.Physics3D PRIVATE /FS /bigobj)
endif()
