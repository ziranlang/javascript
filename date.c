#include <math.h>
#include <stdlib.h>
#include <zx.h>
#include "date_policy.h"

/* Internal preparation surface, before constructor/brand/receiver linking.
 * These routines accept typed data; public Date coercion stays in the adapter. */
static double clipDateTime(double time) {
  return js_date_clip(time);
}

static double makeUTCDate(double year, double month, double day, double hour,
                          double minute, double second, double millisecond) {
  if (isfinite(year) && trunc(year) >= 0 && trunc(year) <= 99) {
    year = 1900 + trunc(year);
  }
  double fields[] = {year, month, day, hour, minute, second, millisecond};
  return js_date_make(fields, NULL, NULL);
}

static double parseISODateUTC(Value text) {
  if (zxv_value_type(text) != ZXV_STRING) {
    zxv_throw(zxv_type_error(zx("ISO date input must be a string")));
  }
  size_t count = (size_t)zxv_length(text);
  char *bytes = malloc(count ? count : 1);
  if (!bytes) {
    zxv_throw(zxv_range_error(zx("date text allocation failed")));
  }
  for (size_t i = 0; i < count; i++) {
    unsigned unit = (unsigned)zxv_char_code(text, i);
    if (unit > 127) {
      free(bytes);
      return NAN;
    }
    bytes[i] = (char)unit;
  }
  double result = js_date_parse_iso(bytes, count, NULL, NULL);
  free(bytes);
  return result;
}

static Value formatISODate(double time) {
  char text[27];
  size_t count = js_date_iso(time, text);
  if (!count) {
    zxv_throw(zxv_range_error(zx("Invalid time value")));
  }
  return zxv_string_from_utf8(text, count);
}

static void zx_module_init(void) {
  zxv_export("clipDateTime", zxv_callback(clipDateTime));
  zxv_export("makeUTCDate", zxv_callback(makeUTCDate));
  zxv_export("parseISODateUTC", zxv_callback(parseISODateUTC));
  zxv_export("formatISODate", zxv_callback(formatISODate));
}
