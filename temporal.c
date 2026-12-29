#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zx.h>
#include "common.h"
#include "number.h"
#include "engine.h"
#include "constructor.h"

/* Temporal over calendars with ISO months, UTC, IANA zones and fixed offsets.
 * Every object keeps its fields as hidden state that only this module can read. */
enum {
  T_DATE,
  T_TIME,
  T_DATETIME,
  T_MONTH_DAY,
  T_YEAR_MONTH,
  T_INSTANT,
  T_ZONED,
  T_DURATION,
  T_ZONE_ID,
  T_RELATIVE
};

static const char *const temporal_names[] = {
    "Temporal.PlainDate",     "Temporal.PlainTime",      "Temporal.PlainDateTime",
    "Temporal.PlainMonthDay", "Temporal.PlainYearMonth", "Temporal.Instant",
    "Temporal.ZonedDateTime", "Temporal.Duration"};
static const char *const temporal_clock_fields[] = {
    "hour", "minute", "second", "millisecond", "microsecond", "nanosecond"};
static const int temporal_limits[] = {24, 60, 60, 1000, 1000, 1000};

/* The key only this module holds, and the engine's operations. */
static Value state_key, state_set, state_get, make_bigint;
static Value temporal_object, temporal_global, prototypes;

#include "locale_options.h"
#include "locale_date.h"

static int integer(Value value) {
  return (int)zx_number(value);
}

static double number_of(Value value) {
  return to_number(value, primitive_key);
}

#include "temporal_iso.h"
static IsoTime temporal_from_iso(int, Value);
static IsoTime temporal_bag(int, Value, Value, const IsoTime *, int *);
#include "temporal_duration.h"

static Value temporal_state(Value value) {
  return zxv_call2(state_get, value, state_key);
}

static int temporal_kind(Value value) {
  if (zxv_value_type(value) != ZXV_OBJECT) {
    return -1;
  }
  Value state = temporal_state(value);
  return absent(state) ? -1 : integer(zx_get(state, 0));
}

static IsoTime temporal_time(Value value) {
  Value state = temporal_state(value);
  IsoTime t = {.date = {integer(zx_get(state, 1)), integer(zx_get(state, 2)),
                        integer(zx_get(state, 3))},
               .time = (int64_t)zx_number(zx_get(state, 4)),
               .offset = integer(zx_get(state, 5)),
               .utc = integer(zx_get(state, 6)),
               .calendar = integer(zx_get(state, 7))};
  t.zone = zx_get(state, 8);
  t.region = !absent(t.zone);
  return t;
}

static TemporalDuration temporal_fields(Value value) {
  Value state = temporal_state(value);
  TemporalDuration d;
  for (int i = 0; i < 10; i++) {
    d.fields[i] = zx_number(zx_get(state, i + 1));
  }
  return d;
}

static void temporal_limit(int kind, const IsoTime *t);

static Value temporal_create(int kind, const void *source) {
  Value state[11];
  int count = 0;
  state[count++] = zxv_number(kind);
  if (kind == T_DURATION) {
    const TemporalDuration *d = source;
    for (int i = 0; i < 10; i++) {
      state[count++] = zxv_number(d->fields[i]);
    }
  } else {
    const IsoTime *t = source;
    temporal_limit(kind, t);
    state[count++] = zxv_number(t->date.year);
    state[count++] = zxv_number(t->date.month);
    state[count++] = zxv_number(t->date.day);
    state[count++] = zxv_number((double)t->time);
    state[count++] = zxv_number(t->offset);
    state[count++] = zxv_number(t->utc);
    state[count++] =
        zxv_number(kind == T_TIME || kind == T_INSTANT ? CAL_ISO : t->calendar);
    if (kind == T_ZONED && t->region) {
      state[count++] = t->zone;
    }
  }
  return zxv_invoke(state_set, zx_undefined(), state_key, zx(temporal_names[kind]),
                    zxv_array_from(state, (unsigned)count), zx_get(prototypes, kind));
}

static int copy_arguments(Value *out, int capacity, Value call, int from) {
  int count = zx_length(call) - from;
  count = count < 0 ? 0 : count > capacity ? capacity : count;
  for (int i = 0; i < count; i++) {
    out[i] = zx_get(call, i + from);
  }
  return count;
}

static Value temporal_arg(const Value *args, int n, int i) {
  return i < n ? args[i] : zx_undefined();
}

/* A date-time starts one nanosecond after the first midnight of the range. */
static void temporal_limit(int kind, const IsoTime *t) {
  if (kind == T_DATETIME && !t->time && iso_day(t->date) == -100000001) {
    temporal_range("date-time outside the Temporal range");
  }
}

static int temporal_calendar(Value calendar, int allow_date) {
  int source = temporal_kind(calendar);
  if (absent(calendar) ||
      (allow_date && (source == T_DATE || source == T_DATETIME || source == T_ZONED ||
                      source == T_YEAR_MONTH || source == T_MONTH_DAY))) {
    return absent(calendar) ? 0 : temporal_time(calendar).calendar;
  }
  char text[512];
  const char *s = temporal_ascii(calendar, text, sizeof text);
  int id = calendar_identifier(s);
  if (id >= 0) {
    return id;
  }
  if (!allow_date) {
    temporal_range("unsupported calendar");
  }
  int n = strcspn(s, "["), digits = strspn(s, "0123456789");
  int kind = T_TIME;
  if ((n == 5 && s[2] == '-') || !strncmp(s, "--", 2) || (n == 4 && digits == 4)) {
    kind = T_MONTH_DAY;
  } else if ((n == 7 && s[4] == '-') ||
             (n == 6 && digits == 6 &&
              (s[4] == '0' ? s[5] != '0' : s[4] == '1' && s[5] <= '2'))) {
    kind = T_YEAR_MONTH;
  } else if (digits >= 8 || (digits == 4 && s[4] == '-') || *s == '+' || *s == '-') {
    kind = T_DATE;
  }
  return iso_parse(s, kind, zx_undefined()).calendar;
}

static int temporal_reject(Value options) {
  Value overflow = temporal_string_option(options, "overflow");
  if (absent(overflow) || named(overflow, "constrain")) {
    return 0;
  }
  if (!named(overflow, "reject")) {
    temporal_range("invalid overflow option");
  }
  return 1;
}

/* ISO bag fields are constrained by default. Constructors always reject
 * overflow, and month/day must be positive even in constrain mode. */
static int temporal_component(Value v, int min, int max, int reject) {
  double x = trunc(number_of(v));
  if (!isfinite(x) || (min && x < min) || (reject && (x < min || x > max))) {
    temporal_range("Temporal component out of range");
  }
  return x < min ? min : x > max ? max : (int)x;
}

/* A field converts to a finite integer when it is read. Date fields other
 * than the year are positive. */
static double temporal_truncated(Value v, int positive) {
  double x = trunc(number_of(v));
  if (!isfinite(x) || (positive && x < 1)) {
    temporal_range("Temporal component out of range");
  }
  return x;
}

static int64_t temporal_clock(const Value *args, int n, int reject, int64_t initial) {
  int64_t time = 0;
  for (int i = 0; i < 6; i++) {
    int64_t scale = temporal_sizes[i + 4];
    int field = i < n && !absent(args[i])
                    ? temporal_component(args[i], 0, temporal_limits[i] - 1, reject)
                    : (int)(initial / scale % temporal_limits[i]);
    time += field * scale;
  }
  return time;
}

static Value temporal_number_field(Value bag, const char *key, int positive) {
  Value value = zx_get(bag, key);
  return absent(value) ? value : zxv_number(temporal_truncated(value, positive));
}

/* ECMA-402 era and monthCode proposal, tables 2 and 4. The proleptic
 * Japanese calendar uses Gregorian eras before the 1873 reform. The first
 * Gregorian date in Meiji was already year 6 of that era. */
static const struct {
  const char *name;
  IsoDate start;
  int first_year;
} japanese_eras[] = {{"reiwa", {2019, 5, 1}, 1},
                     {"heisei", {1989, 1, 8}, 1},
                     {"showa", {1926, 12, 25}, 1},
                     {"taisho", {1912, 7, 30}, 1},
                     {"meiji", {1873, 1, 1}, 6}};

static const char *calendar_era(int calendar, IsoDate date, int *era_year) {
  int year = date.year - calendar_epoch(calendar);
  if (calendar == CAL_BUDDHIST) {
    *era_year = year;
    return "be";
  }
  if (calendar == CAL_JAPANESE) {
    for (size_t i = 0; i < sizeof japanese_eras / sizeof japanese_eras[0]; i++) {
      IsoDate start = japanese_eras[i].start;
      if (iso_day(date) >= iso_day(start)) {
        *era_year = year - start.year + japanese_eras[i].first_year;
        return japanese_eras[i].name;
      }
    }
  }
  *era_year = year > 0 ? year : 1 - year;
  if (calendar == CAL_ROC) {
    return year > 0 ? "roc" : "broc";
  }
  return year > 0 ? "ce" : "bce";
}

static double arithmetic_year(int calendar, Value era, double year) {
  if (calendar == CAL_BUDDHIST) {
    if (named(era, "be")) {
      return year;
    }
  } else if (calendar == CAL_ROC) {
    if (named(era, "roc") || named(era, "broc")) {
      return named(era, "roc") ? year : 1 - year;
    }
  } else {
    if (named(era, "bce") || named(era, "bc")) {
      return 1 - year;
    }
    if (named(era, "ce") || named(era, "ad")) {
      return year;
    }
    if (calendar == CAL_JAPANESE) {
      for (size_t i = 0; i < sizeof japanese_eras / sizeof japanese_eras[0]; i++) {
        if (named(era, japanese_eras[i].name)) {
          return year + japanese_eras[i].start.year - japanese_eras[i].first_year;
        }
      }
    }
  }
  temporal_range("unknown calendar era");
  return 0;
}

/* Convert a bag's arithmetic year only once. An omitted year in with()
 * keeps the receiver's ISO year, even across a mid-year era transition. */
static Value calendar_iso_year(int calendar, Value era, Value era_year, Value year) {
  if (absent(era) != absent(era_year)) {
    type_error("era and eraYear must be paired");
  }
  if (!absent(era)) {
    double y = arithmetic_year(calendar, era, zx_number(era_year));
    if (!absent(year) && zx_number(year) != y) {
      temporal_range("year disagrees with eraYear");
    }
    year = zxv_number(y);
  }
  return absent(year) ? year : zxv_number(zx_number(year) + calendar_epoch(calendar));
}

/* PrepareCalendarFields reads and converts each property in lexicographic
 * order. Resolve required fields before constraining the calendar values. */
static IsoTime temporal_bag(int kind, Value value, Value options, const IsoTime *base,
                            int *zoned) {
  if (!object(value) || (base && temporal_kind(value) >= 0)) {
    type_error("expected a Temporal property bag");
  }
  IsoTime t = base ? *base : (IsoTime){.date = {1972, 1, 1}};
  int supplied = 0;
  if (base) {
    if (!absent(zx_get(value, "calendar")) || !absent(zx_get(value, "timeZone"))) {
      type_error("calendar and timeZone cannot be replaced by with");
    }
  } else if (kind != T_TIME) {
    t.calendar = temporal_calendar(zx_get(value, "calendar"), 1);
  }
  int date = kind != T_TIME;
  int time =
      kind == T_TIME || kind == T_DATETIME || kind == T_ZONED || kind == T_RELATIVE;
  int zone = kind == T_ZONED || kind == T_RELATIVE;
  Value day = date && kind != T_YEAR_MONTH ? temporal_number_field(value, "day", 1)
                                           : zx_undefined();
  Value era = t.calendar ? temporal_string_option(value, "era") : zx_undefined();
  Value era_year =
      t.calendar ? temporal_number_field(value, "eraYear", 0) : zx_undefined();
  Value clock[6];
  if (time) {
    const int order[] = {0, 4, 3, 1};
    for (int i = 0; i < 4; i++) {
      int slot = order[i];
      clock[slot] = temporal_number_field(value, temporal_clock_fields[slot], 0);
    }
  }
  Value month = date ? temporal_number_field(value, "month", 1) : zx_undefined();
  Value code = date ? zx_get(value, "monthCode") : zx_undefined();
  int code_month = 0, leap = 0;
  if (!absent(code)) {
    char buffer[8];
    const char *p = temporal_ascii(to_primitive(code, primitive_key, HINT_STRING),
                                   buffer, sizeof buffer);
    size_t length = strlen(p);
    leap = length == 4 && p[3] == 'L';
    if (p[0] != 'M' || length < 3 || p[1] < '0' || p[1] > '9' || p[2] < '0' ||
        p[2] > '9' || (length != 3 && !leap) || (!leap && !strcmp(p, "M00"))) {
      temporal_range("invalid month code");
    }
    code_month = (p[1] - '0') * 10 + p[2] - '0';
  }
  if (time) {
    clock[5] = temporal_number_field(value, "nanosecond", 0);
  }
  Value offset = zone ? zx_get(value, "offset") : zx_undefined();
  int64_t offset_ns = 0;
  if (!absent(offset)) {
    char text[40];
    const char *p = temporal_ascii(to_primitive(offset, primitive_key, HINT_STRING),
                                   text, sizeof text);
    offset_ns = iso_offset_ns(&p, 1);
    if (*p) {
      temporal_range("invalid offset");
    }
    supplied = 1;
  }
  if (time) {
    clock[2] = temporal_number_field(value, "second", 0);
  }
  if (zone && !base) {
    Value id = zx_get(value, "timeZone");
    if (kind == T_RELATIVE) {
      *zoned = !absent(id);
      kind = *zoned ? T_ZONED : T_DATE;
    }
    if (kind == T_ZONED) {
      iso_set_zone(&t, id);
    }
  }
  Value year = date ? temporal_number_field(value, "year", 0) : zx_undefined();
  if (t.calendar) {
    year = calendar_iso_year(t.calendar, era, era_year, year);
  }
  Value choice;
  Value mode =
      kind == T_ZONED ? temporal_zone_options(options, &choice) : zx_undefined();
  int reject = temporal_reject(options);
  if (date) {
    supplied |= !absent(day) || !absent(month) || !absent(code) || !absent(year);
    double d = zx_number(day), m = zx_number(month), y = zx_number(year);
    if (!base) {
      if (absent(year) && kind != T_MONTH_DAY) {
        type_error("year is required");
      }
      if (absent(month) && absent(code)) {
        type_error("month or monthCode is required");
      }
      if (absent(day) && kind != T_YEAR_MONTH) {
        type_error("day is required");
      }
    }
    if (!absent(year)) {
      /* For ISO month-days only leap status matters. Reduce before the
       * integer conversion so even a large finite year can constrain Feb 29. */
      if (kind == T_MONTH_DAY && !t.calendar) {
        y = fmod(y, 400);
      }
      if (y < -271821 || y > 275760) {
        temporal_range("Temporal component out of range");
      }
      t.date.year = (int)y;
    }
    if (!absent(code)) {
      if (leap || code_month < 1 || code_month > 12 ||
          (!absent(month) && m != code_month)) {
        temporal_range("invalid ISO month code");
      }
      t.date.month = code_month;
    } else if (!absent(month)) {
      if (reject && m > 12) {
        temporal_range("Temporal component out of range");
      }
      t.date.month = m > 12 ? 12 : (int)m;
    }
    int last = iso_days(t.date.year, t.date.month);
    if (kind == T_YEAR_MONTH) {
      t.date.day = 1;
    } else if (!absent(day)) {
      if (reject && d > last) {
        temporal_range("Temporal component out of range");
      }
      t.date.day = d > last ? last : (int)d;
    } else if (!reject && t.date.day > last) {
      t.date.day = last;
    }
    if (kind == T_YEAR_MONTH) {
      iso_validate_month(t.date);
    } else {
      iso_validate(t.date);
    }
    if (kind == T_MONTH_DAY) {
      t.date.year = 1972;
    }
  }
  if (time && kind != T_DATE) {
    for (int i = 0; i < 6; i++) {
      supplied |= !absent(clock[i]);
    }
    t.time = temporal_clock(clock, 6, reject, t.time);
  }
  if (kind == T_ZONED) {
    if (t.region) {
      iso_wall(&t, choice, base || !absent(offset),
               absent(offset) ? t.offset * NS_SECOND : offset_ns,
               base && absent(mode) ? zx("prefer") : mode, 0);
    } else if (!absent(offset)) {
      iso_resolve_offset(&t, offset_ns, base && absent(mode) ? zx("prefer") : mode);
    }
    iso_utc(t);
  }
  if (!supplied) {
    type_error("Temporal fields are required");
  }
  return t;
}

static IsoTime temporal_convert(int kind, Value value, Value options) {
  int source = temporal_kind(value);
  /* The overflow option is validated even when the input needs no
   * constraining. */
  if (source == kind) {
    if (kind == T_ZONED) {
      temporal_zone_options(options, NULL);
    }
    temporal_reject(options);
    return temporal_time(value);
  }
  if (source == T_ZONED && kind == T_INSTANT) {
    return iso_utc(temporal_time(value));
  }
  if (((source == T_ZONED || source == T_DATETIME) &&
       (kind == T_TIME || kind == T_DATE || kind == T_DATETIME)) ||
      (source == T_DATE && kind == T_DATETIME)) {
    temporal_reject(options);
    IsoTime t = temporal_time(value);
    t.region = t.utc = t.offset = 0;
    if (kind == T_DATE) {
      t.time = 0;
    } else if (kind == T_TIME) {
      t.date = (IsoDate){1972, 1, 1};
    }
    return t;
  }
  if (zxv_is_string(value)) {
    char text[1024];
    IsoTime t = iso_parse(temporal_ascii(value, text, sizeof text), kind, options);
    temporal_reject(options);
    temporal_limit(kind, &t);
    return t;
  }
  if (kind == T_INSTANT) {
    /* An instant has no fields. Any other object converts to a string. */
    Value text =
        object(value) ? to_primitive(value, primitive_key, HINT_STRING) : value;
    if (!zxv_is_string(text)) {
      type_error("expected an instant or ISO string");
    }
    return temporal_convert(kind, text, options);
  }
  IsoTime t = temporal_bag(kind, value, options, NULL, NULL);
  temporal_limit(kind, &t);
  return t;
}

static IsoTime temporal_from_iso(int kind, Value value) {
  return temporal_convert(kind, value, zx_undefined());
}

static Value temporal_new(int kind, const Value *args, int n) {
  if (kind == T_DURATION) {
    TemporalDuration d = {0};
    for (int i = 0; i < n && i < 10; i++) {
      if (!absent(args[i])) {
        double value = number_of(args[i]);
        if (!isfinite(value) || value != trunc(value)) {
          temporal_range("expected an integral duration field");
        }
        d.fields[i] = value + 0.0;
      }
    }
    duration_validate(&d);
    return temporal_create(kind, &d);
  }
  IsoTime t = {.date = {1972, 1, 1}};
  if (kind == T_INSTANT || kind == T_ZONED) {
    t = iso_instant(temporal_arg(args, n, 0));
    if (kind == T_ZONED) {
      Value zone = temporal_arg(args, n, 1);
      if (!zxv_is_string(zone)) {
        type_error("time zone identifier must be a string");
      }
      t.calendar = temporal_calendar(temporal_arg(args, n, 2), 0);
      char id[512];
      iso_zone(&t, temporal_ascii(zone, id, sizeof id));
      iso_project(&t);
    }
  } else if (kind == T_TIME) {
    t.time = temporal_clock(args, n, 1, 0);
  } else {
    int md = kind == T_MONTH_DAY, ym = kind == T_YEAR_MONTH;
    /* Convert in argument order. An omitted required field converts like
     * undefined. The optional reference year or day follows the calendar. */
    double year = md ? 1972 : temporal_truncated(temporal_arg(args, n, 0), 0);
    double month = temporal_truncated(temporal_arg(args, n, md ? 0 : 1), 0);
    double day = ym ? 1 : temporal_truncated(temporal_arg(args, n, md ? 1 : 2), 0);
    if (kind == T_DATETIME) {
      t.time = temporal_clock(args + 3, n - 3, 1, 0);
    }
    t.calendar = temporal_calendar(temporal_arg(args, n,
                                                kind == T_DATETIME ? 9
                                                : md || ym         ? 2
                                                                   : 3),
                                   0);
    Value reference = temporal_arg(args, n, 3);
    if (md && !absent(reference)) {
      year = temporal_truncated(reference, 0);
    } else if (ym && !absent(reference)) {
      day = temporal_truncated(reference, 0);
    }
    if (year < -271821 || year > 275760 || month < 1 || month > 12 || day < 1 ||
        day > 31) {
      temporal_range("Temporal component out of range");
    }
    t.date = (IsoDate){(int)year, (int)month, (int)day};
    if (ym) {
      iso_validate_month(t.date);
    } else {
      iso_validate(t.date);
    }
  }
  return temporal_create(kind, &t);
}

static int temporal_compare(IsoTime a, IsoTime b) {
  int days = iso_day(a.date) - iso_day(b.date);
  if (days) {
    return days < 0 ? -1 : 1;
  }
  return (a.time > b.time) - (a.time < b.time);
}

/* RoundTemporalInstant uses the positive rounding mode even before 1970.
 * For halfEven, instants count units from the epoch and wall clocks count
 * from local midnight. The day count matters for an odd number of steps. */
static void temporal_round(int kind, IsoTime *t, int64_t step, Value mode,
                           int nearest) {
  if (absent(mode)) {
    mode = zx(nearest ? "halfExpand" : "trunc");
  }
  if (kind == T_ZONED && t->region && step == NS_DAY) {
    IsoTime start = *t;
    iso_midnight(&start);
    int64_t elapsed = iso_elapsed(start, *t);
    if (temporal_round_up(mode, 0, 0, elapsed, iso_day_boundaries(*t)) && elapsed) {
      start.date = iso_date(iso_day(start.date) + 1);
      iso_midnight(&start);
    }
    *t = start;
    return;
  }
  int64_t lower = t->time / step, rem = t->time % step;
  int days = kind == T_INSTANT ? iso_day(t->date) : 0;
  int odd = (lower + (NS_DAY / step % 2) * days) & 1;
  int up = temporal_round_up(mode, 0, odd, rem, step);
  if (!rem) {
    return;
  }
  int64_t delta = (up ? step : 0) - rem;
  if (kind == T_TIME) {
    t->time = (t->time + delta) % NS_DAY;
  } else {
    iso_shift(t, delta);
    if (kind == T_ZONED && t->region) {
      iso_wall(t, zx_undefined(), 1, t->offset * NS_SECOND, zx("prefer"), 0);
    }
  }
  temporal_limit(kind, t);
  if (kind == T_ZONED || kind == T_INSTANT) {
    iso_utc(*t);
  }
}

/* fractionalSecondDigits is "auto" or a number that floors to 0 through 9.
 * It is validated even when smallestUnit decides the precision. */
static int temporal_fraction_digits(Value value) {
  if (absent(value)) {
    return -1;
  }
  if (!zxv_is_number(value)) {
    value = to_primitive(value, primitive_key, HINT_STRING);
    if (symbol(value)) {
      type_error("cannot convert a symbol to a string");
    }
    if (!named(zx_text(value), "auto")) {
      temporal_range("invalid fractionalSecondDigits");
    }
    return -1;
  }
  double digits = floor(zx_number(value));
  if (!(digits >= 0 && digits <= 9)) {
    temporal_range("fractionalSecondDigits out of range");
  }
  return (int)digits;
}

static Value temporal_string(Value value, Value options) {
  int kind = temporal_kind(value);
  IsoTime t = {0};
  TemporalDuration duration = {0};
  if (kind == T_DURATION) {
    duration = temporal_fields(value);
  } else {
    t = temporal_time(value);
  }
  int digits = -1, minute = 0, explicit_zone = 0;
  Value calendar = kind == T_TIME || kind == T_INSTANT || kind == T_DURATION
                       ? zx_undefined()
                       : temporal_string_option(options, "calendarName");
  Value display = zx_undefined(), name = zx_undefined();
  int show_calendar = named(calendar, "always") || named(calendar, "critical");
  if (!show_calendar && !absent(calendar) && !named(calendar, "auto") &&
      !named(calendar, "never")) {
    temporal_range("invalid calendarName");
  }
  if (kind == T_TIME || kind == T_DATETIME || kind == T_ZONED || kind == T_INSTANT ||
      kind == T_DURATION) {
    int precision =
        temporal_fraction_digits(temporal_option(options, "fractionalSecondDigits"));
    if (kind == T_ZONED) {
      display = temporal_string_option(options, "offset");
      if (!absent(display) && !named(display, "auto") && !named(display, "never")) {
        temporal_range("invalid offset display option");
      }
    }
    Value mode = temporal_string_option(options, "roundingMode");
    Value unit = temporal_string_option(options, "smallestUnit");
    Value zone =
        kind == T_INSTANT ? temporal_option(options, "timeZone") : zx_undefined();
    if (kind == T_ZONED) {
      name = temporal_string_option(options, "timeZoneName");
      if (!absent(name) && !named(name, "auto") && !named(name, "critical") &&
          !named(name, "never")) {
        temporal_range("invalid timeZoneName");
      }
    }
    /* Read the zone option before checking whether this unit can be displayed. */
    int64_t step = 1;
    if (!absent(unit)) {
      int index = temporal_unit(unit);
      if (index < 5 || (index == 5 && kind == T_DURATION)) {
        temporal_range("invalid smallestUnit for toString");
      }
      minute = index == 5;
      digits = (index - 6) * 3;
      step = temporal_sizes[index];
    } else if (precision >= 0) {
      digits = precision;
      for (int i = digits; i < 9; i++) {
        step *= 10;
      }
    }
    if (kind == T_DURATION) {
      return duration_string(&duration, digits, step,
                             absent(mode) ? zx("trunc") : mode);
    }
    temporal_round(kind, &t, step, mode, 0);
    if (!absent(zone)) {
      iso_set_zone(&t, zone);
      iso_project(&t);
      explicit_zone = 1;
    }
  }
  char out[640] = {0};
  size_t len = 0;
  show_calendar |= t.calendar && !named(calendar, "never");
  char suffix[24] = "";
  if (show_calendar) {
    snprintf(suffix, sizeof suffix, "[%su-ca=%s]",
             named(calendar, "critical") ? "!" : "", calendar_names[t.calendar]);
  }
  if (kind != T_TIME) {
    if (kind != T_MONTH_DAY || show_calendar || t.calendar) {
      int y = t.date.year;
      len = snprintf(out, sizeof out, y < 0 || y > 9999 ? "%+07d-" : "%04d-", y);
    }
    len += snprintf(out + len, sizeof out - len, "%02d", t.date.month);
    if (kind != T_YEAR_MONTH || show_calendar || t.calendar) {
      len += snprintf(out + len, sizeof out - len, "-%02d", t.date.day);
    }
    if (kind == T_DATE || kind == T_YEAR_MONTH || kind == T_MONTH_DAY) {
      snprintf(out + len, sizeof out - len, "%s", suffix);
      return zx(out);
    }
    out[len++] = 'T';
  }
  len += snprintf(out + len, sizeof out - len, "%02d:%02d", (int)(t.time / NS_HOUR),
                  (int)(t.time / NS_MINUTE % 60));
  if (!minute) {
    char tail[16];
    temporal_fraction_text(tail, (int)(t.time % NS_SECOND), digits);
    len += snprintf(out + len, sizeof out - len, ":%02d%s",
                    (int)(t.time / NS_SECOND % 60), tail);
  }
  if (kind == T_INSTANT) {
    if (explicit_zone) {
      iso_offset_text(out + len, iso_minute_offset(t.offset));
    } else {
      strcpy(out + len, "Z");
    }
  }
  if (kind == T_ZONED) {
    char offset[16];
    iso_offset_text(offset, iso_minute_offset(t.offset));
    if (!named(display, "never")) {
      len += snprintf(out + len, sizeof out - len, "%s", offset);
    }
    if (!named(name, "never")) {
      char key[512];
      const char *id = t.region ? temporal_ascii(zx_get(t.zone, "key"), key, sizeof key)
                                : (t.utc ? "UTC" : offset);
      len += snprintf(out + len, sizeof out - len, "[%s%s]",
                      named(name, "critical") ? "!" : "", id);
    }
  }
  if (show_calendar) {
    snprintf(out + len, sizeof out - len, "%s", suffix);
  }
  return zx(out);
}

/* Whole calendar months are applied before weeks and days. Only the clock
 * remainder crosses midnight, so even the largest valid instants fit. */
static IsoTime temporal_add(int kind, IsoTime t, const TemporalDuration *d,
                            int subtract, Value options) {
  int sign = subtract ? -1 : 1;
  int reject = kind != T_INSTANT && kind != T_TIME && temporal_reject(options);
  if (kind == T_YEAR_MONTH) {
    for (int i = 2; i < 10; i++) {
      if (d->fields[i]) {
        temporal_range("year-month arithmetic requires years or months");
      }
    }
  }
  if (kind == T_INSTANT && duration_largest(d) < 4) {
    temporal_range("instant arithmetic requires time units");
  }
  Span ns = duration_ns(d, 4);
  int64_t rem = sign * ns.ns;
  if (kind == T_TIME) {
    t.time = (t.time + NS_DAY + rem) % NS_DAY;
    return t;
  }
  int64_t days = sign * (ns.days + (int64_t)d->fields[2] * 7 + (int64_t)d->fields[3]);
  int64_t months = sign * ((int64_t)d->fields[0] * 12 + (int64_t)d->fields[1]);
  if (kind == T_YEAR_MONTH) {
    t.date.day = duration_sign(d) * sign < 0 ? iso_days(t.date.year, t.date.month) : 1;
    iso_validate(t.date);
  }
  IsoDate anchor = iso_add_months(t.date, months);
  if (reject && kind != T_YEAR_MONTH && anchor.day != t.date.day) {
    temporal_range("day outside destination month");
  }
  if (kind == T_ZONED && t.region) {
    // Calendar units keep the wall clock. Clock units measure elapsed time.
    int64_t calendar_days = days - sign * ns.days;
    if (months || calendar_days) {
      t.date = iso_date(iso_day(anchor) + calendar_days);
      iso_compatible(&t);
    }
    IsoTime instant = iso_utc(t);
    t.date = iso_date(iso_day(instant.date) + sign * ns.days);
    t.time = instant.time;
    iso_shift(&t, rem);
    iso_project(&t);
    iso_utc(t);
    return t;
  }
  if (kind != T_DATE && kind != T_YEAR_MONTH) {
    t.time += rem;
    if (t.time < 0) {
      days--;
      t.time += NS_DAY;
    } else if (t.time >= NS_DAY) {
      days++;
      t.time -= NS_DAY;
    }
  }
  t.date = iso_date(iso_day(anchor) + days);
  if (kind == T_YEAR_MONTH) {
    t.date.day = 1;
  }
  if (kind == T_INSTANT || kind == T_ZONED) {
    iso_utc(t);
  }
  return t;
}

static int temporal_increment(Value options) {
  Value value = temporal_option(options, "roundingIncrement");
  return absent(value) ? 1 : temporal_int(value, 1, 1000000000);
}

static int64_t temporal_round_step(int unit, int n) {
  if (unit < 4 || n >= temporal_limits[unit - 4] || temporal_limits[unit - 4] % n) {
    temporal_range("invalid rounding increment");
  }
  return n * temporal_sizes[unit];
}

/* Count whole ISO months before constraining the day. January 31 through
 * February 29 is 29 days, even though adding one month also reaches it. */
static int temporal_months(IsoTime start, IsoTime end, int direction) {
  int months =
      (end.date.year - start.date.year) * 12 + end.date.month - start.date.month;
  int days = end.date.day - start.date.day;
  if (months &&
      (days * direction < 0 || (!days && (end.time - start.time) * direction < 0))) {
    months -= direction;
  }
  return months;
}

static Span temporal_distance(IsoTime start, IsoTime end) {
  return span_of(iso_day(end.date) - iso_day(start.date),
                 end.time - start.time + (start.offset - end.offset) * NS_SECOND);
}

/* The full range of day increments cannot be represented in int64 nanoseconds.
 * For zoned days compare the two local boundaries on the instant timeline. */
static Span temporal_round_days(Span elapsed, const IsoTime *zone, IsoTime end,
                                int increment, Value mode, int since) {
  int direction = span_sign(elapsed);
  int64_t days = elapsed.days;
  if (zone) {
    int64_t rest;
    direction = span_sign(temporal_distance(*zone, end));
    days = duration_whole_days(*zone, end, direction, &rest);
  }
  int64_t count = days / increment;
  int64_t lower = count * increment;
  int64_t upper = lower + direction * increment;
  Span before = zone ? temporal_distance(duration_day_anchor(*zone, (int)lower), end)
                     : span_add(elapsed, span_of(-lower, 0));
  Span after = zone ? temporal_distance(duration_day_anchor(*zone, (int)upper), end)
                    : span_add(elapsed, span_of(-upper, 0));
  int comparison = span_compare(span_magnitude(before), span_magnitude(after));
  int up = temporal_round_direction(mode, since ? direction > 0 : direction < 0,
                                    count % 2 != 0, comparison);
  days = up && span_sign(before) ? upper : lower;
  return span_of(since ? -days : days, 0);
}

/* Construct each endpoint from the receiver. Repeated month additions would
 * drift at short months, and a zoned calendar week need not last 168 hours. */
static IsoTime temporal_boundary(IsoTime start, int64_t months, int64_t weeks) {
  if (months || weeks) {
    start.date = iso_add_months(start.date, months);
    start.date = iso_date(iso_day(start.date) + 7 * weeks);
    if (start.region) {
      iso_compatible(&start);
    }
  }
  return start;
}

static Value temporal_round_calendar(IsoTime start, IsoTime end, int largest,
                                     int smallest, int increment, Value mode,
                                     int since) {
  int direction = span_sign(temporal_distance(start, end));
  int sign = since ? -1 : 1;
  int months = largest < 2 ? temporal_months(start, end, direction) : 0;
  int base = 0;
  int64_t count;
  if (smallest == 2) {
    base = months;
    int days = iso_day(end.date) - iso_day(iso_add_months(start.date, base));
    count = days / 7;
    if (count &&
        span_sign(temporal_distance(temporal_boundary(start, base, count), end)) *
                direction <
            0) {
      count -= direction;
    }
  } else if (smallest == 1) {
    base = largest == 0 ? months / 12 * 12 : 0;
    count = months - base;
  } else {
    count = months / 12;
  }
  int factor = smallest == 0 ? 12 : smallest == 1 ? 1 : 0;
  count = count / increment * increment;
  IsoTime near = temporal_boundary(start, base + count * factor, factor ? 0 : count);
  Span rest = span_magnitude(temporal_distance(near, end));
  int comparison = -1, at_next = 0;
  int64_t next = count + direction * increment;
  if (span_sign(rest)) {
    IsoTime far = temporal_boundary(start, base + next * factor, factor ? 0 : next);
    /* Constraining a short month can put its last day just before the
     * destination, for example January 31 plus a month and ten hours. */
    if (factor && span_sign(temporal_distance(far, end)) == direction) {
      count = next;
      rest = span_magnitude(temporal_distance(far, end));
      next += direction * increment;
      far = temporal_boundary(start, base + next * factor, 0);
    }
    Span remaining = span_magnitude(temporal_distance(far, end));
    comparison = span_compare(rest, remaining);
    at_next = !span_sign(remaining);
  }
  int up = temporal_round_direction(mode, sign * direction < 0,
                                    count / increment % 2 != 0, comparison);
  if (span_sign(rest) && (up || at_next)) {
    count = next;
  }
  TemporalDuration result = {0};
  if (smallest == 2) {
    result.fields[2] = sign * count;
  } else if (smallest == 1 && largest == 0 && (count >= 12 || count <= -12)) {
    /* A month increment can jump past the next year boundary. */
    months = base + 12 * direction;
  } else {
    months = (int)(base + factor * count);
  }
  if (largest == 0) {
    result.fields[0] = sign * (months / 12);
    months %= 12;
  }
  result.fields[1] = sign * months;
  return temporal_create(T_DURATION, &result);
}

/* Only whole local days can become weeks, months or years. In particular,
 * 24 elapsed hours can still be a clock remainder during a backward shift. */
static TemporalDuration temporal_zoned_balance(IsoTime start, int64_t days, Span clock,
                                               int largest, int since) {
  TemporalDuration result = duration_balance(clock, 4);
  int sign = since ? -1 : 1;
  if (largest < 2 && days) {
    IsoTime anchor = start;
    anchor.date = iso_date(iso_day(start.date) + days);
    int months = temporal_months(start, anchor, days < 0 ? -1 : 1);
    days = iso_day(anchor.date) - iso_day(iso_add_months(start.date, months));
    if (!largest) {
      result.fields[0] = sign * (months / 12);
      months %= 12;
    }
    result.fields[1] = sign * months;
  } else if (largest == 2) {
    result.fields[2] = sign * (days / 7);
    days %= 7;
  }
  result.fields[3] = sign * days;
  return result;
}

/* A zoned duration counts whole local days separately. Only the clock
 * remainder determines parity when a tie rounds to an even multiple. */
static TemporalDuration temporal_round_zoned(IsoTime start, IsoTime end, int largest,
                                             int smallest, int increment, Value mode,
                                             int since) {
  if (absent(mode)) {
    mode = zx("trunc");
  }
  if (smallest == 3) {
    Span rounded =
        temporal_round_days(span_of(0, 0), &start, end, increment, mode, since);
    return temporal_zoned_balance(start, since ? -rounded.days : rounded.days,
                                  span_of(0, 0), largest, since);
  }
  int direction = temporal_compare(iso_utc(end), iso_utc(start));
  int64_t rest;
  int days = duration_whole_days(start, end, direction, &rest);
  int64_t step = temporal_round_step(smallest, increment);
  Span rounded = duration_round_ns(span_of(0, since ? -rest : rest), step, mode);
  if (direction && (smallest != 9 || increment != 1)) {
    IsoTime anchor = duration_day_anchor(start, days);
    IsoTime next = duration_day_anchor(start, days + direction);
    Span day = temporal_distance(anchor, next);
    if (span_compare(span_magnitude(rounded), span_magnitude(day)) >= 0) {
      days += direction;
      rounded = span_add(rounded, since ? day : span_negate(day));
    }
  }
  return temporal_zoned_balance(start, days, rounded, largest, since);
}

static Value temporal_difference(int kind, IsoTime start, IsoTime end, Value options,
                                 int since) {
  if (start.calendar != end.calendar) {
    temporal_range("calendar mismatch in Temporal difference");
  }
  int smallest = kind == T_DATE ? 3 : kind == T_YEAR_MONTH ? 1 : 9;
  int largest = kind == T_INSTANT                      ? 6
                : kind == T_YEAR_MONTH                 ? 0
                : kind == T_DATE || kind == T_DATETIME ? 3
                                                       : 4;
  Value unit = temporal_string_option(options, "largestUnit");
  int increment = temporal_increment(options);
  Value mode = temporal_string_option(options, "roundingMode");
  Value small = temporal_string_option(options, "smallestUnit");
  if (!absent(small)) {
    smallest = temporal_unit(small);
  }
  if (!absent(unit) && !named(unit, "auto")) {
    largest = temporal_unit(unit);
  } else if (largest > smallest) {
    largest = smallest;
  }
  if (largest > smallest || ((kind == T_INSTANT || kind == T_TIME) && largest < 4) ||
      (kind == T_DATE && smallest > 3) || (kind == T_YEAR_MONTH && smallest > 1)) {
    temporal_range("invalid difference units");
  }
  if (kind == T_ZONED) {
    if (largest < 4 && !iso_same_zone(start, end)) {
      temporal_range("calendar differences require the same time zone");
    }
    if (largest <= 3 && smallest >= 3) {
      TemporalDuration rounded =
          temporal_round_zoned(start, end, largest, smallest, increment, mode, since);
      return temporal_create(T_DURATION, &rounded);
    }
    if (largest >= 4) {
      start = iso_utc(start);
      end = iso_utc(end);
    }
  }
  if (kind == T_YEAR_MONTH) {
    start.date.day = end.date.day = 1;
    if (temporal_compare(start, end)) {
      iso_validate(start.date);
      iso_validate(end.date);
    }
  }
  if (smallest < 3) {
    return temporal_round_calendar(start, end, largest, smallest, increment,
                                   absent(mode) ? zx("trunc") : mode, since);
  }
  IsoDate origin = start.date;
  int months = 0;
  if (largest < 2) {
    months = temporal_months(start, end, temporal_compare(end, start));
    start.date = iso_add_months(start.date, months);
  }
  int days = iso_day(end.date) - iso_day(start.date);
  Span ns = span_of(days, end.time - start.time);
  if (absent(mode)) {
    mode = zx("trunc");
  }
  if (since) {
    months = -months;
  }
  if (smallest == 3) {
    ns = temporal_round_days(ns, NULL, end, increment, mode, since);
  } else {
    int64_t step = temporal_round_step(smallest, increment);
    ns = duration_round_ns(since ? span_negate(ns) : ns, step, mode);
  }
  /* A rounded clock remainder can carry the last day into a new month.
   * Compare against the boundary from the original date to preserve its day. */
  if (largest < 2 && llabs(ns.days) > abs(days)) {
    int sign = since ? -1 : 1;
    int direction = span_sign(ns);
    int next = sign * (months + direction);
    int length = iso_day(iso_add_months(origin, next)) - iso_day(start.date);
    if (llabs(ns.days) >= abs(length)) {
      months += direction;
      ns = span_of(ns.days - sign * length, ns.ns);
    }
  }
  TemporalDuration d = duration_balance(ns, largest < 2 ? 3 : largest);
  if (largest == 0) {
    d.fields[0] = months / 12;
    months %= 12;
  }
  d.fields[1] = months;
  return temporal_create(T_DURATION, &d);
}

static Value temporal_duration_method(const TemporalDuration *d, Value name,
                                      Value arg) {
  if (named(name, "total")) {
    return duration_total(d, arg);
  }
  TemporalDuration result = *d;
  if (named(name, "with")) {
    result = duration_fields_from(arg, result);
  } else if (named(name, "abs") || named(name, "negated")) {
    for (int i = 0; i < 10; i++) {
      result.fields[i] = named(name, "abs") ? fabs(d->fields[i]) : -d->fields[i] + 0.0;
    }
  } else if (named(name, "round")) {
    int direct = zxv_is_string(arg);
    if (absent(arg)) {
      type_error("rounding options are required");
    }
    Value options = direct ? zx_undefined() : arg;
    Value large = temporal_string_option(options, "largestUnit");
    DurationRelative relative = duration_relative(options);
    int increment = temporal_increment(options);
    Value mode = temporal_string_option(options, "roundingMode");
    Value small = direct ? arg : temporal_string_option(options, "smallestUnit");
    if (absent(small) && absent(large)) {
      temporal_range("a rounding unit is required");
    }
    int smallest = absent(small) ? 9 : temporal_unit(small);
    int largest = duration_largest(d);
    if (!absent(large) && !named(large, "auto")) {
      largest = temporal_unit(large);
    } else if (smallest < largest) {
      largest = smallest;
    }
    if (largest > smallest || (smallest <= 3 && largest != smallest && increment > 1)) {
      temporal_range("invalid rounding units");
    }
    if (absent(mode)) {
      mode = zx("halfExpand");
    }
    if (smallest < 3 && relative.present) {
      IsoTime end = temporal_add(relative.zoned ? T_ZONED : T_DATETIME, relative.start,
                                 d, 0, zx_undefined());
      return temporal_round_calendar(relative.start, end, largest, smallest, increment,
                                     mode, 0);
    }
    if (relative.zoned && largest <= 3) {
      IsoTime end = temporal_add(T_ZONED, relative.start, d, 0, zx_undefined());
      result = temporal_round_zoned(relative.start, end, largest, smallest, increment,
                                    mode, 0);
      duration_validate(&result);
      return temporal_create(T_DURATION, &result);
    }
    Span ns = duration_relative_ns(d, relative, largest);
    if (smallest == 3) {
      ns = temporal_round_days(ns, NULL, relative.start, increment, mode, 0);
    } else {
      ns = duration_round_ns(ns, temporal_round_step(smallest, increment), mode);
    }
    if (largest < 2) {
      /* Find the last whole month from the original anchor. Adding each
       * month in turn would drift for dates at the end of the month. */
      IsoDate start = relative.start.date;
      int64_t days = ns.days;
      IsoDate end = iso_date(iso_day(start) + days);
      int months = (end.year - start.year) * 12 + end.month - start.month;
      int anchor = iso_day(iso_add_months(start, months)) - iso_day(start);
      if ((anchor - days) * duration_sign(d) > 0) {
        months -= duration_sign(d);
        anchor = iso_day(iso_add_months(start, months)) - iso_day(start);
      }
      ns = span_of(ns.days - anchor, ns.ns);
      result = duration_balance(ns, 3);
      if (!largest) {
        result.fields[0] = months / 12;
        months %= 12;
      }
      result.fields[1] = months;
    } else {
      result = duration_balance(ns, largest);
    }
    duration_validate(&result);
  } else {
    TemporalDuration other = duration_from(arg);
    result = duration_add(d, &other, named(name, "subtract"));
  }
  return temporal_create(T_DURATION, &result);
}

/* Short English duration units, with the sign on the first displayed field. */
static Value duration_locale(TemporalDuration d, int british) {
  static const char *const units[] = {"yr",  "mth", "wk", "day", "hr",
                                      "min", "sec", "ms", "μs",  "ns"};
  char out[512];
  size_t used = 0;
  for (int i = 0; i < 10; i++) {
    double value = d.fields[i];
    if (value == 0) {
      continue;
    }
    int plural = fabs(value) != 1 && (i < 4 || (british && i < 7));
    int length =
        snprintf(out + used, sizeof out - used, "%s%.0f %s%s", used ? ", " : "",
                 used ? fabs(value) : value, units[i], plural ? "s" : "");
    if (length < 0 || (size_t)length >= sizeof out - used) {
      temporal_range("duration text too long");
    }
    used += length;
  }
  return zxv_string_from_utf8(out, used);
}

/* Plain fields are wall time. Format them in UTC so neither local offsets
 * nor daylight saving changes shift the supplied hour or date. */
static Value temporal_locale(int kind, Value self, Value locale, Value options) {
  if (kind == T_DURATION) {
    if (zxv_value_type(locale) == ZXV_ARRAY) {
      locale = zx_get(locale, 0);
    }
    return duration_locale(temporal_fields(self), named(locale, "en-GB"));
  }
  IsoTime t = temporal_time(self);
  int partial = kind == T_MONTH_DAY || kind == T_YEAR_MONTH;
  int fields = kind == T_TIME              ? NEEDS_TIME
               : kind == T_DATE || partial ? NEEDS_DATE
                                           : NEEDS_DATE | NEEDS_TIME;
  Value format =
      date_format(locale, options, fields, fields | (kind == T_ZONED ? NEEDS_ZONE : 0));
  Value calendar = zx_get(zx_get(format, 1), "calendar");
  if ((partial || t.calendar) && !named(calendar, calendar_names[t.calendar])) {
    temporal_range("mismatched calendars");
  }
  if (partial) {
    // Restrict the resolved date pattern to the two fields the value owns.
    Value skeleton = zx_get(format, 4);
    char marks[64];
    int used = 0;
    for (int i = 0; i < zx_length(skeleton) && used < 63; i++) {
      int c = zx_char_code(skeleton, i);
      if (c == 'M' || c == 'L' || c == (kind == T_MONTH_DAY ? 'd' : 'y')) {
        marks[used++] = (char)c;
      }
    }
    marks[used] = 0;
    if (!used) {
      type_error("no matching date fields");
    }
    zx_set(format, 2, zxv_locale(DATA_PATTERN, zx_list(zx_get(format, 0), marks)));
  }
  if (kind == T_ZONED) {
    char offset[16];
    iso_offset_text(offset, t.offset);
    zx_set(format, 3,
           t.region ? zx_get(t.zone, "key")
           : t.utc  ? zx("UTC")
                    : zxv_concat(zx("GMT"), zx(offset)));
    t = iso_utc(t);
  } else if (kind != T_INSTANT) {
    zx_set(format, 3, "UTC");
  }
  return date_text(format, iso_day(t.date) * 86400000.0 + t.time / 1000000);
}

static Value temporal_method(int kind, Value self, Value name, const Value *args,
                             int n) {
  Value arg = temporal_arg(args, n, 0);
  if (named(name, "toLocaleString")) {
    return temporal_locale(kind, self, arg, temporal_arg(args, n, 1));
  }
  if (named(name, "toString") || named(name, "toJSON")) {
    return temporal_string(self, named(name, "toString") ? arg : zx_undefined());
  }
  if (named(name, "valueOf")) {
    type_error("cannot convert a Temporal value to a number");
  }
  if (kind == T_DURATION) {
    TemporalDuration d = temporal_fields(self);
    return temporal_duration_method(&d, name, arg);
  }
  IsoTime t = temporal_time(self);
  if (named(name, "equals")) {
    IsoTime b = temporal_from_iso(kind, arg);
    return zxv_boolean(
        !temporal_compare(t, b) && t.calendar == b.calendar &&
        (kind != T_ZONED || (iso_same_zone(t, b) && t.offset == b.offset)));
  }
  if (named(name, "since") || named(name, "until")) {
    IsoTime b = temporal_from_iso(kind, arg);
    return temporal_difference(kind, t, b, temporal_arg(args, n, 1),
                               named(name, "since"));
  }
  if (named(name, "add") || named(name, "subtract")) {
    TemporalDuration d = duration_from(arg);
    t = temporal_add(kind, t, &d, named(name, "subtract"), temporal_arg(args, n, 1));
  } else if (named(name, "with")) {
    t = temporal_bag(kind, arg, temporal_arg(args, n, 1), &t, NULL);
  } else if (named(name, "withCalendar")) {
    if (absent(arg)) {
      type_error("calendar is required");
    }
    t.calendar = temporal_calendar(arg, 1);
  } else if (named(name, "withPlainTime") ||
             (named(name, "toPlainDateTime") && kind == T_DATE)) {
    t.time = absent(arg) ? 0 : temporal_from_iso(T_TIME, arg).time;
    if (kind == T_ZONED) {
      iso_compatible(&t);
      iso_utc(t);
    } else {
      kind = T_DATETIME;
    }
  } else if (named(name, "toZonedDateTime")) {
    Value zone = arg;
    if (kind == T_DATE && object(arg) && temporal_kind(arg) != T_ZONED) {
      zone = zx_get(arg, "timeZone");
      Value clock = zx_get(arg, "plainTime");
      if (!absent(clock)) {
        t.time = temporal_from_iso(T_TIME, clock).time;
      }
    }
    iso_set_zone(&t, zone);
    if (kind == T_DATETIME) {
      Value choice = temporal_disambiguation(temporal_arg(args, n, 1));
      iso_wall(&t, choice, 0, 0, zx_undefined(), 0);
    } else {
      iso_compatible(&t);
    }
    iso_utc(t);
    kind = T_ZONED;
  } else if (named(name, "getTimeZoneTransition")) {
    Value direction =
        zxv_is_string(arg) ? arg : temporal_string_option(arg, "direction");
    if (absent(arg)) {
      type_error("transition direction is required");
    }
    if (!named(direction, "next") && !named(direction, "previous")) {
      temporal_range("invalid transition direction");
    }
    if (!t.region) {
      return zx_null();
    }
    int next = named(direction, "next");
    iso_load_zone(&t);
    double seconds = iso_seconds(t) - t.offset;
    double at =
        tz_transition(t.zone, seconds + (!next && t.time % NS_SECOND ? 1 : 0), next);
    if (!(fabs(at) <= 8640000000000.0)) {
      return zx_null();
    }
    double days = floor(at / 86400);
    t.date = iso_date((int64_t)days);
    t.time = (int64_t)(at - days * 86400) * NS_SECOND;
    iso_project(&t);
  } else if (named(name, "toPlainYearMonth")) {
    t.date.day = 1;
    kind = T_YEAR_MONTH;
  } else if (named(name, "toPlainMonthDay")) {
    t.date.year = 1972;
    kind = T_MONTH_DAY;
  } else if (named(name, "toPlainDate") &&
             (kind == T_MONTH_DAY || kind == T_YEAR_MONTH)) {
    if (!object(arg)) {
      type_error("expected date fields");
    }
    const char *key = kind == T_MONTH_DAY ? "year" : "day";
    Value field;
    if (kind == T_MONTH_DAY && t.calendar) {
      Value era = temporal_string_option(arg, "era");
      Value era_year = temporal_number_field(arg, "eraYear", 0);
      field = calendar_iso_year(t.calendar, era, era_year,
                                temporal_number_field(arg, "year", 0));
    } else {
      field = zx_get(arg, key);
    }
    if (absent(field)) {
      type_error("missing date field");
    }
    if (kind == T_MONTH_DAY) {
      t.date.year = temporal_int(field, -271821, 275760);
    } else {
      t.date.day = temporal_component(field, 1, 31, 0);
    }
    int last = iso_days(t.date.year, t.date.month);
    if (t.date.day > last) {
      t.date.day = last;
    }
    iso_validate(t.date);
    kind = T_DATE;
  } else if (named(name, "round")) {
    int direct = zxv_is_string(arg);
    if (absent(arg)) {
      type_error("rounding options are required");
    }
    Value options = direct ? zx_undefined() : arg;
    int increment = temporal_increment(options);
    Value mode = temporal_string_option(options, "roundingMode");
    Value small = direct ? arg : temporal_string_option(options, "smallestUnit");
    if (absent(small)) {
      temporal_range("missing required Temporal unit");
    }
    int unit = temporal_unit(small);
    if (unit < 3 || (unit == 3 && (kind == T_TIME || kind == T_INSTANT))) {
      temporal_range("invalid rounding unit");
    }
    int max = kind == T_INSTANT ? (int)fmin(1000000000, NS_DAY / temporal_sizes[unit])
              : unit == 3       ? 1
                                : temporal_limits[unit - 4];
    if (increment > max ||
        (kind == T_INSTANT ? (NS_DAY / temporal_sizes[unit]) % increment
                           : max % increment || (max > 1 && increment == max))) {
      temporal_range("invalid rounding increment");
    }
    if (kind == T_ZONED && unit == 3) {
      iso_day_boundaries(t);
    }
    temporal_round(kind, &t, increment * temporal_sizes[unit], mode, 1);
  } else if (named(name, "startOfDay")) {
    iso_midnight(&t);
    iso_utc(t);
  } else if (named(name, "toInstant")) {
    kind = T_INSTANT;
    t = iso_utc(t);
  } else if (named(name, "withTimeZone") || named(name, "toZonedDateTimeISO")) {
    t = iso_utc(t);
    iso_set_zone(&t, arg);
    iso_project(&t);
    kind = T_ZONED;
  } else {
    t.region = t.utc = t.offset = 0;
    if (named(name, "toPlainDate")) {
      kind = T_DATE;
      t.time = 0;
    } else if (named(name, "toPlainTime")) {
      kind = T_TIME;
      t.date = (IsoDate){1972, 1, 1};
    } else {
      kind = T_DATETIME;
    }
  }
  return temporal_create(kind, &t);
}

static Value temporal_field(int kind, Value self, Value key) {
  if (kind == T_DURATION) {
    TemporalDuration d = temporal_fields(self);
    for (int i = 0; i < 10; i++) {
      if (named(key, duration_fields[i])) {
        return zxv_number(d.fields[i]);
      }
    }
    if (named(key, "blank")) {
      return zxv_boolean(!duration_sign(&d));
    }
    return zxv_number(duration_sign(&d));
  }
  IsoTime t = temporal_time(self);
  IsoDate date = t.date;
  if (named(key, "calendarId")) {
    return zx(calendar_names[t.calendar]);
  }
  if (named(key, "era") || named(key, "eraYear")) {
    if (!t.calendar) {
      return zx_undefined();
    }
    int era_year;
    const char *era = calendar_era(t.calendar, date, &era_year);
    return named(key, "era") ? zx(era) : zxv_number(era_year);
  }
  if (named(key, "year")) {
    return zxv_number(date.year - calendar_epoch(t.calendar));
  }
  if (named(key, "month")) {
    return zxv_number(date.month);
  }
  if (named(key, "day")) {
    return zxv_number(date.day);
  }
  if (named(key, "monthCode")) {
    char code[16];
    snprintf(code, sizeof code, "M%02d", date.month);
    return zx(code);
  }
  if (named(key, "dayOfYear")) {
    return zxv_number(iso_day(date) - iso_january(date.year) + 1);
  }
  if (named(key, "dayOfWeek")) {
    return zxv_number(((iso_day(date) + 3) % 7 + 7) % 7 + 1);
  }
  if (named(key, "yearOfWeek") || named(key, "weekOfYear")) {
    if (t.calendar != CAL_ISO) {
      return zx_undefined();
    }
    // The Thursday of an ISO week is always in its week-numbering year.
    int day = iso_day(date);
    int thursday = day + 3 - ((day + 3) % 7 + 7) % 7;
    int year = date.year;
    if (thursday < iso_january(year)) {
      year--;
    } else if (thursday >= iso_january(year + 1)) {
      year++;
    }
    return zxv_number(
        named(key, "yearOfWeek") ? year : (thursday - iso_january(year)) / 7 + 1);
  }
  if (named(key, "daysInWeek")) {
    return zxv_number(7);
  }
  if (named(key, "daysInMonth")) {
    return zxv_number(iso_days(date.year, date.month));
  }
  if (named(key, "monthsInYear")) {
    return zxv_number(12);
  }
  if (named(key, "inLeapYear")) {
    return zxv_boolean(iso_leap(date.year));
  }
  if (named(key, "daysInYear")) {
    return zxv_number(365 + iso_leap(date.year));
  }
  if (named(key, "hoursInDay")) {
    return zxv_number((double)iso_day_boundaries(t) / NS_HOUR);
  }
  for (int i = 0; i < 6; i++) {
    if (named(key, temporal_clock_fields[i])) {
      return zxv_number((double)(t.time / temporal_sizes[i + 4] % temporal_limits[i]));
    }
  }
  if (named(key, "offsetNanoseconds")) {
    return zxv_number((double)(t.offset * NS_SECOND));
  }
  if (named(key, "timeZoneId") || named(key, "offset")) {
    if (named(key, "timeZoneId") && t.region) {
      return zx_get(t.zone, "key");
    }
    if (named(key, "timeZoneId") && t.utc) {
      return zx("UTC");
    }
    char offset[16];
    iso_offset_text(offset, t.offset);
    return zx(offset);
  }
  if (named(key, "epochNanoseconds")) {
    return iso_epoch(t);
  }
  if (named(key, "epochMilliseconds")) {
    t = iso_utc(t);
    return zxv_number((double)((int64_t)iso_day(t.date) * 86400000 + t.time / 1000000));
  }
  return zx_undefined();
}

/* CONTEXT is [kind, name]; ARGS is [receiver, ...arguments]. */
static Value temporal_static(Value context, Value call) {
  Value args[3];
  int n = copy_arguments(args, 3, call, 1), kind = integer(zx_get(context, 0));
  Value method = zx_get(context, 1), first = temporal_arg(args, n, 0);
  if (named(method, "fromEpochNanoseconds")) {
    IsoTime t = iso_instant(first);
    return temporal_create(T_INSTANT, &t);
  }
  if (named(method, "fromEpochMilliseconds")) {
    double ms = number_of(first);
    if (!isfinite(ms) || trunc(ms) != ms || fabs(ms) > 8640000000000000.0) {
      temporal_range("invalid epoch milliseconds");
    }
    IsoTime t = {.date = iso_date((int64_t)floor(ms / 86400000)), .utc = 1};
    iso_shift(&t, (int64_t)(ms - floor(ms / 86400000) * 86400000) * 1000000);
    return temporal_create(T_INSTANT, &t);
  }
  if (kind == T_DURATION) {
    TemporalDuration d = duration_from(first);
    if (named(method, "compare")) {
      TemporalDuration other = duration_from(temporal_arg(args, n, 1));
      return zxv_number(duration_compare(&d, &other, temporal_arg(args, n, 2)));
    }
    return temporal_create(kind, &d);
  }
  Value options = named(method, "from") && kind != T_INSTANT ? temporal_arg(args, n, 1)
                                                             : zx_undefined();
  IsoTime a = temporal_convert(kind, first, options);
  if (named(method, "compare")) {
    IsoTime b = temporal_from_iso(kind, temporal_arg(args, n, 1));
    if (kind == T_ZONED) {
      a = iso_utc(a);
      b = iso_utc(b);
    }
    return zxv_number(temporal_compare(a, b));
  }
  return temporal_create(kind, &a);
}

/* CONTEXT is [kind, name, is a getter]; ARGS is [receiver, ...arguments]. */
static Value temporal_member(Value context, Value call) {
  int kind = integer(zx_get(context, 0));
  Value self = zx_get(call, 0), name = zx_get(context, 1);
  if (temporal_kind(self) != kind) {
    type_error("incompatible Temporal receiver");
  }
  if (zx_truth(zx_get(context, 2))) {
    return temporal_field(kind, self, name);
  }
  Value args[2];
  int n = copy_arguments(args, 2, call, 1);
  return temporal_method(kind, self, name, args, n);
}

/* The arguments a method needs before the optional ones. */
static int temporal_length(int kind, const char *name) {
  static const char *const needed[] = {"add",
                                       "subtract",
                                       "with",
                                       "until",
                                       "since",
                                       "equals",
                                       "round",
                                       "withCalendar",
                                       "withTimeZone",
                                       "toZonedDateTime",
                                       "total",
                                       "getTimeZoneTransition",
                                       "toZonedDateTimeISO"};
  for (int i = 0; i < (int)(sizeof needed / sizeof *needed); i++) {
    if (!strcmp(needed[i], name)) {
      return 1;
    }
  }
  return !strcmp(name, "toPlainDate") && (kind == T_MONTH_DAY || kind == T_YEAR_MONTH);
}

static void temporal_properties(Value proto, int kind, int accessor,
                                const char *names) {
  while (*names) {
    char name[32], label[40];
    int length = (int)strcspn(names, " ");
    memcpy(name, names, (size_t)length);
    name[length] = 0;
    snprintf(label, sizeof label, "%s%s", accessor ? "get " : "", name);
    Value context = zx_list(kind, name, accessor);
    Value member = zxv_bind_receiver(temporal_member, context, zx(label),
                                     zx(accessor ? 0 : temporal_length(kind, name)));
    zxv_define_property(
        proto, zx(name),
        accessor ? zx_props("get", member, "configurable", 1)
                 : zx_props("value", member, "writable", 1, "configurable", 1));
    names += length;
    names += *names == ' ';
  }
}

/* The system zone is its UTC offset at the time of the one clock read. */
static Value temporal_now(Value context, Value call) {
  int kind = integer(context);
  double now = zxv_now(), seconds = floor(now / 1000);
  IsoTime t = {.date = iso_date((int64_t)floor(seconds / 86400)), .utc = 1};
  iso_shift(&t, (int64_t)(seconds - floor(seconds / 86400) * 86400) * NS_SECOND +
                    (int64_t)((now - seconds * 1000) * 1000) * 1000);
  if (kind == T_INSTANT) {
    return temporal_create(kind, &t);
  }
  Value zone = zx_get(call, 1);
  if (kind == T_ZONE_ID) {
    Value name;
    zone_option(zx_undefined(), &name);
    return name;
  }
  if (absent(zone)) {
    t.offset = -60 * integer(zx_get(zxv_local_time(seconds), "offset"));
    iso_shift(&t, t.offset * NS_SECOND);
    if (kind == T_ZONED) {
      Value name;
      zone_option(zx_undefined(), &name);
      t.utc = named(name, "UTC");
      if (!t.utc) {
        t.region = 1;
        t.zone = zx_props("key", name);
      }
    }
  } else {
    iso_set_zone(&t, zone);
    iso_project(&t);
  }
  if (kind != T_ZONED) {
    t.region = t.utc = t.offset = 0;
    if (kind == T_DATE) {
      t.time = 0;
    }
    if (kind == T_TIME) {
      t.date = (IsoDate){1972, 1, 1};
    }
  }
  return temporal_create(kind, &t);
}

static Value temporal_call(Value unused, Value call) {
  (void)unused;
  (void)call;
  type_error("Temporal constructor requires new");
  return zx_undefined();
}

/* CALL is [record, arguments, new target]. */
static Value temporal_construct(Value context, Value call) {
  int kind = integer(context);
  Value args[10], target = zx_get(call, 2);
  int n = copy_arguments(args, 10, zx_get(call, 1), 0);
  Value made = temporal_new(kind, args, n);
  Value prototype = zxv_call3(engine_get, target, zx("prototype"), target);
  if (object(prototype)) {
    zxv_call2(engine_set_prototype, made, prototype);
  }
  return made;
}

static void temporal_tag(Value target, Value key, const char *tag) {
  zxv_define_property(target, key, zx_props("value", tag, "configurable", 1));
}

static void temporal_members(Value proto, int kind) {
  temporal_properties(proto, kind, 0, "toString toJSON toLocaleString valueOf");
  if (kind == T_DURATION) {
    temporal_properties(proto, kind, 1,
                        "years months weeks days hours minutes seconds milliseconds "
                        "microseconds nanoseconds blank sign");
    temporal_properties(proto, kind, 0, "total abs negated with add subtract round");
    return;
  }
  temporal_properties(proto, kind, 0, "equals");
  if (kind != T_MONTH_DAY) {
    temporal_properties(proto, kind, 0, "add subtract since until");
  }
  if (kind != T_INSTANT) {
    temporal_properties(proto, kind, 0, "with");
  }
  if (kind == T_DATE || kind == T_DATETIME || kind == T_ZONED) {
    temporal_properties(proto, kind, 0, "withCalendar");
  }
  if (kind == T_DATE || kind == T_DATETIME) {
    temporal_properties(proto, kind, 0, "toZonedDateTime");
  }
  if (kind == T_DATE) {
    temporal_properties(proto, kind, 0,
                        "toPlainDateTime toPlainYearMonth toPlainMonthDay");
  }
  if (kind == T_MONTH_DAY || kind == T_YEAR_MONTH) {
    temporal_properties(proto, kind, 0, "toPlainDate");
  }
  if (kind != T_TIME && kind != T_INSTANT) {
    temporal_properties(proto, kind, 1, "monthCode calendarId");
    if (kind != T_MONTH_DAY) {
      temporal_properties(
          proto, kind, 1,
          "year month daysInMonth daysInYear monthsInYear inLeapYear era eraYear");
    }
    if (kind != T_YEAR_MONTH) {
      temporal_properties(proto, kind, 1, "day");
    }
    if (kind != T_MONTH_DAY && kind != T_YEAR_MONTH) {
      temporal_properties(proto, kind, 1,
                          "dayOfWeek dayOfYear daysInWeek yearOfWeek weekOfYear");
    }
  }
  if (kind == T_TIME || kind == T_DATETIME || kind == T_ZONED) {
    temporal_properties(proto, kind, 1,
                        "hour minute second millisecond microsecond nanosecond");
  }
  if (kind == T_TIME || kind == T_DATETIME || kind == T_ZONED || kind == T_INSTANT) {
    temporal_properties(proto, kind, 0, "round");
  }
  if (kind == T_DATETIME || kind == T_ZONED) {
    temporal_properties(proto, kind, 0, "toPlainDate toPlainTime withPlainTime");
  }
  if (kind == T_INSTANT || kind == T_ZONED) {
    temporal_properties(proto, kind, 1, "epochMilliseconds epochNanoseconds");
  }
  if (kind == T_INSTANT) {
    temporal_properties(proto, kind, 0, "toZonedDateTimeISO");
  }
  if (kind == T_ZONED) {
    temporal_properties(proto, kind, 1,
                        "timeZoneId offset offsetNanoseconds hoursInDay");
    temporal_properties(
        proto, kind, 0,
        "withTimeZone startOfDay toInstant toPlainDateTime getTimeZoneTransition");
  }
}

static Value temporal_class(Value proto, int kind) {
  static const char *const statics[] = {"from", "compare", "fromEpochNanoseconds",
                                        "fromEpochMilliseconds"};
  static const int lengths[] = {3, 0, 3, 2, 2, 1, 2, 0};
  const char *name = temporal_names[kind] + strlen("Temporal.");
  Value record = constructor_record(), none = zx_undefined();
  zxv_call2(engine_set_prototype, record,
            zxv_call1(engine_prototype, zxv_bind_method(temporal_now, none)));
  zxv_define_property(record, zx("length"),
                      zx_props("value", lengths[kind], "configurable", 1));
  zxv_define_property(record, zx("name"), zx_props("value", name, "configurable", 1));
  zxv_define_property(record, zx("prototype"), zx_props("value", proto, "writable", 0));
  int count = kind == T_INSTANT ? 4 : kind == T_MONTH_DAY ? 1 : 2;
  for (int i = 0; i < count; i++) {
    Value context = zx_list(kind, statics[i]);
    define_method(record, statics[i], i == 1 ? 2 : 1,
                  zxv_bind_receiver(temporal_static, context, zx(statics[i]), zx(1)));
  }
  return constructor_new(record, zx(kind), temporal_call, temporal_construct);
}

static Value getTemporal(void) {
  return absent(temporal_global) ? temporal_object
                                 : zx_get(temporal_global, "Temporal");
}

/* For Date.prototype.toTemporalInstant. */
static Value instantFromMilliseconds(double time) {
  return temporal_static(zx_list(T_INSTANT, "fromEpochMilliseconds"),
                         zx_list(zx_undefined(), time));
}

static void installTemporal(Value global) {
  static const struct {
    const char *name;
    int kind;
  } clocks[] = {{"instant", T_INSTANT},           {"timeZoneId", T_ZONE_ID},
                {"plainDateISO", T_DATE},         {"plainTimeISO", T_TIME},
                {"plainDateTimeISO", T_DATETIME}, {"zonedDateTimeISO", T_ZONED}};

  if (!absent(temporal_object)) {
    /* Re-reading the global must preserve replacements and deletions. */
    if (absent(temporal_global) && !absent(global)) {
      define_builtin_property(
          global, zx("Temporal"),
          zx_props("value", temporal_object, "writable", 1, "configurable", 1));
      temporal_global = global;
    }
    return;
  }
  engine_install();
  Value tagKey = WELL_KNOWN("toStringTag");
  state_key = zx_object();
  state_set = ENGINE_STATE_SET;
  state_get = ENGINE_STATE_GET;
  make_bigint = ENGINE_BIGINT;
  prototypes = zx_array();
  Value namespace = zx_object();
  temporal_tag(namespace, tagKey, "Temporal");
  for (int kind = 0; kind < T_ZONE_ID; kind++) {
    Value proto = zx_object();
    zxv_append(prototypes, proto);
    temporal_tag(proto, tagKey, temporal_names[kind]);
    temporal_members(proto, kind);
    Value constructor = temporal_class(proto, kind);
    zxv_define_property(
        proto, zx("constructor"),
        zx_props("value", constructor, "writable", 1, "configurable", 1));
    zxv_define_property(
        namespace, zx(temporal_names[kind] + strlen("Temporal.")),
        zx_props("value", constructor, "writable", 1, "configurable", 1));
  }
  Value now = zx_object();
  temporal_tag(now, tagKey, "Temporal.Now");
  for (int i = 0; i < (int)(sizeof clocks / sizeof *clocks); i++) {
    define_method(
        now, clocks[i].name, 0,
        zxv_bind_receiver(temporal_now, zx(clocks[i].kind), zx(clocks[i].name), zx(0)));
  }
  zxv_define_property(namespace, zx("Now"),
                      zx_props("value", now, "writable", 1, "configurable", 1));
  temporal_object = namespace;
}

static void zx_module_init(void) {
  temporal_zones = zx_object();
  temporal_object = zx_undefined();
  temporal_global = zx_undefined();
  zxv_export("getTemporal", zxv_callback(getTemporal));
  zxv_export("installTemporal", zxv_callback(installTemporal));
  zxv_export("instantFromMilliseconds", zxv_callback(instantFromMilliseconds));
}
