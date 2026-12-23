// Starboard's OpenGL ES table, with the calls timed that can hold up a frame.
#include "starboard/gles.h"

#include <GLES3/gl3.h>

#include <algorithm>

#include "frame_time.h"

extern "C" const SbGlesInterface* SystemGlesInterface();  // Cobalt's own table.

namespace {
size_t Bytes(GLsizei width, GLsizei height, GLenum format, GLenum type) {
  const size_t pixel = type != GL_UNSIGNED_BYTE ? 2 : format == GL_ALPHA || format == GL_LUMINANCE || format == GL_RED ? 1
                       : format == GL_LUMINANCE_ALPHA || format == GL_RG ? 2 : format == GL_RGB ? 3 : 4;
  return pixel * width * height;
}

void TexImage2D(GLenum target, GLint level, GLint internal, GLsizei width, GLsizei height, GLint border, GLenum format,
                GLenum type, const void* pixels) {
  FrameTimer timer(&g_frame_time.images);
  ++g_frame_time.image_count;
  if (pixels) g_frame_time.image_bytes += Bytes(width, height, format, type);
  glTexImage2D(target, level, internal, width, height, border, format, type, pixels);
}
void TexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,
                   GLenum type, const void* pixels) {
  FrameTimer timer(&g_frame_time.images);
  ++g_frame_time.image_count;
  g_frame_time.image_bytes += Bytes(width, height, format, type);
  glTexSubImage2D(target, level, x, y, width, height, format, type, pixels);
}
void CompileShader(GLuint shader) {
  FrameTimer timer(&g_frame_time.shaders);
  glCompileShader(shader);
}
void LinkProgram(GLuint program) {
  FrameTimer timer(&g_frame_time.shaders);
  ++g_frame_time.shader_count;
  glLinkProgram(program);
}
void GetProgramiv(GLuint program, GLenum name, GLint* value) {  // Waits for the link.
  FrameTimer timer(&g_frame_time.shaders);
  glGetProgramiv(program, name, value);
}
template <typename Draw>
void TimeDraw(const Draw& draw) {
  FrameTimer timer(&g_frame_time.draws);
  ++g_frame_time.draw_count;
  draw();
  g_frame_time.longest_draw = std::max(g_frame_time.longest_draw, timer.Elapsed());
}
void DrawArrays(GLenum mode, GLint first, GLsizei count) {
  TimeDraw([=] { glDrawArrays(mode, first, count); });
}
void DrawElements(GLenum mode, GLsizei count, GLenum type, const void* indices) {
  TimeDraw([=] { glDrawElements(mode, count, type, indices); });
}
void Finish() {
  FrameTimer timer(&g_frame_time.wait);
  glFinish();
}
void Flush() {
  FrameTimer timer(&g_frame_time.wait);
  glFlush();
}
void ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels) {
  FrameTimer timer(&g_frame_time.wait);
  glReadPixels(x, y, width, height, format, type, pixels);
}

void GenTextures(GLsizei count, GLuint* textures) {
  FrameTimer timer(&g_frame_time.other);
  glGenTextures(count, textures);
}
void DeleteTextures(GLsizei count, const GLuint* textures) {
  FrameTimer timer(&g_frame_time.other);
  glDeleteTextures(count, textures);
}
GLenum GetError() {
  FrameTimer timer(&g_frame_time.other);
  return glGetError();
}
GLenum CheckFramebufferStatus(GLenum target) {
  FrameTimer timer(&g_frame_time.other);
  return glCheckFramebufferStatus(target);
}
void BufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage) {
  FrameTimer timer(&g_frame_time.other);
  glBufferData(target, size, data, usage);
}

SbGlesInterface Timed() {
  SbGlesInterface table = *SystemGlesInterface();
  table.glTexImage2D = &TexImage2D;
  table.glTexSubImage2D = &TexSubImage2D;
  table.glCompileShader = &CompileShader;
  table.glLinkProgram = &LinkProgram;
  table.glGetProgramiv = &GetProgramiv;
  table.glDrawArrays = &DrawArrays;
  table.glDrawElements = &DrawElements;
  table.glFinish = &Finish;
  table.glFlush = &Flush;
  table.glReadPixels = &ReadPixels;
  table.glGenTextures = &GenTextures;
  table.glDeleteTextures = &DeleteTextures;
  table.glGetError = &GetError;
  table.glCheckFramebufferStatus = &CheckFramebufferStatus;
  table.glBufferData = &BufferData;
  return table;
}
}  // namespace

const SbGlesInterface* SbGetGlesInterface() {
  static const SbGlesInterface table = Timed();
  return &table;
}
