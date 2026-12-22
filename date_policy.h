#ifndef ZIRAN_JAVASCRIPT_DATE_POLICY_H
#define ZIRAN_JAVASCRIPT_DATE_POLICY_H

#include <math.h>
#include <stddef.h>
#include "../time/gregorian.h"
#include "../time/zone.h"

/* ECMAScript milliseconds, field normalization and grammar belong to the
 * compatibility module. The time core owns Gregorian arithmetic and zone
 * inversion. A null offset callback explicitly selects UTC. */
static double js_date_clip(double time) {
  return fabs(time) <= 8640000000000000.0 ? trunc(time) + 0.0 : NAN;
}

/* The milliseconds the fields name, before any time zone and range check. */
static double js_date_join(const double fields[7]) {
  double year = trunc(fields[0]), months = trunc(fields[1]), day = trunc(fields[2]);
  double clock = trunc(fields[3]) * 3600000 + trunc(fields[4]) * 60000 +
                 trunc(fields[5]) * 1000 + trunc(fields[6]);
  double sum = year + months + day + clock;
  if (sum - sum != 0) {
    return NAN; /* A field is infinite or not a number. */
  }
  int month;
  if (months >= 0 && months < 12) {
    month = (int)months;
  } else {
    year += floor(months / 12);
    month = (int)fmod(months, 12);
    month += month < 0 ? 12 : 0;
  }
  return ziran_days_from_civil(year, month + 1, day) * 86400000 + clock;
}

/* Local times this far out can still name a valid instant. */
static int js_date_near(double time) {
  return time >= -8640000086400000.0 && time <= 8640000086400000.0;
}

static double js_date_make(const double fields[7], ZiranZoneOffset offset,
                           void *context) {
  double time = js_date_join(fields);
  if (!offset || !js_date_near(time)) {
    return js_date_clip(time);
  }
  double seconds = floor(time / 1000);
  double instant = ziran_zone_compatible(seconds, offset, context);
  return js_date_clip(instant * 1000 + (time - seconds * 1000));
}

/* No process clock, time_t, locale or host Date implementation is involved. */
static int js_date_fields(double time, double offset_seconds, double fields[7]) {
  if (!isfinite(time) || !isfinite(offset_seconds)) {
    return 0;
  }
  double whole = floor(time / 1000), seconds = whole + offset_seconds;
  double days = floor(seconds / 86400);
  int clock = (int)(seconds - days * 86400);
  int month, day;
  ziran_civil_from_days(days, &fields[0], &month, &day);
  fields[1] = month - 1;
  fields[2] = day;
  fields[3] = clock / 3600;
  fields[4] = clock / 60 % 60;
  fields[5] = clock % 60;
  fields[6] = time - whole * 1000;
  return 1;
}

typedef struct {
  const char *text;
  size_t length, at;
} JsDateText;

static int js_date_peek(const JsDateText *input) {
  return input->at < input->length ? (unsigned char)input->text[input->at] : -1;
}

static int js_date_take(JsDateText *input, int unit) {
  if (js_date_peek(input) != unit) {
    return 0;
  }
  input->at++;
  return 1;
}

static int js_date_digits(JsDateText *input, int count) {
  int value = 0;
  while (count--) {
    int unit = js_date_peek(input);
    if (unit < '0' || unit > '9') {
      return -1;
    }
    input->at++;
    value = value * 10 + unit - '0';
  }
  return value;
}

/* Date Time String Format. Unrecognized text returns NaN; the complete Date
 * adapter additionally owns the required English output round trips. Counted
 * input rejects embedded NUL and never reads beyond a truncated component. */
static int js_date_pair(const char *text) {
  int tens = text[0] - '0', ones = text[1] - '0';
  return tens < 0 || tens > 9 || ones < 0 || ones > 9 ? -10000 : tens * 10 + ones;
}

/* The two forms toISOString and HTTP interfaces write, read at fixed places:
 * YYYY-MM-DDTHH:MM:SSZ, also with .mmm. NaN for any other text. */
static double js_date_fixed(const char *text, size_t length) {
  if ((length != 20 && length != 24) || text[length - 1] != 'Z' || text[4] != '-' ||
      text[7] != '-' || text[10] != 'T' || text[13] != ':' || text[16] != ':') {
    return NAN;
  }
  int year = js_date_pair(text) * 100 + js_date_pair(text + 2);
  int month = js_date_pair(text + 5), day = js_date_pair(text + 8);
  int hour = js_date_pair(text + 11), minute = js_date_pair(text + 14);
  int second = js_date_pair(text + 17), millisecond = 0;
  if (length == 24) {
    int last = text[22] - '0';
    millisecond = js_date_pair(text + 20) * 10 + last;
    if (text[19] != '.' || last < 0 || last > 9) {
      return NAN;
    }
  }
  if (year < 0 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 ||
      hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59 ||
      millisecond < 0) {
    return NAN;
  }
  return ziran_days_from_civil(year, month, day) * 86400000 +
         ((hour * 60 + minute) * 60 + second) * 1000.0 + millisecond;
}

static double js_date_parse_iso(const char *text, size_t length, ZiranZoneOffset offset,
                                void *context) {
  double fixed = js_date_fixed(text, length);
  if (fixed == fixed) {
    return fixed;
  }
  JsDateText input = {text, length, 0};
  int negative = js_date_peek(&input) == '-';
  int extended = negative || js_date_peek(&input) == '+';
  input.at += extended;
  int year = js_date_digits(&input, extended ? 6 : 4);
  if (year < 0 || (negative && !year)) {
    return NAN;
  }
  double v[7] = {negative ? -year : year, 0, 1, 0, 0, 0, 0};
  if (js_date_take(&input, '-')) {
    v[1] = js_date_digits(&input, 2) - 1;
    if (v[1] < 0 || v[1] > 11) {
      return NAN;
    }
    if (js_date_take(&input, '-')) {
      v[2] = js_date_digits(&input, 2);
      if (v[2] < 1 || v[2] > 31) {
        return NAN;
      }
    }
  }
  if (input.at == length) {
    return js_date_make(v, NULL, NULL);
  }
  if (!js_date_take(&input, 'T') && !js_date_take(&input, 't') &&
      !js_date_take(&input, ' ')) {
    return NAN;
  }
  /* A time requires the complete YYYY-MM-DD calendar date. */
  if (input.at != (size_t)(extended ? 14 : 11)) {
    return NAN;
  }
  v[3] = js_date_digits(&input, 2);
  if (v[3] < 0 || v[3] > 24 || !js_date_take(&input, ':')) {
    return NAN;
  }
  v[4] = js_date_digits(&input, 2);
  if (v[4] < 0 || v[4] > 59) {
    return NAN;
  }
  int fraction_nonzero = 0;
  if (js_date_take(&input, ':')) {
    v[5] = js_date_digits(&input, 2);
    if (v[5] < 0 || v[5] > 59) {
      return NAN;
    }
    if (js_date_take(&input, '.')) {
      int scale = 100, count = 0;
      while (js_date_peek(&input) >= '0' && js_date_peek(&input) <= '9') {
        int digit = js_date_peek(&input) - '0';
        fraction_nonzero |= digit != 0;
        v[6] += digit * scale;
        scale /= 10;
        input.at++;
        count = 1;
      }
      if (!count) {
        return NAN;
      }
    }
  }
  if (v[3] == 24 && (v[4] || v[5] || fraction_nonzero)) {
    return NAN;
  }
  if (input.at == length) {
    return js_date_make(v, offset, context);
  }
  if (!js_date_take(&input, 'Z') && !js_date_take(&input, 'z')) {
    int sign = js_date_take(&input, '+') ? 1 : js_date_take(&input, '-') ? -1 : 0;
    if (!sign) {
      return NAN;
    }
    int hour = js_date_digits(&input, 2);
    js_date_take(&input, ':');
    int minute = js_date_digits(&input, 2);
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
      return NAN;
    }
    v[4] -= sign * (60 * hour + minute);
  }
  return input.at == length ? js_date_make(v, NULL, NULL) : NAN;
}

static void js_date_write_digits(char *text, unsigned value, int count) {
  while (count) {
    text[--count] = (char)('0' + value % 10);
    value /= 10;
  }
}

static void js_date_write_pair(char *text, int value) {
  text[0] = (char)('0' + value / 10);
  text[1] = (char)('0' + value % 10);
}

/* Returns the exact 24- or 27-byte ISO representation, or zero for invalid
 * time. The adapter chooses the RangeError; this routine never throws. */
static size_t js_date_iso(double time, char text[27]) {
  double fields[7];
  if (!isfinite(time) || time != js_date_clip(time) ||
      !js_date_fields(time, 0, fields)) {
    return 0;
  }
  int year = (int)fields[0];
  size_t at = 4;
  if (year < 0 || year > 9999) {
    text[0] = year < 0 ? '-' : '+';
    js_date_write_digits(text + 1, (unsigned)(year < 0 ? -year : year), 6);
    at = 7;
  } else {
    js_date_write_pair(text, year / 100);
    js_date_write_pair(text + 2, year % 100);
  }
  char *rest = text + at;
  int millisecond = (int)fields[6];
  rest[0] = rest[3] = '-';
  js_date_write_pair(rest + 1, (int)fields[1] + 1);
  js_date_write_pair(rest + 4, (int)fields[2]);
  rest[6] = 'T';
  js_date_write_pair(rest + 7, (int)fields[3]);
  rest[9] = rest[12] = ':';
  js_date_write_pair(rest + 10, (int)fields[4]);
  js_date_write_pair(rest + 13, (int)fields[5]);
  rest[15] = '.';
  rest[16] = (char)('0' + millisecond / 100);
  js_date_write_pair(rest + 17, millisecond % 100);
  at += 19;
  text[at++] = 'Z';
  return at;
}
#endif
