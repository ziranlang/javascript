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
  DAYS_IN_MONTH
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
  return -1;
}

static Value wrap(Value d, int utc);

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
    if (zx_equal(name, "week") || zx_equal(name, "weeks") || zx_equal(name, "w")) {
      k = DAY;
      n *= 7;
    }
    shift(d, k == -1 ? MS : k, k == DAY ? floor(n + 0.5) : n, utc);
#else
    if (zxv_value_type(arg) == ZXV_NUMBER) {
      shift(d, MS, sign * zx_number(arg), utc);
    } else {
      double amounts[7] = {0};
      for (int k = 0; k <= MS; k++) {
        Value v = zx_get(arg, plurals[k]);
        if (zxv_value_type(v) == ZXV_UNDEFINED) {
          v = zx_get(arg, units[k]);
        }
        if (zxv_value_type(v) != ZXV_UNDEFINED) {
          amounts[k] = sign * zx_number(v);
        }
      }
      shift(d, MONTH, amounts[YEAR] * 12 + amounts[MONTH], utc);
      for (int k = DAY; k <= MS; k++) {
        shift(d, k, amounts[k], utc);
      }
    }
#endif
    break;
  }
  case START:
  case END: {
    int k = unit(arg);
    if (k >= YEAR && k <= DAY) {
      boundary(d, k, op == END, utc);
    }
    break;
  }
  case FORMAT:
    if (!valid) {
      return zx(DAYJS ? "Invalid Date" : "Invalid DateTime");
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
    return zx(part(d, op - GET_YEAR, utc));
  }
  return wrap(d, utc);
}

static Value wrap(Value d, int utc) {
  Value result = zx_object();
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
  return result;
}
