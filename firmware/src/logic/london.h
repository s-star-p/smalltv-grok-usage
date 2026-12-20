#pragma once

#include <cstdint>

// Europe/London civil time, including UK daylight saving.
// BST starts on the last Sunday of March at 01:00 UTC (clocks go forward to 02:00).
// GMT resumes on the last Sunday of October at 01:00 UTC (clocks go back to 01:00).

struct CivilTime {
  int year = 1970;
  int month = 1;
  int day = 1;
  int hour = 0;
  int min = 0;
  int sec = 0;
  int wday = 0;  // 0 = Sunday
  bool dst = false;
};

int64_t days_from_civil(int year, int month, int day);
void civil_from_days(int64_t days, int& year, int& month, int& day);

int64_t civil_to_unix(int year, int month, int day, int hour, int min, int sec);
CivilTime unix_to_utc(int64_t unix_sec);

int weekday_sun0(int year, int month, int day);
int last_sunday(int year, int month);

// Seconds to add to UTC to get the London wall clock. 0 or 3600.
int london_offset(int64_t unix_sec);

CivilTime unix_to_london(int64_t unix_sec);
int64_t london_to_unix(int year, int month, int day, int hour, int min, int sec);

void london_add_days(int& year, int& month, int& day, int delta);
