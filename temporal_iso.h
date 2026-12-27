/* ISO calendar arithmetic. Splitting an instant at midnight keeps both parts
 * exact even at the limits of the Temporal epoch range. All local-date math
 * is independent of the machine's clock, time_t width and process time zone. */
#include "../time/gregorian.h"

enum { TEXT_LIMIT = 1024 };

static int date_digits(const char **p, int count) {
  int value = 0;
  while (count--) {
    if (**p < '0' || **p > '9') {
      return -1;
    }
    value = value * 10 + *(*p)++ - '0';
  }
  return value;
}

#define NS_SECOND INT64_C(1000000000)
#define NS_MINUTE (60 * NS_SECOND)
#define NS_HOUR (60 * NS_MINUTE)
#define NS_DAY (24 * NS_HOUR)

#include "temporal_span.h"

typedef struct {
  int year, month, day;
} IsoDate;

typedef struct {
  IsoDate date;
  int64_t time;
  int offset, utc, gregory, region;
  Value zone;
} IsoTime;

static void temporal_range(const char *message) {
  zxv_throw(zxv_range_error(zx(message)));
}

static const char *temporal_ascii(Value value, char *text, unsigned capacity) {
  if (!zxv_is_string(value)) {
    type_error("Temporal requires a string");
  }
  unsigned length = (unsigned)zx_length(value);
  if (length >= capacity || length >= TEXT_LIMIT) {
    temporal_range("Temporal input too long");
  }
  unsigned short units[TEXT_LIMIT];
  zxv_unit_data(value, units, length);
  for (unsigned i = 0; i < length; i++) {
    if (!units[i] || units[i] > 127) {
      temporal_range("invalid ISO character");
    }
    text[i] = (char)units[i];
  }
  text[length] = 0;
  return text;
}

/* An options argument is undefined or an object. */
static void temporal_options(Value options) {
  if (!absent(options) && !object(options)) {
    type_error("expected a Temporal options object");
  }
}

static Value temporal_option(Value options, const char *key) {
  temporal_options(options);
  return absent(options) ? zx_undefined() : zx_get(options, key);
}

static Value temporal_string_option(Value options, const char *key) {
  Value v = temporal_option(options, key);
  if (absent(v)) {
    return v;
  }
  v = to_primitive(v, primitive_key, HINT_STRING);
  if (symbol(v)) {
    type_error("cannot convert a symbol to a string");
  }
  return zx_text(v);
}

static Value temporal_disambiguation(Value options) {
  Value mode = temporal_string_option(options, "disambiguation");
  if (!absent(mode) && !named(mode, "compatible") && !named(mode, "earlier") &&
      !named(mode, "later") && !named(mode, "reject")) {
    temporal_range("invalid disambiguation");
  }
  return mode;
}

static Value temporal_zone_options(Value options, Value *choice) {
  Value disambiguation = temporal_disambiguation(options);
  if (choice) {
    *choice = disambiguation;
  }
  Value mode = temporal_string_option(options, "offset");
  if (!absent(mode) && !named(mode, "use") && !named(mode, "ignore") &&
      !named(mode, "prefer") && !named(mode, "reject")) {
    temporal_range("invalid offset option");
  }
  return mode;
}

static int temporal_int(Value value, int min, int max) {
  double n = trunc(number_of(value));
  if (!(n >= min && n <= max)) {
    temporal_range("Temporal component out of range");
  }
  return (int)n;
}

static int iso_identifier(const char *text, const char *lower) {
  while (*text && *lower) {
    char c = *text++;
    if ((c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c) != *lower++) {
      return 0;
    }
  }
  return !*text && !*lower;
}

static int iso_leap(int year) {
  return ziran_is_leap_year(year);
}

static int iso_days(int year, int month) {
  return ziran_days_in_month(year, month);
}

static int iso_january(int year) {
  return (int)ziran_days_from_civil(year, 1, 1);
}

static int iso_day(IsoDate date) {
  return (int)ziran_days_from_civil(date.year, date.month, date.day);
}

static IsoDate iso_date(int64_t days) {
  if (days < -100000001 || days > 100000000) {
    temporal_range("Temporal date outside the ISO range");
  }
  double year;
  IsoDate date;
  ziran_civil_from_days((double)days, &year, &date.month, &date.day);
  date.year = (int)year;
  return date;
}

static void iso_validate(IsoDate date) {
  if (date.year < -271821 || date.year > 275760 || date.day < 1 ||
      date.day > iso_days(date.year, date.month) || iso_day(date) < -100000001 ||
      iso_day(date) > 100000000) {
    temporal_range("invalid ISO date");
  }
}

/* A year-month is limited by its month. The day only has to exist. */
static void iso_validate_month(IsoDate date) {
  int month = date.year * 12 + date.month;
  if (date.day < 1 || date.day > iso_days(date.year, date.month) ||
      month < -271821 * 12 + 4 || month > 275760 * 12 + 9) {
    temporal_range("invalid ISO year and month");
  }
}

static void iso_shift(IsoTime *t, int64_t delta) {
  int64_t time = t->time + delta;
  int64_t days = time / NS_DAY - (time % NS_DAY < 0);
  t->date = iso_date(iso_day(t->date) + days);
  t->time = time - days * NS_DAY;
}

#include "temporal_zone.h"

static IsoTime iso_utc(IsoTime t) {
  t.region = 0;
  iso_shift(&t, -t.offset * NS_SECOND);
  int day = iso_day(t.date);
  if (day < -100000000 || (day == 100000000 && t.time)) {
    temporal_range("instant outside the Temporal range");
  }
  t.offset = 0;
  t.utc = 1;
  return t;
}

/* Both endpoints must be instants, even for a fixed-offset day. */
static int64_t iso_day_boundaries(IsoTime t) {
  IsoTime start = t;
  iso_midnight(&start);
  iso_utc(start);
  t.date = iso_date(iso_day(t.date) + 1);
  iso_midnight(&t);
  iso_utc(t);
  return iso_elapsed(start, t);
}

/* Nanoseconds since 1970 as a BigInt, through its decimal text. */
static Value iso_epoch(IsoTime t) {
  t = iso_utc(t);
  char text[48];
  return zxv_call1(make_bigint, zx(span_text(span_of(iso_day(t.date), t.time), text)));
}

static IsoTime iso_instant(Value ns) {
  ns = to_primitive(ns, primitive_key, HINT_NUMBER);
  if (absent(ns) || zxv_is_number(ns) || zxv_same(ns, zx_null()) || symbol(ns)) {
    type_error("nanoseconds must be a BigInt");
  }
  char buffer[32];
  Value digits = zx_text(zxv_call1(make_bigint, ns));
  if (zx_length(digits) > 24) {
    temporal_range("instant outside the Temporal range");
  }
  const char *p = temporal_ascii(digits, buffer, sizeof buffer);
  int negative = *p == '-';
  p += negative;
  Span total = {0, 0};
  while (*p) {
    total = span_of(total.days * 10, total.ns * 10 + *p++ - '0');
  }
  if (total.days > 100000001) {
    temporal_range("instant outside the Temporal range");
  }
  if (negative) {
    total = span_negate(total);
  }
  IsoTime t = {.date = iso_date(total.days), .utc = 1};
  iso_shift(&t, total.ns);
  return iso_utc(t);
}

static int64_t iso_fraction(const char **);

/* An offset in a timestamp can include fractional seconds. A fixed-offset
 * zone identifier, in contrast, has at most minute precision. */
static int64_t iso_offset_ns(const char **text, int allow_seconds) {
  const char *p = *text;
  if (*p != '+' && *p != '-') {
    temporal_range("expected a numeric time zone");
  }
  int sign = *p++ == '-' ? -1 : 1;
  int h = date_digits(&p, 2), m = 0;
  int separated = *p == ':';
  int64_t subminute = 0;
  if (separated || (*p >= '0' && *p <= '9')) {
    p += separated;
    m = date_digits(&p, 2);
    if (allow_seconds && (separated ? *p == ':' : *p >= '0' && *p <= '9')) {
      p += separated;
      int second = date_digits(&p, 2);
      if (second < 0 || second > 59) {
        temporal_range("invalid offset seconds");
      }
      subminute = second * NS_SECOND + iso_fraction(&p);
    }
  }
  if (h < 0 || h > 23 || m < 0 || m > 59) {
    temporal_range("invalid time zone offset");
  }
  *text = p;
  return sign * (h * NS_HOUR + m * NS_MINUTE + subminute);
}

static void iso_zone_syntax(const char *id);

static void iso_zone(IsoTime *t, const char *id) {
  t->region = 0;
  t->utc = iso_identifier(id, "utc");
  if (t->utc) {
    t->offset = 0;
    return;
  }
  if (*id != '+' && *id != '-') {
    iso_zone_syntax(id);
    t->zone = temporal_zone_data(id);
    t->region = 1;
    t->offset = 0;
    return;
  }
  t->offset = (int)(iso_offset_ns(&id, 0) / NS_SECOND);
  if (*id) {
    temporal_range("invalid time zone");
  }
}

static void iso_offset_text(char *s, int offset) {
  snprintf(s, 16, "%c%02d:%02d", offset < 0 ? '-' : '+', abs(offset) / 3600,
           abs(offset) / 60 % 60);
  if (offset % 60) {
    snprintf(s + 6, 10, ":%02d", abs(offset) % 60);
  }
}

static int64_t iso_fraction(const char **p) {
  int64_t fraction = 0;
  if (**p == '.' || **p == ',') {
    (*p)++;
    int digits = 0;
    while (**p >= '0' && **p <= '9') {
      if (++digits > 9) {
        temporal_range("more than nine fractional digits");
      }
      fraction = fraction * 10 + *(*p)++ - '0';
    }
    if (!digits) {
      temporal_range("missing fractional digits");
    }
    while (digits++ < 9) {
      fraction *= 10;
    }
  }
  return fraction;
}

static int64_t iso_clock(const char **text) {
  const char *p = *text;
  int h = date_digits(&p, 2), m = 0, s = 0;
  int separators = *p == ':', seconds = 0;
  if (separators || (*p >= '0' && *p <= '9')) {
    p += separators;
    m = date_digits(&p, 2);
    if (separators ? *p == ':' : *p >= '0' && *p <= '9') {
      p += separators;
      s = date_digits(&p, 2);
      seconds = 1;
    }
  }
  if (!seconds && (*p == '.' || *p == ',')) {
    temporal_range("expected seconds");
  }
  if (h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 60) {
    temporal_range("invalid ISO time");
  }
  if (s == 60) {
    s = 59;
  }
  int64_t ns = iso_fraction(&p);
  *text = p;
  return h * NS_HOUR + m * NS_MINUTE + s * NS_SECOND + ns;
}

/* UTC and fixed-offset zones have one possible offset at every wall time.
 * Only "use" lets a conflicting timestamp offset determine the instant. */
static void iso_resolve_offset(IsoTime *t, int64_t ns, Value mode) {
  int64_t delta = t->offset * NS_SECOND - ns;
  if (named(mode, "use")) {
    iso_shift(t, delta);
    return;
  }
  if (named(mode, "ignore")) {
    return;
  }
  /* Matching the offset looks the wall-clock time up in the zone, so its
   * date has to be in range even when the instant itself is. */
  int day = iso_day(t->date);
  if (day < -100000000 || day > 100000000) {
    temporal_range("wall-clock time outside the Temporal range");
  }
  if (!named(mode, "prefer")) {
    if (delta) {
      temporal_range("time zone offset mismatch");
    }
  }
}

/* A time zone annotation is a numeric offset or a name made of components
 * separated by slashes. Types without a time zone still reject other text. */
static void iso_zone_syntax(const char *id) {
  if (*id == '+' || *id == '-') {
    iso_offset_ns(&id, 0);
    if (*id) {
      temporal_range("invalid time zone");
    }
    return;
  }
  for (int leading = 1; *id || leading; id++) {
    int letter = (*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z') ||
                 *id == '.' || *id == '_';
    int later = (*id >= '0' && *id <= '9') || *id == '-' || *id == '+';
    if (!(letter || (!leading && (later || *id == '/')))) {
      temporal_range("invalid time zone");
    }
    leading = *id == '/';
  }
}

static IsoTime iso_parse(const char *p, int kind, Value options) {
  IsoTime t = {.date = {1972, 1, 1}};
  size_t leading = strspn(p, "0123456789");
  int date_prefix = *p == '+' || *p == '-' || leading >= 8 ||
                    (leading == 4 && p[4] == '-' &&
                     (kind != T_TIME || (strlen(p) > 7 && p[7] == '-')));
  int time_only = kind == T_TIME && !date_prefix;
  /* Ignore annotations, but keep an offset when checking whether the whole
   * string also spells a month-day or year-month. 2020-0101 is a time. */
  if (time_only && (leading == 2 || leading == 4 || leading == 6)) {
    const char *digits = p;
    int first = date_digits(&digits, 2);
    if (leading == 2 && *digits == '-') {
      digits++;
    }
    int second = date_digits(&digits, 2);
    int month = -1;
    if (leading == 6 || (leading == 4 && *digits == '-')) {
      digits += leading == 4;
      month = date_digits(&digits, 2);
    }
    if ((!*digits || *digits == '[') &&
        ((month < 0 && first >= 1 && first <= 12 && second >= 1 &&
          second <= iso_days(1972, first)) ||
         (month >= 1 && month <= 12))) {
      temporal_range("ambiguous ISO time, use a T prefix");
    }
  }
  int month_day = kind == T_MONTH_DAY && (!strncmp(p, "--", 2) || leading == 2 ||
                                          (leading == 4 && p[4] != '-'));
  if (month_day) {
    if (!strncmp(p, "--", 2)) {
      p += 2;
    }
    t.date.month = date_digits(&p, 2);
    if (*p == '-') {
      p++;
    }
    t.date.day = date_digits(&p, 2);
  } else if (!time_only) {
    int sign = *p == '-' ? -1 : 1;
    int extended = *p == '+' || *p == '-';
    p += extended;
    int year = date_digits(&p, extended ? 6 : 4);
    if (year < 0 || (sign < 0 && !year)) {
      temporal_range("invalid ISO year");
    }
    t.date.year = year * sign;
    int separators = *p == '-';
    p += separators;
    t.date.month = date_digits(&p, 2);
    if (kind != T_YEAR_MONTH || *p == '-' || (*p >= '0' && *p <= '9')) {
      if (separators && *p++ != '-') {
        temporal_range("invalid ISO date separator");
      }
      t.date.day = date_digits(&p, 2);
    }
  }
  if (kind == T_MONTH_DAY) {
    /* Check that this day exists in the input year. The result uses 1972. */
    if (t.date.day < 1 || t.date.day > iso_days(t.date.year, t.date.month)) {
      temporal_range("invalid ISO month and day");
    }
  } else if (kind == T_YEAR_MONTH) {
    iso_validate_month(t.date);
  } else {
    iso_validate(t.date);
  }
  int has_time = *p == 'T' || *p == 't' || (!time_only && *p == ' ');
  if (has_time) {
    p++;
  }
  if (has_time || time_only) {
    t.time = iso_clock(&p);
  } else if (kind == T_TIME || kind == T_INSTANT) {
    temporal_range("missing ISO time");
  }
  int has_offset = *p == '+' || *p == '-' || *p == 'Z' || *p == 'z';
  if (has_offset && !has_time && !time_only) {
    temporal_range("offset without time");
  }
  int64_t offset_ns = 0;
  int exact_utc = *p == 'Z' || *p == 'z', offset_seconds = 0;
  if (exact_utc) {
    if (kind != T_INSTANT && kind != T_ZONED && kind != T_ZONE_ID) {
      temporal_range("unexpected UTC designator");
    }
    p++;
    t.utc = 1;
  } else if (has_offset) {
    const char *offset = p;
    offset_ns = iso_offset_ns(&p, 1);
    t.offset = (int)(offset_ns / NS_SECOND);
    /* Hours and minutes take at most six characters, as in +07:00. */
    offset_seconds = p - offset > 6;
  }
  int zone = 0, calendar = 0, critical_calendar = 0;
  while (*p == '[') {
    const char *start = ++p, *end = strchr(start, ']');
    int critical = *start == '!';
    if (critical) {
      start++;
    }
    if (!end || end <= start || end - start > 255) {
      temporal_range("invalid ISO annotation");
    }
    char part[256];
    memcpy(part, start, (size_t)(end - start));
    part[end - start] = 0;
    /* A key is lowercase letters, digits, hyphens and underscores, and does
     * not start with a digit or hyphen. */
    const char *equals = strchr(part, '=');
    for (const char *c = part; equals && c < equals; c++) {
      int leading = (*c >= 'a' && *c <= 'z') || *c == '_';
      if (!leading && (c == part || !((*c >= '0' && *c <= '9') || *c == '-'))) {
        temporal_range("invalid ISO annotation key");
      }
    }
    if (equals) {
      int leading = 1;
      for (const char *c = equals + 1; *c || leading; c++) {
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || (!leading && *c == '-'))) {
          temporal_range("invalid ISO annotation value");
        }
        leading = *c == '-';
      }
    }
    if (!equals) {
      if (zone++ || calendar) {
        temporal_range("duplicate time zone");
      }
      iso_zone_syntax(part);
      if (kind == T_ZONE_ID || kind == T_ZONED) {
        iso_zone(&t, part);
      }
    } else if (!strncmp(part, "u-ca=", 5)) {
      if (!part[5] || (calendar && (critical_calendar || critical))) {
        temporal_range("invalid calendar annotation");
      }
      if (!calendar && kind != T_INSTANT && kind != T_TIME && kind != T_ZONE_ID &&
          !iso_identifier(part + 5, "iso8601")) {
        if (month_day || !iso_identifier(part + 5, "gregory")) {
          temporal_range("unsupported calendar");
        }
        t.gregory = 1;
      }
      calendar = 1;
      critical_calendar = critical;
    } else if (critical || equals == part) {
      temporal_range("invalid or unsupported ISO annotation");
    }
    p = end + 1;
  }
  if (*p || (kind == T_INSTANT && !has_offset) || (kind == T_ZONED && !zone) ||
      (kind == T_ZONE_ID && !zone && !has_offset)) {
    temporal_range("invalid ISO string");
  }
  if (kind == T_ZONE_ID && !zone && offset_seconds) {
    temporal_range("sub-minute precision in a fixed-offset zone");
  }
  if (kind == T_ZONED) {
    Value choice;
    Value mode = temporal_zone_options(options, &choice);
    if (exact_utc) {
      iso_project(&t);
    } else if (t.region) {
      iso_wall(&t, choice, has_offset, offset_ns, mode, !offset_seconds);
    } else if (has_offset) {
      iso_resolve_offset(&t, offset_ns, mode);
    }
    iso_utc(t);
  }
  if (kind == T_INSTANT) {
    t.offset = 0;
    iso_shift(&t, -offset_ns);
    t = iso_utc(t);
  }
  if (kind == T_MONTH_DAY) {
    if (t.gregory) {
      iso_validate(t.date);
    }
    t.date.year = 1972;
  }
  if (kind == T_YEAR_MONTH) {
    t.date.day = 1;
  }
  if (kind == T_TIME) {
    t.date = (IsoDate){1972, 1, 1};
  }
  if (kind == T_DATE || kind == T_MONTH_DAY || kind == T_YEAR_MONTH) {
    t.time = 0;
  }
  if (kind != T_ZONED && kind != T_ZONE_ID) {
    t.offset = 0;
  }
  return t;
}

static int temporal_kind(Value);
static IsoTime temporal_time(Value);

static void iso_set_zone(IsoTime *t, Value zone) {
  if (temporal_kind(zone) == T_ZONED) {
    IsoTime source = temporal_time(zone);
    t->offset = source.offset;
    t->utc = source.utc;
    t->region = source.region;
    t->zone = source.zone;
    return;
  }
  char text[512];
  const char *p = temporal_ascii(zone, text, sizeof text);
  if ((*p >= '0' && *p <= '9') || strchr(text, '[')) {
    IsoTime parsed = iso_parse(p, T_ZONE_ID, zx_undefined());
    t->offset = parsed.offset;
    t->utc = parsed.utc;
    t->region = parsed.region;
    t->zone = parsed.zone;
  } else {
    iso_zone(t, p);
  }
}
