#include "library_date.h"

/* Each method carries its immutable instant, zone mode and operation. */
enum {
  ADD,
  SUB,
  START,
  END,
  FORMAT,
  DATE,
  VALUE,
  ISO,
  VALID,
  CLONE,
  UNIX,
  GET_YEAR,
  GET_MONTH,
  GET_DAY,
  GET_HOUR,
  GET_MINUTE,
  GET_SECOND,
  GET_MS,
  DAYS_IN_MONTH,
  WEEK,
  QUARTER,
  WEEKDAY,
  CALENDAR_DATE,
  EXTRA
};

static const char *const units[] = {"year",   "month",  "day",        "hour",
                                    "minute", "second", "millisecond"};
static const char *const plurals[] = {"years",   "months",  "days",        "hours",
                                      "minutes", "seconds", "milliseconds"};

static int unit(Value name) {
  static const char *const short_names[] = {"y", "M", "d", "h", "m", "s", "ms"};
  for (int k = 0; k <= MS; k++) {
    if (zx_equal(name, units[k]) || zx_equal(name, plurals[k]) ||
        zx_equal(name, short_names[k])) {
      return k;
    }
  }
  if (zx_equal(name, "week") || zx_equal(name, "weeks") || zx_equal(name, "w")) {
    return WEEK;
  }
  if (zx_equal(name, "quarter") || zx_equal(name, "quarters") || zx_equal(name, "Q")) {
    return QUARTER;
  }
  if (zx_equal(name, "date") || zx_equal(name, "D")) {
    return CALENDAR_DATE;
  }
  return -1;
}

static Value wrap(Value d, int utc);

static Value extra_operation(Value d, int utc, int op, Value args);
static void attach(Value result, Value d, int utc);

static int missing(Value v) {
  return zxv_value_type(v) == ZXV_UNDEFINED;
}

static int marked(Value v, const char *key) {
  return zxv_value_type(v) == ZXV_OBJECT && zx_truth(zx_get(v, key));
}

static double weekday(Value d, int utc) {
  return zx_number(utc ? zx_method(d, "getUTCDay") : zx_method(d, "getDay"));
}

static void edge(Value d, int k, int end, int utc) {
  if (k == WEEK) {
    double index = weekday(d, utc);
    if (!DAYJS) {
      index = fmod(index + 6, 7);
    }
    shift(d, DAY, (end ? 6 : 0) - index, utc);
    k = DAY;
  } else if (!DAYJS && k == QUARTER) {
    shift(d, MONTH, (end ? 2 : 0) - fmod(part(d, MONTH, utc), 3), utc);
    k = MONTH;
  } else if (k == CALENDAR_DATE) {
    k = DAY;
  }
  if (k >= YEAR && k <= MS) {
    boundary(d, k, end, utc);
  }
}

static void set_clock(Value d, int k, double value, int utc) {
  double h = part(d, HOUR, utc), m = part(d, MINUTE, utc), s = part(d, SECOND, utc),
         ms = part(d, MS, utc);
  if (k == HOUR) {
    h = value;
  }
  if (k == MINUTE) {
    m = value;
  }
  if (k == SECOND) {
    s = value;
  }
  if (k == MS) {
    ms = value;
  }
  if (utc) {
    zx_method(d, "setUTCHours", h, m, s, ms);
  } else {
    zx_method(d, "setHours", h, m, s, ms);
  }
}

static double quantity(Value obj, const char *multiple, const char *single) {
  Value v = zx_get(obj, multiple);
  if (missing(v)) {
    v = zx_get(obj, single);
  }
  return missing(v) ? 0 : zx_number(v);
}

static Value operation(Value context, Value args) {
  Value d = date_of(zx_get(context, 0)), arg = zx_get(args, 0);
  int utc = zx_truth(zx_get(context, 1)), op = zx_number(zx_get(context, 2));
  int valid = isfinite(millis(d));
  switch (op) {
  case ADD:
  case SUB: {
    int sign = op == ADD ? 1 : -1;
#if DAYJS
    Value name = zx_get(args, 1);
    int k = unit(name);
    double n = sign * zx_number(arg);
    if (k == WEEK) {
      k = DAY;
      n *= 7;
    }
    shift(d, k == -1 ? MS : k, k == DAY ? floor(n + 0.5) : n, utc);
#else
    if (zxv_value_type(arg) == ZXV_NUMBER) {
      shift(d, MS, sign * zx_number(arg), utc);
    } else {
      double amounts[7];
      for (int k = 0; k <= MS; k++) {
        amounts[k] = sign * quantity(arg, plurals[k], units[k]);
      }
      double quarters = sign * quantity(arg, "quarters", "quarter"),
             weeks = sign * quantity(arg, "weeks", "week");
      shift(d, MONTH,
            trunc(amounts[YEAR]) * 12 + trunc(quarters) * 3 + trunc(amounts[MONTH]),
            utc);
      shift(d, DAY, trunc(weeks) * 7 + trunc(amounts[DAY]), utc);
      /* Whole calendar units preserve the wall clock. Fractional remainders
       * and clock units form one elapsed duration, rounded only at the end. */
      double days = fmod(amounts[YEAR], 1) * 365 + fmod(quarters, 1) * 91 +
                    fmod(amounts[MONTH], 1) * 30 + fmod(weeks, 1) * 7 +
                    fmod(amounts[DAY], 1);
      shift(d, MS,
            days * 86400000 + amounts[HOUR] * 3600000 + amounts[MINUTE] * 60000 +
                amounts[SECOND] * 1000 + amounts[MS],
            utc);
    }
#endif
    break;
  }
  case START:
  case END: {
    int k = unit(arg);
    edge(d, k, op == END, utc);
    break;
  }
  case FORMAT:
    if (!valid) {
      return zx(DAYJS ? "Invalid Date" : "Invalid DateTime");
    }
    if (DAYJS && missing(arg)) {
      arg = zx("YYYY-MM-DDTHH:mm:ssZ");
    }
    return render(d, arg, DAYJS, utc);
  case DATE:
    return d;
  case VALUE:
    return zx(millis(d));
  case UNIX:
    return zx(floor(millis(d) / 1000));
  case VALID:
    return zx_bool(valid);
  case ISO:
    if (!valid && !DAYJS) {
      return zx_null();
    }
    return DAYJS ? zx_method(d, "toISOString") : render(d, zx("yyyy-MM-dd"), 0, utc);
  case DAYS_IN_MONTH:
    return valid ? zx(ziran_days_in_month((int)part(d, YEAR, utc),
                                          (int)part(d, MONTH, utc) + 1))
                 : zx(NAN);
  case CLONE:
    break;
  default:
    if (op >= GET_YEAR && op <= GET_MS && missing(arg)) {
      return zx(part(d, op - GET_YEAR, utc));
    }
    return extra_operation(d, utc, op, args);
  }
  return wrap(d, utc);
}

static Value initialize_chain(Value result, Value d, int utc) {
  double t = millis(d);
#define METHOD(NAME, OP)                                                               \
  zx_set(result, NAME, zxv_bind_method(operation, zx_list(t, utc, OP)))
  METHOD("startOf", START);
  METHOD("endOf", END);
  METHOD("valueOf", VALUE);
#if DAYJS
  METHOD("add", ADD);
  METHOD("subtract", SUB);
  METHOD("format", FORMAT);
  METHOD("isValid", VALID);
  METHOD("toDate", DATE);
  METHOD("toISOString", ISO);
  METHOD("clone", CLONE);
  METHOD("unix", UNIX);
  METHOD("daysInMonth", DAYS_IN_MONTH);
  for (int k = 0; k <= MS; k++) {
    METHOD(k == DAY ? "date" : units[k], GET_YEAR + k);
  }
#else
  METHOD("plus", ADD);
  METHOD("minus", SUB);
  METHOD("toFormat", FORMAT);
  METHOD("toMillis", VALUE);
  METHOD("toJSDate", DATE);
  METHOD("toISODate", ISO);
  zx_set(result, "isValid", zx_bool(isfinite(t)));
  for (int k = 0; k <= MS; k++) {
    zx_set(result, units[k], part(d, k, utc) + (k == MONTH));
  }
  if (isfinite(t)) {
    zx_set(result, "daysInMonth",
           ziran_days_in_month((int)part(d, YEAR, utc), (int)part(d, MONTH, utc) + 1));
  }
#endif
  attach(result, d, utc);
  return result;
}

static Value wrap(Value d, int utc) {
  return initialize_chain(zx_object(), d, utc);
}
