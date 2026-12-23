// The part of libounce's <switch2/video/decoder.h> that the port uses, for the
// test bed. src/linux/video_decoder.cc implements it with libvpx.
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64; typedef u32 Result;
#define R_SUCCEEDED(rc) ((rc) == 0)
#define R_FAILED(rc) ((rc) != 0)
#define MAKERESULT(module, description) (((module) & 0x1FF) | ((description) & 0x1FFF) << 9)
#define R_MODULE(rc) ((rc) & 0x1FF)
#define R_DESCRIPTION(rc) (((rc) >> 9) & 0x1FFF)
#define KernelError_TimedOut 117
#define KERNELRESULT(name) MAKERESULT(1, KernelError_##name)
void svcSleepThread(s64 ns);

typedef enum { ViddecCodec_H264 = 0, ViddecCodec_Vp9 = 1 } ViddecCodec;
typedef enum { ViddecTilingMode_PitchLinear = 1, ViddecTilingMode_BlockLinear = 2 } ViddecTilingMode;
typedef struct {
  ViddecCodec codec; u32 width, height, image_count, frame_rate; ViddecTilingMode tiling; u32 color_policy;
  u64 max_sample_size; const void* codec_config; size_t codec_config_size;
} VideoDecoderConfig;
typedef struct {
  u32 width, height; s64 timestamp_ns; bool end_of_stream; ViddecTilingMode tiling; const u8* planes[2];
  u32 pitches[2]; u32 slot;
} VideoFrame;
typedef struct { struct FakeDecoder* fake; } VideoDecoder;
Result videoDecoderCreate(VideoDecoder* d, const VideoDecoderConfig* config);
Result videoDecoderSubmit(VideoDecoder* d, const void* sample, size_t size, s64 timestamp_ns, bool last, u64 timeout_ns);
Result videoDecoderGetFrame(VideoDecoder* d, VideoFrame* out, u64 timeout_ns);
Result videoDecoderCopyFrame(VideoDecoder* d, const VideoFrame* frame, u8* out_y, size_t y_pitch, u8* out_uv, size_t uv_pitch);
void videoDecoderReleaseFrame(VideoDecoder* d, VideoFrame* frame);
void videoDecoderClose(VideoDecoder* d);
