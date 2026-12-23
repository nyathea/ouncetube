#include "avc.h"

#include <functional>

namespace {
void ForEachUnit(const uint8_t* data, size_t size, const std::function<void(const uint8_t*, size_t)>& unit) {
  size_t start = 0;  // Of the unit, or 0 before the first start code.
  for (size_t i = 0; i + 3 <= size;) {
    if (data[i] || data[i + 1] || data[i + 2] != 1) {
      ++i;
      continue;
    }
    // Zeros before a start code belong to it, and never end a unit.
    size_t end = i;
    while (end > start && !data[end - 1]) --end;
    if (start && end > start) unit(data + start, end - start);
    i += 3;
    start = i;
  }
  if (start && size > start) unit(data + start, size - start);
}

void Append(std::vector<uint8_t>* out, const uint8_t* unit, size_t size) {
  static const uint8_t kStartCode[] = {0, 0, 0, 1};
  out->insert(out->end(), kStartCode, kStartCode + 4);
  out->insert(out->end(), unit, unit + size);
}
}  // namespace

std::vector<uint8_t> AvcNormalize(const uint8_t* data, size_t size) {
  std::vector<uint8_t> out;
  out.reserve(size + 64);
  ForEachUnit(data, size, [&](const uint8_t* unit, size_t length) { Append(&out, unit, length); });
  return out;
}

std::vector<uint8_t> AvcParameterSets(const std::vector<uint8_t>& sample) {
  std::vector<uint8_t> out;
  bool sps = false, pps = false;
  ForEachUnit(sample.data(), sample.size(), [&](const uint8_t* unit, size_t length) {
    const int type = unit[0] & 31;
    if (type != 7 && type != 8) return;
    (type == 7 ? sps : pps) = true;
    Append(&out, unit, length);
  });
  if (!sps || !pps) out.clear();
  return out;
}
