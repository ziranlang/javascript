static Value fns_defaults;

static Value getDefaultOptions(void) {
  Value out = zx_object(), keys = zxv_keys(fns_defaults);
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    zxv_set(out, key, zxv_get(fns_defaults, key));
  }
  return out;
}

static Value setDefaultOptions(Value options) {
  Value keys = zxv_keys(options);
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i), v = zxv_get(options, key);
    if (zxv_value_type(v) == ZXV_UNDEFINED) {
      zxv_delete_property(fns_defaults, key);
    } else {
      zxv_set(fns_defaults, key, v);
    }
  }
  return zx_undefined();
}

static Value constructFrom(Value reference, Value value) {
  if (zxv_value_type(reference) == ZXV_FUNCTION) {
    return zxv_call1(reference, value);
  }
  return date_of(value);
}

static Value constructNow(Value reference) {
  return constructFrom(reference, zxv_number(zxv_now()));
}

static Value transpose(Value input, Value target) {
  Value source = date_of(input), d = zxv_value_type(target) == ZXV_FUNCTION
                                         ? zxv_call1(target, zx(0))
                                         : date_of(zx(0));
  zx_method(d, "setFullYear", part(source, YEAR, 0), part(source, MONTH, 0),
            part(source, DAY, 0));
  zx_method(d, "setHours", part(source, HOUR, 0), part(source, MINUTE, 0),
            part(source, SECOND, 0), part(source, MS, 0));
  return d;
}

static Value clock_day(int offset) {
  return addDays(zxv_number(zxv_now()), offset);
}

#define RELATIVE_DAY(Name, Delta)                                                      \
  static Value startOf##Name(void) {                                                   \
    return startOfDay(clock_day(Delta));                                               \
  }                                                                                    \
  static Value endOf##Name(void) {                                                     \
    return endOfDay(clock_day(Delta));                                                 \
  }                                                                                    \
  static Value is##Name(Value input) {                                                 \
    return isSameDay(input, clock_day(Delta));                                         \
  }
RELATIVE_DAY(Today, 0)
RELATIVE_DAY(Tomorrow, 1)
RELATIVE_DAY(Yesterday, -1)
#define CURRENT(Name)                                                                  \
  static Value isThis##Name(Value input) {                                             \
    return isSame##Name(input, zxv_number(zxv_now()));                                 \
  }
CURRENT(Year)
CURRENT(Quarter)
CURRENT(Month)
CURRENT(Week)
CURRENT(ISOWeek)
CURRENT(Hour)
CURRENT(Minute)
CURRENT(Second)

static Value isPast(Value input) {
  return zx_bool(millis(date_of(input)) < zxv_now());
}

static Value isFuture(Value input) {
  return zx_bool(millis(date_of(input)) > zxv_now());
}

static double rounded_unit(Value method, double x) {
  if (zx_equal(method, "floor")) {
    return floor(x);
  }
  if (zx_equal(method, "ceil")) {
    return ceil(x);
  }
  if (zx_equal(method, "trunc")) {
    return trunc(x);
  }
  return floor(x + 0.5);
}

static Value round_clock(Value input, Value options, int hours) {
  double step = option_number(options, "nearestTo", 1);
  Value d = date_of(input);
  if (step < 1 || step > (hours ? 12 : 30)) {
    return date_of(zxv_number(NAN));
  }
  Value method =
      missing_field(options) ? zx_undefined() : zx_get(options, "roundingMethod");
  double current =
      part(d, MINUTE, 0) + part(d, SECOND, 0) / 60 + part(d, MS, 0) / 60000;
  if (hours) {
    current = part(d, HOUR, 0) + current / 60;
  }
  double rounded = rounded_unit(method, current / step) * step;
  if (hours) {
    zx_method(d, "setHours", rounded, 0, 0, 0);
  } else {
    zx_method(d, "setMinutes", rounded, 0, 0);
  }
  return d;
}

static Value roundToNearestMinutes(Value input, Value options) {
  return round_clock(input, options, 0);
}

static Value roundToNearestHours(Value input, Value options) {
  return round_clock(input, options, 1);
}
