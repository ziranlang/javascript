/* Date-fns 4.1.0 uses local calendar units through days and absolute clock
 * units below days. Keep that distinction across DST boundaries. */
static int missing_field(Value v) {
  return zxv_value_type(v) == ZXV_UNDEFINED || zx_equal(v, zx_null());
}

static double option_number(Value options, const char *key, double fallback) {
  if (missing_field(options)) {
    return fallback;
  }
  Value v = zx_get(options, key);
  return missing_field(v) ? fallback : zx_number(v);
}

static const char *const duration_keys[] = {"years", "months",  "weeks",  "days",
                                            "hours", "minutes", "seconds"};

static Value duration_shift(Value input, Value span, int direction) {
  Value d = date_of(input);
  double amounts[7];
  for (int i = 0; i < 7; i++) {
    amounts[i] = direction * option_number(span, duration_keys[i], 0);
  }
  shift(d, MONTH, 12 * amounts[0] + amounts[1], 0);
  shift(d, DAY, 7 * amounts[2] + amounts[3], 0);
  shift(d, SECOND, amounts[4] * 3600 + amounts[5] * 60 + amounts[6], 0);
  return d;
}

static Value add(Value input, Value span) {
  return duration_shift(input, span, 1);
}

static Value sub(Value input, Value span) {
  return duration_shift(input, span, -1);
}

static Value milliseconds(Value span) {
  double days = option_number(span, "years", 0) * 365.2425 +
                option_number(span, "months", 0) * 365.2425 / 12 +
                option_number(span, "weeks", 0) * 7 + option_number(span, "days", 0);
  return zxv_number(trunc((days * 86400 + option_number(span, "hours", 0) * 3600 +
                           option_number(span, "minutes", 0) * 60 +
                           option_number(span, "seconds", 0)) *
                          1000));
}

static Value set(Value input, Value fields) {
  Value d = date_of(input);
  if (!isfinite(millis(d))) {
    return d;
  }
  const char *keys[] = {"year",    "month",   "date",        "hours",
                        "minutes", "seconds", "milliseconds"};
  for (int i = 0; i < 7; i++) {
    Value value = zx_get(fields, keys[i]);
    if (missing_field(value)) {
      continue;
    }
    double n = zx_number(value);
    switch (i) {
    case YEAR:
      zx_method(d, "setFullYear", n);
      break;
    case MONTH:
      d = setMonth(d, n);
      break;
    case DAY:
      set_day(d, n, 0);
      break;
    case HOUR:
      zx_method(d, "setHours", n);
      break;
    case MINUTE:
      zx_method(d, "setMinutes", n);
      break;
    case SECOND:
      zx_method(d, "setSeconds", n);
      break;
    case MS:
      zx_method(d, "setMilliseconds", n);
      break;
    }
  }
  return d;
}

static Value change_week_year(Value input, double year, int iso) {
  Value d = date_of(input);
  if (!isfinite(millis(d)) || !isfinite(year) || year < -271821 || year > 275760) {
    return date_of(zxv_number(NAN));
  }
  shift(d, DAY, week_one(trunc(year), iso) - week_one(week_year(d, iso), iso), 0);
  boundary(d, DAY, 0, 0);
  return d;
}

static Value setWeekYear(Value input, double year) {
  return change_week_year(input, year, 0);
}

static Value setISOWeekYear(Value input, double year) {
  return change_week_year(input, year, 1);
}

static Value addISOWeekYears(Value input, double years) {
  return setISOWeekYear(input, week_year(date_of(input), 1) + years);
}

static Value subISOWeekYears(Value input, double years) {
  return addISOWeekYears(input, -years);
}

static Value differenceInISOWeekYears(Value left, Value right) {
  Value a = date_of(left), b = date_of(right);
  double diff = week_year(a, 1) - week_year(b, 1);
  double rem = millis(subISOWeekYears(a, diff)) - millis(b);
  return zxv_number(diff > 0 && rem < 0   ? diff - 1
                    : diff < 0 && rem > 0 ? diff + 1
                                          : diff);
}

static Value differenceInBusinessDays(Value left, Value right) {
  double a = civil_day(date_of(left)), b = civil_day(date_of(right));
  if (!isfinite(a) || !isfinite(b)) {
    return zxv_number(NAN);
  }
  int days = (int)(a - b), weeks = days / 7, count = weeks * 5,
      sign = days < 0 ? -1 : 1;
  for (int i = 0; i < abs(days % 7); i++) {
    int day = ziran_days_weekday(b + i * sign);
    if (day != 0 && day != 6) {
      count += sign;
    }
  }
  return zxv_number(count);
}

static Value differenceInYears(Value left, Value right) {
  Value a = date_of(left), b = date_of(right);
  double diff = part(a, YEAR, 0) - part(b, YEAR, 0);
  zx_method(a, "setFullYear", 1584);
  zx_method(b, "setFullYear", 1584);
  double rem = millis(a) - millis(b);
  return zxv_number(diff > 0 && rem < 0   ? diff - 1
                    : diff < 0 && rem > 0 ? diff + 1
                                          : diff);
}

static Value differenceInMonths(Value left, Value right) {
  Value a = date_of(left), b = date_of(right);
  double diff = month_index(a) - month_index(b);
  if (!diff || !isfinite(diff)) {
    return zxv_number(diff);
  }
  int end = part(a, DAY, 0) == month_length(a);
  if (part(a, MONTH, 0) == 1 && part(a, DAY, 0) > 27) {
    set_day(a, 30, 0);
  }
  zx_method(a, "setMonth", part(a, MONTH, 0) - diff);
  double rem = millis(a) - millis(b);
  if (diff == 1 && end) {
    return zxv_number(1);
  }
  return zxv_number(diff > 0 && rem < 0   ? diff - 1
                    : diff < 0 && rem > 0 ? diff + 1
                                          : diff);
}

static Value differenceInQuarters(Value a, Value b) {
  return zxv_number(trunc(zx_number(differenceInMonths(a, b)) / 3));
}

static Value intervalToDuration(Value interval) {
  Value a = date_of(zx_get(interval, "start")), b = date_of(zx_get(interval, "end")),
        out = zx_object();
  if (!isfinite(millis(a)) || !isfinite(millis(b))) {
    return out;
  }
  for (int i = 0; i < 7; i++) {
    if (i == 2) {
      continue;
    }
    double amount = i == 0   ? zx_number(differenceInYears(b, a))
                    : i == 1 ? zx_number(differenceInMonths(b, a))
                    : i == 3 ? zx_number(differenceInDays(b, a))
                             : trunc((millis(b) - millis(a)) / (i == 4   ? 3600000
                                                                : i == 5 ? 60000
                                                                         : 1000));
    if (amount) {
      zx_set(out, duration_keys[i], amount);
      shift(a, i < 2 ? i : i - 1, amount, 0);
    }
  }
  return out;
}

static Value interval(Value left, Value right, Value options) {
  Value a = date_of(left), b = date_of(right);
  if (!isfinite(millis(a)) || !isfinite(millis(b))) {
    zxv_throw(zxv_type_error(
        zx(!isfinite(millis(a)) ? "Start date is invalid" : "End date is invalid")));
  }
  if (!missing_field(options) && zx_truth(zx_get(options, "assertPositive")) &&
      millis(a) > millis(b)) {
    zxv_throw(zxv_type_error(zx("End date must be after start date")));
  }
  return zx_props("start", a, "end", b);
}

static double overlap(Value a, Value b) {
  double x = millis(date_of(zx_get(a, "start"))), y = millis(date_of(zx_get(a, "end"))),
         z = millis(date_of(zx_get(b, "start"))), w = millis(date_of(zx_get(b, "end")));
  if (!isfinite(x) || !isfinite(y) || !isfinite(z) || !isfinite(w)) {
    return NAN;
  }
  return fmin(fmax(x, y), fmax(z, w)) - fmax(fmin(x, y), fmin(z, w));
}

static Value areIntervalsOverlapping(Value a, Value b, Value options) {
  double n = overlap(a, b);
  return zx_bool(n > 0 || (n == 0 && !missing_field(options) &&
                           zx_truth(zx_get(options, "inclusive"))));
}

static Value getOverlappingDaysInIntervals(Value a, Value b) {
  double n = overlap(a, b);
  return zxv_number(n > 0 ? ceil(n / 86400000) : 0);
}

static Value clamp(Value input, Value range) {
  double lo = millis(date_of(zx_get(range, "start"))),
         hi = millis(date_of(zx_get(range, "end"))), t = millis(date_of(input));
  return date_of(zxv_number(
      isfinite(lo) && isfinite(hi) && isfinite(t) ? fmin(hi, fmax(lo, t)) : NAN));
}

static Value closestIndexTo(Value input, Value dates) {
  double t = millis(date_of(input)), best = INFINITY;
  Value index = zx_undefined();
  if (!isfinite(t)) {
    return zxv_number(NAN);
  }
  for (int i = 0; i < zx_length(dates); i++) {
    double delta = fabs(millis(date_of(zx_get(dates, i))) - t);
    if (!isfinite(delta)) {
      return zxv_number(NAN);
    }
    if (delta < best) {
      best = delta;
      index = zxv_number(i);
    }
  }
  return index;
}

static Value closestTo(Value input, Value dates) {
  Value index = closestIndexTo(input, dates);
  if (missing_field(index)) {
    return index;
  }
  return date_of(isfinite(zx_number(index)) ? zxv_get(dates, index) : index);
}

static Value each_interval(Value range, Value options, int unit, int factor,
                           int weekend) {
  Value a = date_of(zx_get(range, "start")), b = date_of(zx_get(range, "end")),
        out = zx_array();
  double step = option_number(options, "step", 1);
  if (!isfinite(millis(a)) || !isfinite(millis(b)) || !isfinite(step) || !step) {
    return out;
  }
  int reverse = millis(a) > millis(b);
  Value d = reverse ? b : a;
  double limit = millis(reverse ? a : b);
  if (step < 0) {
    reverse = !reverse;
    step = -step;
  }
  if (unit == MONTH && factor == 3) {
    d = startOfQuarter(d);
  } else if (unit == DAY && factor == 7) {
    d = startOfWeek(d);
  } else {
    boundary(d, unit, 0, 0);
  }
  while (millis(d) <= limit) {
    if (!weekend || weekday_of(d) == 0 || weekday_of(d) == 6) {
      zx_set(out, zx_length(out), date_of(d));
    }
    double previous = millis(d);
    if (unit == HOUR) {
      zx_method(d, "setHours", part(d, HOUR, 0) + step);
    } else {
      shift(d, unit, step * factor, 0);
    }
    if (unit <= DAY) {
      boundary(d, DAY, 0, 0);
    }
    if (!(millis(d) > previous)) {
      break;
    }
  }
  if (reverse) {
    zx_method(out, "reverse");
  }
  return out;
}

#define EACH(Name, Unit, Factor)                                                       \
  static Value each##Name##OfInterval(Value range, Value options) {                    \
    return each_interval(range, options, Unit, Factor, 0);                             \
  }
EACH(Year, YEAR, 1)
EACH(Quarter, MONTH, 3)
EACH(Month, MONTH, 1)
EACH(Week, DAY, 7)
EACH(Day, DAY, 1)
EACH(Hour, HOUR, 1)
EACH(Minute, MINUTE, 1)

static Value eachWeekendOfInterval(Value range) {
  return each_interval(range, zx_undefined(), DAY, 1, 1);
}

static Value eachWeekendOfMonth(Value d) {
  return eachWeekendOfInterval(
      zx_props("start", startOfMonth(d), "end", endOfMonth(d)));
}

static Value eachWeekendOfYear(Value d) {
  return eachWeekendOfInterval(zx_props("start", startOfYear(d), "end", endOfYear(d)));
}
