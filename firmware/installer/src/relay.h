#pragma once
// Rewrite a factory SDC2 partition table into our layout.
// nvs and otadata stay put. The two 768 KB slots become 1.5 MB slots and
// the old spiffs (0x190000) becomes the second app slot plus a 960 KB
// filesystem. Same result as CAW Clock's relay, reimplemented here.
#include <stddef.h>
#include <stdint.h>

#define RELAY_TABLE_BYTES 0xC00u
#define RELAY_APP_SIZE 0x180000u

typedef void (*relay_md5_fn)(const uint8_t *data, size_t length, uint8_t digest[16]);

// Returns NULL, or a short reason the old table is not the factory layout.
const char *relay_build_table(const uint8_t *old_table, uint8_t *new_table, relay_md5_fn md5_of);

// otadata sequence whose low bit selects `slot` (0 or 1), strictly after `newest`.
static inline uint32_t ota_seq_for_slot(uint32_t newest, uint32_t slot) {
  uint32_t seq = newest + 1;
  if (seq == 0) seq = 1;
  while (((seq - 1) & 1u) != (slot & 1u)) {
    seq++;
    if (seq == 0) seq = 1;
  }
  return seq;
}
