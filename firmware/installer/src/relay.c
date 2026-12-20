#include "relay.h"

#include <string.h>

const char *relay_build_table(const uint8_t *old_table, uint8_t *new_table, relay_md5_fn md5_of) {
  memset(new_table, 0xFF, RELAY_TABLE_BYTES);
  size_t used = 0;
  int apps = 0;
  int data = 0;
  int had_md5 = 0;
  for (size_t off = 0; off + 32 <= RELAY_TABLE_BYTES; off += 32) {
    const uint8_t *entry = old_table + off;
    if (entry[0] == 0xEB && entry[1] == 0xEB) {
      had_md5 = 1;
      break;
    }
    if (!(entry[0] == 0xAA && entry[1] == 0x50)) break;
    uint8_t out[32];
    memcpy(out, entry, 32);
    uint32_t addr = 0;
    uint32_t size = 0;
    const uint8_t type = entry[2];
    const uint8_t subtype = entry[3];
    if (type == 0x00 && subtype == 0x10) {
      addr = 0x10000;
      size = RELAY_APP_SIZE;
      ++apps;
    } else if (type == 0x00 && subtype == 0x11) {
      addr = 0x10000 + RELAY_APP_SIZE;
      size = RELAY_APP_SIZE;
      ++apps;
    } else if (type == 0x01 && subtype == 0x82) {
      addr = 0x10000 + 2 * RELAY_APP_SIZE;
      size = 0x400000u - addr;
      ++data;
    } else {
      memcpy(&addr, entry + 4, 4);
      memcpy(&size, entry + 8, 4);
      if (addr + size > 0x10000) return "unexpected partition";
    }
    memcpy(out + 4, &addr, 4);
    memcpy(out + 8, &size, 4);
    memcpy(new_table + used, out, 32);
    used += 32;
  }
  if (apps != 2 || data != 1) return "not the factory layout";
  if (had_md5) {
    if (!md5_of) return "md5 missing";
    new_table[used] = 0xEB;
    new_table[used + 1] = 0xEB;
    md5_of(new_table, used, new_table + used + 16);
  }
  return NULL;
}
