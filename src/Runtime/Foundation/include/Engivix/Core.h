#pragma once
#ifndef _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
#define _SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING
#endif


#ifdef ENG_PLATFORM_WINDOWS
    // Foundation DLL Macros
    #ifdef Engivix_Foundation_EXPORTS
        #define ENG_FOUNDATION_API __declspec(dllexport)
    #else
        #define ENG_FOUNDATION_API __declspec(dllimport)
    #endif

    // Platform DLL Macros
    #ifdef Engivix_Platform_EXPORTS
        #define ENG_PLATFORM_API __declspec(dllexport)
    #else
        #define ENG_PLATFORM_API __declspec(dllimport)
    #endif

    // VFS DLL Macros
    #ifdef Engivix_VFS_EXPORTS
        #define ENG_VFS_API __declspec(dllexport)
    #else
        #define ENG_VFS_API __declspec(dllimport)
    #endif

    // Engine DLL Macros
    #ifdef Engine_EXPORTS
        #define ENGIVIX_API __declspec(dllexport)
    #else
        #define ENGIVIX_API __declspec(dllimport)
    #endif
    #define ENGINIXY_API ENGIVIX_API

    // Physics2D DLL Macros
    #ifdef Engivix_Physics2D_EXPORTS
        #define ENG_PHYSICS2D_API __declspec(dllexport)
    #else
        #define ENG_PHYSICS2D_API __declspec(dllimport)
    #endif

    // Physics3D DLL Macros
    #ifdef Engivix_Physics3D_EXPORTS
        #define ENG_PHYSICS3D_API __declspec(dllexport)
    #else
        #define ENG_PHYSICS3D_API __declspec(dllimport)
    #endif

    // Renderer DLL Macros
    #ifdef Engivix_Renderer_EXPORTS
        #define ENG_RENDERER_API __declspec(dllexport)
    #else
        #define ENG_RENDERER_API __declspec(dllimport)
    #endif

    // EngivixUI Core DLL Macros
    #ifdef EngivixUI_Core_EXPORTS
        #define ENG_UI_CORE_API __declspec(dllexport)
    #else
        #define ENG_UI_CORE_API __declspec(dllimport)
    #endif

    // EngivixUI Editor DLL Macros
    #ifdef EngivixUI_Editor_EXPORTS
        #define ENG_UI_EDITOR_API __declspec(dllexport)
    #else
        #define ENG_UI_EDITOR_API __declspec(dllimport)
    #endif

    // Editor Core DLL Macros
    #ifdef EngivixEditorCore_EXPORTS
        #define ENG_EDITOR_CORE_API __declspec(dllexport)
    #else
        #define ENG_EDITOR_CORE_API __declspec(dllimport)
    #endif

    // Editor and project tooling support DLL
    #ifdef EngivixEditorSupport_EXPORTS
        #define ENG_EDITOR_SUPPORT_API __declspec(dllexport)
    #else
        #define ENG_EDITOR_SUPPORT_API __declspec(dllimport)
    #endif

    // Consolidated Editor Panels (merged into EngivixEditorCore)
    #define ENG_BLUEPRINT_EDITOR_API ENG_EDITOR_CORE_API
    #define ENG_BEHAVIOR_TREE_EDITOR_API ENG_EDITOR_CORE_API
    #define ENG_MATERIAL_EDITOR_API ENG_EDITOR_CORE_API
    #define ENG_ANIM_GRAPH_EDITOR_API ENG_EDITOR_CORE_API
    #define ENG_INPUT_CONFIG_EDITOR_API ENG_EDITOR_CORE_API
#else
    #define ENG_FOUNDATION_API
    #define ENG_PLATFORM_API
    #define ENG_VFS_API
    #define ENGIVIX_API
    #define ENGINIXY_API
    #define ENG_PHYSICS2D_API
    #define ENG_PHYSICS3D_API
    #define ENG_RENDERER_API
    #define ENG_UI_CORE_API
    #define ENG_UI_EDITOR_API
    #define ENG_BLUEPRINT_EDITOR_API
    #define ENG_BEHAVIOR_TREE_EDITOR_API
    #define ENG_MATERIAL_EDITOR_API
    #define ENG_ANIM_GRAPH_EDITOR_API
    #define ENG_INPUT_CONFIG_EDITOR_API
    #define ENG_EDITOR_CORE_API
    #define ENG_EDITOR_SUPPORT_API
#endif

#include "Engivix/Core/Log.h"
