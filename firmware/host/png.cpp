#include "png.h"

#include <cstdio>
#include <cstdint>
#include <vector>

namespace {

uint32_t crc_table[256];
bool crc_ready = false;

void init_crc() {
  if (crc_ready) return;
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
    crc_table[i] = c;
  }
  crc_ready = true;
}

uint32_t crc32(const uint8_t* data, size_t n) {
  init_crc();
  uint32_t c = 0xffffffffu;
  for (size_t i = 0; i < n; ++i) c = crc_table[(c ^ data[i]) & 0xff] ^ (c >> 8);
  return c ^ 0xffffffffu;
}

uint32_t adler32(const uint8_t* data, size_t n) {
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < n; ++i) {
    a = (a + data[i]) % 65521u;
    b = (b + a) % 65521u;
  }
  return (b << 16) | a;
}

void be32(std::vector<uint8_t>& o, uint32_t v) {
  o.push_back(static_cast<uint8_t>(v >> 24));
  o.push_back(static_cast<uint8_t>(v >> 16));
  o.push_back(static_cast<uint8_t>(v >> 8));
  o.push_back(static_cast<uint8_t>(v));
}

void chunk(std::vector<uint8_t>& o, const char* type, const uint8_t* data, size_t n) {
  be32(o, static_cast<uint32_t>(n));
  const size_t at = o.size();
  o.push_back(static_cast<uint8_t>(type[0]));
  o.push_back(static_cast<uint8_t>(type[1]));
  o.push_back(static_cast<uint8_t>(type[2]));
  o.push_back(static_cast<uint8_t>(type[3]));
  o.insert(o.end(), data, data + n);
  const uint32_t c = crc32(o.data() + at, 4 + n);
  be32(o, c);
}

}  // namespace

bool write_png(const char* path, const uint8_t* rgb, int width, int height) {
  std::vector<uint8_t> raw;
  raw.reserve(static_cast<size_t>(height * (1 + width * 3)));
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);
    const uint8_t* row = rgb + static_cast<size_t>(y * width * 3);
    raw.insert(raw.end(), row, row + width * 3);
  }

  std::vector<uint8_t> zlib;
  zlib.push_back(0x78);
  zlib.push_back(0x01);
  size_t off = 0;
  while (off < raw.size()) {
    const size_t chunk_n = raw.size() - off > 65535 ? 65535 : raw.size() - off;
    const bool last = off + chunk_n >= raw.size();
    zlib.push_back(last ? 0x01 : 0x00);
    zlib.push_back(static_cast<uint8_t>(chunk_n & 0xff));
    zlib.push_back(static_cast<uint8_t>((chunk_n >> 8) & 0xff));
    const uint16_t nlen = static_cast<uint16_t>(chunk_n) ^ 0xffff;
    zlib.push_back(static_cast<uint8_t>(nlen & 0xff));
    zlib.push_back(static_cast<uint8_t>((nlen >> 8) & 0xff));
    zlib.insert(zlib.end(), raw.begin() + static_cast<std::ptrdiff_t>(off),
                raw.begin() + static_cast<std::ptrdiff_t>(off + chunk_n));
    off += chunk_n;
  }
  const uint32_t ad = adler32(raw.data(), raw.size());
  be32(zlib, ad);

  std::vector<uint8_t> png;
  const uint8_t sig[] = {137, 80, 78, 71, 13, 10, 26, 10};
  png.insert(png.end(), sig, sig + 8);
  uint8_t ihdr[13] = {};
  ihdr[0] = static_cast<uint8_t>((width >> 24) & 0xff);
  ihdr[1] = static_cast<uint8_t>((width >> 16) & 0xff);
  ihdr[2] = static_cast<uint8_t>((width >> 8) & 0xff);
  ihdr[3] = static_cast<uint8_t>(width & 0xff);
  ihdr[4] = static_cast<uint8_t>((height >> 24) & 0xff);
  ihdr[5] = static_cast<uint8_t>((height >> 16) & 0xff);
  ihdr[6] = static_cast<uint8_t>((height >> 8) & 0xff);
  ihdr[7] = static_cast<uint8_t>(height & 0xff);
  ihdr[8] = 8;
  ihdr[9] = 2;
  chunk(png, "IHDR", ihdr, 13);
  chunk(png, "IDAT", zlib.data(), zlib.size());
  chunk(png, "IEND", nullptr, 0);

  FILE* f = std::fopen(path, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(png.data(), 1, png.size(), f) == png.size();
  std::fclose(f);
  return ok;
}
