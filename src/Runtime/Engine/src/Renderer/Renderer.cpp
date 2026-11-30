#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include <glm/gtc/matrix_transform.hpp>
#include <memory>

namespace Engivix {

    struct RendererData
    {
        unsigned int VertexArray;
        unsigned int VertexBuffer;
        unsigned int IndexBuffer;
        std::unique_ptr<Shader> QuadShader;
    };

    static std::unique_ptr<RendererData> s_Data = nullptr;

    void Renderer::Init()
    {
        if (!GraphicsAPI::GetImpl()) return;

        s_Data = std::make_unique<RendererData>();

        GraphicsAPI::GenVertexArrays(1, &s_Data->VertexArray);
        GraphicsAPI::BindVertexArray(s_Data->VertexArray);

        float vertices[4 * 5] = {
            -0.5f, -0.5f, 0.0f, 0.0f, 0.0f,
             0.5f, -0.5f, 0.0f, 1.0f, 0.0f,
             0.5f,  0.5f, 0.0f, 1.0f, 1.0f,
            -0.5f,  0.5f, 0.0f, 0.0f, 1.0f
        };

        GraphicsAPI::GenBuffers(1, &s_Data->VertexBuffer);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->VertexBuffer);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), nullptr);

        GraphicsAPI::EnableVertexAttribArray(1);
        GraphicsAPI::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));

        unsigned int indices[6] = { 0, 1, 2, 2, 3, 0 };
        GraphicsAPI::GenBuffers(1, &s_Data->IndexBuffer);
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_Data->IndexBuffer);
        GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

        s_Data->QuadShader = std::make_unique<Shader>("assets/shaders/Quad.exsh");
    }

    void Renderer::Shutdown()
    {
        if (!s_Data) return;
        GraphicsAPI::DeleteVertexArrays(1, &s_Data->VertexArray);
        GraphicsAPI::DeleteBuffers(1, &s_Data->VertexBuffer);
        GraphicsAPI::DeleteBuffers(1, &s_Data->IndexBuffer);
        s_Data.reset();
    }

    void Renderer::ReloadShaders()
    {
        if (!s_Data) return;
        if (s_Data->QuadShader) s_Data->QuadShader->Reload();
    }

    void Renderer::BeginScene(const glm::mat4& viewProjection)
    {
        if (!s_Data || !s_Data->QuadShader) return;
        s_Data->QuadShader->Bind();
        s_Data->QuadShader->SetMat4("u_ViewProjection", viewProjection);
    }

    void Renderer::EndScene()
    {
    }

    void Renderer::SetViewport(int x, int y, int width, int height)
    {
        RenderCommand::SetViewport(x, y, width, height);
    }

    void Renderer::Clear(float r, float g, float b, float a)
    {
        RenderCommand::SetClearColor({ r, g, b, a });
        RenderCommand::Clear();
    }

    void Renderer::DrawQuad(float x, float y, float w, float h, float r, float g, float b, float a)
    {
        if (!s_Data || !s_Data->QuadShader) return;
        s_Data->QuadShader->Bind();
        glm::mat4 transform = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(w, h, 1.0f));
        s_Data->QuadShader->SetMat4("u_Transform", transform);
        s_Data->QuadShader->SetFloat4("u_Color", r, g, b, a);
        s_Data->QuadShader->SetInt("u_GradientType", -1);
        s_Data->QuadShader->SetFloat("u_UseTexture", 0.0f);

        GraphicsAPI::BindVertexArray(s_Data->VertexArray);
        GraphicsAPI::DrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    }

    void Renderer::DrawQuad(float x, float y, float w, float h, Ref<Texture2D> texture, float r, float g, float b, float a)
    {
        if (!s_Data || !s_Data->QuadShader) return;
        s_Data->QuadShader->Bind();
        glm::mat4 transform = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(w, h, 1.0f));
        s_Data->QuadShader->SetMat4("u_Transform", transform);
        s_Data->QuadShader->SetFloat4("u_Color", r, g, b, a);
        s_Data->QuadShader->SetInt("u_GradientType", -1);
        
        if (texture) {
            texture->Bind(0);
            s_Data->QuadShader->SetInt("u_Texture", 0);
            s_Data->QuadShader->SetFloat("u_UseTexture", 1.0f);
        } else {
            s_Data->QuadShader->SetFloat("u_UseTexture", 0.0f);
        }

        GraphicsAPI::BindVertexArray(s_Data->VertexArray);
        GraphicsAPI::DrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    }

    void Renderer::DrawGradientQuad(float x, float y, float w, float h, const glm::vec4& colorStart, const glm::vec4& colorEnd, int gradientType)
    {
        if (!s_Data || !s_Data->QuadShader) return;
        s_Data->QuadShader->Bind();
        glm::mat4 transform = glm::translate(glm::mat4(1.0f), glm::vec3(x, y, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(w, h, 1.0f));
        s_Data->QuadShader->SetMat4("u_Transform", transform);
        s_Data->QuadShader->SetFloat4("u_Color", colorStart.r, colorStart.g, colorStart.b, colorStart.a);
        s_Data->QuadShader->SetFloat4("u_ColorEnd", colorEnd.r, colorEnd.g, colorEnd.b, colorEnd.a);
        s_Data->QuadShader->SetInt("u_GradientType", gradientType);
        s_Data->QuadShader->SetFloat("u_UseTexture", 0.0f);

        GraphicsAPI::BindVertexArray(s_Data->VertexArray);
        GraphicsAPI::DrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
    }
}
