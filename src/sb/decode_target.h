// Decoded pictures as textures that Cobalt draws.
#pragma once
#include <memory>

#include "starboard/common/ref_counted.h"
#include "starboard/decode_target.h"
#include "starboard/shared/starboard/player/filter/video_frame_internal.h"

// A decoded picture: rows of `stride` Y bytes, then rows of UV pairs.
class Nv12Frame : public starboard::shared::starboard::player::filter::VideoFrame {
 public:
  Nv12Frame(int64_t timestamp, int width, int height)
      : VideoFrame(timestamp), width(width), height(height), stride((width + 1) & ~1),
        pixels(new uint8_t[stride * (height + (height + 1) / 2)]) {}
  uint8_t* y() const { return pixels.get(); }
  uint8_t* uv() const { return pixels.get() + stride * height; }
  const int width, height, stride;
  const std::unique_ptr<uint8_t[]> pixels;
};

// `part` of 256 of `to`, the rest is `from`, or black. All have the same size.
void Nv12Mix(const Nv12Frame* from, const Nv12Frame& to, int part, Nv12Frame* mixed);

struct SbDecodeTargetPrivate {
  struct Data : public starboard::RefCountedThreadSafe<Data> {
    SbDecodeTargetInfo info = {};
    ~Data();  // With the GL context.
  };
  starboard::scoped_refptr<Data> data;
};

// Puts the picture into `target`, or into a new target if that is invalid.
SbDecodeTarget DecodeTargetUpdate(SbDecodeTargetGraphicsContextProvider* provider, const Nv12Frame& frame,
                                  SbDecodeTarget target);
SbDecodeTarget DecodeTargetCopy(SbDecodeTarget target);
