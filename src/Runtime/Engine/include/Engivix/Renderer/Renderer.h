#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include <glm/glm.hpp>
#include <memory>

namespace Engivix {

    class Texture2D;

    class ENGIVIX_API Renderer
    {
    public:
        static void Init();
        static void Shutdown();
        static void ReloadShaders();

        // NVRHI RHI Accessors
        static NVRHIDeviceManager& GetNVRHIDeviceManager() { return NVRHIDeviceManager::Get(); }
        static nvrhi::IDevice* GetNVRHIDevice() { return NVRHIDeviceManager::Get().GetDevice(); }

        static void BeginScene(const glm::mat4& viewProjection);
        static void EndScene();

        static void SetViewport(int x, int y, int width, int height);
        static void Clear(float r, float g, float b, float a);
        static void DrawQuad(float x, float y, float w, float h, float r, float g, float b, float a = 1.0f);
        static void DrawQuad(float x, float y, float w, float h, Ref<Texture2D> texture, float r = 1.0f, float g = 1.0f, float b = 1.0f, float a = 1.0f);
        static void DrawGradientQuad(float x, float y, float w, float h, const glm::vec4& colorStart, const glm::vec4& colorEnd, int gradientType);
    };
}
