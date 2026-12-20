#pragma once

#include <cstddef>
#include <cstdint>

struct Sha256 {
  Sha256() { reset(); }
  void reset();
  void update(const uint8_t* data, size_t len);
  void final(uint8_t out[32]);

  uint32_t h[8]{};
  uint8_t buf[64]{};
  size_t len = 0;
  uint64_t bits = 0;
};

void sha256_hex(const uint8_t dig[32], char out[65]);
