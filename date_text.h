/* The English and locale forms of a date, without the engine. Fields are those
 * of js_date_fields. Every writer returns the length and adds no NUL. */
#include <string.h>
#include "date_policy.h"

enum { JS_DATE_US, JS_DATE_GB, JS_DATE_DE };

static const char js_date_days[] = "SunMonTueWedThuFriSat";
static const char js_date_months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";

static int js_date_weekday(const double fields[7]) {
  return ziran_days_weekday(
      ziran_days_from_civil(fields[0], (int)fields[1] + 1, fields[2]));
}

typedef struct {
  char *text;
  size_t at;
} JsDateOutput;

static void js_date_put(JsDateOutput *out, const char *text, size_t count) {
  memcpy(out->text + out->at, text, count);
  out->at += count;
}

/* At least WIDTH digits. */
static void js_date_number(JsDateOutput *out, double value, int width) {
  unsigned rest = (unsigned)value;
  if (rest < 100 && (width == 2 || (width < 2 && rest > 9))) {
    js_date_write_pair(out->text + out->at, (int)rest);
    out->at += 2;
    return;
  }
  int digits = 1;
  for (unsigned n = rest; n >= 10; n /= 10) {
    digits++;
  }
  digits = digits < width ? width : digits;
  js_date_write_digits(out->text + out->at, rest, digits);
  out->at += (size_t)digits;
}

static void js_date_year(JsDateOutput *out, double year, int width) {
  if (year < 0) {
    js_date_put(out, "-", 1);
  }
  js_date_number(out, fabs(year), width);
}

static void js_date_clock(JsDateOutput *out, const double fields[7], double hour,
                          int width) {
  js_date_number(out, hour, width);
  js_date_put(out, ":", 1);
  js_date_number(out, fields[4], 2);
  js_date_put(out, ":", 1);
  js_date_number(out, fields[5], 2);
}

/* Thu Jan 01 1970 and 00:00:00 GMT+0000; the caller adds the zone's name. */
static size_t js_date_english(const double fields[7], double offset, int day, int clock,
                              char *text) {
  JsDateOutput out = {text, 0};
  if (day) {
    js_date_put(&out, js_date_days + 3 * js_date_weekday(fields), 3);
    js_date_put(&out, " ", 1);
    js_date_put(&out, js_date_months + 3 * (int)fields[1], 3);
    js_date_put(&out, " ", 1);
    js_date_number(&out, fields[2], 2);
    js_date_put(&out, " ", 1);
    js_date_year(&out, fields[0], 4);
  }
  if (clock) {
    if (day) {
      js_date_put(&out, " ", 1);
    }
    js_date_clock(&out, fields, fields[3], 2);
    js_date_put(&out, offset < 0 ? " GMT-" : " GMT+", 5);
    double minutes = floor(fabs(offset) / 60);
    js_date_number(&out, floor(minutes / 60), 2);
    js_date_number(&out, fmod(minutes, 60), 2);
  }
  return out.at;
}

/* Thu, 01 Jan 1970 00:00:00 GMT */
static size_t js_date_utc_text(const double fields[7], char *text) {
  JsDateOutput out = {text, 0};
  js_date_put(&out, js_date_days + 3 * js_date_weekday(fields), 3);
  js_date_put(&out, ", ", 2);
  js_date_number(&out, fields[2], 2);
  js_date_put(&out, " ", 1);
  js_date_put(&out, js_date_months + 3 * (int)fields[1], 3);
  js_date_put(&out, " ", 1);
  js_date_year(&out, fields[0], 4);
  js_date_put(&out, " ", 1);
  js_date_clock(&out, fields, fields[3], 2);
  js_date_put(&out, " GMT", 4);
  return out.at;
}

static size_t js_date_locale(const double fields[7], int style, int day, int clock,
                             char *text) {
  JsDateOutput out = {text, 0};
  if (day) {
    const char *separator = style == JS_DATE_DE ? "." : "/";
    int width = style == JS_DATE_GB ? 2 : 1;
    int us = style == JS_DATE_US;
    js_date_number(&out, us ? fields[1] + 1 : fields[2], width);
    js_date_put(&out, separator, 1);
    js_date_number(&out, us ? fields[2] : fields[1] + 1, width);
    js_date_put(&out, separator, 1);
    js_date_year(&out, fields[0], style == JS_DATE_GB ? 4 : 1);
  }
  if (day && clock) {
    js_date_put(&out, ", ", 2);
  }
  if (clock && style == JS_DATE_US) {
    js_date_clock(&out, fields, fmod(fields[3] + 11, 12) + 1, 1);
    js_date_put(&out, fields[3] < 12 ? " AM" : " PM", 3);
  } else if (clock) {
    js_date_clock(&out, fields, fields[3], 2);
  }
  return out.at;
}

static int js_date_name(JsDateText *input, const char *names, int count) {
  for (int i = 0; i < count && input->length - input->at >= 3; i++) {
    if (!memcmp(input->text + input->at, names + 3 * i, 3)) {
      input->at += 3;
      return i;
    }
  }
  return -1;
}

static int js_date_word(JsDateText *input, const char *word) {
  size_t length = strlen(word);
  if (input->length - input->at < length ||
      memcmp(input->text + input->at, word, length)) {
    return 0;
  }
  input->at += length;
  return 1;
}

/* Date.parse: the ISO form, and the two English ones this file writes. The
 * offset names the instant; the zone's name in parentheses is only a label. */
static double js_date_parse(const char *text, size_t length, ZiranZoneOffset offset,
                            void *context) {
  if (length && text[0] >= '0' && text[0] <= '9') {
    return js_date_parse_iso(text, length, offset, context);
  }
  JsDateText input = {text, length, 0};
  if (js_date_name(&input, js_date_days, 7) < 0) {
    return js_date_parse_iso(text, length, offset, context);
  }
  int utc = js_date_take(&input, ',');
  if (!js_date_take(&input, ' ')) {
    return NAN;
  }
  int day = utc ? js_date_digits(&input, 2) : 0;
  if (utc && !js_date_take(&input, ' ')) {
    return NAN;
  }
  int month = js_date_name(&input, js_date_months, 12);
  if (month < 0 || !js_date_take(&input, ' ')) {
    return NAN;
  }
  if (!utc) {
    day = js_date_digits(&input, 2);
    if (!js_date_take(&input, ' ')) {
      return NAN;
    }
  }
  int negative = js_date_take(&input, '-'), digits = 0;
  while (digits < 6 && input.at + (size_t)digits < length &&
         text[input.at + (size_t)digits] >= '0' &&
         text[input.at + (size_t)digits] <= '9') {
    digits++;
  }
  int year = js_date_digits(&input, digits);
  if (day < 1 || day > 31 || digits < 4 || !js_date_take(&input, ' ')) {
    return NAN;
  }
  int hour = js_date_digits(&input, 2);
  int colon = js_date_take(&input, ':');
  int minute = js_date_digits(&input, 2);
  colon &= js_date_take(&input, ':');
  int second = js_date_digits(&input, 2);
  if (!colon || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
      second > 59 || !js_date_word(&input, " GMT")) {
    return NAN;
  }
  if (!utc) {
    int sign = js_date_take(&input, '+') ? 1 : js_date_take(&input, '-') ? -1 : 0;
    int hours = js_date_digits(&input, 2), minutes = js_date_digits(&input, 2);
    if (!sign || hours < 0 || hours > 23 || minutes < 0 || minutes > 59) {
      return NAN;
    }
    minute -= sign * (hours * 60 + minutes);
    if (js_date_word(&input, " (") && text[length - 1] == ')') {
      input.at = length;
    }
  }
  double fields[] = {negative ? -year : year, month, day, hour, minute, second, 0};
  return input.at == length ? js_date_make(fields, NULL, NULL) : NAN;
}
