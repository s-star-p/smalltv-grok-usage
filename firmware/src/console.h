#pragma once

#include <stddef.h>

class Print;

// Mirrors Serial and keeps a RAM copy for GET /log. Secrets passed to
// console_note_secret are stored as masks, not as log lines.
void console_begin();
void console_printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void console_println(const char* line);
void console_note_secret(const char* secret);
size_t console_copy(char* dst, size_t cap);
void console_clear();
Print& console_print();
