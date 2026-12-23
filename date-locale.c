/* The texts of dates for locales and options that Date does not write itself. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zx.h>
#include "common.h"
#include "number.h"
#include "engine.h"
#include "locale_options.h"
#include "locale_text.h"
#include "locale_date.h"

/* The numbers of the date in the time zone of the options, for a computer without
 * locale data. Undefined without such an option. */
static Value zone_fields(Value time, Value options) {
  Value report;
  if (!object(options) || absent(zx_get(options, "timeZone"))) {
    return zx_undefined();
  }
  Value text = zxv_locale(
      DATA_DATE, zx_list("en-US", "y M d H m s", zone_option(options, &report), time));
  Value parts = zx_method(text, "split", " "), numbers = zx_array();
  for (int i = 0; i < 6; i++) {
    zxv_append(numbers, zx(zx_number(zx_get(parts, i))));
  }
  return numbers;
}

/* FIELDS is what the method shows without options: the day, the clock or both. */
static Value formatDate(Value time, Value locales, Value options, Value fields) {
  static int ready;
  if (!ready) {
    engine_install();
    ready = 1;
  }
  if (absent(zxv_locale(DATA_DEFAULTS, zx_list("en")))) {
    return zone_fields(time, options);
  }
  int needs = (int)zx_number(fields);
  return date_text(date_format(locales, options, needs, needs), zx_number(time));
}

static void zx_module_init(void) {
  zxv_export("formatDate", zxv_callback(formatDate));
}
