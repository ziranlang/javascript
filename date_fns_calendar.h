/* Local calendar calculations use civil days, independent of the number of
 * hours between consecutive midnights. */
static double civil_day(Value d) {
  if (!isfinite(millis(d))) {
    return NAN;
  }
  return ziran_days_from_civil(part(d, YEAR, 0), (int)part(d, MONTH, 0) + 1,
                               part(d, DAY, 0));
}

static double weekday_of(Value d) {
  return zx_number(zx_method(d, "getDay"));
}

static double month_length(Value d) {
  if (!isfinite(millis(d))) {
    return NAN;
  }
  return ziran_days_in_month((int)part(d, YEAR, 0), (int)part(d, MONTH, 0) + 1);
}

static double week_start(double day, int monday) {
  if (!isfinite(day)) {
    return NAN;
  }
  return day - (ziran_days_weekday(day) + 7 - monday) % 7;
}

static double week_one(double year, int iso) {
  return week_start(ziran_days_from_civil(year, 1, iso ? 4 : 1), iso);
}

static double week_year(Value d, int iso) {
  double year = part(d, YEAR, 0), day = civil_day(d);
  if (!isfinite(day)) {
    return NAN;
  }
  return day < week_one(year, iso)        ? year - 1
         : day >= week_one(year + 1, iso) ? year + 1
                                          : year;
}

static double week_number(Value d, int iso) {
  double year = week_year(d, iso);
  return isfinite(year) ? 1 + (week_start(civil_day(d), iso) - week_one(year, iso)) / 7
                        : NAN;
}

static Value isDate(Value input) {
  return zx_bool(zxv_value_type(zx_call(zx_import("./date.c", "copyDate"), input)) !=
                 ZXV_UNDEFINED);
}

static Value fromUnixTime(double seconds) {
  return date_of(zxv_number(seconds * 1000));
}

static Value isExists(double year, double month, double day) {
  Value date = zx_call(construct, zx_list(year, month, day));
  return zx_bool(part(date, YEAR, 0) == year && part(date, MONTH, 0) == month &&
                 part(date, DAY, 0) == day);
}

#define FIELD(Name, Expr)                                                              \
  static Value Name(Value input) {                                                     \
    Value d = date_of(input);                                                          \
    return zxv_number(Expr);                                                           \
  }
FIELD(getYear, part(d, YEAR, 0))
FIELD(getMonth, part(d, MONTH, 0))
FIELD(getDate, part(d, DAY, 0))
FIELD(getHours, part(d, HOUR, 0))
FIELD(getMinutes, part(d, MINUTE, 0))
FIELD(getSeconds, part(d, SECOND, 0))
FIELD(getMilliseconds, part(d, MS, 0))
FIELD(getDay, weekday_of(d))
FIELD(getISODay, weekday_of(d) == 0 ? 7 : weekday_of(d))
FIELD(getTime, millis(d))
FIELD(getUnixTime, trunc(millis(d) / 1000))
FIELD(getDaysInMonth, month_length(d))
FIELD(getDaysInYear,
      isfinite(millis(d)) ? 365 + ziran_is_leap_year((int)part(d, YEAR, 0)) : NAN)
FIELD(getDayOfYear,
      isfinite(millis(d))
          ? civil_day(d) - ziran_days_from_civil(part(d, YEAR, 0), 1, 1) + 1
          : NAN)
FIELD(getDecade, floor(part(d, YEAR, 0) / 10) * 10)
FIELD(getQuarter, floor(part(d, MONTH, 0) / 3) + 1)
FIELD(getISOWeekYear, week_year(d, 1))
FIELD(getISOWeek, week_number(d, 1))
FIELD(getWeekYear, week_year(d, 0))
FIELD(getWeek, week_number(d, 0))
FIELD(getISOWeeksInYear,
      isfinite(millis(d))
          ? (week_one(week_year(d, 1) + 1, 1) - week_one(week_year(d, 1), 1)) / 7
          : NAN)
FIELD(getWeekOfMonth, 1 + (week_start(civil_day(d), 0) -
                           week_start(civil_day(d) - part(d, DAY, 0) + 1, 0)) /
                              7)
FIELD(getWeeksInMonth,
      1 + (week_start(civil_day(d) - part(d, DAY, 0) + month_length(d), 0) -
           week_start(civil_day(d) - part(d, DAY, 0) + 1, 0)) /
              7)
#undef FIELD
#define TEST(Name, Expr)                                                               \
  static Value Name(Value input) {                                                     \
    Value d = date_of(input);                                                          \
    return zx_bool(Expr);                                                              \
  }
TEST(isLeapYear, isfinite(millis(d)) && ziran_is_leap_year((int)part(d, YEAR, 0)))
TEST(isFirstDayOfMonth, part(d, DAY, 0) == 1)
TEST(isLastDayOfMonth, part(d, DAY, 0) == month_length(d))
TEST(isWeekend, weekday_of(d) == 0 || weekday_of(d) == 6)

static Value adjacent(Value input, double target, int sign) {
  Value d = date_of(input);
  double delta = sign * (target - weekday_of(d));
  shift(d, DAY, sign * (delta <= 0 ? delta + 7 : delta), 0);
  return d;
}

static Value nextDay(Value input, double target) {
  return adjacent(input, target, 1);
}

static Value previousDay(Value input, double target) {
  return adjacent(input, target, -1);
}

#define WEEKDAY(Name, N)                                                               \
  TEST(is##Name, weekday_of(d) == N)                                                   \
  static Value next##Name(Value input) {                                               \
    return nextDay(input, N);                                                          \
  }                                                                                    \
  static Value previous##Name(Value input) {                                           \
    return previousDay(input, N);                                                      \
  }
WEEKDAY(Sunday, 0)
WEEKDAY(Monday, 1)
WEEKDAY(Tuesday, 2)
WEEKDAY(Wednesday, 3)
WEEKDAY(Thursday, 4)
WEEKDAY(Friday, 5)
WEEKDAY(Saturday, 6)
#undef WEEKDAY
#undef TEST
#define CONVERT(Name, Expr)                                                            \
  static Value Name(double n) {                                                        \
    return zxv_number(trunc(Expr));                                                    \
  }
CONVERT(daysToWeeks, n / 7)
CONVERT(weeksToDays, n * 7)
CONVERT(yearsToDays, n * 365.2425)
CONVERT(yearsToMonths, n * 12)
CONVERT(yearsToQuarters, n * 4)
CONVERT(quartersToMonths, n * 3)
CONVERT(quartersToYears, n / 4)
CONVERT(monthsToQuarters, n / 3)
CONVERT(monthsToYears, n / 12)
CONVERT(hoursToMinutes, n * 60)
CONVERT(hoursToSeconds, n * 3600)
CONVERT(hoursToMilliseconds, n * 3600000)
CONVERT(minutesToHours, n / 60)
CONVERT(minutesToSeconds, n * 60)
CONVERT(minutesToMilliseconds, n * 60000)
CONVERT(secondsToHours, n / 3600)
CONVERT(secondsToMinutes, n / 60)
CONVERT(secondsToMilliseconds, n * 1000)
CONVERT(millisecondsToHours, n / 3600000)
CONVERT(millisecondsToMinutes, n / 60000)
CONVERT(millisecondsToSeconds, n / 1000)
#undef CONVERT

static double month_index(Value d) {
  return part(d, YEAR, 0) * 12 + part(d, MONTH, 0);
}

#define DIFF(Name, Expr)                                                               \
  static Value Name(Value left, Value right) {                                         \
    Value a = date_of(left), b = date_of(right);                                       \
    return zxv_number(Expr);                                                           \
  }
DIFF(differenceInMilliseconds, millis(a) - millis(b))
DIFF(differenceInSeconds, trunc((millis(a) - millis(b)) / 1000))
DIFF(differenceInMinutes, trunc((millis(a) - millis(b)) / 60000))
DIFF(differenceInHours, trunc((millis(a) - millis(b)) / 3600000))
DIFF(differenceInCalendarDays, civil_day(a) - civil_day(b))
DIFF(differenceInCalendarMonths, month_index(a) - month_index(b))
DIFF(differenceInCalendarYears, part(a, YEAR, 0) - part(b, YEAR, 0))
DIFF(differenceInCalendarQuarters,
     floor(month_index(a) / 3) - floor(month_index(b) / 3))
DIFF(differenceInCalendarISOWeekYears, week_year(a, 1) - week_year(b, 1))
DIFF(differenceInCalendarWeeks,
     (week_start(civil_day(a), 0) - week_start(civil_day(b), 0)) / 7)
DIFF(differenceInCalendarISOWeeks,
     (week_start(civil_day(a), 1) - week_start(civil_day(b), 1)) / 7)
DIFF(compareAsc, millis(a) < millis(b)   ? -1
                 : millis(a) > millis(b) ? 1
                                         : millis(a) - millis(b))
DIFF(compareDesc, millis(a) < millis(b)   ? 1
                  : millis(a) > millis(b) ? -1
                                          : millis(a) - millis(b))
#undef DIFF
#define PAIR(Name, Expr)                                                               \
  static Value Name(Value left, Value right) {                                         \
    Value a = date_of(left), b = date_of(right);                                       \
    return zx_bool(Expr);                                                              \
  }
PAIR(isEqual, millis(a) == millis(b))
PAIR(isBefore, millis(a) < millis(b))
PAIR(isAfter, millis(a) > millis(b))
PAIR(isSameYear, part(a, YEAR, 0) == part(b, YEAR, 0))
PAIR(isSameMonth, month_index(a) == month_index(b))
PAIR(isSameQuarter, floor(month_index(a) / 3) == floor(month_index(b) / 3))
PAIR(isSameDay, civil_day(a) == civil_day(b))
PAIR(isSameISOWeekYear, week_year(a, 1) == week_year(b, 1))
PAIR(isSameISOWeek, week_start(civil_day(a), 1) == week_start(civil_day(b), 1))
PAIR(isSameWeek, week_start(civil_day(a), 0) == week_start(civil_day(b), 0))
PAIR(isSameSecond, floor(millis(a) / 1000) == floor(millis(b) / 1000))
PAIR(isSameMinute, floor(millis(a) / 60000) == floor(millis(b) / 60000))
PAIR(isSameHour, civil_day(a) == civil_day(b) && part(a, HOUR, 0) == part(b, HOUR, 0))
#undef PAIR
