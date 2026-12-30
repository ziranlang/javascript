/* The ECMAScript Date class. The engine supplies local time, hidden object
 * state and the strict object operations; everything else is here. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zx.h>
#include "common.h"
#include "number.h"

#include "engine.h"
#include "constructor.h"
#include "date_policy.h"
#include "date_text.h"

/* Typed operations on times, for programs that need no Date object. */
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

/* The class ---------------------------------------------------------------*/

enum { YEAR, MONTH, DAY, HOURS, MINUTES, SECONDS, MILLISECONDS, FIELD_COUNT };

/* One prototype method: the field it starts at and what it does with it. */
enum {
  GET_FIELD,
  SET_FIELD,
  GET_SHORT_YEAR,
  SET_SHORT_YEAR,
  GET_WEEKDAY,
  GET_TIME,
  SET_TIME,
  GET_OFFSET,
  TO_TEXT,
  TO_DAY_TEXT,
  TO_CLOCK_TEXT,
  TO_ISO,
  TO_UTC_TEXT,
  TO_LOCALE,
  TO_LOCALE_DAY,
  TO_LOCALE_CLOCK,
  TO_JSON,
  TO_INSTANT
};

typedef struct {
  const char *name;
  int operation, field, utc, length;
} DateMethod;

#define PART(name, field, length)                                                      \
  {"get" name, GET_FIELD, field, 0, 0}, {"getUTC" name, GET_FIELD, field, 1, 0},       \
      {"set" name, SET_FIELD, field, 0, length}, {                                     \
    "setUTC" name, SET_FIELD, field, 1, length                                         \
  }
static const DateMethod methods[] = {PART("FullYear", YEAR, 3),
                                     PART("Month", MONTH, 2),
                                     PART("Date", DAY, 1),
                                     PART("Hours", HOURS, 4),
                                     PART("Minutes", MINUTES, 3),
                                     PART("Seconds", SECONDS, 2),
                                     PART("Milliseconds", MILLISECONDS, 1),
                                     {"getYear", GET_SHORT_YEAR, 0, 0, 0},
                                     {"setYear", SET_SHORT_YEAR, 0, 0, 1},
                                     {"getDay", GET_WEEKDAY, 0, 0, 0},
                                     {"getUTCDay", GET_WEEKDAY, 0, 1, 0},
                                     {"getTime", GET_TIME, 0, 0, 0},
                                     {"setTime", SET_TIME, 0, 0, 1},
                                     {"getTimezoneOffset", GET_OFFSET, 0, 0, 0},
                                     {"valueOf", GET_TIME, 0, 0, 0},
                                     {"toString", TO_TEXT, 0, 0, 0},
                                     {"toDateString", TO_DAY_TEXT, 0, 0, 0},
                                     {"toTimeString", TO_CLOCK_TEXT, 0, 0, 0},
                                     {"toJSON", TO_JSON, 0, 0, 1},
                                     {"toTemporalInstant", TO_INSTANT, 0, 0, 0},
                                     {"toISOString", TO_ISO, 0, 1, 0},
                                     {"toUTCString", TO_UTC_TEXT, 0, 1, 0},
                                     {"toLocaleDateString", TO_LOCALE_DAY, 0, 0, 0},
                                     {"toLocaleTimeString", TO_LOCALE_CLOCK, 0, 0, 0},
                                     {"toLocaleString", TO_LOCALE, 0, 0, 0}};
#undef PART

static int installed;
/* The key only this module holds, and the engine's operations. */
static Value state_key, state_set, state_get, date_name, local_time, make_instant;
static Value date_prototype, date_constructor;

/* The parts of the host's local time, in the order of the fields. */
enum { LOCAL_OFFSET = MILLISECONDS, LOCAL_ZONE, LOCAL_PARTS };

static Value part_names[LOCAL_PARTS];

static Value local_part(double seconds, int part) {
  return zxv_call2(local_time, zxv_number(seconds), part_names[part]);
}

/* Seconds east of UTC. Zone rules are probed a day past the range of times. */
static double zone_offset(void *unused, double utc) {
  (void)unused;
  double limit = 8640000000000.0;
  utc = utc > limit ? limit : utc < -limit ? -limit : utc;
  return -floor(zxv_as_number(local_part(utc, LOCAL_OFFSET)) * 60 + 0.5);
}

/* The time of a Date, or 0 without storing one. The engine compares the key by
 * identity, so only objects made here have a state, which is a number. */
static int date_time(Value value, double *time) {
  Value state = zxv_call2(state_get, value, state_key);
  if (zxv_value_type(state) != ZXV_NUMBER) {
    return 0;
  }
  *time = zxv_as_number(state);
  return 1;
}

static Value store_time(Value date, double time) {
  Value value = zx(time);
  zxv_invoke(state_set, date, state_key, date_name, value);
  return value;
}

static int split(double time, int utc, double fields[7]) {
  return isfinite(time) &&
         js_date_fields(time, utc ? 0 : zone_offset(NULL, floor(time / 1000)), fields);
}

/* One field, without computing the others. */
static double utc_field(double time, int field) {
  double seconds = floor(time / 1000);
  if (field == MILLISECONDS) {
    return time - seconds * 1000;
  }
  double days = floor(seconds / 86400);
  if (field >= HOURS) {
    int clock = (int)(seconds - days * 86400);
    return field == HOURS     ? clock / 3600
           : field == MINUTES ? clock / 60 % 60
                              : clock % 60;
  }
  double year;
  int month, day;
  ziran_civil_from_days(days, &year, &month, &day);
  return field == YEAR ? year : field == MONTH ? month - 1 : day;
}

/* The host's calendar already holds every local field. */
static double local_field(double time, int field) {
  double seconds = floor(time / 1000);
  if (field == MILLISECONDS) {
    return time - seconds * 1000;
  }
  double value = zxv_as_number(local_part(seconds, field));
  return field == MONTH ? value - 1 : value;
}

/* The instant of a local time. Only near a clock change do the offsets a day
 * before and after differ, and the general rule decides. */
static double join(const double fields[7], int utc) {
  double time = js_date_join(fields);
  if (utc || !js_date_near(time)) {
    return js_date_clip(time);
  }
  double seconds = floor(time / 1000), offset = zone_offset(NULL, seconds - 86400);
  if (offset != zone_offset(NULL, seconds + 86400)) {
    offset = seconds - ziran_zone_compatible(seconds, zone_offset, NULL);
  }
  return js_date_clip(time - offset * 1000);
}

/* No date text is longer than the buffer. */
static double parse_text(Value text) {
  unsigned short units[256];
  char bytes[256];
  unsigned count = (unsigned)fmin(zx_length(text), 257);
  if (count > 256) {
    return NAN;
  }
  zxv_unit_data(text, units, count);
  for (unsigned i = 0; i < count; i++) {
    if (units[i] > 127) {
      return NAN;
    }
    bytes[i] = (char)units[i];
  }
  double fixed = js_date_fixed(bytes, count);
  return fixed == fixed ? fixed : js_date_parse(bytes, count, zone_offset, NULL);
}

static double number_at(Value args, int i) {
  Value value = zx_get(args, i);
  return zxv_value_type(value) == ZXV_NUMBER ? zxv_as_number(value)
                                             : to_number(value, primitive_key);
}

/* The fields a constructor or Date.UTC receives, converted in order. */
static double time_from(Value args, int utc) {
  double fields[7] = {NAN, 0, 1, 0, 0, 0, 0};
  int count = (int)fmin(7, zx_length(args));
  for (int i = 0; i < count; i++) {
    fields[i] = number_at(args, i);
  }
  double year = trunc(fields[0]);
  if (year >= 0 && year <= 99) {
    fields[0] = 1900 + year;
  }
  return join(fields, utc);
}

static Value english_text(double time, int day, int clock) {
  double fields[7];
  if (!split(time, 0, fields)) {
    return zx("Invalid Date");
  }
  char text[64];
  double seconds = floor(time / 1000);
  size_t count = js_date_english(fields, zone_offset(NULL, seconds), day, clock, text);
  Value out = zxv_string_from_utf8(text, count);
  return clock ? zx_method(out, "concat", " (", local_part(seconds, LOCAL_ZONE), ")")
               : out;
}

/* The first requested locale as text; an Intl.Locale converts itself. */
static Value first_locale(Value locales) {
  if (zxv_value_type(locales) == ZXV_ARRAY) {
    locales = zx_get(locales, 0);
  }
  return object(locales) ? zx_method(locales, "toString") : locales;
}

/* Writes what this module leaves to the locale data. */
static Value format_date;

static void connectLocale(Value formatDate) {
  format_date = formatDate;
}

/* Without locale data a date has the three forms this module writes itself, and every
 * other language gets the English one. SHOWN has the fields in the time zone of the
 * options, or is undefined for the local one. Options for single fields are not read.
 */
static Value plain_text(double time, Value locales, Value shown, int day, int clock) {
  Value locale = first_locale(locales);
  int style = zx_equal(locale, "en-GB")                             ? JS_DATE_GB
              : zx_equal(locale, "de-DE") || zx_equal(locale, "de") ? JS_DATE_DE
                                                                    : JS_DATE_US;
  double fields[7] = {0};
  char text[64];
  if (zxv_value_type(shown) == ZXV_ARRAY) {
    for (int i = 0; i < 6; i++) {
      fields[i] = zx_number(zx_get(shown, i)) - (i == 1);
    }
  } else {
    split(time, 0, fields);
  }
  return zxv_string_from_utf8(text, js_date_locale(fields, style, day, clock, text));
}

static Value locale_text(double time, Value args, int day, int clock) {
  Value locales = zx_get(args, 1), options = zx_get(args, 2), none = zx_undefined();
  double fields[7];
  if (!split(time, 0, fields)) {
    return zx("Invalid Date");
  }
  int style = zxv_same(locales, none) || zx_equal(locales, "en-US") ? JS_DATE_US
              : zx_equal(locales, "en-GB")                          ? JS_DATE_GB
              : zx_equal(locales, "de-DE")                          ? JS_DATE_DE
                                                                    : -1;
  if (style >= 0 && zxv_same(options, none)) {
    char text[64];
    return zxv_string_from_utf8(text, js_date_locale(fields, style, day, clock, text));
  }
  if (!callable(format_date)) {
    zxv_throw(zxv_range_error(zx("this program has no locale data for dates")));
  }
  Value needs = zx((day ? 1 : 0) + (clock ? 2 : 0));
  Value text =
      zxv_call_receiver(format_date, none, zx_list(time, locales, options, needs));
  return zxv_is_string(text) ? text : plain_text(time, locales, text, day, clock);
}

/* Generic, unlike the other methods: any object with toISOString will do. */
static Value to_json(Value receiver) {
  if (zxv_same(receiver, zx_undefined()) || zxv_same(receiver, zx_null())) {
    type_error("Date.prototype.toJSON called on null or undefined");
  }
  Value value = to_primitive(receiver, primitive_key, HINT_NUMBER);
  if (zxv_value_type(value) == ZXV_NUMBER && !isfinite(zxv_as_number(value))) {
    return zx_null();
  }
  Value method = zx_get(receiver, "toISOString");
  if (!callable(method)) {
    type_error("toISOString is not a function");
  }
  return zxv_call_receiver(method, receiver, zx_array());
}

/* Conversions run before the fields change and may themselves change the date;
 * the setter continues from the time it saw first. */
static Value set_field(const DateMethod *method, Value date, double time, Value args) {
  double fields[7] = {1970, 0, 1, 0, 0, 0, 0}, values[4] = {NAN};
  int count = (int)fmin(method->length, zx_length(args) - 1);
  for (int i = 0; i < count; i++) {
    values[i] = number_at(args, i + 1);
  }
  if (!split(time, method->utc, fields) && method->field != YEAR) {
    return zx(NAN);
  }
  for (int i = 0; i < (count ? count : 1); i++) {
    fields[method->field + i] = values[i];
  }
  return store_time(date, join(fields, method->utc));
}

/* The years 0 to 99 mean 1900 to 1999. */
static Value set_short_year(Value date, double time, double year) {
  double fields[7] = {1970, 0, 1, 0, 0, 0, 0};
  split(time, 0, fields);
  year = trunc(year);
  fields[YEAR] = year >= 0 && year <= 99 ? year + 1900 : year;
  return store_time(date, join(fields, 0));
}

/* ARGS is [receiver, ...arguments]. */
static Value date_method(Value context, Value args) {
  const DateMethod *method = &methods[(int)zxv_as_number(context)];
  Value date = zx_get(args, 0);
  double time, fields[7];
  if (method->operation == TO_JSON) {
    return to_json(date);
  }
  if (!date_time(date, &time)) {
    type_error("this is not a Date object");
  }
  switch (method->operation) {
  case GET_FIELD:
    return zx(!isfinite(time) ? NAN
              : method->utc   ? utc_field(time, method->field)
                              : local_field(time, method->field));
  case SET_FIELD:
    return set_field(method, date, time, args);
  case GET_SHORT_YEAR:
    return zx(split(time, 0, fields) ? fields[YEAR] - 1900 : NAN);
  case SET_SHORT_YEAR:
    return set_short_year(date, time, to_number(zx_get(args, 1), primitive_key));
  case GET_WEEKDAY:
    return zx(split(time, method->utc, fields) ? js_date_weekday(fields) : NAN);
  case GET_TIME:
    return zx(time);
  case SET_TIME:
    return store_time(date, js_date_clip(to_number(zx_get(args, 1), primitive_key)));
  case GET_OFFSET:
    return zx(isfinite(time) ? trunc(-zone_offset(NULL, floor(time / 1000)) / 60) + 0.0
                             : NAN);
  case TO_TEXT:
    return english_text(time, 1, 1);
  case TO_DAY_TEXT:
    return english_text(time, 1, 0);
  case TO_CLOCK_TEXT:
    return english_text(time, 0, 1);
  case TO_ISO:
    return formatISODate(time);
  case TO_UTC_TEXT: {
    char text[64];
    return split(time, 1, fields)
               ? zxv_string_from_utf8(text, js_date_utc_text(fields, text))
               : zx("Invalid Date");
  }
  case TO_LOCALE:
    return locale_text(time, args, 1, 1);
  case TO_LOCALE_DAY:
    return locale_text(time, args, 1, 0);
  case TO_LOCALE_CLOCK:
    return locale_text(time, args, 0, 1);
  default:
    if (!isfinite(time)) {
      zxv_throw(zxv_range_error(zx("Invalid time value")));
    }
    if (!callable(make_instant)) {
      type_error("Date.prototype.toTemporalInstant needs Temporal in the program");
    }
    return zxv_call1(make_instant, zx(time));
  }
}

static Value date_primitive(Value unused, Value args) {
  (void)unused;
  Value receiver = zx_get(args, 0), hint = zx_get(args, 1);
  if (!object(receiver)) {
    type_error("Date.prototype[Symbol.toPrimitive] called on a non-object");
  }
  int text = zx_equal(hint, "string") || zx_equal(hint, "default");
  if (!text && !zx_equal(hint, "number")) {
    type_error("invalid Date conversion hint");
  }
  return ordinary_primitive(receiver, text);
}

static Value date_call(Value unused, Value args) {
  (void)unused;
  (void)args;
  return english_text(zxv_now(), 1, 1);
}

static double constructed_time(Value args) {
  double time;
  int count = zx_length(args);
  if (!count) {
    return zxv_now();
  }
  if (count > 1) {
    return time_from(args, 0);
  }
  Value value = zx_get(args, 0);
  if (zxv_value_type(value) != ZXV_NUMBER) {
    if (date_time(value, &time)) {
      return time;
    }
    value = to_primitive(value, primitive_key, HINT_DEFAULT);
    if (zxv_value_type(value) == ZXV_STRING) {
      return parse_text(value);
    }
  }
  return js_date_clip(to_number(value, primitive_key));
}

static Value date_with(double time, Value prototype) {
  return zxv_invoke(state_set, zx_undefined(), state_key, date_name, zxv_number(time),
                    prototype);
}

/* `new Date(...)` where the frontend knows the constructor. */
static Value newDate(Value args) {
  return date_with(constructed_time(args), date_prototype);
}

static Value date_construct(Value unused, Value call) {
  (void)unused;
  Value target = zx_get(call, 2);
  double time = constructed_time(zx_get(call, 1));
  Value prototype = zxv_call3(engine_get, target, zx("prototype"), target);
  return date_with(time, target_parent(target, prototype, "Date", date_prototype));
}

static Value date_now(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx(zxv_now());
}

static Value date_parse(Value unused, Value args) {
  (void)unused;
  Value text = to_primitive(zx_get(args, 0), primitive_key, HINT_STRING);
  return zx(parse_text(zx_text(text)));
}

static Value date_utc(Value unused, Value args) {
  (void)unused;
  return zx(time_from(args, 1));
}

/* The frontend connects the two when a program has both. */
static void connectTemporal(Value instantFromMilliseconds) {
  make_instant = instantFromMilliseconds;
}

static Value getDate(void) {
  return date_constructor;
}

static void installDate(void) {
  if (installed) {
    return;
  }
  engine_install();
  state_key = zx_object();
  date_name = zx("Date");
  state_set = ENGINE_STATE_SET;
  state_get = ENGINE_STATE_GET;
  local_time = ENGINE_LOCAL_TIME;
  static const char *const parts[] = {"year",   "month",  "day",    "hour",
                                      "minute", "second", "offset", "zone"};
  for (int i = 0; i < LOCAL_PARTS; i++) {
    part_names[i] = zx(parts[i]);
  }
  date_prototype = zx_object();
  register_parent("Date", date_prototype);
  for (int i = 0; i < (int)(sizeof methods / sizeof *methods); i++) {
    Value name = zx(methods[i].name);
    Value function = zxv_bind_receiver(date_method, zx(i), name, zx(methods[i].length));
    zxv_define_property(date_prototype, name,
                        zx_props("value", function, "writable", 1, "configurable", 1));
  }
  zxv_define_property(date_prototype, zx("toGMTString"),
                      zx_props("value", zx_get(date_prototype, "toUTCString"),
                               "writable", 1, "configurable", 1));
  Value convert = zxv_bind_receiver(date_primitive, zx_undefined(),
                                    zx("[Symbol.toPrimitive]"), zx(1));
  zxv_define_property(date_prototype, primitive_key,
                      zx_props("value", convert, "configurable", 1));
  Value record = constructor_record(), none = zx_undefined();
  Value now = zxv_bind_method(date_now, none);
  zxv_call2(engine_set_prototype, record, zxv_call1(engine_prototype, now));
  zxv_define_property(record, zx("length"), zx_props("value", 7, "configurable", 1));
  zxv_define_property(record, zx("name"), zx_props("value", "Date", "configurable", 1));
  zxv_define_property(record, zx("prototype"),
                      zx_props("value", date_prototype, "writable", 0));
  define_method(record, "now", 0, now);
  define_method(record, "parse", 1, zxv_bind_method(date_parse, none));
  define_method(record, "UTC", 7, zxv_bind_method(date_utc, none));
  date_constructor = constructor_new(record, none, date_call, date_construct);
  zxv_define_property(
      date_prototype, zx("constructor"),
      zx_props("value", date_constructor, "writable", 1, "configurable", 1));
  installed = 1;
}

/* A new Date of the same time, for structuredClone. */
static Value copyDate(Value date) {
  double time;
  return date_time(date, &time) ? date_with(time, date_prototype) : zx_undefined();
}

static void zx_module_init(void) {
  make_instant = format_date = zx_undefined();
  zxv_export("connectTemporal", zxv_callback(connectTemporal));
  zxv_export("connectLocale", zxv_callback(connectLocale));
  zxv_export("clipDateTime", zxv_callback(clipDateTime));
  zxv_export("makeUTCDate", zxv_callback(makeUTCDate));
  zxv_export("parseISODateUTC", zxv_callback(parseISODateUTC));
  zxv_export("formatISODate", zxv_callback(formatISODate));
  zxv_export("getDate", zxv_callback(getDate));
  zxv_export("copyDate", zxv_callback(copyDate));
  zxv_export("newDate", zxv_callback(newDate));
  zxv_export("installDate", zxv_callback(installDate));
}
