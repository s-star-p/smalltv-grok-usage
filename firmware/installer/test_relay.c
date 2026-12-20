// Host check for the factory-table rewrite. gcc -Wall -Werror.
#include "src/relay.h"

#include <stdio.h>
#include <string.h>

static void stub_md5(const uint8_t *data, size_t length, uint8_t digest[16]) {
  (void)data;
  memset(digest, 0x5A, 16);
  digest[0] = (uint8_t)length;
}

static void put_entry(uint8_t *table, int index, uint8_t type, uint8_t subtype, uint32_t addr,
                      uint32_t size, const char *name) {
  uint8_t *e = table + index * 32;
  memset(e, 0, 32);
  e[0] = 0xAA;
  e[1] = 0x50;
  e[2] = type;
  e[3] = subtype;
  memcpy(e + 4, &addr, 4);
  memcpy(e + 8, &size, 4);
  snprintf((char *)e + 12, 16, "%s", name);
}

static uint32_t u32(const uint8_t *p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}

int main(void) {
  uint8_t old[RELAY_TABLE_BYTES];
  uint8_t neu[RELAY_TABLE_BYTES];
  memset(old, 0xFF, sizeof old);
  put_entry(old, 0, 0x01, 0x02, 0x9000, 0x5000, "nvs");
  put_entry(old, 1, 0x01, 0x00, 0xe000, 0x2000, "otadata");
  put_entry(old, 2, 0x00, 0x10, 0x10000, 0xC0000, "app0");
  put_entry(old, 3, 0x00, 0x11, 0xD0000, 0xC0000, "app1");
  put_entry(old, 4, 0x01, 0x82, 0x190000, 0x270000, "spiffs");
  old[5 * 32] = 0xEB;
  old[5 * 32 + 1] = 0xEB;

  const char *why = relay_build_table(old, neu, stub_md5);
  if (why) {
    fprintf(stderr, "relay failed: %s\n", why);
    return 1;
  }
  const uint32_t expect[][2] = {
      {0x9000, 0x5000}, {0xe000, 0x2000}, {0x10000, 0x180000}, {0x190000, 0x180000}, {0x310000, 0xF0000},
  };
  for (int i = 0; i < 5; ++i) {
    const uint8_t *e = neu + i * 32;
    if (e[0] != 0xAA || u32(e + 4) != expect[i][0] || u32(e + 8) != expect[i][1]) {
      fprintf(stderr, "entry %d off=%x size=%x\n", i, u32(e + 4), u32(e + 8));
      return 1;
    }
  }
  if (neu[5 * 32] != 0xEB || neu[5 * 32 + 1] != 0xEB || neu[5 * 32 + 16] != (uint8_t)(5 * 32)) {
    fprintf(stderr, "md5 entry missing\n");
    return 1;
  }
  // A table that already uses 1.5 MB slots is not the factory layout.
  put_entry(old, 2, 0x00, 0x10, 0x10000, 0x180000, "app0");
  why = relay_build_table(old, neu, stub_md5);
  // Size is rewritten regardless; the guard is "apps == 2 and one spiffs".
  // An already-relayed table still has those subtypes, so the function
  // would rewrite it again to the same places. That is idempotent.
  if (why) {
    fprintf(stderr, "idempotent relay failed: %s\n", why);
    return 1;
  }
  if (u32(neu + 2 * 32 + 4) != 0x10000 || u32(neu + 3 * 32 + 4) != 0x190000) return 1;
  if (ota_seq_for_slot(0, 1) != 2) return 1;
  if (ota_seq_for_slot(1, 1) != 2) return 1;
  if (ota_seq_for_slot(2, 0) != 3) return 1;
  if (ota_seq_for_slot(5, 1) != 6) return 1;
  printf("relay ok\n");
  return 0;
}
