#include "input.h"

#include <math.h>

#include "starboard/common/log.h"
#include "starboard/key.h"

namespace {
constexpr int64_t kRepeatDelay = 500'000, kRepeatInterval = 100'000;
constexpr float kStickPress = 0.6f, kStickRelease = 0.4f;

// By position, as Cobalt numbers them, except A and B, which go by name: A
// confirms and B goes back on this console.
const struct { uint32_t button; int key; } kKeys[] = {
    {kInputUp, kSbKeyGamepadDPadUp}, {kInputDown, kSbKeyGamepadDPadDown},
    {kInputLeft, kSbKeyGamepadDPadLeft}, {kInputRight, kSbKeyGamepadDPadRight},
    {kInputA, kSbKeyGamepad1}, {kInputB, kSbKeyGamepad2},
    {kInputY, kSbKeyGamepad3}, {kInputX, kSbKeyGamepad4},
    {kInputL, kSbKeyGamepadLeftBumper}, {kInputR, kSbKeyGamepadRightBumper},
    {kInputZL, kSbKeyGamepadLeftTrigger}, {kInputZR, kSbKeyGamepadRightTrigger},
    {kInputMinus, kSbKeyGamepad5},  // Plus closes the app: InputUpdate().
    // For TizenTube, the green and blue keys of a remote: its settings, and speed.
    {kInputStickL, kSbKeyGreen}, {kInputStickR, kSbKeyBlue},
};
}  // namespace

int InputState::Update(uint32_t held, int64_t now, InputKeyEvent* out) {
  int count = 0;
  const uint32_t pressed = held & ~held_, released = held_ & ~held;
  for (const auto& k : kKeys)
    if (released & k.button) out[count++] = {k.key, false};
  if (released & repeating_) repeating_ = 0;
  for (const auto& k : kKeys) {
    if (!(pressed & k.button)) continue;
    out[count++] = {k.key, true};
    if (k.button & kInputDirections) {
      repeating_ = k.button;
      next_repeat_ = now + kRepeatDelay;
    }
  }
  // Cobalt leaves repeats to the platform; a press of a held key is one.
  if (repeating_ && now >= next_repeat_) {
    for (const auto& k : kKeys)
      if (k.button == repeating_) out[count++] = {k.key, true};
    next_repeat_ = now + kRepeatInterval;
  }
  held_ = held;
  return count;
}

uint32_t InputStickDirection(float x, float y, uint32_t previous) {
  if ((previous == kInputRight && x > kStickRelease) || (previous == kInputLeft && x < -kStickRelease) ||
      (previous == kInputUp && y > kStickRelease) || (previous == kInputDown && y < -kStickRelease))
    return previous;
  if (fabsf(x) >= fabsf(y)) return x > kStickPress ? kInputRight : x < -kStickPress ? kInputLeft : 0;
  return y > kStickPress ? kInputUp : y < -kStickPress ? kInputDown : 0;
}

bool InputTapState::Update(const InputFinger* fingers, int count, float* x, float* y) {
  if (count <= 0) {
    const bool tap = state_ == kDown;
    state_ = kNone;
    *x = static_cast<float>(first_.x) / width_;
    *y = static_cast<float>(first_.y) / height_;
    return tap;
  }
  for (int i = 0; i < count; ++i) {
    if (width_ == 1920 || (fingers[i].x <= width_ && fingers[i].y <= height_)) continue;
    SB_LOG(INFO) << "The touch screen has 1920x1080 units: " << fingers[i].x << "," << fingers[i].y;
    width_ = 1920;
    height_ = 1080;
  }
  if (state_ == kNone) {
    state_ = kDown;
    first_ = fingers[0];
  }
  const int64_t dx = static_cast<int64_t>(fingers[0].x) - first_.x, dy = static_cast<int64_t>(fingers[0].y) - first_.y;
  const int64_t most = width_ / 40;
  if (count > 1 || fingers[0].id != first_.id || dx * dx + dy * dy > most * most) state_ = kNoTap;
  return false;
}
