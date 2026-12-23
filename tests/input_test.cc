#include <stdio.h>
#include <vector>
#include "input.h"
#include "starboard/key.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
  InputState s;
  InputKeyEvent e[InputState::kMaxEvents];
  CHECK(s.Update(0, 0, e) == 0);
  CHECK(s.Update(kInputA, 0, e) == 1 && e[0].key == kSbKeyGamepad1 && e[0].press);
  CHECK(s.Update(kInputA, 5'000'000, e) == 0);  // A does not repeat.
  { InputState t; CHECK(t.Update(kInputStickL | kInputStickR, 0, e) == 2 && e[0].key == kSbKeyGreen && e[1].key == kSbKeyBlue); }
  CHECK(s.Update(0, 5'000'000, e) == 1 && !e[0].press);
  CHECK(s.Update(kInputDown, 0, e) == 1 && e[0].key == kSbKeyGamepadDPadDown);
  CHECK(s.Update(kInputDown, 499'000, e) == 0);
  CHECK(s.Update(kInputDown, 500'000, e) == 1 && e[0].press);
  CHECK(s.Update(kInputDown, 599'000, e) == 0 && s.Update(kInputDown, 600'000, e) == 1);
  // The release comes first, and the new direction starts its own delay.
  CHECK(s.Update(kInputRight, 700'000, e) == 2 && !e[0].press && e[1].press && e[1].key == kSbKeyGamepadDPadRight);
  CHECK(s.Update(kInputRight, 1'100'000, e) == 0 && s.Update(kInputRight, 1'200'000, e) == 1);
  CHECK(s.Update(0, 1'200'001, e) == 1 && s.Update(0, 9'000'000, e) == 0);
  CHECK(s.Update(0x3FFF, 0, e) == 13 && s.Update(0, 0, e) == 13);  // All but Plus, which closes the app.
  CHECK(s.Update(kInputPlus, 0, e) == 0 && s.Update(0, 0, e) == 0);
  // After a pause (HOME menu) one repeat, not a burst.
  CHECK(s.Update(kInputUp, 0, e) == 1 && s.Update(kInputUp, 60'000'000, e) == 1 && s.Update(kInputUp, 60'000'001, e) == 0);

  CHECK(InputStickDirection(0.1f, -0.1f, 0) == 0);
  CHECK(InputStickDirection(0.9f, 0.2f, 0) == kInputRight && InputStickDirection(-0.9f, 0.2f, 0) == kInputLeft);
  CHECK(InputStickDirection(0.1f, 0.9f, 0) == kInputUp && InputStickDirection(0.1f, -0.9f, 0) == kInputDown);
  CHECK(InputStickDirection(0.68f, 0.72f, kInputRight) == kInputRight);  // A diagonal keeps its direction.
  CHECK(InputStickDirection(0.5f, 0, 0) == 0 && InputStickDirection(0.5f, 0, kInputRight) == kInputRight);
  CHECK(InputStickDirection(0.3f, 0, kInputRight) == 0 && InputStickDirection(-0.9f, 0, kInputRight) == kInputLeft);

  InputTapState t;
  float x = 0, y = 0;
  const auto touch = [&](std::vector<InputFinger> fingers) { return t.Update(fingers.data(), fingers.size(), &x, &y); };
  CHECK(!touch({}) && !touch({{7, 640, 180}}) && !touch({{7, 650, 190}}) && touch({}) && x == 0.5f && y == 0.25f);
  CHECK(!touch({}));                                                                   // Once.
  CHECK(!touch({{7, 640, 180}}) && !touch({{7, 700, 180}}) && !touch({}));               // A swipe,
  CHECK(!touch({{7, 640, 180}}) && !touch({{7, 640, 260}}) && !touch({{7, 640, 180}}) && !touch({}));  // there and back,
  CHECK(!touch({{7, 640, 180}}) && !touch({{7, 640, 180}, {3, 9, 9}}) && !touch({{7, 640, 180}}) && !touch({}));  // or two fingers.
  CHECK(!touch({{1, 1280, 720}}) && touch({}) && x == 1 && y == 1);
  CHECK(!touch({{1, 960, 1080}}) && touch({}) && x == 0.5f && y == 1);  // 1920x1080 from here on.
  CHECK(!touch({{1, 480, 540}}) && touch({}) && x == 0.25f && y == 0.5f);
  puts("input: ok");
}
