#include "london.h"

int64_t days_from_civil(int year, int month, int day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned doy =
      (153u * static_cast<unsigned>(month + (month > 2 ? -3 : 9)) + 2u) / 5u +
      static_cast<unsigned>(day) - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

void civil_from_days(int64_t z, int& year, int& month, int& day) {
  z += 719468;
  const int era = static_cast<int>((z >= 0 ? z : z - 146096) / 146097);
  const unsigned doe = static_cast<unsigned>(z - static_cast<int64_t>(era) * 146097);
  const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
  year = static_cast<int>(yoe) + era * 400;
  const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
  const unsigned mp = (5u * doy + 2u) / 153u;
  day = static_cast<int>(doy - (153u * mp + 2u) / 5u + 1u);
  month = static_cast<int>(mp < 10u ? mp + 3u : mp - 9u);
  year += (month <= 2);
}

int64_t civil_to_unix(int year, int month, int day, int hour, int min, int sec) {
  return days_from_civil(year, month, day) * 86400 +
         static_cast<int64_t>(hour) * 3600 + static_cast<int64_t>(min) * 60 + sec;
}

CivilTime unix_to_utc(int64_t unix_sec) {
  CivilTime t;
  int64_t days = unix_sec / 86400;
  int sod = static_cast<int>(unix_sec % 86400);
  if (sod < 0) {
    sod += 86400;
    days -= 1;
  }
  civil_from_days(days, t.year, t.month, t.day);
  t.hour = sod / 3600;
  t.min = (sod % 3600) / 60;
  t.sec = sod % 60;
  t.wday = weekday_sun0(t.year, t.month, t.day);
  t.dst = false;
  return t;
}

int weekday_sun0(int year, int month, int day) {
  const int64_t days = days_from_civil(year, month, day);
  int w = static_cast<int>((days + 4) % 7);
  if (w < 0) w += 7;
  return w;
}

static int days_in_month(int year, int month) {
  static const int kDays[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2) {
    const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    return leap ? 29 : 28;
  }
  if (month < 1 || month > 12) return 30;
  return kDays[month];
}

int last_sunday(int year, int month) {
  const int dim = days_in_month(year, month);
  const int wd = weekday_sun0(year, month, dim);
  return dim - wd;
}

int london_offset(int64_t unix_sec) {
  const CivilTime u = unix_to_utc(unix_sec);
  const int64_t start = civil_to_unix(u.year, 3, last_sunday(u.year, 3), 1, 0, 0);
  const int64_t end = civil_to_unix(u.year, 10, last_sunday(u.year, 10), 1, 0, 0);
  if (unix_sec >= start && unix_sec < end) return 3600;
  return 0;
}

CivilTime unix_to_london(int64_t unix_sec) {
  const int off = london_offset(unix_sec);
  CivilTime t = unix_to_utc(unix_sec + off);
  t.dst = off == 3600;
  t.wday = weekday_sun0(t.year, t.month, t.day);
  return t;
}

int64_t london_to_unix(int year, int month, int day, int hour, int min, int sec) {
  const int64_t naive = civil_to_unix(year, month, day, hour, min, sec);
  if (london_offset(naive) == 0) return naive;
  return naive - 3600;
}

void london_add_days(int& year, int& month, int& day, int delta) {
  const int64_t days = days_from_civil(year, month, day) + delta;
  civil_from_days(days, year, month, day);
}
