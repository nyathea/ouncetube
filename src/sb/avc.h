// H.264 as the hardware wants it: every NAL unit after 00 00 00 01.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <vector>

// Rewrites a sample with start codes of 3 or 4 bytes.
std::vector<uint8_t> AvcNormalize(const uint8_t* data, size_t size);
// The SPS and PPS units of a normalized sample. Empty if it lacks either.
std::vector<uint8_t> AvcParameterSets(const std::vector<uint8_t>& sample);
