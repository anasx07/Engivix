#pragma once
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/UUID.h"
#include <glm/glm.hpp>
#include <memory>

namespace Engivix {

    class ENGIVIX_API Renderer2D
    {
    public:
        static void Init();
        static void Shutdown();
        static void ReloadShaders();

        static void BeginScene(const glm::mat4& viewProjection);
        static void EndScene();
        static void Flush();
        static void RestoreState();

        // Batching
        static void StartBatch();
        static void NextBatch();

        static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color);
        static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color);
        static void DrawQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor = glm::vec4(1.0f));
        static void DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor = glm::vec4(1.0f));

        struct UIQuadParams
        {
            float EffectType = 0.0f; // 1.0f = Rect
            glm::vec4 CornerRadii = glm::vec4(0.0f);
            float BorderWidth = 0.0f;
            glm::vec4 BorderColor = glm::vec4(0.0f);
            float ShadowBlur = 0.0f;
            glm::vec2 ShadowOffset = glm::vec2(0.0f);
            glm::vec4 ShadowColor = glm::vec4(0.0f);
            glm::vec4 ClipRect = glm::vec4(-1.0f);
            glm::vec4 ClipCornerRadii = glm::vec4(0.0f);
            glm::vec4 UVRect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
            float Rotation = 0.0f;
            glm::vec4 ColorEnd = glm::vec4(0.0f);
            float GradientType = -1.0f; // -1.0f = None, 0.0f = Vertical, 1.0f = Horizontal, 2.0f = Diagonal
        };

        static void DrawUIQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color, const UIQuadParams& params);
        static void DrawUIQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, const UIQuadParams& params);
        static void DrawUIQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor, const UIQuadParams& params);
        static void DrawUIQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor, const UIQuadParams& params);
        static void DrawUIQuad(const glm::vec2& position, const glm::vec2& size, uint32_t textureID, const glm::vec4& tintColor, const UIQuadParams& params);
        static void DrawUIQuad(const glm::vec3& position, const glm::vec2& size, uint32_t textureID, const glm::vec4& tintColor, const UIQuadParams& params);

        struct Statistics
        {
            uint32_t DrawCalls = 0;
            uint32_t QuadCount = 0;

            uint32_t GetTotalVertexCount() const { return QuadCount * 4; }
            uint32_t GetTotalIndexCount() const { return QuadCount * 6; }
        };

        static void ResetStats();
        static Statistics GetStats();

    private:
        static void FlushAndReset();
    };

}
