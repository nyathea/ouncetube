// Turns the state of a controller into Cobalt's key events.
#pragma once
#include <stdint.h>

enum InputButton : uint32_t {
  kInputUp = 1 << 0, kInputDown = 1 << 1, kInputLeft = 1 << 2, kInputRight = 1 << 3,
  kInputA = 1 << 4, kInputB = 1 << 5, kInputX = 1 << 6, kInputY = 1 << 7,
  kInputL = 1 << 8, kInputR = 1 << 9, kInputZL = 1 << 10, kInputZR = 1 << 11,
  kInputPlus = 1 << 12, kInputMinus = 1 << 13,
  kInputStickL = 1 << 14, kInputStickR = 1 << 15,  // Pressed in.
};
constexpr uint32_t kInputDirections = kInputUp | kInputDown | kInputLeft | kInputRight;

struct InputKeyEvent {
  int key;  // An SbKey.
  bool press;
};

class InputState {
 public:
  // Call it often, with the buttons held now and the time in microseconds.
  // Writes at most kMaxEvents events and returns how many.
  static constexpr int kMaxEvents = 32;
  int Update(uint32_t held, int64_t now, InputKeyEvent* out);

 private:
  uint32_t held_ = 0;
  uint32_t repeating_ = 0;  // The direction pressed last, while it is held.
  int64_t next_repeat_ = 0;
};

// One direction for a stick at x, y (-1 to 1, up and right positive), or 0.
// `previous` is the last result: a direction holds on until the stick is well
// back, so that a diagonal does not flicker.
uint32_t InputStickDirection(float x, float y, uint32_t previous);

// Finds taps: one finger that leaves about where it came. YouTube's page does
// not know swipes, so they do nothing.
struct InputFinger {
  uint32_t id, x, y;  // From the top left, in the units of the touch screen.
};
class InputTapState {
 public:
  // Returns if a tap has just ended, and then where, 0 to 1.
  bool Update(const InputFinger* fingers, int count, float* x, float* y);

 private:
  enum { kNone, kDown, kNoTap } state_ = kNone;
  InputFinger first_ = {};
  // The touch screen has 1280x720 units, however large the picture is. If it
  // should have 1920x1080, the first finger outside changes this.
  uint32_t width_ = 1280, height_ = 720;
};

// Sends the changes to Cobalt, if it has its window. From one thread.
void InputUpdate(uint32_t held);
// Touches the page for a moment. The place counts from the top left, 0 to 1.
void InputTap(float x, float y);
