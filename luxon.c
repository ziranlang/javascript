#define DAYJS 0
#include "library_chain.h"
#include "luxon_formats.h"
#include "builtins.h"
#include "luxon_zones.h"

enum {
  GET = EXTRA,
  SET,
  EQUALS,
  HAS_SAME,
  DIFF,
  SECONDS,
  ISO_TIME,
  ISO_STAMP,
  ISO_WEEK,
  HTTP,
  OBJECT,
  UTC,
  LOCAL,
  ZONE,
  TEXT,
  SQL_TIME,
  SQL_STAMP,
  RFC2822,
  UNTIL
};

enum {
  FROM_DATE,
  FROM_ISO,
  FROM_SECONDS,
  FROM_OBJECT,
  MAKE_LOCAL,
  MAKE_UTC,
  IS_DATETIME,
  MINIMUM,
  MAXIMUM,
  INVALID
};

static int use_utc(Value zone) {
  return zx_equal(zone, "utc") || zx_equal(zone, "UTC");
}

/* ISO weeks use the Monday containing Jan 4. The default US locale uses
 * Sunday and the week containing Jan 1. */
static double first_week(int year, int local) {
  int day = local ? 1 : 4;
  return ziran_days_from_civil(year, 1, day) -
         (ziran_weekday_of(year, 1, day) + local) % 7;
}

static Value week_fields(Value d, int utc, int local) {
  int year = (int)part(d, YEAR, utc);
  double day =
      ziran_days_from_civil(year, (int)part(d, MONTH, utc) + 1, part(d, DAY, utc));
  if (day < first_week(year, local)) {
    year--;
  } else if (day >= first_week(year + 1, local)) {
    year++;
  }
  double first = first_week(year, local);
  return zx_list(year, 1 + floor((day - first) / 7), 1 + fmod(day - first, 7),
                 (first_week(year + 1, local) - first) / 7);
}

static Value components(Value d, int utc) {
  Value out = zx_object();
  if (isfinite(millis(d))) {
    for (int i = YEAR; i <= MS; i++) {
      zx_set(out, units[i], part(d, i, utc) + (i == MONTH));
    }
  }
  return out;
}

/* Apply calendar fields together so setting February and a day on January
 * 31 does not first overflow into March. Missing lower units default only
 * during construction. */
static Value build_fields(Value fields, int utc, int setting, Value d, int positional) {
  double data[7];
  int seen = 0, explicit_day = 0;
  for (int k = YEAR; k <= MS; k++) {
    Value value = positional ? zx_get(fields, k) : zx_get(fields, units[k]);
    if (!positional && missing(value)) {
      value = zx_get(fields, plurals[k]);
    }
    if (!missing(value) && zxv_value_type(value) != ZXV_OBJECT) {
      data[k] = zx_number(value);
      seen = 1;
      if (k == DAY) {
        explicit_day = 1;
      }
    } else if (!seen || setting) {
      data[k] = part(d, k, utc) + (k == MONTH);
    } else {
      data[k] = k <= DAY ? 1 : 0;
    }
    if (!isfinite(data[k]) || fabs(data[k]) > 100000000 ||
        (!setting && data[k] != trunc(data[k]))) {
      return date_of(zx(NAN));
    }
  }
  int maxday = ziran_days_in_month((int)data[YEAR], (int)data[MONTH]);
  if (setting && !explicit_day && maxday && data[DAY] > maxday) {
    data[DAY] = maxday;
  }
  if (!setting &&
      (data[DAY] < 1 || data[DAY] > maxday || data[HOUR] < 0 || data[HOUR] > 24 ||
       data[MINUTE] < 0 || data[MINUTE] > 59 || data[SECOND] < 0 || data[SECOND] > 59 ||
       data[MS] < 0 || data[MS] > 999 ||
       (data[HOUR] == 24 && (data[MINUTE] || data[SECOND] || data[MS])))) {
    return date_of(zx(NAN));
  }
  if (utc) {
    zx_method(d, "setUTCFullYear", data[YEAR], data[MONTH] - 1, data[DAY]);
    zx_method(d, "setUTCHours", data[HOUR], data[MINUTE], data[SECOND], data[MS]);
  } else {
    zx_method(d, "setFullYear", data[YEAR], data[MONTH] - 1, data[DAY]);
    zx_method(d, "setHours", data[HOUR], data[MINUTE], data[SECOND], data[MS]);
  }
  return d;
}

static Value dt_now(void) {
  return date_of(zx_call(zx_get(lux_settings, "now")));
}

static Value create_date(Value mode, Value args) {
  int kind = zx_number(mode);
  Value input = zx_get(args, 0), opts = zx_get(args, 1);
  int utc = zxv_value_type(opts) == ZXV_OBJECT && use_utc(zx_get(opts, "zone"));
  switch (kind) {
  case IS_DATETIME:
    return zx_bool(marked(input, "isLuxonDateTime"));
  case MINIMUM:
  case MAXIMUM:
    for (int i = 1; i < zx_length(args); i++) {
      Value candidate = zx_get(args, i);
      double delta = zx_number(zx_method(candidate, "valueOf")) -
                     zx_number(zx_method(input, "valueOf"));
      if (kind == MINIMUM ? delta < 0 : delta > 0) {
        input = candidate;
      }
    }
    return input;
  case MAKE_LOCAL:
  case MAKE_UTC:
    utc = kind == MAKE_UTC;
    return wrap(build_fields(args, utc, 0, dt_now(), 1), utc);
  case FROM_OBJECT:
    return wrap(build_fields(input, utc, 0, dt_now(), 0), utc);
  case FROM_SECONDS:
    return wrap(date_of(zx(zx_number(input) * 1000)), utc);
  case FROM_ISO: {
    /* Date normalizes nonexistent month days, whereas Luxon rejects them. */
    if (zxv_value_type(input) == ZXV_STRING && zx_length(input) >= 10 &&
        zxv_char_code(input, 4) == '-' && zxv_char_code(input, 7) == '-') {
      double year = zx_number(zx_method(input, "slice", 0, 4));
      double month = zx_number(zx_method(input, "slice", 5, 7));
      double day = zx_number(zx_method(input, "slice", 8, 10));
      if (!(year >= 0 && year <= 9999 && month >= 1 && month <= 12 && day >= 1 &&
            day <= ziran_days_in_month((int)year, (int)month))) {
        return wrap(date_of(zx(NAN)), utc);
      }
    }
    return wrap(iso_date(input, utc), utc);
  }
  case INVALID: {
    Value invalid = wrap(date_of(zx(NAN)), utc);
    zx_set(invalid, "invalidReason", input);
    zx_set(invalid, "invalidExplanation", missing(opts) ? zx_null() : opts);
    return invalid;
  }
  default:
    return wrap(date_of(input), utc);
  }
}

static void configure(Value target, Value opts);

static Value create(Value mode, Value args) {
  Value result = create_date(mode, args);
  if (marked(result, "isLuxonDateTime") && zx_number(mode) != MINIMUM &&
      zx_number(mode) != MAXIMUM) {
    Value opts = zx_get(args, 1);
    if (zxv_value_type(opts) == ZXV_OBJECT) {
      configure(result, opts);
    }
  }
  return result;
}

static Value iso_text(Value d, int utc, int op) {
  if (!isfinite(millis(d))) {
    return op == TEXT ? zx("Invalid DateTime") : zx_null();
  }
  if (op == RFC2822) {
    Value date =
        zx_method(english_name(d, 0, utc, 3), "concat", ", ",
                  padded(part(d, DAY, utc), 2), " ", english_name(d, 1, utc, 3));
    return zx_method(date, "concat", render(d, zx(" yyyy HH:mm:ss "), 0, utc),
                     offset_text(d, utc, 0));
  }
  if (op == ISO_WEEK) {
    Value week = week_fields(d, utc, 0);
    return zx_method(padded(zx_number(zx_get(week, 0)), 4), "concat", "-W",
                     padded(zx_number(zx_get(week, 1)), 2), "-", zx_get(week, 2));
  }
  int sql = op == SQL_TIME || op == SQL_STAMP;
  Value pattern = op == ISO_TIME || op == SQL_TIME ? zx("HH:mm:ss.SSS")
                  : sql                            ? zx("yyyy-MM-dd HH:mm:ss.SSS")
                                                   : zx("yyyy-MM-dd'T'HH:mm:ss.SSS");
  Value suffix = utc ? zx("Z") : offset_text(d, utc, 1);
  return zx_method(render(d, pattern, 0, utc), "concat", sql ? " " : "", suffix);
}

static double civil_day(Value d, int utc) {
  return ziran_days_from_civil(part(d, YEAR, utc), (int)part(d, MONTH, utc) + 1,
                               part(d, DAY, utc));
}

/* A partial calendar unit is measured against the next actual boundary,
 * including shorter months and 23/25-hour days. */
static double elapsed_units(Value a, Value b, int k, int utc) {
  double delta = millis(a) - millis(b);
  if (!isfinite(delta)) {
    return NAN;
  }
  if (k >= HOUR && k <= MS) {
    return delta / (k == HOUR ? 3600000 : k == MINUTE ? 60000 : k == SECOND ? 1000 : 1);
  }
  int sign = delta < 0 ? -1 : 1;
  if (sign < 0) {
    Value tmp = a;
    a = b;
    b = tmp;
  }
  int calendar = k == DAY || k == WEEK ? DAY : MONTH;
  int stride = k == WEEK ? 7 : k == QUARTER ? 3 : k == YEAR ? 12 : 1;
  double distance = calendar == DAY ? civil_day(a, utc) - civil_day(b, utc)
                                    : (part(a, YEAR, utc) - part(b, YEAR, utc)) * 12 +
                                          part(a, MONTH, utc) - part(b, MONTH, utc);
  double whole = floor(distance / stride);
  Value anchor = date_of(b), next = date_of(b);
  shift(anchor, calendar, whole * stride, utc);
  if (millis(anchor) > millis(a)) {
    whole--;
    anchor = date_of(b);
    shift(anchor, calendar, whole * stride, utc);
  }
  shift(next, calendar, (whole + 1) * stride, utc);
  return sign *
         (whole + (millis(a) - millis(anchor)) / (millis(next) - millis(anchor)));
}

static Value lux_duration(Value fields);
static Value lux_interval(Value a, Value b);
#include "luxon_locale.h"

static Value extra_operation(Value d, int utc, int op, Value args) {
  Value arg = zx_get(args, 0), other = zx_get(args, 1);
  int valid = isfinite(millis(d));
  switch (op) {
  case UNTIL:
    return lux_interval(wrap(d, utc), arg);
  case GET:
    return zx_get(wrap(d, utc), arg);
  case SET:
    return wrap(build_fields(arg, utc, 1, d, 0), utc);
  case OBJECT:
    return components(d, utc);
  case SECONDS:
    return zx(millis(d) / 1000);
  case UTC:
  case LOCAL:
  case ZONE:
    return wrap(d, op == UTC || (op == ZONE && use_utc(arg)));
  case HTTP:
    return valid ? zx_method(d, "toUTCString") : zx_null();
  case EQUALS:
  case HAS_SAME:
  case DIFF: {
    if (!marked(arg, "isLuxonDateTime")) {
      return zx_bool(0);
    }
    double t = zx_number(zx_method(arg, "valueOf"));
    if (op == EQUALS) {
      return zx_bool(valid && t == millis(d) &&
                     utc == zx_truth(zx_get(arg, "isOffsetFixed")));
    }
    int k = missing(other) ? MS : unit(other);
    if (op == DIFF) {
      Value result = zx_object();
      if ((k >= YEAR && k <= MS) || k == WEEK || k == QUARTER) {
        const char *key = k == WEEK ? "weeks" : k == QUARTER ? "quarters" : plurals[k];
        zx_set(result, key, elapsed_units(d, date_of(zx(t)), k, utc));
      }
      return lux_duration(result);
    }
    /* hasSame compares wall clocks in the other DateTime's zone. */
    int target_utc = zx_truth(zx_get(arg, "isOffsetFixed"));
    if (target_utc != utc) {
      if (!valid) {
        return zx_bool(0);
      }
      d = build_fields(components(d, utc), target_utc, 0, date_of(zx(0)), 0);
      utc = target_utc;
    }
    Value upper = date_of(d);
    edge(d, k, 0, utc);
    edge(upper, k, 1, utc);
    return zx_bool(millis(d) <= t && t <= millis(upper));
  }
  default:
    return iso_text(d, utc, op);
  }
}

static void attach(Value result, Value d, int utc) {
  double t = millis(d);
  zx_set(result, "isLuxonDateTime", zx_bool(1));
  METHOD("until", UNTIL);
  METHOD("get", GET);
  METHOD("set", SET);
  METHOD("equals", EQUALS);
  METHOD("hasSame", HAS_SAME);
  METHOD("diff", DIFF);
  METHOD("toUnixInteger", UNIX);
  METHOD("toSeconds", SECONDS);
  METHOD("toObject", OBJECT);
  METHOD("toBSON", DATE);
  METHOD("toUTC", UTC);
  METHOD("toLocal", LOCAL);
  METHOD("setZone", ZONE);
  METHOD("toISOTime", ISO_TIME);
  METHOD("toISOWeekDate", ISO_WEEK);
  METHOD("toISO", ISO_STAMP);
  METHOD("toString", TEXT);
  METHOD("toJSON", ISO_STAMP);
  METHOD("toHTTP", HTTP);
  METHOD("toRFC2822", RFC2822);
  METHOD("toSQLDate", ISO);
  METHOD("toSQLTime", SQL_TIME);
  METHOD("toSQL", SQL_STAMP);
  zx_set(result, "invalidReason", isfinite(t) ? zx_null() : zx("invalid input"));
  zx_set(result, "invalidExplanation", zx_null());
  zx_set(result, "monthShort", english_name(d, 1, utc, 3));
  zx_set(result, "monthLong", english_name(d, 1, utc, 4));
  zx_set(result, "weekdayShort", english_name(d, 0, utc, 3));
  zx_set(result, "weekdayLong", english_name(d, 0, utc, 4));
  if (!isfinite(t)) {
    return;
  }
  int y = part(d, YEAR, utc), m = part(d, MONTH, utc) + 1;
  Value iso = week_fields(d, utc, 0), local = week_fields(d, utc, 1);
  zx_set(result, "isInLeapYear", zx_bool(ziran_is_leap_year(y)));
  zx_set(result, "daysInYear", 365 + ziran_is_leap_year(y));
  zx_set(result, "ordinal", ziran_days_before_month(y, m) + part(d, DAY, utc));
  zx_set(result, "quarter", 1 + (m - 1) / 3);
  zx_set(result, "weekday", zx_get(iso, 2));
  zx_set(result, "weekNumber", zx_get(iso, 1));
  zx_set(result, "weekYear", zx_get(iso, 0));
  zx_set(result, "weeksInWeekYear", zx_get(iso, 3));
  zx_set(result, "localWeekday", zx_get(local, 2));
  zx_set(result, "localWeekNumber", zx_get(local, 1));
  zx_set(result, "localWeekYear", zx_get(local, 0));
  zx_set(result, "weeksInLocalWeekYear", zx_get(local, 3));
  zx_set(result, "isWeekend", zx_bool(zx_number(zx_get(iso, 2)) >= 6));
  zx_set(result, "offset", offset_minutes(d, utc));
  zx_set(result, "isOffsetFixed", zx_bool(utc));
  int dst = 0;
  if (!utc) {
    Value winter = date_of(d), summer = date_of(d);
    shift(winter, MONTH, 1 - m, 0);
    shift(summer, MONTH, 7 - m, 0);
    dst = offset_minutes(d, 0) >
          fmin(offset_minutes(winter, 0), offset_minutes(summer, 0));
  }
  zx_set(result, "isInDST", zx_bool(dst));
  configure(result, zx_undefined());
}

#include "luxon_duration.h"
#include "luxon_interval.h"
#include "luxon_parser.h"

static void zx_module_init(void) {
  init_dates();
  Value api = zx_object();
#define FACTORY(NAME, MODE) zx_set(api, NAME, zxv_bind_method(create, zx(MODE)))
  FACTORY("fromISO", FROM_ISO);
  FACTORY("fromMillis", FROM_DATE);
  FACTORY("fromSeconds", FROM_SECONDS);
  FACTORY("fromJSDate", FROM_DATE);
  FACTORY("fromObject", FROM_OBJECT);
  FACTORY("local", MAKE_LOCAL);
  FACTORY("utc", MAKE_UTC);
  FACTORY("now", MAKE_LOCAL);
  FACTORY("min", MINIMUM);
  FACTORY("max", MAXIMUM);
  FACTORY("isDateTime", IS_DATETIME);
  FACTORY("invalid", INVALID);
  install_formats(api);
  dt_install_parse(api);
  Value zones = lux_zones_init();
  zxv_export("Zone", zx_get(zones, "Zone"));
  zxv_export("InvalidZone", zx_get(zones, "InvalidZone"));
  zxv_export("FixedOffsetZone", zx_get(zones, "FixedOffsetZone"));
  zxv_export("IANAZone", zx_get(zones, "IANAZone"));
  zxv_export("SystemZone", zx_get(zones, "SystemZone"));
  zxv_export("Info", zx_get(zones, "Info"));
  zxv_export("Settings", zx_get(zones, "Settings"));
  zxv_export("Interval", lux_interval_init());
  zxv_export("Duration", lux_duration_init());
  zxv_export("VERSION", zx("3.6.1"));
  zxv_export("DateTime", api);
}
