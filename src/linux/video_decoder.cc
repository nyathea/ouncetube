// The test bed's stand-in for the video hardware: VP9 with libvpx. Of H.264 it only checks the
// form, and gives grey pictures. It
// keeps the hardware's limits: few images, and no input while all are used.
#include <string.h>
#include <switch2/video/decoder.h>
#include <time.h>

#include <deque>
#include <vector>

#include "vpx/vp8dx.h"
#include "vpx/vpx_decoder.h"

struct FakeDecoder {
  struct Image { u32 width, height; s64 timestamp; bool last; std::vector<u8> pixels; };
  vpx_codec_ctx_t codec;
  u32 width, height, images;
  std::deque<Image> ready;
  bool held = false;
  bool h264 = false;
  bool blocks = false;  // The pictures are only for videoDecoderCopyFrame.
  int samples = 0;
};

void svcSleepThread(s64 ns) {
  const timespec t = {static_cast<time_t>(ns / 1000000000), static_cast<long>(ns % 1000000000)};
  nanosleep(&t, nullptr);
}

Result videoDecoderCreate(VideoDecoder* d, const VideoDecoderConfig* config) {
  d->fake = nullptr;
  if (!config->width || !config->height || config->image_count < 2 ||
      config->image_count > 8)
    return MAKERESULT(345, 11);
  FakeDecoder* fake = new FakeDecoder;
  if (config->codec == ViddecCodec_H264) {
    const u8* c = static_cast<const u8*>(config->codec_config);
    if (!c || config->codec_config_size < 10 || memcmp(c, "\0\0\0\1", 4) || (c[4] & 31) != 7) {
      delete fake;
      return MAKERESULT(345, 12);
    }
    fake->h264 = true;
  }
  vpx_codec_dec_cfg_t vpx = {4, config->width, config->height};
  if (!fake->h264 && vpx_codec_dec_init(&fake->codec, vpx_codec_vp9_dx(), &vpx, 0)) {
    delete fake;
    return MAKERESULT(345, 2);
  }
  fake->blocks = config->tiling == ViddecTilingMode_BlockLinear;
  fake->width = config->width;
  fake->height = config->height;
  fake->images = config->image_count;
  d->fake = fake;
  return 0;
}

Result videoDecoderSubmit(VideoDecoder* d, const void* sample, size_t size, s64 timestamp, bool last, u64) {
  FakeDecoder* fake = d->fake;
  if (fake->ready.size() + fake->held >= fake->images) return KERNELRESULT(TimedOut);
  if (fake->h264) {
    const u8* s = static_cast<const u8*>(sample);
    if (size < 6 || memcmp(s, "\0\0\0\1", 4)) return MAKERESULT(111, 3);
    int type = 0;
    for (size_t i = 0; i + 4 < size; ++i)
      if (!s[i] && !s[i + 1] && !s[i + 2] && s[i + 3] == 1 && ((s[i + 4] & 31) == 5 || (s[i + 4] & 31) == 1)) type = s[i + 4] & 31;
    if (!type || (!fake->samples && type != 5)) return MAKERESULT(111, 4);  // Starts at a key frame.
    ++fake->samples;
    const u32 stride = (fake->width + 1) & ~1u;
    fake->ready.push_back({fake->width, fake->height, timestamp, last,
                           std::vector<u8>(stride * (fake->height + (fake->height + 1) / 2), 128)});
    memset(fake->ready.back().pixels.data(), 40 + fake->samples % 180, stride * fake->height);
    return 0;
  }
  if (vpx_codec_decode(&fake->codec, static_cast<const u8*>(sample), size, nullptr, 0)) return MAKERESULT(111, 1);
  vpx_codec_iter_t iterator = nullptr;
  while (const vpx_image_t* image = vpx_codec_get_frame(&fake->codec, &iterator)) {
    if (image->fmt != VPX_IMG_FMT_I420 || image->d_w > fake->width || image->d_h > fake->height)
      return MAKERESULT(111, 2);
    FakeDecoder::Image out = {image->d_w, image->d_h, timestamp, false, {}};
    const u32 stride = (out.width + 1) & ~1u;
    out.pixels.resize(stride * (out.height + (out.height + 1) / 2));
    for (u32 y = 0; y < out.height; ++y)
      memcpy(&out.pixels[y * stride], image->planes[0] + y * image->stride[0], out.width);
    for (u32 y = 0; y < (out.height + 1) / 2; ++y)
      for (u32 x = 0; x < stride / 2; ++x)
        for (int c = 0; c < 2; ++c)
          out.pixels[(out.height + y) * stride + 2 * x + c] = image->planes[1 + c][y * image->stride[1 + c] + x];
    fake->ready.push_back(std::move(out));
  }
  if (last && !fake->ready.empty()) fake->ready.back().last = true;
  return 0;
}

Result videoDecoderGetFrame(VideoDecoder* d, VideoFrame* out, u64) {
  *out = {};
  FakeDecoder* fake = d->fake;
  if (fake->ready.empty() || fake->held) return KERNELRESULT(TimedOut);
  if (!fake->blocks && fake->width > 1920) {  // As the console.
    fake->ready.clear();
    return MAKERESULT(111, 2003);
  }
  const FakeDecoder::Image& image = fake->ready.front();
  const u32 stride = (image.width + 1) & ~1u;
  *out = {image.width, image.height, image.timestamp, image.last, ViddecTilingMode_PitchLinear,
          {image.pixels.data(), image.pixels.data() + stride * image.height}, {stride, stride}, 0};
  if (fake->blocks) {
    out->tiling = ViddecTilingMode_BlockLinear;
    out->planes[0] = out->planes[1] = nullptr;
    out->pitches[0] = out->pitches[1] = 0;
  }
  fake->held = true;
  return 0;
}

Result videoDecoderCopyFrame(VideoDecoder* d, const VideoFrame* frame, u8* out_y, size_t y_pitch, u8* out_uv, size_t uv_pitch) {
  const FakeDecoder::Image& image = d->fake->ready.front();
  const u32 stride = (image.width + 1) & ~1u;
  for (u32 y = 0; y < frame->height; ++y) memcpy(out_y + y * y_pitch, &image.pixels[y * stride], frame->width);
  for (u32 y = 0; y < frame->height / 2; ++y)
    memcpy(out_uv + y * uv_pitch, &image.pixels[(image.height + y) * stride], frame->width);
  return 0;
}

void videoDecoderReleaseFrame(VideoDecoder* d, VideoFrame* frame) {
  if (!frame->width) return;
  d->fake->ready.pop_front();
  d->fake->held = false;
  *frame = {};
}

void videoDecoderClose(VideoDecoder* d) {
  if (!d->fake) return;
  if (!d->fake->h264) vpx_codec_destroy(&d->fake->codec);
  delete d->fake;
  d->fake = nullptr;
}
