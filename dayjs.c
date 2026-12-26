#define DAYJS 1
#include "library_chain.h"

static Value factory, extension_class, english;

enum {
  GET = EXTRA,
  SET,
  SAME,
  BEFORE,
  AFTER,
  DIFF,
  OFFSET,
  JSON_DATE,
  STRING_DATE,
  LOCALE
};

static Value as_date(Value input) {
  if (missing(input)) {
    input = zx(zxv_now());
  }
  if (zxv_value_type(input) == ZXV_NULL) {
    input = zx(NAN);
  }
  if (marked(input, "$isDayjsObject")) {
    input = zx_method(input, "valueOf");
  }
  return iso_date(input, 0);
}

/* Interpolate between consecutive clamped anniversaries. Anchor at the
 * later day of month so that Jan 31 and Feb 28 are one whole month apart. */
static double month_gap(Value a, Value b) {
  int reverse = part(a, DAY, 0) < part(b, DAY, 0);
  if (reverse) {
    Value tmp = a;
    a = b;
    b = tmp;
  }
  double n = (part(b, YEAR, 0) - part(a, YEAR, 0)) * 12 + part(b, MONTH, 0) -
             part(a, MONTH, 0);
  Value anchor = date_of(a), next = date_of(a);
  shift(anchor, MONTH, n, 0);
  double delta = millis(b) - millis(anchor);
  shift(next, MONTH, n + (delta < 0 ? -1 : 1), 0);
  return (reverse ? 1 : -1) * (n + delta / fabs(millis(next) - millis(anchor)));
}

static double difference(Value d, Value other, int k) {
  if (k == YEAR || k == MONTH || k == QUARTER) {
    return month_gap(d, other) / (k == YEAR ? 12 : k == QUARTER ? 3 : 1);
  }
  double elapsed = millis(d) - millis(other);
  if (k == DAY || k == WEEK) {
    elapsed += (offset_minutes(d, 0) - offset_minutes(other, 0)) * 60000;
    return elapsed / (k == WEEK ? 604800000 : 86400000);
  }
  return elapsed / (k == HOUR ? 3600000 : k == MINUTE ? 60000 : k == SECOND ? 1000 : 1);
}

static Value extra_operation(Value d, int utc, int op, Value args) {
  (void)utc;
  Value arg = zx_get(args, 0), second = zx_get(args, 1);
  switch (op) {
  case SAME:
  case BEFORE:
  case AFTER: {
    double target = millis(as_date(arg));
    int k = unit(second);
    Value upper = date_of(d);
    edge(d, k, 0, 0);
    edge(upper, k, 1, 0);
    return zx_bool(op == BEFORE  ? millis(upper) < target
                   : op == AFTER ? millis(d) > target
                                 : millis(d) <= target && target <= millis(upper));
  }
  case DIFF: {
    double n = difference(d, as_date(arg), unit(second));
    return zx(zx_truth(zx_get(args, 2)) ? n : trunc(n) + 0.0);
  }
  case OFFSET:
    return zx(offset_minutes(d, 0));
  case JSON_DATE:
    return isfinite(millis(d)) ? zx_method(d, "toISOString") : zx_null();
  case STRING_DATE:
    return zx_method(d, "toUTCString");
  case LOCALE:
    return missing(arg) ? zx_get(english, "name") : wrap(d, 0);
  default:
    break;
  }
  int k = op == GET || op == SET ? unit(arg) : op == WEEKDAY ? WEEKDAY : op - GET_YEAR;
  if (op == GET || op == SET) {
    if (k == DAY) {
      k = WEEKDAY;
    } else if (k == CALENDAR_DATE) {
      k = DAY;
    }
  }
  double current = k == WEEKDAY ? weekday(d, 0) : part(d, k, 0);
  if (op == GET || (op == WEEKDAY && missing(arg))) {
    return zx(current);
  }
  double value = zx_number(op == SET ? second : arg);
  if (k == YEAR || k == MONTH || k == WEEKDAY) {
    shift(d, k == WEEKDAY ? DAY : k, value - current, 0);
  } else if (k == DAY) {
    set_day(d, value, 0);
  } else if (k >= HOUR && k <= MS) {
    set_clock(d, k, value, 0);
  }
  return wrap(d, 0);
}

/* Plugins can replace $d and explicitly refresh the cached calendar fields. */
static Value refresh(Value parse, Value args) {
  Value self = zx_get(args, 0);
  Value d =
      zx_truth(parse) ? as_date(zx_get(zx_get(args, 1), "date")) : zx_get(self, "$d");
  initialize_chain(self, d, 0);
  return zx_undefined();
}

static void attach(Value result, Value d, int utc) {
  static const char *const cache[] = {"$y", "$M", "$D", "$H", "$m", "$s", "$ms"};
  zx_set(result, "$d", d);
  for (int k = YEAR; k <= MS; k++) {
    zx_set(result, cache[k], part(d, k, utc));
  }
  zx_set(result, "$W", weekday(d, utc));
  double t = millis(d);
  zxv_set_prototype(result, zx_get(extension_class, "prototype"));
  zx_set(result, "$isDayjsObject", zx_bool(1));
  METHOD("get", GET);
  METHOD("set", SET);
  METHOD("day", WEEKDAY);
  METHOD("isSame", SAME);
  METHOD("isBefore", BEFORE);
  METHOD("isAfter", AFTER);
  METHOD("diff", DIFF);
  METHOD("utcOffset", OFFSET);
  METHOD("toJSON", JSON_DATE);
  METHOD("toString", STRING_DATE);
  METHOD("locale", LOCALE);
}

static Value dayjs(Value mode, Value args) {
  Value input = zx_get(args, 0);
  if (zx_equal(mode, "extend")) {
    if (!zx_truth(zx_get(input, "$i"))) {
      zxv_call3(input, zx_get(args, 1), extension_class, factory);
      zx_set(input, "$i", zx_bool(1));
    }
    return factory;
  }
  if (zx_equal(mode, "isDayjs")) {
    return zx_bool(marked(input, "$isDayjsObject"));
  }
  if (zx_equal(mode, "unix")) {
    input = zx(zx_number(input) * 1000);
  }
  if (zx_equal(mode, "locale")) {
    return zx_get(english, "name");
  }
  return wrap(as_date(input), 0);
}

static void zx_module_init(void) {
  init_dates();
  factory = zxv_bind_method(dayjs, zx_undefined());
  Value proto = zx_object();
  zx_set(proto, "parse", zxv_bind_receiver(refresh, zx_bool(1), zx("parse"), zx(1)));
  zx_set(proto, "init", zxv_bind_receiver(refresh, zx_bool(0), zx("init"), zx(0)));
  extension_class = zx_props("prototype", proto);
  Value months = zx_array(), days = zx_array();
  for (int i = 0; i < 12; i++) {
    zx_set(months, i, english_months[i]);
  }
  for (int i = 0; i < 7; i++) {
    zx_set(days, i, english_days[i]);
  }
  english = zx_props("name", "en", "months", months, "weekdays", days);
  zx_set(factory, "en", english);
  zx_set(factory, "Ls", zx_props("en", english));
  zx_set(factory, "p", zx_object());
  zx_set(factory, "extend", zxv_bind_method(dayjs, zx("extend")));
  zx_set(factory, "isDayjs", zxv_bind_method(dayjs, zx("isDayjs")));
  zx_set(factory, "unix", zxv_bind_method(dayjs, zx("unix")));
  zx_set(factory, "locale", zxv_bind_method(dayjs, zx("locale")));
  zxv_export("default", factory);
  zxv_export("dayjs", factory);
}
