// For Cobalt's sound renderer, which fills its buffer up every 42 ms. When the
// app has to leave out what the background player has played already, that is
// how fast it gets there, and the picture has to wait for it.
#pragma once
#include <algorithm>

#include "starboard/shared/starboard/player/filter/audio_renderer_internal_pcm.h"

#define Schedule(job, ...) Schedule(job, std::min<int64_t>(10'000, 0 __VA_OPT__(+) __VA_ARGS__))
