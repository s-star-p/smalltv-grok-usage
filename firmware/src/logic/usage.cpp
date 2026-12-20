#include "usage.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

const char* skip_ws(const char* p) {
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
  return p;
}

// Find "key" as a JSON object key and return a pointer at the value.
const char* find_value(const char* json, const char* key) {
  const size_t key_len = std::strlen(key);
  bool in_string = false;
  bool escape = false;
  for (const char* p = json; *p; ++p) {
    if (in_string) {
      if (escape) {
        escape = false;
      } else if (*p == '\\') {
        escape = true;
      } else if (*p == '"') {
        in_string = false;
      }
      continue;
    }
    if (*p != '"') continue;
    const char* start = p + 1;
    const char* end = start;
    while (*end && *end != '"') ++end;
    if (!*end) return nullptr;
    const bool match =
        static_cast<size_t>(end - start) == key_len && std::memcmp(start, key, key_len) == 0;
    p = end;
    if (!match) continue;
    const char* after = skip_ws(end + 1);
    if (*after != ':') continue;
    return skip_ws(after + 1);
  }
  return nullptr;
}

bool parse_string(const char* p, char* out, size_t cap) {
  if (*p != '"') return false;
  ++p;
  size_t n = 0;
  while (*p && *p != '"') {
    char c = *p++;
    if (c == '\\' && *p) c = *p++;
    if (n + 1 < cap) out[n++] = c;
  }
  if (*p != '"') return false;
  out[n] = 0;
  return true;
}

bool parse_number(const char* p, double* out) {
  if (!p || (!is_digit(*p) && *p != '-' && *p != '+')) return false;
  char* end = nullptr;
  const double v = std::strtod(p, &end);
  if (end == p) return false;
  *out = v;
  return true;
}

bool same_word(const char* p, const char* word) {
  const size_t n = std::strlen(word);
  return std::strncmp(p, word, n) == 0;
}

}  // namespace

bool parse_iso8601(const char* text, int64_t* unix_out) {
  if (!text) return false;
  int y = 0, mo = 0, d = 0, h = 0, mi = 0, s = 0;
  const int got = std::sscanf(text, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s);
  if (got < 5) return false;
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 ||
      s > 60) {
    return false;
  }
  int64_t unix_sec = civil_to_unix(y, mo, d, h, mi, s);
  const char* p = std::strchr(text, 'T');
  if (!p) return false;
  p = std::strchr(p, ':');
  if (p) p = std::strchr(p + 1, ':');
  if (p) {
    ++p;
    while (is_digit(*p)) ++p;
    if (*p == '.') {
      ++p;
      while (is_digit(*p)) ++p;
    }
    if (*p == 'Z' || *p == 'z' || *p == 0) {
      *unix_out = unix_sec;
      return true;
    }
    if (*p == '+' || *p == '-') {
      const int sign = (*p == '+') ? 1 : -1;
      int oh = 0, om = 0;
      if (std::sscanf(p + 1, "%d:%d", &oh, &om) < 1) return false;
      if (oh < 0 || oh > 14 || om < 0 || om > 59) return false;
      unix_sec -= sign * (static_cast<int64_t>(oh) * 3600 + om * 60);
      *unix_out = unix_sec;
      return true;
    }
  }
  return false;
}

bool parse_usage(const char* json, Usage* out) {
  if (!json || !out) return false;
  *out = Usage{};
  const char* body = skip_ws(json);
  if (*body != '{') return false;

  double number = 0;
  if (const char* p = find_value(json, "remaining_percent")) {
    if (parse_number(p, &number) && std::isfinite(number)) {
      out->has_remaining = true;
      out->remaining_percent = number;
    }
  }
  if (const char* p = find_value(json, "used_percent")) {
    if (parse_number(p, &number) && std::isfinite(number)) {
      out->has_used = true;
      out->used_percent = number;
    }
  }
  if (const char* p = find_value(json, "extra_credits_usd")) {
    if (parse_number(p, &number) && std::isfinite(number)) {
      out->has_extra = true;
      out->extra_credits_usd = number;
    }
  }
  if (const char* p = find_value(json, "resets_at")) {
    char stamp[40];
    if (parse_string(p, stamp, sizeof stamp)) {
      int64_t unix_sec = 0;
      if (parse_iso8601(stamp, &unix_sec)) {
        out->has_resets = true;
        out->resets_at = unix_sec;
      }
    }
  }
  if (const char* p = find_value(json, "updated_at")) {
    char stamp[40];
    if (parse_string(p, stamp, sizeof stamp)) {
      int64_t unix_sec = 0;
      if (parse_iso8601(stamp, &unix_sec)) {
        out->has_updated = true;
        out->updated_at = unix_sec;
      }
    }
  }
  if (const char* p = find_value(json, "plan")) {
    parse_string(p, out->plan, sizeof out->plan);
  }
  if (const char* p = find_value(json, "shared_with_other_apps")) {
    if (same_word(p, "true")) out->shared = true;
    if (same_word(p, "false")) out->shared = false;
  }
  return true;
}

bool shown_used_percent(const Usage& usage, double* out) {
  if (!out) return false;
  if (usage.has_used && std::isfinite(usage.used_percent)) {
    *out = usage.used_percent;
    return true;
  }
  if (usage.has_remaining && std::isfinite(usage.remaining_percent)) {
    *out = 100.0 - usage.remaining_percent;
    return true;
  }
  return false;
}

Freshness freshness_of(const Usage& usage, int64_t now_unix, const Schedule& schedule) {
  double used = 0;
  if (!shown_used_percent(usage, &used) || used < -0.5 || used > 100.5) {
    return Freshness::NoData;
  }
  // time() is 0 until NTP. Anything before 2023 is not a real clock.
  if (now_unix < 1700000000LL) return Freshness::NoClock;
  if (!usage.has_updated) return Freshness::Stale;
  if (usage.updated_at > now_unix + 6 * 3600) return Freshness::Stale;

  const CivilTime local = unix_to_london(now_unix);
  const int tod = local.hour * 3600 + local.min * 60 + local.sec;
  const bool daytime = tod >= schedule.day_start_sec && tod < schedule.day_end_sec;

  if (daytime) {
    if (usage.updated_at > now_unix) return Freshness::Fresh;
    const int64_t age = now_unix - usage.updated_at;
    if (age > schedule.day_max_age_sec) return Freshness::Stale;
    return Freshness::Fresh;
  }

  int year = local.year;
  int month = local.month;
  int day = local.day;
  if (tod < schedule.last_publish_sec) london_add_days(year, month, day, -1);
  const int hour = schedule.last_publish_sec / 3600;
  const int minute = (schedule.last_publish_sec % 3600) / 60;
  const int64_t last = london_to_unix(year, month, day, hour, minute, 0);
  if (usage.updated_at + schedule.night_margin_sec < last) return Freshness::Stale;
  return Freshness::Fresh;
}

const char* weekday_name(int wday) {
  static const char* kNames[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  if (wday < 0 || wday > 6) return "???";
  return kNames[wday];
}

void format_hhmm(const CivilTime& t, char* out, size_t n) {
  std::snprintf(out, n, "%02d:%02d", t.hour, t.min);
}

void format_percent(double value, char* out, size_t n) {
  if (!std::isfinite(value)) {
    std::snprintf(out, n, "--");
    return;
  }
  int whole = static_cast<int>(std::round(value));
  if (whole < 0) whole = 0;
  if (whole > 100) whole = 100;
  std::snprintf(out, n, "%d", whole);
}

void format_reset_when(const Usage& usage, int64_t now_unix, char* out, size_t n) {
  if (!usage.has_resets || now_unix < 1700000000LL) {
    std::snprintf(out, n, "RESET UNKNOWN");
    return;
  }
  if (usage.resets_at <= now_unix) {
    std::snprintf(out, n, "RESET DUE");
    return;
  }
  const CivilTime when = unix_to_london(usage.resets_at);
  std::snprintf(out, n, "RESETS %s %02d:%02d", weekday_name(when.wday), when.hour, when.min);
}

void format_reset_in(const Usage& usage, int64_t now_unix, char* out, size_t n) {
  if (!usage.has_resets || now_unix < 1700000000LL) {
    if (n) out[0] = 0;
    return;
  }
  int64_t delta = usage.resets_at - now_unix;
  if (delta <= 0) {
    std::snprintf(out, n, "NOW");
    return;
  }
  if (delta < 60) {
    std::snprintf(out, n, "<1M");
    return;
  }
  const int days = static_cast<int>(delta / 86400);
  delta %= 86400;
  const int hours = static_cast<int>(delta / 3600);
  delta %= 3600;
  const int mins = static_cast<int>(delta / 60);
  if (days > 0) {
    std::snprintf(out, n, "%dD %dH", days, hours);
  } else if (hours > 0) {
    std::snprintf(out, n, "%dH %dM", hours, mins);
  } else {
    std::snprintf(out, n, "%dM", mins);
  }
}

void format_updated(const Usage& usage, int64_t now_unix, char* out, size_t n) {
  if (!usage.has_updated || now_unix < 1700000000LL) {
    std::snprintf(out, n, "UPDATED --");
    return;
  }
  const CivilTime upd = unix_to_london(usage.updated_at);
  const CivilTime now = unix_to_london(now_unix);
  if (upd.year == now.year && upd.month == now.month && upd.day == now.day) {
    std::snprintf(out, n, "UPDATED %02d:%02d", upd.hour, upd.min);
  } else {
    std::snprintf(out, n, "UPDATED %s %02d:%02d", weekday_name(upd.wday), upd.hour, upd.min);
  }
}
