/* Date libraries share ECMAScript's Date storage and local zone conversion. */
#include <zx.h>
#include <math.h>
#include "../time/gregorian.h"

static Value construct;

static void init_dates(void) {
  zx_call(zx_import("./date.c", "installDate"));
  construct = zx_import("./date.c", "newDate");
}

static Value date_of(Value value) {
  return zx_call(construct, zx_list(value));
}

static Value iso_date(Value input, int utc) {
  if (zxv_value_type(input) == ZXV_STRING) {
    if (zx_length(input) == 10) {
      input = zx_method(input, "concat", "T00:00:00");
    }
    if (utc && zx_length(input) > 10 &&
        zxv_char_code(input, zx_length(input) - 1) != 'Z' &&
        zx_number(zx_method(input, "lastIndexOf", "+")) < 10 &&
        zx_number(zx_method(input, "lastIndexOf", "-")) < 10) {
      input = zx_method(input, "concat", "Z");
    }
  }
  return date_of(input);
}

static double millis(Value date) {
  return zx_number(zx_method(date, "getTime"));
}

enum { YEAR, MONTH, DAY, HOUR, MINUTE, SECOND, MS };

static double part(Value d, int field, int utc) {
  switch (field) {
#define GET(K, N)                                                                      \
  case K:                                                                              \
    return zx_number(utc ? zx_method(d, "getUTC" N) : zx_method(d, "get" N))
    GET(YEAR, "FullYear");
    GET(MONTH, "Month");
    GET(DAY, "Date");
    GET(HOUR, "Hours");
    GET(MINUTE, "Minutes");
    GET(SECOND, "Seconds");
    GET(MS, "Milliseconds");
#undef GET
  }
  return NAN;
}

static void set_day(Value d, double day, int utc) {
  if (utc) {
    zx_method(d, "setUTCDate", day);
  } else {
    zx_method(d, "setDate", day);
  }
}

static void shift(Value d, int field, double n, int utc) {
  if (!n) {
    return;
  }
  if (field == DAY) {
    set_day(d, part(d, DAY, utc) + n, utc);
    return;
  }
  if (field == MONTH || field == YEAR) {
    double target = part(d, MONTH, utc) + n * (field == YEAR ? 12 : 1),
           day = part(d, DAY, utc);
    if (utc) {
      zx_method(d, "setUTCMonth", target + 1, 0);
    } else {
      zx_method(d, "setMonth", target + 1, 0);
    }
    if (day < part(d, DAY, utc)) {
      set_day(d, day, utc);
    }
    return;
  }
  double scale = field == HOUR     ? 3600000
                 : field == MINUTE ? 60000
                 : field == SECOND ? 1000
                                   : 1;
  zx_method(d, "setTime", millis(d) + n * scale);
}

static void boundary(Value d, int field, int end, int utc) {
  if (!isfinite(millis(d))) {
    return;
  }
  if (field == YEAR) {
    if (utc) {
      zx_method(d, "setUTCMonth", end ? 11 : 0, 1);
    } else {
      zx_method(d, "setMonth", end ? 11 : 0, 1);
    }
  }
  if (field <= MONTH) {
    set_day(d, 1, utc);
    if (end) {
      shift(d, MONTH, 1, utc);
      set_day(d, 0, utc);
    }
  }
  if (field >= MS) {
    return;
  }
  int h = field >= HOUR ? (int)part(d, HOUR, utc) : end ? 23 : 0;
  int m = field >= MINUTE ? (int)part(d, MINUTE, utc) : end ? 59 : 0;
  int sec = field >= SECOND ? (int)part(d, SECOND, utc) : end ? 59 : 0;
  int s = end ? 999 : 0;
  if (utc) {
    zx_method(d, "setUTCHours", h, m, sec, s);
  } else {
    zx_method(d, "setHours", h, m, sec, s);
  }
}

static double offset_minutes(Value d, int utc) {
  return utc ? 0 : -zx_number(zx_method(d, "getTimezoneOffset"));
}

static Value padded(double n, int width) {
  return zx_method(zx_method(zx(""), "concat", n), "padStart", width, "0");
}

static Value offset_text(Value d, int utc, int colon) {
  double minutes = offset_minutes(d, utc);
  return zx_method(zx(minutes < 0 ? "-" : "+"), "concat",
                   padded(floor(fabs(minutes) / 60), 2), colon ? ":" : "",
                   padded(fmod(fabs(minutes), 60), 2));
}

/* Shared default English calendar names for text fields and RFC 2822. */
static const char *const english_months[] = {
    "January", "February", "March",     "April",   "May",      "June",
    "July",    "August",   "September", "October", "November", "December"};
static const char *const english_days[] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                           "Thursday", "Friday", "Saturday"};

static Value english_name(Value d, int month, int utc, int width) {
  if (!isfinite(millis(d))) {
    return zx_null();
  }
  int index =
      month ? (int)part(d, MONTH, utc)
            : (int)zx_number(utc ? zx_method(d, "getUTCDay") : zx_method(d, "getDay"));
  Value text = zx(month ? english_months[index] : english_days[index]);
  return width >= 4 ? text : zx_method(text, "slice", 0, width);
}

/* Numeric tokens have different case in the two pattern dialects. */
static Value render(Value d, Value pattern, int dayjs, int utc) {
  Value out = zx("");
  int literal = 0;
  for (int i = 0; i < zx_length(pattern);) {
    int c = zxv_char_code(pattern, i), start = i++;
    if (c == (dayjs ? (literal ? ']' : '[') : '\'')) {
      literal = !literal;
      continue;
    }
    if (!literal && dayjs && c == 'Z') {
      int compact = i < zx_length(pattern) && zxv_char_code(pattern, i) == 'Z';
      if (compact) {
        i++;
      }
      out = zx_method(out, "concat", offset_text(d, utc, !compact));
      continue;
    }
    if (!literal && dayjs && (c == 'a' || c == 'A')) {
      int pm = part(d, HOUR, utc) >= 12;
      out =
          zx_method(out, "concat", c == 'a' ? (pm ? "pm" : "am") : (pm ? "PM" : "AM"));
      continue;
    }
    if (!literal && dayjs && c == 'd') {
      while (i < zx_length(pattern) && zxv_char_code(pattern, i) == 'd') {
        i++;
      }
      Value text =
          i - start == 1 ? zx_method(d, "getDay") : english_name(d, 0, utc, i - start);
      out = zx_method(out, "concat", text);
      continue;
    }
    int field = c == (dayjs ? 'Y' : 'y')            ? YEAR
                : c == 'M'                          ? MONTH
                : c == (dayjs ? 'D' : 'd')          ? DAY
                : (c == 'H' || (dayjs && c == 'h')) ? HOUR
                : c == 'm'                          ? MINUTE
                : c == 's'                          ? SECOND
                : c == 'S'                          ? MS
                                                    : -1;
    if (literal || field < 0) {
      out = zx_method(out, "concat", zx_method(pattern, "charAt", start));
      continue;
    }
    while (i < zx_length(pattern) && zxv_char_code(pattern, i) == c) {
      i++;
    }
    int width = i - start;
    if (field == MONTH && width >= 3) {
      out = zx_method(out, "concat", english_name(d, 1, utc, width));
      continue;
    }
    double n = part(d, field, utc) + (field == MONTH);
    if (c == 'h') {
      n = fmod(n + 11, 12) + 1;
    }
    if (field == YEAR && width == 2) {
      n = fmod(n, 100);
    }
    Value text = padded(n, width);
    out = zx_method(out, "concat", text);
  }
  return out;
}
