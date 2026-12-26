#include <stdlib.h>
#include "library_date.h"

static Value parseISO(Value input) {
  return iso_date(input, 0);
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
EDGE(Hour, HOUR)
EDGE(Minute, MINUTE)
EDGE(Second, SECOND)

#include "date_fns_calendar.h"
#include "date_fns_interval.h"
#include "date_fns_clock.h"
#include "date_fns_format.h"
#include "date_fns_tokens.h"
#include "date_fns_parse.h"

static void zx_module_init(void) {
  init_dates();
  fns_defaults = zx_object();
#define EXPORT(N) zxv_export(#N, zxv_callback(N))
  EXPORT(parseISO);
  init_fns_parsers();
  EXPORT(parse);
  EXPORT(isMatch);
  EXPORT(parseJSON);
  zxv_export("parsers", fp_registry);
  EXPORT(format);
  EXPORT(lightFormat);
  zxv_export("formatters", fns_registry(0));
  zxv_export("lightFormatters", fns_registry(1));
  zxv_export("longFormatters", zx_props("P", zxv_callback(fns_long_date), "p",
                                        zxv_callback(fns_long_time)));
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
  EXPORT(compareAsc);
  EXPORT(compareDesc);
  EXPORT(daysToWeeks);
  EXPORT(differenceInCalendarDays);
  EXPORT(differenceInCalendarISOWeekYears);
  EXPORT(differenceInCalendarISOWeeks);
  EXPORT(differenceInCalendarMonths);
  EXPORT(differenceInCalendarQuarters);
  EXPORT(differenceInCalendarWeeks);
  EXPORT(differenceInCalendarYears);
  EXPORT(differenceInHours);
  EXPORT(differenceInMilliseconds);
  EXPORT(differenceInMinutes);
  EXPORT(differenceInSeconds);
  EXPORT(fromUnixTime);
  EXPORT(getDate);
  EXPORT(getDay);
  EXPORT(getDayOfYear);
  EXPORT(getDaysInMonth);
  EXPORT(getDaysInYear);
  EXPORT(getDecade);
  EXPORT(getHours);
  EXPORT(getISODay);
  EXPORT(getISOWeek);
  EXPORT(getISOWeekYear);
  EXPORT(getISOWeeksInYear);
  EXPORT(getMilliseconds);
  EXPORT(getMinutes);
  EXPORT(getMonth);
  EXPORT(getQuarter);
  EXPORT(getSeconds);
  EXPORT(getTime);
  EXPORT(getUnixTime);
  EXPORT(getWeek);
  EXPORT(getWeekOfMonth);
  EXPORT(getWeekYear);
  EXPORT(getWeeksInMonth);
  EXPORT(getYear);
  EXPORT(hoursToMilliseconds);
  EXPORT(hoursToMinutes);
  EXPORT(hoursToSeconds);
  EXPORT(isAfter);
  EXPORT(isBefore);
  EXPORT(isDate);
  EXPORT(isEqual);
  EXPORT(isExists);
  EXPORT(isFirstDayOfMonth);
  EXPORT(isFriday);
  EXPORT(isLastDayOfMonth);
  EXPORT(isLeapYear);
  EXPORT(isMonday);
  EXPORT(isSameDay);
  EXPORT(isSameHour);
  EXPORT(isSameISOWeek);
  EXPORT(isSameISOWeekYear);
  EXPORT(isSameMinute);
  EXPORT(isSameMonth);
  EXPORT(isSameQuarter);
  EXPORT(isSameSecond);
  EXPORT(isSameWeek);
  EXPORT(isSameYear);
  EXPORT(isSaturday);
  EXPORT(isSunday);
  EXPORT(isThursday);
  EXPORT(isTuesday);
  EXPORT(isWednesday);
  EXPORT(isWeekend);
  EXPORT(millisecondsToHours);
  EXPORT(millisecondsToMinutes);
  EXPORT(millisecondsToSeconds);
  EXPORT(minutesToHours);
  EXPORT(minutesToMilliseconds);
  EXPORT(minutesToSeconds);
  EXPORT(monthsToQuarters);
  EXPORT(monthsToYears);
  EXPORT(nextDay);
  EXPORT(nextFriday);
  EXPORT(nextMonday);
  EXPORT(nextSaturday);
  EXPORT(nextSunday);
  EXPORT(nextThursday);
  EXPORT(nextTuesday);
  EXPORT(nextWednesday);
  EXPORT(previousDay);
  EXPORT(previousFriday);
  EXPORT(previousMonday);
  EXPORT(previousSaturday);
  EXPORT(previousSunday);
  EXPORT(previousThursday);
  EXPORT(previousTuesday);
  EXPORT(previousWednesday);
  EXPORT(quartersToMonths);
  EXPORT(quartersToYears);
  EXPORT(secondsToHours);
  EXPORT(secondsToMilliseconds);
  EXPORT(secondsToMinutes);
  EXPORT(weeksToDays);
  EXPORT(yearsToDays);
  EXPORT(yearsToMonths);
  EXPORT(yearsToQuarters);
  EXPORT(addBusinessDays);
  EXPORT(addQuarters);
  EXPORT(addWeeks);
  EXPORT(differenceInDays);
  EXPORT(differenceInWeeks);
  EXPORT(endOfDecade);
  EXPORT(endOfHour);
  EXPORT(endOfISOWeek);
  EXPORT(endOfISOWeekYear);
  EXPORT(endOfMinute);
  EXPORT(endOfQuarter);
  EXPORT(endOfSecond);
  EXPORT(endOfWeek);
  EXPORT(isWithinInterval);
  EXPORT(lastDayOfDecade);
  EXPORT(lastDayOfISOWeek);
  EXPORT(lastDayOfISOWeekYear);
  EXPORT(lastDayOfMonth);
  EXPORT(lastDayOfQuarter);
  EXPORT(lastDayOfWeek);
  EXPORT(lastDayOfYear);
  EXPORT(setDate);
  EXPORT(setDay);
  EXPORT(setDayOfYear);
  EXPORT(setHours);
  EXPORT(setISODay);
  EXPORT(setISOWeek);
  EXPORT(setMilliseconds);
  EXPORT(setMinutes);
  EXPORT(setMonth);
  EXPORT(setQuarter);
  EXPORT(setSeconds);
  EXPORT(setWeek);
  EXPORT(setYear);
  EXPORT(startOfDecade);
  EXPORT(startOfHour);
  EXPORT(startOfISOWeek);
  EXPORT(startOfISOWeekYear);
  EXPORT(startOfMinute);
  EXPORT(startOfQuarter);
  EXPORT(startOfSecond);
  EXPORT(startOfWeek);
  EXPORT(startOfWeekYear);
  EXPORT(subBusinessDays);
  EXPORT(subQuarters);
  EXPORT(subWeeks);
  zxv_export("min", zxv_callback(minimum_date));
  zxv_export("max", zxv_callback(maximum_date));
  zxv_export("formatDate", zxv_callback(format));
  EXPORT(add);
  EXPORT(addISOWeekYears);
  EXPORT(areIntervalsOverlapping);
  EXPORT(clamp);
  EXPORT(closestIndexTo);
  EXPORT(closestTo);
  EXPORT(differenceInBusinessDays);
  EXPORT(differenceInISOWeekYears);
  EXPORT(differenceInMonths);
  EXPORT(differenceInQuarters);
  EXPORT(differenceInYears);
  EXPORT(eachDayOfInterval);
  EXPORT(eachHourOfInterval);
  EXPORT(eachMinuteOfInterval);
  EXPORT(eachMonthOfInterval);
  EXPORT(eachQuarterOfInterval);
  EXPORT(eachWeekOfInterval);
  EXPORT(eachWeekendOfInterval);
  EXPORT(eachWeekendOfMonth);
  EXPORT(eachWeekendOfYear);
  EXPORT(eachYearOfInterval);
  EXPORT(getOverlappingDaysInIntervals);
  EXPORT(interval);
  EXPORT(intervalToDuration);
  EXPORT(milliseconds);
  EXPORT(set);
  EXPORT(setISOWeekYear);
  EXPORT(setWeekYear);
  EXPORT(sub);
  EXPORT(subISOWeekYears);
  EXPORT(constructFrom);
  EXPORT(constructNow);
  EXPORT(endOfToday);
  EXPORT(endOfTomorrow);
  EXPORT(endOfYesterday);
  EXPORT(getDefaultOptions);
  EXPORT(isFuture);
  EXPORT(isPast);
  EXPORT(isThisHour);
  EXPORT(isThisISOWeek);
  EXPORT(isThisMinute);
  EXPORT(isThisMonth);
  EXPORT(isThisQuarter);
  EXPORT(isThisSecond);
  EXPORT(isThisWeek);
  EXPORT(isThisYear);
  EXPORT(isToday);
  EXPORT(isTomorrow);
  EXPORT(isYesterday);
  EXPORT(roundToNearestHours);
  EXPORT(roundToNearestMinutes);
  EXPORT(setDefaultOptions);
  EXPORT(startOfToday);
  EXPORT(startOfTomorrow);
  EXPORT(startOfYesterday);
  EXPORT(transpose);
  EXPORT(formatISO);
  EXPORT(formatISO9075);
  EXPORT(formatRFC3339);
  EXPORT(formatRFC7231);
  EXPORT(formatISODuration);
  EXPORT(formatDuration);
  EXPORT(formatRelative);
  EXPORT(intlFormat);
  EXPORT(intlFormatDistance);
  EXPORT(formatDistance);
  EXPORT(formatDistanceStrict);
  EXPORT(formatDistanceToNow);
  EXPORT(formatDistanceToNowStrict);
}
