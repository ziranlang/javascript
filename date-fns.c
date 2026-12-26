#include "library_date.h"

static Value parseISO(Value input) {
  return iso_date(input, 0);
}

static Value format(Value input, Value pattern) {
  Value d = date_of(input);
  if (!isfinite(millis(d))) {
    zxv_throw(zxv_range_error(zx("Invalid time value")));
  }
  return render(d, pattern, 0, 0);
}

static Value isValid(Value input) {
  if (zxv_value_type(input) == ZXV_NUMBER) {
    return zx_bool(isfinite(millis(date_of(input))));
  }
  Value copy = zx_call(zx_import("./date.c", "copyDate"), input);
  return zx_bool(zxv_value_type(copy) != ZXV_UNDEFINED && isfinite(millis(copy)));
}

#define UNIT(Name, K)                                                                  \
  static Value add##Name##s(Value input, double n) {                                   \
    Value d = date_of(input);                                                          \
    shift(d, K, n, 0);                                                                 \
    return d;                                                                          \
  }                                                                                    \
  static Value sub##Name##s(Value input, double n) {                                   \
    return add##Name##s(input, -n);                                                    \
  }

UNIT(Year, YEAR)

UNIT(Month, MONTH)

UNIT(Day, DAY)

UNIT(Hour, HOUR)

UNIT(Minute, MINUTE)

UNIT(Second, SECOND)

UNIT(Millisecond, MS)

#define EDGE(Name, K)                                                                  \
  static Value startOf##Name(Value input) {                                            \
    Value d = date_of(input);                                                          \
    boundary(d, K, 0, 0);                                                              \
    return d;                                                                          \
  }                                                                                    \
  static Value endOf##Name(Value input) {                                              \
    Value d = date_of(input);                                                          \
    boundary(d, K, 1, 0);                                                              \
    return d;                                                                          \
  }

EDGE(Year, YEAR)

EDGE(Month, MONTH)

EDGE(Day, DAY)

static void zx_module_init(void) {
  init_dates();
#define EXPORT(N) zxv_export(#N, zxv_callback(N))
  EXPORT(parseISO);
  EXPORT(format);
  EXPORT(isValid);
  zxv_export("toDate", zxv_callback(date_of));
  EXPORT(addYears);
  EXPORT(addMonths);
  EXPORT(addDays);
  EXPORT(addHours);
  EXPORT(addMinutes);
  EXPORT(addSeconds);
  EXPORT(addMilliseconds);
  EXPORT(subYears);
  EXPORT(subMonths);
  EXPORT(subDays);
  EXPORT(subHours);
  EXPORT(subMinutes);
  EXPORT(subSeconds);
  EXPORT(subMilliseconds);
  EXPORT(startOfYear);
  EXPORT(endOfYear);
  EXPORT(startOfMonth);
  EXPORT(endOfMonth);
  EXPORT(startOfDay);
  EXPORT(endOfDay);
}
