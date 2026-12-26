// SPDX-License-Identifier: GPL-2.0-or-later
#include "icons.h"

#include <math.h>

namespace {
// In a square of 24.
struct Point {
  float x, y;
};
bool InRect(Point p, float x0, float y0, float x1, float y1) { return p.x >= x0 && p.x < x1 && p.y >= y0 && p.y < y1; }
bool InTriangle(Point p, Point a, Point b, Point c) {
  const auto side = [&](Point from, Point to) { return (to.x - from.x) * (p.y - from.y) - (to.y - from.y) * (p.x - from.x); };
  const float d = side(a, b), e = side(b, c), f = side(c, a);
  return (d >= 0 && e >= 0 && f >= 0) || (d <= 0 && e <= 0 && f <= 0);
}
bool InRoundRect(Point p, float x0, float y0, float x1, float y1, float radius) {
  if (!InRect(p, x0, y0, x1, y1)) return false;
  const float dx = fmaxf(fmaxf(x0 + radius - p.x, p.x - x1 + radius), 0), dy = fmaxf(fmaxf(y0 + radius - p.y, p.y - y1 + radius), 0);
  return dx * dx + dy * dy <= radius * radius;
}
// Two arrows that go round, with a gap before each head.
bool InRepeat(Point p) {
  const bool ring = InRoundRect(p, 2, 5, 22, 19, 5) && !InRoundRect(p, 4.2f, 7.2f, 19.8f, 16.8f, 2.8f);
  const bool gaps = InRect(p, 12.5f, 0, 24, 9.8f) || InRect(p, 0, 14.2f, 11.5f, 24);
  const bool shafts = InRect(p, 12, 5, 17, 7.2f) || InRect(p, 7, 16.8f, 12, 19);
  const bool sides = InRect(p, 19.8f, 9.8f, 22, 13) || InRect(p, 2, 11, 4.2f, 14.2f);
  return (ring && !gaps) || shafts || sides || InTriangle(p, {16.5f, 1.8f}, {16.5f, 10.4f}, {21.5f, 6.1f}) ||
         InTriangle(p, {7.5f, 13.6f}, {7.5f, 22.2f}, {2.5f, 17.9f});
}
bool InOne(Point p) { return InRect(p, 11.4f, 9, 13.2f, 15.2f) || InTriangle(p, {9.8f, 11}, {11.6f, 9}, {11.6f, 11}); }

bool Inside(IconShape shape, Point p) {
  switch (shape) {
    case kIconPrevious: return InRoundRect(p, 4.5f, 5, 7, 19, 1) || InTriangle(p, {19.5f, 5}, {19.5f, 19}, {8.5f, 12});
    case kIconNext: return InRoundRect(p, 17, 5, 19.5f, 19, 1) || InTriangle(p, {4.5f, 5}, {4.5f, 19}, {15.5f, 12});
    case kIconPlay: return InTriangle(p, {6.5f, 3}, {6.5f, 21}, {21, 12});
    case kIconPause: return InRoundRect(p, 5.5f, 4, 10, 20, 1) || InRoundRect(p, 14, 4, 18.5f, 20, 1);
    case kIconRepeat: return InRepeat(p);
    case kIconRepeatOne: return InRepeat(p) || InOne(p);
  }
  return false;
}
}  // namespace

std::vector<uint8_t> DrawIcon(IconShape shape, int size, uint8_t red, uint8_t green, uint8_t blue) {
  constexpr int kParts = 5;  // Each way, of a pixel.
  std::vector<uint8_t> pixels(static_cast<size_t>(size) * size * 4);
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      int inside = 0;
      for (int i = 0; i < kParts * kParts; ++i)
        inside += Inside(shape, {(x + (i % kParts + 0.5f) / kParts) * 24 / size, (y + (static_cast<float>(i / kParts) + 0.5f) / kParts) * 24 / size});
      uint8_t* const pixel = &pixels[(static_cast<size_t>(y) * size + x) * 4];
      pixel[0] = red;
      pixel[1] = green;
      pixel[2] = blue;
      pixel[3] = static_cast<uint8_t>(inside * 255 / (kParts * kParts));
    }
  }
  return pixels;
}
