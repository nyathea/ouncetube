#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>

class Sha256 {
 public:
  void Add(const void* data, size_t size);
  std::string Finish();  // In hexadecimal. Once, at the end.

 private:
  void Block(const uint8_t* block);
  uint32_t state_[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint8_t buffer_[64];
  uint64_t size_ = 0;
};
