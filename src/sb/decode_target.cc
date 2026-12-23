#include "decode_target.h"

#include <GLES2/gl2.h>
#include <string.h>

#include "frame_time.h"

SbDecodeTargetPrivate::Data::~Data() {
  const GLuint textures[] = {info.planes[0].texture, info.planes[1].texture};
  glDeleteTextures(2, textures);
}

namespace {
struct Update {
  const Nv12Frame* frame;
  SbDecodeTarget target;
};

void UpdateInContext(void* context) {
  FrameTimer timer(&g_frame_time.video);
  FrameTimeVideo();
  Update* update = static_cast<Update*>(context);
  const Nv12Frame& frame = *update->frame;
  if (!SbDecodeTargetIsValid(update->target)) {
    update->target = new SbDecodeTargetPrivate;
    update->target->data = new SbDecodeTargetPrivate::Data;
    SbDecodeTargetInfo& info = update->target->data->info;
    info.format = kSbDecodeTargetFormat2PlaneYUVNV12;
    info.is_opaque = true;
    GLuint textures[2];
    glGenTextures(2, textures);
    for (int i = 0; i < 2; ++i) info.planes[i].texture = textures[i];
  }
  SbDecodeTargetInfo& info = update->target->data->info;
  info.width = frame.width;
  info.height = frame.height;
  GLint alignment = 4, bound = 0;
  glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
  glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  for (int i = 0; i < 2; ++i) {
    SbDecodeTargetInfoPlane& plane = info.planes[i];
    // The first plane is one column wider than an odd picture; it is not shown.
    const int width = i ? frame.stride / 2 : frame.stride, height = i ? (frame.height + 1) / 2 : frame.height;
    const GLenum format = i ? GL_LUMINANCE_ALPHA : GL_ALPHA;
    const uint8_t* pixels = i ? frame.uv() : frame.y();
    glBindTexture(GL_TEXTURE_2D, plane.texture);
    if (plane.width == width && plane.height == height) {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, format, GL_UNSIGNED_BYTE, pixels);
      continue;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, format, GL_UNSIGNED_BYTE, pixels);
    plane.gl_texture_target = GL_TEXTURE_2D;
    plane.gl_texture_format = format;
    plane.width = width;
    plane.height = height;
    plane.content_region = {0, 0, static_cast<float>(i ? width : frame.width), static_cast<float>(height)};
  }
  glPixelStorei(GL_UNPACK_ALIGNMENT, alignment);
  glBindTexture(GL_TEXTURE_2D, bound);
}
}  // namespace

SbDecodeTarget DecodeTargetUpdate(SbDecodeTargetGraphicsContextProvider* provider, const Nv12Frame& frame,
                                  SbDecodeTarget target) {
  Update update = {&frame, target};
  SbDecodeTargetRunInGlesContext(provider, &UpdateInContext, &update);
  return update.target;
}

SbDecodeTarget DecodeTargetCopy(SbDecodeTarget target) {
  SbDecodeTarget copy = new SbDecodeTargetPrivate;
  copy->data = target->data;
  return copy;
}

void SbDecodeTargetRelease(SbDecodeTarget target) { delete target; }

bool SbDecodeTargetGetInfo(SbDecodeTarget target, SbDecodeTargetInfo* out) {
  if (!SbDecodeTargetIsValid(target) || !out) return false;
  memcpy(out, &target->data->info, sizeof(*out));
  return true;
}
