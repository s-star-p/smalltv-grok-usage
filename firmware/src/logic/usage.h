#pragma once

#include "london.h"

#include <cstddef>
#include <cstdint>

// How usage.json goes stale.
//
// The file is rewritten hourly from 09:00 through 21:00 Europe/London, and not
// overnight. Daytime (09:30 inclusive to 22:00 exclusive) a reading older than
// 90 minutes is stale: that is long enough to have missed an hourly publish,
// and 09:30 gives the 09:00 publish half an hour to land.
//
// Outside that window the last expected publish is 21:00 Europe/London. A
// reading is stale only when its timestamp is more than kNightMarginSec before
// that instant. A normal 21:00 reading therefore stays fresh all night and
// until 09:30. The margin is 30 minutes, short of the one-hour gap, so a
// missed 21:00 publish (previous reading around 20:00) stays stale, while a
// publish timestamped a little before 21:00 still counts. Using the 90-minute
// daytime allowance here would clear that stale flag at 22:00.

struct Schedule {
  int day_start_sec = 9 * 3600 + 30 * 60;
  int day_end_sec = 22 * 3600;
  int last_publish_sec = 21 * 3600;
  int day_max_age_sec = 90 * 60;
  int night_margin_sec = 30 * 60;
};

enum class Freshness { NoData, NoClock, Fresh, Stale };

struct Usage {
  bool has_remaining = false;
  double remaining_percent = 0;
  bool has_used = false;
  double used_percent = 0;
  bool has_resets = false;
  int64_t resets_at = 0;
  bool has_updated = false;
  int64_t updated_at = 0;
  char plan[24] = {0};
  bool shared = false;
  bool has_extra = false;
  double extra_credits_usd = 0;
};

bool parse_usage(const char* json, Usage* out);
bool parse_iso8601(const char* text, int64_t* unix_out);

// Figure on the glass. Prefers used_percent. If that field is missing, uses
// 100 - remaining_percent. Returns false when neither is a finite number.
bool shown_used_percent(const Usage& usage, double* out);

Freshness freshness_of(const Usage& usage, int64_t now_unix, const Schedule& schedule = Schedule{});

// now_unix == 0 means the clock is not set. Formatters then write a placeholder.
void format_hhmm(const CivilTime& t, char* out, size_t n);
void format_reset_when(const Usage& usage, int64_t now_unix, char* out, size_t n);
// Countdown for the glass, with no "RESETS IN" prefix: "3D 9H", "3H 30M",
// "22M", "<1M", "NOW", or empty when the reset time or the clock is missing.
void format_reset_in(const Usage& usage, int64_t now_unix, char* out, size_t n);
void format_updated(const Usage& usage, int64_t now_unix, char* out, size_t n);
void format_percent(double value, char* out, size_t n);

const char* weekday_name(int wday);
