#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/IGraphicsAPI.h"

// Standard OpenGL types and aliases (RHI abstraction)
using GLenum = uint32_t;
using GLuint = uint32_t;
using GLint = int32_t;
using GLsizei = int32_t;
using GLsizeiptr = intptr_t;
using GLintptr = intptr_t;
using GLbitfield = uint32_t;
using GLfloat = float;
using GLchar = char;
using GLboolean = uint8_t;
using GLubyte = uint8_t;
using GLint64 = int64_t;
using GLuint64 = uint64_t;
using GLsync = void*;

// Standard OpenGL Constants
#ifndef GL_FALSE
#define GL_FALSE 0
#endif
#ifndef GL_TRUE
#define GL_TRUE 1
#endif
#ifndef GL_NONE
#define GL_NONE 0
#endif
#ifndef GL_ZERO
#define GL_ZERO 0
#endif
#ifndef GL_ONE
#define GL_ONE 1
#endif

#ifndef GL_BYTE
#define GL_BYTE 0x1400
#define GL_UNSIGNED_BYTE 0x1401
#define GL_SHORT 0x1402
#define GL_UNSIGNED_SHORT 0x1403
#define GL_INT 0x1404
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#endif

#ifndef GL_POINTS
#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_LINE_LOOP 0x0002
#define GL_LINE_STRIP 0x0003
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_TRIANGLE_FAN 0x0006
#endif

#ifndef GL_NEVER
#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207
#endif

#ifndef GL_SRC_COLOR
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_CONSTANT_COLOR 0x8001
#define GL_ONE_MINUS_CONSTANT_COLOR 0x8002
#define GL_CONSTANT_ALPHA 0x8003
#define GL_ONE_MINUS_CONSTANT_ALPHA 0x8004
#endif

#ifndef GL_FRONT
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_FRONT_AND_BACK 0x0408
#endif

#ifndef GL_POINT
#define GL_POINT 0x1B00
#define GL_LINE 0x1B01
#define GL_FILL 0x1B02
#endif

#ifndef GL_COLOR_BUFFER_BIT
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_STENCIL_BUFFER_BIT 0x00000400
#endif

#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_PIXEL_PACK_BUFFER 0x88EB
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_SHADER_STORAGE_BUFFER 0x90D2
#define GL_STREAM_DRAW 0x88E0
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#endif

#ifndef GL_TEXTURE_2D
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_3D 0x806F
#define GL_TEXTURE_CUBE_MAP 0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X 0x8515
#define GL_TEXTURE_2D_MULTISAMPLE 0x9100
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_TEXTURE_WRAP_R 0x8072
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_CLAMP_TO_BORDER 0x812D
#define GL_MIRRORED_REPEAT 0x8370
#define GL_TEXTURE_BORDER_COLOR 0x1004
#endif

#ifndef GL_RGB
#define GL_RED 0x1903
#define GL_GREEN 0x1904
#define GL_BLUE 0x1905
#define GL_ALPHA 0x1906
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_RED_INTEGER 0x8D94
#define GL_RGB8 0x8051
#define GL_RGBA8 0x8058
#define GL_RGBA16F 0x881A
#define GL_RGB16F 0x881B
#define GL_RG16F 0x822F
#define GL_R16F 0x822D
#define GL_R32I 0x8235
#define GL_R32UI 0x8236
#define GL_DEPTH_COMPONENT 0x1902
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_DEPTH_COMPONENT32F 0x8CAC
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_COMPRESSED_RGB 0x84ED
#define GL_COMPRESSED_RGBA 0x84EE
#endif

#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_COLOR_ATTACHMENT1 0x8CE1
#define GL_COLOR_ATTACHMENT2 0x8CE2
#define GL_COLOR_ATTACHMENT3 0x8CE3
#define GL_COLOR_ATTACHMENT4 0x8CE4
#define GL_COLOR_ATTACHMENT5 0x8CE5
#define GL_COLOR_ATTACHMENT6 0x8CE6
#define GL_COLOR_ATTACHMENT7 0x8CE7
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif

#ifndef GL_BLEND
#define GL_BLEND 0x0BE2
#define GL_DEPTH_TEST 0x0B71
#define GL_CULL_FACE 0x0B44
#define GL_SCISSOR_TEST 0x0C11
#define GL_POLYGON_OFFSET_FILL 0x8037
#define GL_LINE_SMOOTH 0x0B20
#define GL_VIEWPORT 0x0BA2
#define GL_SCISSOR_BOX 0x0C10
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_COLOR 0x1800
#define GL_DEPTH 0x1801
#define GL_STENCIL 0x1802
#endif

#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_GEOMETRY_SHADER 0x8DD9
#define GL_COMPUTE_SHADER 0x91B9
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#define GL_PROGRAM_BINARY_LENGTH 0x8741
#define GL_PROGRAM_BINARY_RETRIEVABLE_HINT 0x8257
#endif

#ifndef GL_TIME_ELAPSED
#define GL_TIME_ELAPSED 0x88BF
#define GL_QUERY_RESULT 0x8866
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#define GL_ANY_SAMPLES_PASSED 0x8C2F
#endif

#ifndef GL_DEBUG_SOURCE_APPLICATION
#define GL_DEBUG_SOURCE_APPLICATION 0x824A
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#endif

#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_TEXTURE2 0x84C2
#define GL_TEXTURE3 0x84C3
#define GL_TEXTURE4 0x84C4
#define GL_TEXTURE5 0x84C5
#define GL_TEXTURE6 0x84C6
#define GL_TEXTURE7 0x84C7
#define GL_TEXTURE8 0x84C8
#define GL_TEXTURE9 0x84C9
#define GL_TEXTURE12 0x84CC
#define GL_TEXTURE24 0x84D8
#endif

#ifndef GL_SYNC_GPU_COMMANDS_COMPLETE
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#define GL_ALREADY_SIGNALED 0x911A
#define GL_CONDITION_SATISFIED 0x911C
#define GL_RESIDENT_TEXTURE 0x8878
#define GL_STREAM_READ 0x88E1
#define GL_MAP_READ_BIT 0x0001
#define GL_READ_ONLY 0x88B8
#define GL_TIMEOUT_IGNORED 0xFFFFFFFFFFFFFFFFull
#endif

namespace Engivix {

// Backward-compatible static forwarding layer.
// All existing call sites (Renderer, Renderer2D, Renderer3D, Texture, etc.)
// continue to call GraphicsAPI::Xxx(...) unchanged — dispatch is virtual through IGraphicsAPI.
class ENGIVIX_API GraphicsAPI {
public:
    // API-Agnostic RHI Format Constants
    static constexpr uint32_t RGBA = 0x1908;
    static constexpr uint32_t RGB = 0x1907;
    static constexpr uint32_t CompressedRGBA = 0x84EE;
    static constexpr uint32_t CompressedRGB = 0x84ED;
    static constexpr uint32_t Texture2D = 0x0DE1;
    static constexpr uint32_t TextureMinFilter = 0x2801;
    static constexpr uint32_t TextureMagFilter = 0x2800;
    static constexpr uint32_t TextureWrapS = 0x2802;
    static constexpr uint32_t TextureWrapT = 0x2803;
    static constexpr uint32_t Linear = 0x2601;
    static constexpr uint32_t Nearest = 0x2600;
    static constexpr uint32_t LinearMipmapLinear = 0x2703;
    static constexpr uint32_t LinearMipmapNearest = 0x2701;
    static constexpr uint32_t NearestMipmapLinear = 0x2702;
    static constexpr uint32_t NearestMipmapNearest = 0x2700;
    static constexpr uint32_t Repeat = 0x2901;
    static constexpr uint32_t UnsignedByte = 0x1401;

    static constexpr uint32_t ReadFramebuffer = 0x8CA8; // GL_READ_FRAMEBUFFER
    static constexpr uint32_t DrawFramebuffer = 0x8CA9; // GL_DRAW_FRAMEBUFFER
    static constexpr uint32_t FramebufferTarget = 0x8D40; // GL_FRAMEBUFFER
    static constexpr uint32_t DepthBufferBit = 0x00000100; // GL_DEPTH_BUFFER_BIT
    static constexpr uint32_t ColorBufferBit = 0x00004000; // GL_COLOR_BUFFER_BIT
    static constexpr uint32_t ColorAttachment1 = 0x8CE1; // GL_COLOR_ATTACHMENT1
    static constexpr uint32_t ColorAttachment3 = 0x8CE3; // GL_COLOR_ATTACHMENT3
    static constexpr uint32_t NearestFilter = 0x2600; // GL_NEAREST
    static constexpr uint32_t ShaderStorageBuffer = 0x90D2; // GL_SHADER_STORAGE_BUFFER
    static constexpr uint32_t DynamicDraw = 0x88E8; // GL_DYNAMIC_DRAW

    static void SetImpl(IGraphicsAPI* api);
    static IGraphicsAPI* GetImpl();

    static void ActiveTexture(GLenum texture) { if (GetImpl()) GetImpl()->ActiveTexture(static_cast<uint32_t>(texture)); }
    static void AttachShader(GLuint program, GLuint shader) { if (GetImpl()) GetImpl()->AttachShader(program, shader); }
    static void BindBuffer(GLenum target, GLuint buffer) { if (GetImpl()) GetImpl()->BindBuffer(target, buffer); }
    static void BindBufferBase(GLenum target, GLuint index, GLuint buffer) { if (GetImpl()) GetImpl()->BindBufferBase(target, index, buffer); }
    static void BindFramebuffer(GLenum target, GLuint framebuffer) { if (GetImpl()) GetImpl()->BindFramebuffer(target, framebuffer); }
    static void BindTexture(GLenum target, GLuint texture) { if (GetImpl()) GetImpl()->BindTexture(target, texture); }
    static void BindTextureUnit(GLuint unit, GLuint texture) { if (GetImpl()) GetImpl()->BindTextureUnit(unit, texture); }
    static void BindVertexArray(GLuint array) { if (GetImpl()) GetImpl()->BindVertexArray(array); }
    static void BlendFunc(GLenum sfactor, GLenum dfactor) { if (GetImpl()) GetImpl()->BlendFunc(sfactor, dfactor); }
    static void BufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) { if (GetImpl()) GetImpl()->BufferData(target, size, data, usage); }
    static void BufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) { if (GetImpl()) GetImpl()->BufferSubData(target, offset, size, data); }
    static GLenum CheckFramebufferStatus(GLenum target) { if (!GetImpl()) return 0; return static_cast<GLenum>(GetImpl()->CheckFramebufferStatus(target)); }
    static void Clear(GLbitfield mask) { if (GetImpl()) GetImpl()->Clear(mask); }
    static void ClearColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha) { if (GetImpl()) GetImpl()->ClearColor(red, green, blue, alpha); }
    static void ClearBufferiv(GLenum buffer, GLint drawbuffer, const GLint* value) { if (GetImpl()) GetImpl()->ClearBufferiv(buffer, drawbuffer, value); }
    static void ClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat* value) { if (GetImpl()) GetImpl()->ClearBufferfv(buffer, drawbuffer, value); }
    static void PushDebugGroup(GLenum source, GLuint id, GLsizei length, const GLchar* message) { if (GetImpl()) GetImpl()->PushDebugGroup(source, id, length, message); }
    static void PopDebugGroup() { if (GetImpl()) GetImpl()->PopDebugGroup(); }
    static void ColorMaski(GLuint index, GLboolean r, GLboolean g, GLboolean b, GLboolean a) { if (GetImpl()) GetImpl()->ColorMaski(index, r, g, b, a); }
    static void CompileShader(GLuint shader) { if (GetImpl()) GetImpl()->CompileShader(shader); }
    static void CreateFramebuffers(GLsizei n, GLuint* framebuffers) { if (GetImpl()) GetImpl()->CreateFramebuffers(n, framebuffers); }
    static GLuint CreateProgram() { if (!GetImpl()) return 0; return GetImpl()->CreateProgram(); }
    static GLuint CreateShader(GLenum type) { if (!GetImpl()) return 0; return GetImpl()->CreateShader(type); }
    static void CreateTextures(GLenum target, GLsizei n, GLuint* textures) { if (GetImpl()) GetImpl()->CreateTextures(target, n, textures); }
    static void CullFace(GLenum mode) { if (GetImpl()) GetImpl()->CullFace(mode); }
    static void PolygonMode(GLenum face, GLenum mode) { if (GetImpl()) GetImpl()->PolygonMode(face, mode); }
    static void LineWidth(GLfloat width) { if (GetImpl()) GetImpl()->LineWidth(width); }
    static void DeleteBuffers(GLsizei n, const GLuint* buffers) { if (GetImpl()) GetImpl()->DeleteBuffers(n, buffers); }
    static void DeleteFramebuffers(GLsizei n, const GLuint* framebuffers) { if (GetImpl()) GetImpl()->DeleteFramebuffers(n, framebuffers); }
    static void DeleteProgram(GLuint program) { if (GetImpl()) GetImpl()->DeleteProgram(program); }
    static void DeleteShader(GLuint shader) { if (GetImpl()) GetImpl()->DeleteShader(shader); }
    static void DeleteTextures(GLsizei n, const GLuint* textures) { if (GetImpl()) GetImpl()->DeleteTextures(n, textures); }
    static void DeleteVertexArrays(GLsizei n, const GLuint* arrays) { if (GetImpl()) GetImpl()->DeleteVertexArrays(n, arrays); }
    static void DepthFunc(GLenum func) { if (GetImpl()) GetImpl()->DepthFunc(func); }
    static void DepthMask(GLboolean flag) { if (GetImpl()) GetImpl()->DepthMask(static_cast<uint8_t>(flag)); }
    static void Disable(GLenum cap) { if (GetImpl()) GetImpl()->Disable(cap); }
    static void DrawBuffer(GLenum buf) { if (GetImpl()) GetImpl()->DrawBuffer(buf); }
    static void DrawBuffers(GLsizei n, const GLenum* bufs) { if (GetImpl()) GetImpl()->DrawBuffers(n, bufs); }
    static void DrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices) { if (GetImpl()) GetImpl()->DrawElements(mode, count, type, indices); }
    static void DrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void* indices, GLsizei instanceCount) { if (GetImpl()) GetImpl()->DrawElementsInstanced(mode, count, type, indices, instanceCount); }
    static void Enable(GLenum cap) { if (GetImpl()) GetImpl()->Enable(cap); }
    static void EnableVertexAttribArray(GLuint index) { if (GetImpl()) GetImpl()->EnableVertexAttribArray(index); }
    static void FramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) { if (GetImpl()) GetImpl()->FramebufferTexture2D(target, attachment, textarget, texture, level); }
    static void GenBuffers(GLsizei n, GLuint* buffers) { if (GetImpl()) GetImpl()->GenBuffers(n, buffers); }
    static void GenTextures(GLsizei n, GLuint* textures) { if (GetImpl()) GetImpl()->GenTextures(n, textures); }
    static void GenVertexArrays(GLsizei n, GLuint* arrays) { if (GetImpl()) GetImpl()->GenVertexArrays(n, arrays); }
    static void GenFramebuffers(GLsizei n, GLuint* framebuffers) { if (GetImpl()) GetImpl()->GenFramebuffers(n, framebuffers); }
    static void GenRenderbuffers(GLsizei n, GLuint* renderbuffers) { if (GetImpl()) GetImpl()->GenRenderbuffers(n, renderbuffers); }
    static void BindRenderbuffer(GLenum target, GLuint renderbuffer) { if (GetImpl()) GetImpl()->BindRenderbuffer(target, renderbuffer); }
    static void RenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height) { if (GetImpl()) GetImpl()->RenderbufferStorage(target, internalformat, width, height); }
    static void FramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer) { if (GetImpl()) GetImpl()->FramebufferRenderbuffer(target, attachment, renderbuffertarget, renderbuffer); }
    static void DeleteRenderbuffers(GLsizei n, const GLuint* renderbuffers) { if (GetImpl()) GetImpl()->DeleteRenderbuffers(n, renderbuffers); }
    static void GenQueries(GLsizei n, GLuint* ids) { if (GetImpl()) GetImpl()->GenQueries(n, ids); }
    static void DeleteQueries(GLsizei n, const GLuint* ids) { if (GetImpl()) GetImpl()->DeleteQueries(n, ids); }
    static void BeginQuery(GLenum target, GLuint id) { if (GetImpl()) GetImpl()->BeginQuery(target, id); }
    static void EndQuery(GLenum target) { if (GetImpl()) GetImpl()->EndQuery(target); }
    static void GetQueryObjectuiv(GLuint id, GLenum pname, GLuint* params) { if (GetImpl()) GetImpl()->GetQueryObjectuiv(id, pname, params); }
    static void GetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog) { if (GetImpl()) GetImpl()->GetProgramInfoLog(program, bufSize, length, infoLog); }
    static void GetProgramiv(GLuint program, GLenum pname, GLint* params) { if (GetImpl()) GetImpl()->GetProgramiv(program, pname, params); }
    static void GetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog) { if (GetImpl()) GetImpl()->GetShaderInfoLog(shader, bufSize, length, infoLog); }
    static void GetShaderiv(GLuint shader, GLenum pname, GLint* params) { if (GetImpl()) GetImpl()->GetShaderiv(shader, pname, params); }
    static GLint GetUniformLocation(GLuint program, const GLchar* name) { if (!GetImpl()) return -1; return GetImpl()->GetUniformLocation(program, name); }
    static GLuint GetUniformBlockIndex(GLuint program, const GLchar* name) { if (!GetImpl()) return 0; return GetImpl()->GetUniformBlockIndex(program, name); }
    static void UniformBlockBinding(GLuint program, GLuint blockIndex, GLuint blockBinding) { if (GetImpl()) GetImpl()->UniformBlockBinding(program, blockIndex, blockBinding); }
    static void LinkProgram(GLuint program) { if (GetImpl()) GetImpl()->LinkProgram(program); }
    static void ProgramParameteri(GLuint program, GLenum pname, GLint value) { if (GetImpl()) GetImpl()->ProgramParameteri(program, pname, value); }
    static void GetProgramBinary(GLuint program, GLsizei bufSize, GLsizei* length, GLenum* binaryFormat, void* binary) { if (GetImpl()) GetImpl()->GetProgramBinary(program, bufSize, length, reinterpret_cast<uint32_t*>(binaryFormat), binary); }
    static void ProgramBinary(GLuint program, GLenum binaryFormat, const void* binary, GLsizei length) { if (GetImpl()) GetImpl()->ProgramBinary(program, binaryFormat, binary, length); }
    static void ReadBuffer(GLenum src) { if (GetImpl()) GetImpl()->ReadBuffer(src); }
    static void ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels) { if (GetImpl()) GetImpl()->ReadPixels(x, y, width, height, format, type, pixels); }
    static void* MapBuffer(GLenum target, GLenum access) { if (!GetImpl()) return nullptr; return GetImpl()->MapBuffer(target, access); }
    static void* MapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) { if (!GetImpl()) return nullptr; return GetImpl()->MapBufferRange(target, offset, length, access); }
    static GLboolean UnmapBuffer(GLenum target) { if (!GetImpl()) return GL_FALSE; return GetImpl()->UnmapBuffer(target); }
    static void ShaderSource(GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length) { if (GetImpl()) GetImpl()->ShaderSource(shader, count, string, length); }
    static void StencilFunc(GLenum func, GLint ref, GLuint mask) { if (GetImpl()) GetImpl()->StencilFunc(func, ref, mask); }
    static void StencilMask(GLuint mask) { if (GetImpl()) GetImpl()->StencilMask(mask); }
    static void StencilOp(GLenum fail, GLenum zfail, GLenum zpass) { if (GetImpl()) GetImpl()->StencilOp(fail, zfail, zpass); }
    static void TexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels) { if (GetImpl()) GetImpl()->TexImage2D(target, level, internalformat, width, height, border, format, type, pixels); }
    static void TexImage2DMultisample(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height, GLboolean fixedsamplelocations) { if (GetImpl()) GetImpl()->TexImage2DMultisample(target, samples, internalformat, width, height, static_cast<uint8_t>(fixedsamplelocations)); }
    static void TexImage3D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void* pixels) { if (GetImpl()) GetImpl()->TexImage3D(target, level, internalformat, width, height, depth, border, format, type, pixels); }
    static void TexParameteri(GLenum target, GLenum pname, GLint param) { if (GetImpl()) GetImpl()->TexParameteri(target, pname, param); }
    static void TexParameterfv(GLenum target, GLenum pname, const GLfloat* params) { if (GetImpl()) GetImpl()->TexParameterfv(target, pname, params); }
    static void TexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) { if (GetImpl()) GetImpl()->TexStorage2D(target, levels, internalformat, width, height); }
    static void TextureParameteri(GLuint texture, GLenum pname, GLint param) { if (GetImpl()) GetImpl()->TextureParameteri(texture, pname, param); }
    static void TextureStorage2D(GLuint texture, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) { if (GetImpl()) GetImpl()->TextureStorage2D(texture, levels, internalformat, width, height); }
    static void TextureSubImage2D(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void* pixels) { if (GetImpl()) GetImpl()->TextureSubImage2D(texture, level, xoffset, yoffset, width, height, format, type, pixels); }
    static void Uniform1f(GLint location, GLfloat v0) { if (GetImpl()) GetImpl()->Uniform1f(location, v0); }
    static void Uniform1i(GLint location, GLint v0) { if (GetImpl()) GetImpl()->Uniform1i(location, v0); }
    static void Uniform1iv(GLint location, GLsizei count, const GLint* value) { if (GetImpl()) GetImpl()->Uniform1iv(location, count, value); }
    static void Uniform2f(GLint location, GLfloat v0, GLfloat v1) { if (GetImpl()) GetImpl()->Uniform2f(location, v0, v1); }
    static void Uniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) { if (GetImpl()) GetImpl()->Uniform3f(location, v0, v1, v2); }
    static void Uniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) { if (GetImpl()) GetImpl()->Uniform4f(location, v0, v1, v2, v3); }
    static void UniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) { if (GetImpl()) GetImpl()->UniformMatrix4fv(location, count, static_cast<uint8_t>(transpose), value); }
    static void UseProgram(GLuint program) { if (GetImpl()) GetImpl()->UseProgram(program); }
    static void VertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer) { if (GetImpl()) GetImpl()->VertexAttribPointer(index, size, type, static_cast<uint8_t>(normalized), stride, pointer); }
    static void VertexAttribIPointer(GLuint index, GLint size, GLenum type, GLsizei stride, const void* pointer) { if (GetImpl()) GetImpl()->VertexAttribIPointer(index, size, type, stride, pointer); }
    static void VertexAttribDivisor(GLuint index, GLuint divisor) { if (GetImpl()) GetImpl()->VertexAttribDivisor(index, divisor); }
    static void Viewport(GLint x, GLint y, GLsizei width, GLsizei height) { if (GetImpl()) GetImpl()->Viewport(x, y, width, height); }
    static void Scissor(GLint x, GLint y, GLsizei width, GLsizei height) { if (GetImpl()) GetImpl()->Scissor(x, y, width, height); }
    static void PolygonOffset(GLfloat factor, GLfloat units) { if (GetImpl()) GetImpl()->PolygonOffset(factor, units); }
    static void Flush() { if (GetImpl()) GetImpl()->Flush(); }
    static void GenerateMipmap(GLenum target) { if (GetImpl()) GetImpl()->GenerateMipmap(target); }
    static void GenerateTextureMipmap(GLuint texture) { if (GetImpl()) GetImpl()->GenerateTextureMipmap(texture); }
    static void GetIntegerv(GLenum pname, GLint* data) { if (GetImpl()) GetImpl()->GetIntegerv(pname, data); }
    static void DrawArrays(GLenum mode, GLint first, GLsizei count) { if (GetImpl()) GetImpl()->DrawArrays(mode, first, count); }
    static void DrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instanceCount) { if (GetImpl()) GetImpl()->DrawArraysInstanced(mode, first, count, instanceCount); }
    static void BlitFramebuffer(int32_t srcX0, int32_t srcY0, int32_t srcX1, int32_t srcY1, int32_t dstX0, int32_t dstY0, int32_t dstX1, int32_t dstY1, uint32_t mask, uint32_t filter) {
        if (GetImpl()) GetImpl()->BlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
    }

    // Bindless Textures (GL_RESIDENT_TEXTURE / GL_ARB_bindless_texture)
    static uint64_t GetTextureHandle(GLuint texture) { if (!GetImpl()) return 0; return GetImpl()->GetTextureHandle(texture); }
    static void MakeTextureHandleResident(uint64_t handle) { if (GetImpl()) GetImpl()->MakeTextureHandleResident(handle); }
    static void MakeTextureHandleNonResident(uint64_t handle) { if (GetImpl()) GetImpl()->MakeTextureHandleNonResident(handle); }

private:
    static IGraphicsAPI* s_Impl;
};

} // namespace Engivix

// Global C-style compatibility wrappers mapping to Engivix::GraphicsAPI
inline void _Internal_glGetIntegerv(GLenum pname, GLint* data) { ::Engivix::GraphicsAPI::GetIntegerv(pname, data); }
inline void (*glGetIntegerv)(GLenum, GLint*) = _Internal_glGetIntegerv;

inline const GLubyte* _Internal_glGetString(GLenum name) {
    if (name == GL_VENDOR) return (const GLubyte*)"Engivix";
    if (name == GL_RENDERER) return (const GLubyte*)"Direct3D 12 / Vulkan (NVRHI)";
    if (name == GL_VERSION) return (const GLubyte*)"4.6.0";
    return (const GLubyte*)"";
}
inline const GLubyte* (*glGetString)(GLenum) = _Internal_glGetString;

inline void _Internal_glGenerateMipmap(GLenum target) { ::Engivix::GraphicsAPI::GenerateMipmap(target); }
inline void (*glGenerateMipmap)(GLenum) = _Internal_glGenerateMipmap;

inline void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { ::Engivix::GraphicsAPI::ColorMaski(0, r, g, b, a); }

inline void glDeleteSync(GLsync sync) { (void)sync; }
inline GLsync glFenceSync(GLenum condition, GLbitfield flags) { (void)condition; (void)flags; return (GLsync)1; }
inline GLenum glClientWaitSync(GLsync sync, GLbitfield flags, uint64_t timeout) { (void)sync; (void)flags; (void)timeout; return GL_ALREADY_SIGNALED; }

inline void glDrawArrays(GLenum mode, GLint first, GLsizei count) { ::Engivix::GraphicsAPI::DrawArrays(mode, first, count); }
inline void glBindFramebuffer(GLenum target, GLuint framebuffer) { ::Engivix::GraphicsAPI::BindFramebuffer(target, framebuffer); }
inline void glBindBuffer(GLenum target, GLuint buffer) { ::Engivix::GraphicsAPI::BindBuffer(target, buffer); }
inline void glDrawBuffer(GLenum buf) { ::Engivix::GraphicsAPI::DrawBuffer(buf); }
inline void glDrawBuffers(GLsizei n, const GLenum* bufs) { ::Engivix::GraphicsAPI::DrawBuffers(n, bufs); }
inline void glReadBuffer(GLenum src) { ::Engivix::GraphicsAPI::ReadBuffer(src); }
inline void glBlitFramebuffer(int32_t srcX0, int32_t srcY0, int32_t srcX1, int32_t srcY1, int32_t dstX0, int32_t dstY0, int32_t dstX1, int32_t dstY1, uint32_t mask, uint32_t filter) { ::Engivix::GraphicsAPI::BlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter); }
inline void glBindTexture(GLenum target, GLuint texture) { ::Engivix::GraphicsAPI::BindTexture(target, texture); }
inline void glActiveTexture(GLenum texture) { ::Engivix::GraphicsAPI::ActiveTexture(texture); }
inline void glUseProgram(GLuint program) { ::Engivix::GraphicsAPI::UseProgram(program); }
inline void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices) { ::Engivix::GraphicsAPI::DrawElements(mode, count, type, indices); }
inline void glClear(GLbitfield mask) { ::Engivix::GraphicsAPI::Clear(mask); }
inline void glClearColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a) { ::Engivix::GraphicsAPI::ClearColor(r, g, b, a); }
inline void glViewport(GLint x, GLint y, GLsizei w, GLsizei h) { ::Engivix::GraphicsAPI::Viewport(x, y, w, h); }
inline void glScissor(GLint x, GLint y, GLsizei w, GLsizei h) { ::Engivix::GraphicsAPI::Scissor(x, y, w, h); }
inline void glEnable(GLenum cap) { ::Engivix::GraphicsAPI::Enable(cap); }
inline void glDisable(GLenum cap) { ::Engivix::GraphicsAPI::Disable(cap); }
inline void glBindVertexArray(GLuint array) { ::Engivix::GraphicsAPI::BindVertexArray(array); }
inline void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* pixels) { ::Engivix::GraphicsAPI::TexImage2D(target, level, internalformat, width, height, border, format, type, pixels); }
inline void glTexParameteri(GLenum target, GLenum pname, GLint param) { ::Engivix::GraphicsAPI::TexParameteri(target, pname, param); }
inline void glTexParameterfv(GLenum target, GLenum pname, const GLfloat* params) { ::Engivix::GraphicsAPI::TexParameterfv(target, pname, params); }
inline void glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) { ::Engivix::GraphicsAPI::TexStorage2D(target, levels, internalformat, width, height); }
inline void glTextureParameteri(GLuint texture, GLenum pname, GLint param) { ::Engivix::GraphicsAPI::TextureParameteri(texture, pname, param); }
inline void glTextureStorage2D(GLuint texture, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) { ::Engivix::GraphicsAPI::TextureStorage2D(texture, levels, internalformat, width, height); }
inline void glTextureSubImage2D(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void* pixels) { ::Engivix::GraphicsAPI::TextureSubImage2D(texture, level, xoffset, yoffset, width, height, format, type, pixels); }
inline void glDeleteTextures(GLsizei n, const GLuint* textures) { ::Engivix::GraphicsAPI::DeleteTextures(n, textures); }
inline void glDeleteFramebuffers(GLsizei n, const GLuint* framebuffers) { ::Engivix::GraphicsAPI::DeleteFramebuffers(n, framebuffers); }
inline void glDeleteBuffers(GLsizei n, const GLuint* buffers) { ::Engivix::GraphicsAPI::DeleteBuffers(n, buffers); }
inline void glDeleteProgram(GLuint program) { ::Engivix::GraphicsAPI::DeleteProgram(program); }
inline void glDeleteShader(GLuint shader) { ::Engivix::GraphicsAPI::DeleteShader(shader); }
inline void glDeleteVertexArrays(GLsizei n, const GLuint* arrays) { ::Engivix::GraphicsAPI::DeleteVertexArrays(n, arrays); }
inline void glGenTextures(GLsizei n, GLuint* textures) { ::Engivix::GraphicsAPI::GenTextures(n, textures); }
inline void glGenFramebuffers(GLsizei n, GLuint* framebuffers) { ::Engivix::GraphicsAPI::GenFramebuffers(n, framebuffers); }
inline void glGenBuffers(GLsizei n, GLuint* buffers) { ::Engivix::GraphicsAPI::GenBuffers(n, buffers); }
inline void glGenVertexArrays(GLsizei n, GLuint* arrays) { ::Engivix::GraphicsAPI::GenVertexArrays(n, arrays); }
inline void glUniform1i(GLint location, GLint v0) { ::Engivix::GraphicsAPI::Uniform1i(location, v0); }
inline void glUniform1f(GLint location, GLfloat v0) { ::Engivix::GraphicsAPI::Uniform1f(location, v0); }
inline void glUniform2f(GLint location, GLfloat v0, GLfloat v1) { ::Engivix::GraphicsAPI::Uniform2f(location, v0, v1); }
inline void glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) { ::Engivix::GraphicsAPI::Uniform3f(location, v0, v1, v2); }
inline void glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) { ::Engivix::GraphicsAPI::Uniform4f(location, v0, v1, v2, v3); }
inline void glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat* value) { ::Engivix::GraphicsAPI::UniformMatrix4fv(location, count, transpose, value); }
inline GLint glGetUniformLocation(GLuint program, const GLchar* name) { return ::Engivix::GraphicsAPI::GetUniformLocation(program, name); }
inline void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels) { ::Engivix::GraphicsAPI::ReadPixels(x, y, width, height, format, type, pixels); }
inline GLenum glCheckFramebufferStatus(GLenum target) { return ::Engivix::GraphicsAPI::CheckFramebufferStatus(target); }
inline void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) { ::Engivix::GraphicsAPI::FramebufferTexture2D(target, attachment, textarget, texture, level); }
inline void glBufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) { ::Engivix::GraphicsAPI::BufferData(target, size, data, usage); }
inline void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void* data) { ::Engivix::GraphicsAPI::BufferSubData(target, offset, size, data); }
inline void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer) { ::Engivix::GraphicsAPI::VertexAttribPointer(index, size, type, normalized, stride, pointer); }
inline void glEnableVertexAttribArray(GLuint index) { ::Engivix::GraphicsAPI::EnableVertexAttribArray(index); }
