#pragma once

#include <cstdint>

namespace Engivix {

class IGraphicsAPI {
public:
    virtual ~IGraphicsAPI() = default;

    virtual void ActiveTexture(uint32_t texture) = 0;
    virtual void AttachShader(uint32_t program, uint32_t shader) = 0;
    virtual void BindBuffer(uint32_t target, uint32_t buffer) = 0;
    virtual void BindBufferBase(uint32_t target, uint32_t index, uint32_t buffer) = 0;
    virtual void BindFramebuffer(uint32_t target, uint32_t framebuffer) = 0;
    virtual void BindTexture(uint32_t target, uint32_t texture) = 0;
    virtual void BindTextureUnit(uint32_t unit, uint32_t texture) = 0;
    virtual void BindVertexArray(uint32_t array) = 0;
    virtual void BlendFunc(uint32_t sfactor, uint32_t dfactor) = 0;
    virtual void BufferData(uint32_t target, intptr_t size, const void* data, uint32_t usage) = 0;
    virtual void BufferSubData(uint32_t target, intptr_t offset, intptr_t size, const void* data) = 0;
    virtual uint32_t CheckFramebufferStatus(uint32_t target) = 0;
    virtual void Clear(uint32_t mask) = 0;
    virtual void ClearColor(float red, float green, float blue, float alpha) = 0;
    virtual void ClearBufferiv(uint32_t buffer, int32_t drawbuffer, const int32_t* value) = 0;
    virtual void ClearBufferfv(uint32_t buffer, int32_t drawbuffer, const float* value) {}
    virtual void PushDebugGroup(uint32_t source, uint32_t id, int32_t length, const char* message) = 0;
    virtual void PopDebugGroup() = 0;
    virtual void ColorMaski(uint32_t index, uint8_t r, uint8_t g, uint8_t b, uint8_t a) = 0;
    virtual void CompileShader(uint32_t shader) = 0;
    virtual void CreateFramebuffers(int32_t n, uint32_t* framebuffers) = 0;
    virtual uint32_t CreateProgram() = 0;
    virtual uint32_t CreateShader(uint32_t type) = 0;
    virtual void CreateTextures(uint32_t target, int32_t n, uint32_t* textures) = 0;
    virtual void CullFace(uint32_t mode) = 0;
    virtual void PolygonMode(uint32_t face, uint32_t mode) = 0;
    virtual void LineWidth(float width) = 0;
    virtual void DeleteBuffers(int32_t n, const uint32_t* buffers) = 0;
    virtual void DeleteFramebuffers(int32_t n, const uint32_t* framebuffers) = 0;
    virtual void DeleteProgram(uint32_t program) = 0;
    virtual void DeleteShader(uint32_t shader) = 0;
    virtual void DeleteTextures(int32_t n, const uint32_t* textures) = 0;
    virtual void DeleteVertexArrays(int32_t n, const uint32_t* arrays) = 0;
    virtual void DepthFunc(uint32_t func) = 0;
    virtual void DepthMask(uint8_t flag) = 0;
    virtual void Disable(uint32_t cap) = 0;
    virtual void DrawBuffer(uint32_t buf) = 0;
    virtual void DrawBuffers(int32_t n, const uint32_t* bufs) = 0;
    virtual void DrawElements(uint32_t mode, int32_t count, uint32_t type, const void* indices) = 0;
    virtual void DrawElementsInstanced(uint32_t mode, int32_t count, uint32_t type, const void* indices, int32_t instanceCount) = 0;
    virtual void Enable(uint32_t cap) = 0;
    virtual void EnableVertexAttribArray(uint32_t index) = 0;
    virtual void FramebufferTexture2D(uint32_t target, uint32_t attachment, uint32_t textarget, uint32_t texture, int32_t level) = 0;
    virtual void GenBuffers(int32_t n, uint32_t* buffers) = 0;
    virtual void GenTextures(int32_t n, uint32_t* textures) = 0;
    virtual void GenVertexArrays(int32_t n, uint32_t* arrays) = 0;
    virtual void GenFramebuffers(int32_t n, uint32_t* framebuffers) = 0;
    virtual void GenRenderbuffers(int32_t n, uint32_t* renderbuffers) = 0;
    virtual void BindRenderbuffer(uint32_t target, uint32_t renderbuffer) = 0;
    virtual void RenderbufferStorage(uint32_t target, uint32_t internalformat, int32_t width, int32_t height) = 0;
    virtual void FramebufferRenderbuffer(uint32_t target, uint32_t attachment, uint32_t renderbuffertarget, uint32_t renderbuffer) = 0;
    virtual void DeleteRenderbuffers(int32_t n, const uint32_t* renderbuffers) = 0;
    virtual void GenQueries(int32_t n, uint32_t* ids) = 0;
    virtual void DeleteQueries(int32_t n, const uint32_t* ids) = 0;
    virtual void BeginQuery(uint32_t target, uint32_t id) = 0;
    virtual void EndQuery(uint32_t target) = 0;
    virtual void GetQueryObjectuiv(uint32_t id, uint32_t pname, uint32_t* params) = 0;
    virtual void GetProgramInfoLog(uint32_t program, int32_t bufSize, int32_t* length, char* infoLog) = 0;
    virtual void GetProgramiv(uint32_t program, uint32_t pname, int32_t* params) = 0;
    virtual void GetShaderInfoLog(uint32_t shader, int32_t bufSize, int32_t* length, char* infoLog) = 0;
    virtual void GetShaderiv(uint32_t shader, uint32_t pname, int32_t* params) = 0;
    virtual int32_t GetUniformLocation(uint32_t program, const char* name) = 0;
    virtual uint32_t GetUniformBlockIndex(uint32_t program, const char* name) = 0;
    virtual void UniformBlockBinding(uint32_t program, uint32_t blockIndex, uint32_t blockBinding) = 0;
    virtual void LinkProgram(uint32_t program) = 0;
    virtual void ProgramParameteri(uint32_t program, uint32_t pname, int32_t value) = 0;
    virtual void GetProgramBinary(uint32_t program, int32_t bufSize, int32_t* length, uint32_t* binaryFormat, void* binary) = 0;
    virtual void ProgramBinary(uint32_t program, uint32_t binaryFormat, const void* binary, int32_t length) = 0;
    virtual void ReadBuffer(uint32_t src) = 0;
    virtual void ReadPixels(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t format, uint32_t type, void* pixels) = 0;
    virtual void* MapBuffer(uint32_t target, uint32_t access) { return nullptr; }
    virtual void* MapBufferRange(uint32_t target, intptr_t offset, intptr_t length, uint32_t access) { return nullptr; }
    virtual uint8_t UnmapBuffer(uint32_t target) { return 1; }
    virtual void ShaderSource(uint32_t shader, int32_t count, const char* const* string, const int32_t* length) = 0;
    virtual void StencilFunc(uint32_t func, int32_t ref, uint32_t mask) = 0;
    virtual void StencilMask(uint32_t mask) = 0;
    virtual void StencilOp(uint32_t fail, uint32_t zfail, uint32_t zpass) = 0;
    virtual void TexImage2D(uint32_t target, int32_t level, int32_t internalformat, int32_t width, int32_t height, int32_t border, uint32_t format, uint32_t type, const void* pixels) = 0;
    virtual void TexImage2DMultisample(uint32_t target, int32_t samples, uint32_t internalformat, int32_t width, int32_t height, uint8_t fixedsamplelocations) = 0;
    virtual void TexImage3D(uint32_t target, int32_t level, int32_t internalformat, int32_t width, int32_t height, int32_t depth, int32_t border, uint32_t format, uint32_t type, const void* pixels) = 0;
    virtual void TexParameteri(uint32_t target, uint32_t pname, int32_t param) = 0;
    virtual void TexParameterfv(uint32_t target, uint32_t pname, const float* params) {}
    virtual void TexStorage2D(uint32_t target, int32_t levels, uint32_t internalformat, int32_t width, int32_t height) = 0;
    virtual void TextureParameteri(uint32_t texture, uint32_t pname, int32_t param) = 0;
    virtual void TextureStorage2D(uint32_t texture, int32_t levels, uint32_t internalformat, int32_t width, int32_t height) = 0;
    virtual void TextureSubImage2D(uint32_t texture, int32_t level, int32_t xoffset, int32_t yoffset, int32_t width, int32_t height, uint32_t format, uint32_t type, const void* pixels) = 0;
    virtual void Uniform1f(int32_t location, float v0) = 0;
    virtual void Uniform1i(int32_t location, int32_t v0) = 0;
    virtual void Uniform1iv(int32_t location, int32_t count, const int32_t* value) = 0;
    virtual void Uniform2f(int32_t location, float v0, float v1) = 0;
    virtual void Uniform3f(int32_t location, float v0, float v1, float v2) = 0;
    virtual void Uniform4f(int32_t location, float v0, float v1, float v2, float v3) = 0;
    virtual void UniformMatrix4fv(int32_t location, int32_t count, uint8_t transpose, const float* value) = 0;
    virtual void UseProgram(uint32_t program) = 0;
    virtual void VertexAttribPointer(uint32_t index, int32_t size, uint32_t type, uint8_t normalized, int32_t stride, const void* pointer) = 0;
    virtual void VertexAttribIPointer(uint32_t index, int32_t size, uint32_t type, int32_t stride, const void* pointer) = 0;
    virtual void VertexAttribDivisor(uint32_t index, uint32_t divisor) = 0;
    virtual void Viewport(int32_t x, int32_t y, int32_t width, int32_t height) = 0;
    virtual void Scissor(int32_t x, int32_t y, int32_t width, int32_t height) {}
    virtual void PolygonOffset(float factor, float units) {}
    virtual void Flush() = 0;
    virtual void GenerateMipmap(uint32_t target) = 0;
    virtual void GenerateTextureMipmap(uint32_t texture) { GenerateMipmap(0x0DE1 /* GL_TEXTURE_2D */); }
    virtual void GetIntegerv(uint32_t pname, int32_t* data) = 0;
    virtual void DrawArrays(uint32_t mode, int32_t first, int32_t count) = 0;
    virtual void DrawArraysInstanced(uint32_t mode, int32_t first, int32_t count, int32_t instanceCount) = 0;
    virtual void BlitFramebuffer(int32_t srcX0, int32_t srcY0, int32_t srcX1, int32_t srcY1, int32_t dstX0, int32_t dstY0, int32_t dstX1, int32_t dstY1, uint32_t mask, uint32_t filter) {}

    // Bindless Textures (GL_RESIDENT_TEXTURE / GL_ARB_bindless_texture)
    virtual uint64_t GetTextureHandle(uint32_t texture) = 0;
    virtual void MakeTextureHandleResident(uint64_t handle) = 0;
    virtual void MakeTextureHandleNonResident(uint64_t handle) = 0;
};

} // namespace Engivix
