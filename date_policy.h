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

static double js_date_make(const double fields[7], ZiranZoneOffset offset,
                           void *context) {
  double v[7];
  for (int i = 0; i < 7; i++) {
    if (!isfinite(fields[i])) {
      return NAN;
    }
    v[i] = trunc(fields[i]);
  }
  double year = v[0] + floor(v[1] / 12);
  int month = (int)fmod(v[1], 12);
  if (month < 0) {
    month += 12;
  }
  double days = ziran_days_from_civil(year, month + 1, v[2]);
  double clock = v[3] * 3600000 + v[4] * 60000 + v[5] * 1000 + v[6];
  double time = days * 86400000 + clock;
  if (!offset || !isfinite(time) || fabs(time) > 8640000086400000.0) {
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
  double seconds = floor(time / 1000) + offset_seconds;
  double days = floor(seconds / 86400);
  double clock = seconds - days * 86400;
  int month, day;
  ziran_civil_from_days(days, &fields[0], &month, &day);
  fields[1] = month - 1;
  fields[2] = day;
  fields[3] = floor(clock / 3600);
  fields[4] = floor(clock / 60) - fields[3] * 60;
  fields[5] = clock - floor(clock / 60) * 60;
  fields[6] = time - floor(time / 1000) * 1000;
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
static double js_date_parse_iso(const char *text, size_t length, ZiranZoneOffset offset,
                                void *context) {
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
    js_date_write_digits(text, (unsigned)year, 4);
  }
  text[at++] = '-';
  js_date_write_digits(text + at, (unsigned)fields[1] + 1, 2);
  at += 2;
  text[at++] = '-';
  js_date_write_digits(text + at, (unsigned)fields[2], 2);
  at += 2;
  text[at++] = 'T';
  for (int i = 3; i < 6; i++) {
    js_date_write_digits(text + at, (unsigned)fields[i], 2);
    at += 2;
    text[at++] = i == 5 ? '.' : ':';
  }
  js_date_write_digits(text + at, (unsigned)fields[6], 3);
  at += 3;
  text[at++] = 'Z';
  return at;
}
#endif
