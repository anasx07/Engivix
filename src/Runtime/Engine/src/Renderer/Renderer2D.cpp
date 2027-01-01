#include "Engivix/Renderer/Renderer2D.h"
#include <GLFW/glfw3.h>
#include <unordered_map>

static std::unordered_map<GLFWwindow*, unsigned int> s_ContextVAOs;
static GLFWwindow* s_MainWindowHandleForRenderer = nullptr;
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Core/AssetManager.h"
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <vector>
#include <algorithm>

namespace Engivix {

    struct QuadVertex
    {
        glm::vec3 Position;
        glm::vec2 TexCoord;
    };

    struct QuadInstance
    {
        glm::vec3 Position;
        glm::vec4 Color;
        glm::vec4 PackedData; // x = TexIndex, y = EffectType, z = BorderWidth, w = Rotation

        // UI Shader Effects
        glm::vec2 Dimensions;
        glm::vec4 CornerRadii;
        glm::vec4 BorderColor;
        float ShadowBlur;
        glm::vec2 ShadowOffset;
        glm::vec4 ShadowColor;
        glm::vec4 ClipRect;
        glm::vec4 ClipCornerRadii;
        glm::vec4 UVRect;
        glm::vec4 ColorEnd;
        glm::vec2 GradientParams; // x = GradientType (-1.0f = None, 0.0f = Vertical, 1.0f = Horizontal, 2.0f = Diagonal)
    };

    struct QuadDrawCall
    {
        glm::vec3 Position;
        glm::vec2 Size;
        glm::vec4 Color;
        Ref<Texture2D> Texture;
        uint32_t TextureID = 0;

        float EffectType = 0.0f;
        glm::vec4 CornerRadii = glm::vec4(0.0f);
        float BorderWidth = 0.0f;
        glm::vec4 BorderColor = glm::vec4(0.0f);
        float ShadowBlur = 0.0f;
        glm::vec2 ShadowOffset = glm::vec2(0.0f);
        glm::vec4 ShadowColor = glm::vec4(0.0f);
        glm::vec4 ClipRect = glm::vec4(-1.0f); // Default to no clipping (represented by negative width/height)
        glm::vec4 ClipCornerRadii = glm::vec4(0.0f);
        glm::vec4 UVRect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
        float Rotation = 0.0f;
        glm::vec4 ColorEnd = glm::vec4(0.0f);
        float GradientType = -1.0f;
    };

    struct Renderer2DData
    {
        static const uint32_t MaxQuads = 10000;
        static const uint32_t MaxVertices = MaxQuads * 4;
        static const uint32_t MaxIndices = MaxQuads * 6;
        static const uint32_t MaxTextureSlots = 32;

        unsigned int QuadVertexArray = 0;
        unsigned int StaticQuadVBO = 0;    // Static quad VBO
        unsigned int QuadVertexBuffer = 0; // Dynamic instance VBO (holds instances)
        unsigned int QuadIndexBuffer = 0;  // Static index buffer

        std::unique_ptr<Shader> TextureShader;
        Ref<Texture2D> WhiteTexture;

        uint32_t QuadIndexCount = 0;
        std::unique_ptr<QuadInstance[]> QuadVertexBufferBase; // holds instances in memory
        QuadInstance* QuadVertexBufferPtr = nullptr;

        std::array<Ref<Texture2D>, MaxTextureSlots> TextureSlots;
        std::array<uint32_t, MaxTextureSlots> RawTextureSlots;
        uint32_t TextureSlotIndex = 1; // 0 = white texture

        glm::vec4 QuadVertexPositions[4];

        std::vector<QuadDrawCall> QuadDrawCalls;

        Renderer2D::Statistics Stats;
    };

    static constexpr std::array<int, Renderer2DData::MaxTextureSlots> MakeTextureSamplerArray() noexcept {
        std::array<int, Renderer2DData::MaxTextureSlots> samplers{};
        for (uint32_t i = 0; i < Renderer2DData::MaxTextureSlots; ++i) {
            samplers[i] = static_cast<int>(i);
        }
        return samplers;
    }

    static std::unique_ptr<Renderer2DData> s_Data = nullptr;

    static void SetupVertexArrayAttributes(unsigned int& vao) {
        GraphicsAPI::GenVertexArrays(1, &vao);
        GraphicsAPI::BindVertexArray(vao);

        // 1. Bind and set up Static VBO
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->StaticQuadVBO);
        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, Position));

        GraphicsAPI::EnableVertexAttribArray(2);
        GraphicsAPI::VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, TexCoord));

        // Bind Index Buffer
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_Data->QuadIndexBuffer);

        // 3. Bind Dynamic Instanced VBO (Divisor = 1)
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->QuadVertexBuffer);

        GLsizei stride = sizeof(QuadInstance);

        // Location 1: a_Color (vec4)
        GraphicsAPI::EnableVertexAttribArray(1);
        GraphicsAPI::VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, Color));

        // Location 3: a_PackedData (vec4)
        GraphicsAPI::EnableVertexAttribArray(3);
        GraphicsAPI::VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, PackedData));

        // Location 4: a_Dimensions (vec2)
        GraphicsAPI::EnableVertexAttribArray(4);
        GraphicsAPI::VertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, Dimensions));

        // Location 5: a_CornerRadii (vec4)
        GraphicsAPI::EnableVertexAttribArray(5);
        GraphicsAPI::VertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, CornerRadii));

        // Location 6: a_BorderColor (vec4)
        GraphicsAPI::EnableVertexAttribArray(6);
        GraphicsAPI::VertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, BorderColor));

        // Location 7: a_ShadowBlur (float)
        GraphicsAPI::EnableVertexAttribArray(7);
        GraphicsAPI::VertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ShadowBlur));

        // Location 8: a_ShadowOffset (vec2)
        GraphicsAPI::EnableVertexAttribArray(8);
        GraphicsAPI::VertexAttribPointer(8, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ShadowOffset));

        // Location 9: a_ShadowColor (vec4)
        GraphicsAPI::EnableVertexAttribArray(9);
        GraphicsAPI::VertexAttribPointer(9, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ShadowColor));

        // Location 10: a_ClipRect (vec4)
        GraphicsAPI::EnableVertexAttribArray(10);
        GraphicsAPI::VertexAttribPointer(10, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ClipRect));

        // Location 11: a_ClipCornerRadii (vec4)
        GraphicsAPI::EnableVertexAttribArray(11);
        GraphicsAPI::VertexAttribPointer(11, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ClipCornerRadii));

        // Location 12: a_UVRect (vec4)
        GraphicsAPI::EnableVertexAttribArray(12);
        GraphicsAPI::VertexAttribPointer(12, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, UVRect));

        // Location 13: a_InstancePosition (vec3)
        GraphicsAPI::EnableVertexAttribArray(13);
        GraphicsAPI::VertexAttribPointer(13, 3, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, Position));

        // Location 14: a_ColorEnd (vec4)
        GraphicsAPI::EnableVertexAttribArray(14);
        GraphicsAPI::VertexAttribPointer(14, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ColorEnd));

        // Location 15: a_GradientParams (vec2)
        GraphicsAPI::EnableVertexAttribArray(15);
        GraphicsAPI::VertexAttribPointer(15, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, GradientParams));

        // Mark static (non-instanced) attributes
        GraphicsAPI::VertexAttribDivisor(0, 0);
        GraphicsAPI::VertexAttribDivisor(2, 0);

        // Mark instanced attributes
        for (int i = 1; i <= 15; ++i) {
            if (i != 2) GraphicsAPI::VertexAttribDivisor(i, 1);
        }
    }

    static unsigned int GetActiveContextVertexArray() {
        GLFWwindow* currentContext = glfwGetCurrentContext();
        if (!currentContext || currentContext == s_MainWindowHandleForRenderer) {
            return s_Data->QuadVertexArray;
        }
        
        auto it = s_ContextVAOs.find(currentContext);
        if (it != s_ContextVAOs.end()) {
            return it->second;
        }
        
        unsigned int newVAO = 0;
        SetupVertexArrayAttributes(newVAO);
        s_ContextVAOs[currentContext] = newVAO;
        return newVAO;
    }

    void Renderer2D::Init()
    {
        if (!GraphicsAPI::GetImpl()) return;

        s_MainWindowHandleForRenderer = glfwGetCurrentContext();
        s_Data = std::make_unique<Renderer2DData>();

        // 1. Static Unit Quad Vertex Buffer (Divisor = 0)
        QuadVertex quadVertices[4] = {
            { { -0.5f, -0.5f, 0.0f }, { 0.0f, 0.0f } },
            { {  0.5f, -0.5f, 0.0f }, { 1.0f, 0.0f } },
            { {  0.5f,  0.5f, 0.0f }, { 1.0f, 1.0f } },
            { { -0.5f,  0.5f, 0.0f }, { 0.0f, 1.0f } }
        };

        GraphicsAPI::GenVertexArrays(1, &s_Data->QuadVertexArray);
        GraphicsAPI::BindVertexArray(s_Data->QuadVertexArray);

        GraphicsAPI::GenBuffers(1, &s_Data->StaticQuadVBO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->StaticQuadVBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);

        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, Position));
        GraphicsAPI::VertexAttribDivisor(0, 0); // Not instanced

        GraphicsAPI::EnableVertexAttribArray(2);
        GraphicsAPI::VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(QuadVertex), (void*)offsetof(QuadVertex, TexCoord));
        GraphicsAPI::VertexAttribDivisor(2, 0); // Not instanced

        // 2. Static Quad Index Buffer (0, 1, 2, 2, 3, 0)
        uint32_t quadIndices[6] = { 0, 1, 2, 2, 3, 0 };
        GraphicsAPI::GenBuffers(1, &s_Data->QuadIndexBuffer);
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_Data->QuadIndexBuffer);
        GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(quadIndices), quadIndices, GL_STATIC_DRAW);

        // 3. Dynamic Instanced VBO (Divisor = 1)
        GraphicsAPI::GenBuffers(1, &s_Data->QuadVertexBuffer);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->QuadVertexBuffer);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, s_Data->MaxVertices * sizeof(QuadInstance), nullptr, GL_DYNAMIC_DRAW);

        GLsizei stride = sizeof(QuadInstance);

        // Location 1: a_Color (vec4)
        GraphicsAPI::EnableVertexAttribArray(1);
        GraphicsAPI::VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, Color));
        GraphicsAPI::VertexAttribDivisor(1, 1);

        // Location 3: a_PackedData (vec4)
        GraphicsAPI::EnableVertexAttribArray(3);
        GraphicsAPI::VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, PackedData));
        GraphicsAPI::VertexAttribDivisor(3, 1);

        // Location 4: a_Dimensions (vec2)
        GraphicsAPI::EnableVertexAttribArray(4);
        GraphicsAPI::VertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, Dimensions));
        GraphicsAPI::VertexAttribDivisor(4, 1);

        // Location 5: a_CornerRadii (vec4)
        GraphicsAPI::EnableVertexAttribArray(5);
        GraphicsAPI::VertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, CornerRadii));
        GraphicsAPI::VertexAttribDivisor(5, 1);

        // Location 6: a_BorderColor (vec4)
        GraphicsAPI::EnableVertexAttribArray(6);
        GraphicsAPI::VertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, BorderColor));
        GraphicsAPI::VertexAttribDivisor(6, 1);

        // Location 7: a_ShadowBlur (float)
        GraphicsAPI::EnableVertexAttribArray(7);
        GraphicsAPI::VertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ShadowBlur));
        GraphicsAPI::VertexAttribDivisor(7, 1);

        // Location 8: a_ShadowOffset (vec2)
        GraphicsAPI::EnableVertexAttribArray(8);
        GraphicsAPI::VertexAttribPointer(8, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ShadowOffset));
        GraphicsAPI::VertexAttribDivisor(8, 1);

        // Location 9: a_ShadowColor (vec4)
        GraphicsAPI::EnableVertexAttribArray(9);
        GraphicsAPI::VertexAttribPointer(9, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ShadowColor));
        GraphicsAPI::VertexAttribDivisor(9, 1);

        // Location 10: a_ClipRect (vec4)
        GraphicsAPI::EnableVertexAttribArray(10);
        GraphicsAPI::VertexAttribPointer(10, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ClipRect));
        GraphicsAPI::VertexAttribDivisor(10, 1);

        // Location 11: a_ClipCornerRadii (vec4)
        GraphicsAPI::EnableVertexAttribArray(11);
        GraphicsAPI::VertexAttribPointer(11, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ClipCornerRadii));
        GraphicsAPI::VertexAttribDivisor(11, 1);

        // Location 12: a_UVRect (vec4)
        GraphicsAPI::EnableVertexAttribArray(12);
        GraphicsAPI::VertexAttribPointer(12, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, UVRect));
        GraphicsAPI::VertexAttribDivisor(12, 1);

        // Location 13: a_InstancePosition (vec3)
        GraphicsAPI::EnableVertexAttribArray(13);
        GraphicsAPI::VertexAttribPointer(13, 3, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, Position));
        GraphicsAPI::VertexAttribDivisor(13, 1);

        // Location 14: a_ColorEnd (vec4)
        GraphicsAPI::EnableVertexAttribArray(14);
        GraphicsAPI::VertexAttribPointer(14, 4, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, ColorEnd));
        GraphicsAPI::VertexAttribDivisor(14, 1);

        // Location 15: a_GradientParams (vec2)
        GraphicsAPI::EnableVertexAttribArray(15);
        GraphicsAPI::VertexAttribPointer(15, 2, GL_FLOAT, GL_FALSE, stride, (void*)offsetof(QuadInstance, GradientParams));
        GraphicsAPI::VertexAttribDivisor(15, 1);

        // Mark all these attributes as instanced
        for (int i = 1; i <= 15; ++i) {
            if (i != 2) GraphicsAPI::VertexAttribDivisor(i, 1);
        }

        s_Data->QuadVertexBufferBase = std::make_unique<QuadInstance[]>(s_Data->MaxVertices);

        s_Data->WhiteTexture = CreateRef<Texture2D>(1, 1);
        uint32_t whiteTextureData = 0xffffffff;
        s_Data->WhiteTexture->SetData(&whiteTextureData, sizeof(uint32_t));
        s_Data->TextureSlots[0] = s_Data->WhiteTexture;
        s_Data->RawTextureSlots[0] = s_Data->WhiteTexture->GetRendererID();

        s_Data->TextureShader = std::make_unique<Shader>("assets/shaders/Renderer2D.exsh");
        s_Data->TextureShader->Bind();
        auto samplers = MakeTextureSamplerArray();
        s_Data->TextureShader->SetIntArray("u_Textures", samplers.data(), Renderer2DData::MaxTextureSlots);

        s_Data->QuadVertexPositions[0] = { -0.5f, -0.5f, 0.0f, 1.0f };
        s_Data->QuadVertexPositions[1] = {  0.5f, -0.5f, 0.0f, 1.0f };
        s_Data->QuadVertexPositions[2] = {  0.5f,  0.5f, 0.0f, 1.0f };
        s_Data->QuadVertexPositions[3] = { -0.5f,  0.5f, 0.0f, 1.0f };
    }

    void Renderer2D::Shutdown()
    {
        if (!s_Data) return;
        if (GraphicsAPI::GetImpl()) {
            GraphicsAPI::DeleteVertexArrays(1, &s_Data->QuadVertexArray);
            GraphicsAPI::DeleteBuffers(1, &s_Data->QuadVertexBuffer);
            GraphicsAPI::DeleteBuffers(1, &s_Data->StaticQuadVBO);
            GraphicsAPI::DeleteBuffers(1, &s_Data->QuadIndexBuffer);
        }
        s_ContextVAOs.clear();
        s_MainWindowHandleForRenderer = nullptr;
        s_Data.reset();
    }

    void Renderer2D::ReloadShaders()
    {
        if (!s_Data) return;
        if (s_Data->TextureShader) {
            s_Data->TextureShader->Reload(false);
            s_Data->TextureShader->Bind();
            auto samplers = MakeTextureSamplerArray();
            s_Data->TextureShader->SetIntArray("u_Textures", samplers.data(), Renderer2DData::MaxTextureSlots);
        }
    }

    void Renderer2D::BeginScene(const glm::mat4& viewProjection)
    {
        if (!s_Data || !s_Data->TextureShader)
            return;

        s_Data->TextureShader->Bind();
        s_Data->TextureShader->SetMat4("u_ViewProjection", viewProjection);

        StartBatch();
    }

    void Renderer2D::EndScene()
    {
        if (!s_Data || !s_Data->TextureShader)
            return;

        Flush();
    }

    static void RenderBatch()
    {
        if (s_Data->QuadIndexCount == 0)
            return;

        uint32_t dataSize = static_cast<uint32_t>(
            reinterpret_cast<uint8_t*>(s_Data->QuadVertexBufferPtr) -
            reinterpret_cast<uint8_t*>(s_Data->QuadVertexBufferBase.get()));
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->QuadVertexBuffer);
        GraphicsAPI::BufferSubData(GL_ARRAY_BUFFER, 0, dataSize, s_Data->QuadVertexBufferBase.get());

        for (uint32_t i = 0; i < s_Data->TextureSlotIndex; i++)
        {
            if (s_Data->TextureSlots[i])
                s_Data->TextureSlots[i]->Bind(i);
            else if (s_Data->RawTextureSlots[i] != 0)
                GraphicsAPI::BindTextureUnit(i, s_Data->RawTextureSlots[i]);
        }

        uint32_t instanceCount = s_Data->QuadIndexCount / 6;

        GraphicsAPI::BindVertexArray(GetActiveContextVertexArray());
        GraphicsAPI::DrawElementsInstanced(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr, instanceCount);
        s_Data->Stats.DrawCalls++;

        // Reset batch state so next batch has clean slot count and vertex data
        s_Data->QuadIndexCount = 0;
        s_Data->QuadVertexBufferPtr = s_Data->QuadVertexBufferBase.get();
        s_Data->TextureSlotIndex = 1;
        for (uint32_t i = 1; i < s_Data->MaxTextureSlots; i++)
        {
            s_Data->TextureSlots[i] = nullptr;
            s_Data->RawTextureSlots[i] = 0;
        }
    }

    void Renderer2D::StartBatch()
    {
        if (!s_Data) return;
        s_Data->QuadIndexCount = 0;
        s_Data->QuadVertexBufferPtr = s_Data->QuadVertexBufferBase.get();
        s_Data->TextureSlotIndex = 1;
        for (uint32_t i = 1; i < s_Data->MaxTextureSlots; i++)
        {
            s_Data->TextureSlots[i] = nullptr;
            s_Data->RawTextureSlots[i] = 0;
        }
        s_Data->QuadDrawCalls.clear();
    }

    void Renderer2D::Flush()
    {
        if (!s_Data || !s_Data->TextureShader || s_Data->QuadDrawCalls.empty())
            return;

        // 1. Sort the buffered draw calls using stable_sort so original order of identical Z is preserved
        std::stable_sort(s_Data->QuadDrawCalls.begin(), s_Data->QuadDrawCalls.end(),
            [](const QuadDrawCall& a, const QuadDrawCall& b) {
                return a.Position.z < b.Position.z;
            });

        // 2. Clear current batch state
        s_Data->QuadIndexCount = 0;
        s_Data->QuadVertexBufferPtr = s_Data->QuadVertexBufferBase.get();
        s_Data->TextureSlotIndex = 1;

        // 3. Process and batch sorted quads
        for (const auto& call : s_Data->QuadDrawCalls)
        {
            // Flush BEFORE assigning texture slot so RenderBatch() never invalidates the current quad's slot
            if (s_Data->QuadIndexCount >= s_Data->MaxIndices)
            {
                RenderBatch();
            }

            float textureIndex = 0.0f;
            if (call.Texture)
            {
                for (uint32_t i = 1; i < s_Data->TextureSlotIndex; i++)
                {
                    if (s_Data->TextureSlots[i] && *s_Data->TextureSlots[i] == *call.Texture)
                    {
                        textureIndex = (float)i;
                        break;
                    }
                }

                if (textureIndex == 0.0f)
                {
                    if (s_Data->TextureSlotIndex >= s_Data->MaxTextureSlots)
                    {
                        RenderBatch();
                    }
                    textureIndex = (float)s_Data->TextureSlotIndex;
                    s_Data->TextureSlots[s_Data->TextureSlotIndex] = call.Texture;
                    s_Data->RawTextureSlots[s_Data->TextureSlotIndex] = call.Texture->GetRendererID();
                    s_Data->TextureSlotIndex++;
                }
            }
            else if (call.TextureID != 0)
            {
                for (uint32_t i = 1; i < s_Data->TextureSlotIndex; i++)
                {
                    if (s_Data->RawTextureSlots[i] == call.TextureID)
                    {
                        textureIndex = (float)i;
                        break;
                    }
                }

                if (textureIndex == 0.0f)
                {
                    if (s_Data->TextureSlotIndex >= s_Data->MaxTextureSlots)
                    {
                        RenderBatch();
                    }
                    textureIndex = (float)s_Data->TextureSlotIndex;
                    s_Data->TextureSlots[s_Data->TextureSlotIndex] = nullptr;
                    s_Data->RawTextureSlots[s_Data->TextureSlotIndex] = call.TextureID;
                    s_Data->TextureSlotIndex++;
                }
            }

            s_Data->QuadVertexBufferPtr->Position = call.Position;
            s_Data->QuadVertexBufferPtr->Color = call.Color;
            s_Data->QuadVertexBufferPtr->PackedData = {
                textureIndex,
                call.EffectType,
                call.BorderWidth,
                call.Rotation
            };
            s_Data->QuadVertexBufferPtr->Dimensions = call.Size;
            s_Data->QuadVertexBufferPtr->CornerRadii = call.CornerRadii;
            s_Data->QuadVertexBufferPtr->BorderColor = call.BorderColor;
            s_Data->QuadVertexBufferPtr->ShadowBlur = call.ShadowBlur;
            s_Data->QuadVertexBufferPtr->ShadowOffset = call.ShadowOffset;
            s_Data->QuadVertexBufferPtr->ShadowColor = call.ShadowColor;
            s_Data->QuadVertexBufferPtr->ClipRect = call.ClipRect;
            s_Data->QuadVertexBufferPtr->ClipCornerRadii = call.ClipCornerRadii;
            s_Data->QuadVertexBufferPtr->UVRect = call.UVRect;
            s_Data->QuadVertexBufferPtr->ColorEnd = call.ColorEnd;
            s_Data->QuadVertexBufferPtr->GradientParams = glm::vec2(call.GradientType, 0.0f);

            s_Data->QuadVertexBufferPtr++;
            s_Data->QuadIndexCount += 6;
            s_Data->Stats.QuadCount++;
        }

        // Render final batch if there is any remaining quad
        if (s_Data->QuadIndexCount > 0)
        {
            RenderBatch();
        }

        // Clear the buffered draw calls after rendering
        s_Data->QuadDrawCalls.clear();
    }

    void Renderer2D::NextBatch()
    {
        Flush();
        StartBatch();
    }

    void Renderer2D::FlushAndReset()
    {
        EndScene();
        StartBatch();
    }

    void Renderer2D::RestoreState()
    {
        if (!s_Data || !s_Data->TextureShader) return;

        RenderCommand::SetDepthTest(false);
        RenderCommand::SetDepthMask(false);
        RenderCommand::SetCullFace(false);
        RenderCommand::SetBlend(true);
        RenderCommand::SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::OneMinusSrcAlpha);
        GraphicsAPI::ActiveTexture(GL_TEXTURE0);

        s_Data->TextureShader->Bind();

        auto samplers = MakeTextureSamplerArray();
        s_Data->TextureShader->SetIntArray("u_Textures", samplers.data(), Renderer2DData::MaxTextureSlots);
    }

    void Renderer2D::DrawQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color)
    {
        DrawQuad({ position.x, position.y, 0.0f }, size, color);
    }

    void Renderer2D::DrawQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color)
    {
        if (!s_Data) return;
        QuadDrawCall call;
        call.Position = position;
        call.Size = size;
        call.Color = color;
        call.Texture = nullptr;
        s_Data->QuadDrawCalls.push_back(call);
    }

    void Renderer2D::DrawQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor)
    {
        DrawQuad({ position.x, position.y, 0.0f }, size, texture, tintColor);
    }

    void Renderer2D::DrawQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor)
    {
        if (!s_Data) return;
        QuadDrawCall call;
        call.Position = position;
        call.Size = size;
        call.Color = tintColor;
        call.Texture = texture;
        s_Data->QuadDrawCalls.push_back(call);
    }

    void Renderer2D::DrawUIQuad(const glm::vec2& position, const glm::vec2& size, const glm::vec4& color, const UIQuadParams& params)
    {
        DrawUIQuad({ position.x, position.y, 0.0f }, size, color, params);
    }

    void Renderer2D::DrawUIQuad(const glm::vec3& position, const glm::vec2& size, const glm::vec4& color, const UIQuadParams& params)
    {
        if (!s_Data) return;
        QuadDrawCall call;
        call.Position = position;
        call.Size = size;
        call.Color = color;
        call.Texture = nullptr;
        call.EffectType = params.EffectType;
        call.CornerRadii = params.CornerRadii;
        call.BorderWidth = params.BorderWidth;
        call.BorderColor = params.BorderColor;
        call.ShadowBlur = params.ShadowBlur;
        call.ShadowOffset = params.ShadowOffset;
        call.ShadowColor = params.ShadowColor;
        call.ClipRect = params.ClipRect;
        call.ClipCornerRadii = params.ClipCornerRadii;
        call.UVRect = params.UVRect;
        call.Rotation = params.Rotation;
        call.ColorEnd = params.ColorEnd;
        call.GradientType = params.GradientType;
        s_Data->QuadDrawCalls.push_back(call);
    }

    void Renderer2D::DrawUIQuad(const glm::vec2& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor, const UIQuadParams& params)
    {
        DrawUIQuad({ position.x, position.y, 0.0f }, size, texture, tintColor, params);
    }

    void Renderer2D::DrawUIQuad(const glm::vec3& position, const glm::vec2& size, const Ref<Texture2D>& texture, const glm::vec4& tintColor, const UIQuadParams& params)
    {
        if (!s_Data) return;
        QuadDrawCall call;
        call.Position = position;
        call.Size = size;
        call.Color = tintColor;
        call.Texture = texture;
        call.EffectType = params.EffectType;
        call.CornerRadii = params.CornerRadii;
        call.BorderWidth = params.BorderWidth;
        call.BorderColor = params.BorderColor;
        call.ShadowBlur = params.ShadowBlur;
        call.ShadowOffset = params.ShadowOffset;
        call.ShadowColor = params.ShadowColor;
        call.ClipRect = params.ClipRect;
        call.ClipCornerRadii = params.ClipCornerRadii;
        call.UVRect = params.UVRect;
        call.Rotation = params.Rotation;
        call.ColorEnd = params.ColorEnd;
        call.GradientType = params.GradientType;
        s_Data->QuadDrawCalls.push_back(call);
    }

    void Renderer2D::DrawUIQuad(const glm::vec2& position, const glm::vec2& size, uint32_t textureID, const glm::vec4& tintColor, const UIQuadParams& params)
    {
        DrawUIQuad({ position.x, position.y, 0.0f }, size, textureID, tintColor, params);
    }

    void Renderer2D::DrawUIQuad(const glm::vec3& position, const glm::vec2& size, uint32_t textureID, const glm::vec4& tintColor, const UIQuadParams& params)
    {
        if (!s_Data) return;
        QuadDrawCall call;
        call.Position = position;
        call.Size = size;
        call.Color = tintColor;
        call.Texture = nullptr;
        call.TextureID = textureID;
        call.EffectType = params.EffectType;
        call.CornerRadii = params.CornerRadii;
        call.BorderWidth = params.BorderWidth;
        call.BorderColor = params.BorderColor;
        call.ShadowBlur = params.ShadowBlur;
        call.ShadowOffset = params.ShadowOffset;
        call.ShadowColor = params.ShadowColor;
        call.ClipRect = params.ClipRect;
        call.ClipCornerRadii = params.ClipCornerRadii;
        call.UVRect = params.UVRect;
        call.Rotation = params.Rotation;
        call.ColorEnd = params.ColorEnd;
        call.GradientType = params.GradientType;
        s_Data->QuadDrawCalls.push_back(call);
    }

    void Renderer2D::ResetStats()
    {
        if (!s_Data) return;
        memset(&s_Data->Stats, 0, sizeof(Statistics));
    }

    Renderer2D::Statistics Renderer2D::GetStats()
    {
        if (!s_Data) return {};
        return s_Data->Stats;
    }

}
