/* Calendar fields and arithmetic. Every date is kept in ISO coordinates.
 * Calendars up to Japanese share ISO months and leap days, and their internal
 * year is the ISO year. The others have months of their own, from calendars.h. */
#include "calendars.h"

static int calendar_own_months(int calendar) {
  return calendar >= CAL_COPTIC;
}

static ZiranCalendar calendar_kind(int calendar) {
  return (ZiranCalendar)(calendar - CAL_COPTIC);
}

static int calendar_lunisolar(int calendar) {
  return calendar == CAL_HEBREW || calendar == CAL_CHINESE || calendar == CAL_DANGI;
}

static int calendar_has_eras(int calendar) {
  return calendar && calendar != CAL_CHINESE && calendar != CAL_DANGI;
}

static IsoDate calendar_fields(int calendar, IsoDate date) {
  if (calendar_own_months(calendar)) {
    ZiranCalendarDate own =
        ziran_calendar_from_day(calendar_kind(calendar), iso_day(date));
    return (IsoDate){own.year, own.month, own.day};
  }
  return date;
}

static int calendar_months(int calendar, int year) {
  return calendar_own_months(calendar)
             ? ziran_calendar_months(calendar_kind(calendar), year)
             : 12;
}

static int calendar_days(int calendar, int year, int month) {
  return calendar_own_months(calendar)
             ? ziran_calendar_month_days(calendar_kind(calendar), year, month)
             : iso_days(year, month);
}

static int calendar_new_year(int calendar, int year) {
  return calendar_own_months(calendar)
             ? (int)ziran_calendar_new_year(calendar_kind(calendar), year)
             : iso_january(year);
}

static int calendar_year_days(int calendar, int year) {
  return calendar_new_year(calendar, year + 1) - calendar_new_year(calendar, year);
}

/* The first day of a month can be before the first Temporal date. */
static IsoDate calendar_date(int calendar, IsoDate fields) {
  if (!calendar_own_months(calendar)) {
    return fields;
  }
  return iso_from_day(
      ziran_calendar_month_start(calendar_kind(calendar), fields.year, fields.month) +
      fields.day - 1);
}

static IsoDate calendar_first(int calendar, IsoDate date) {
  IsoDate fields = calendar_fields(calendar, date);
  fields.day = 1;
  return calendar_date(calendar, fields);
}

/* A month code names the same month in every year. A leap month follows the
 * month whose number it repeats. */
typedef struct {
  int month, leap;
} MonthCode;

static MonthCode calendar_code(int calendar, IsoDate fields) {
  int leap = calendar_own_months(calendar)
                 ? ziran_leap_month(calendar_kind(calendar), fields.year)
                 : 0;
  return (MonthCode){fields.month - (leap && fields.month >= leap),
                     fields.month == leap};
}

static int calendar_code_valid(int calendar, MonthCode code) {
  int last = calendar >= CAL_COPTIC && calendar <= CAL_ETHIOAA ? 13 : 12;
  return code.month >= 1 && code.month <= last &&
         (!code.leap || calendar == CAL_CHINESE || calendar == CAL_DANGI ||
          (calendar == CAL_HEBREW && code.month == 5));
}

/* The position of a month in one year. A leap month missing from that year
 * becomes the regular month of its number, or Adar in the Hebrew calendar. */
static int calendar_month(int calendar, int year, MonthCode code, int reject) {
  int leap = calendar_own_months(calendar)
                 ? ziran_leap_month(calendar_kind(calendar), year)
                 : 0;
  if (code.leap && leap == code.month + 1) {
    return leap;
  }
  if (code.leap) {
    if (reject) {
      temporal_range("leap month does not occur in this year");
    }
    code.month += calendar == CAL_HEBREW;
  }
  return code.month + (leap && code.month >= leap);
}

static int calendar_year(double year) {
  if (!(year >= -300000 && year <= 300000)) {
    temporal_range("calendar year outside the date range");
  }
  return (int)year;
}

/* The ISO reference date of a month and day: the latest one until the end of
 * 1972, or else the first one after it. Observed lunisolar years bound the
 * search. A leap month that never had 30 days uses its regular month. */
static IsoDate calendar_reference(int calendar, MonthCode code, int day, int reject) {
  int last = calendar_fields(calendar, (IsoDate){1972, 12, 31}).year, longest = 0;
  for (int i = 0; i <= 72 + 78; i++) {
    int year = i <= 72 ? last - i : last + i - 73;
    int month = calendar_month(calendar, year, code, 0);
    MonthCode found = calendar_code(calendar, (IsoDate){year, month, 1});
    if (found.leap != code.leap) {
      continue;
    }
    int days = calendar_days(calendar, year, month);
    longest = days > longest ? days : longest;
    if (days >= day) {
      IsoDate date = calendar_date(calendar, (IsoDate){year, month, day});
      if (i > 72 || date.year <= 1972) {
        return date;
      }
    }
  }
  if (reject) {
    temporal_range("day outside the calendar month");
  }
  if (code.leap && longest < 30) {
    code.leap = 0;
    longest = 30;
  }
  return calendar_reference(calendar, code, day < longest ? day : longest, 0);
}

static IsoDate calendar_month_day(int calendar, IsoDate date) {
  if (!calendar_own_months(calendar)) {
    date.year = 1972;
    return date;
  }
  IsoDate fields = calendar_fields(calendar, date);
  return calendar_reference(calendar, calendar_code(calendar, fields), fields.day, 0);
}

enum { REJECT_DAY = 1, REJECT_MONTH = 2 };

/* Years keep the month code and months then count positions, so an added year
 * can have 12 or 13 months. The day is constrained last. */
static IsoDate calendar_add(int calendar, IsoDate start, int64_t years, int64_t months,
                            int reject) {
  if (!calendar_own_months(calendar)) {
    int64_t index = (start.year + years) * 12 + start.month - 1 + months;
    int64_t year = index / 12 - (index % 12 < 0);
    if (year < -271821 || year > 275760) {
      temporal_range("duration outside the date range");
    }
    start.year = (int)year;
    start.month = (int)(index - year * 12 + 1);
  } else {
    start = calendar_fields(calendar, start);
    MonthCode code = calendar_code(calendar, start);
    int year = calendar_year((double)start.year + (double)years), count;
    int64_t month = calendar_month(calendar, year, code, reject & REJECT_MONTH);
    month += months;
    while (month < 1) {
      year = calendar_year(year - 1);
      month += calendar_months(calendar, year);
    }
    while (month > (count = calendar_months(calendar, year))) {
      month -= count;
      year = calendar_year(year + 1);
    }
    start.year = year;
    start.month = (int)month;
  }
  int last = calendar_days(calendar, start.year, start.month);
  if (start.day > last) {
    if (reject & REJECT_DAY) {
      temporal_range("day outside destination month");
    }
    start.day = last;
  }
  start = calendar_date(calendar, start);
  iso_validate(start);
  return start;
}

typedef struct {
  int years, months;
} CalendarSpan;

static int calendar_passed(int months, int days, int64_t clock, int direction) {
  int64_t order = months ? months : days ? days : clock;
  return order * direction < 0;
}

/* Count whole calendar months, and whole years when LARGEST is 0, before
 * constraining the day. January 31 through February 29 is 29 days, even
 * though adding one month also reaches it. */
static CalendarSpan calendar_between(IsoTime start, IsoTime end, int direction,
                                     int largest) {
  CalendarSpan span = {0, 0};
  int calendar = start.calendar;
  int64_t clock = end.time - start.time;
  IsoDate from = calendar_fields(calendar, start.date);
  IsoDate to = calendar_fields(calendar, end.date);
  int days = to.day - from.day;
  if (!calendar_own_months(calendar)) {
    int months = (to.year - from.year) * 12 + to.month - from.month;
    if (months && calendar_passed(0, days, clock, direction)) {
      months -= direction;
    }
    span.years = largest ? 0 : months / 12;
    span.months = months - span.years * 12;
    return span;
  }
  MonthCode code = calendar_code(calendar, from), target = calendar_code(calendar, to);
  if (!largest && to.year != from.year) {
    int codes = (target.month - code.month) * 2 + target.leap - code.leap;
    int months = to.month - calendar_month(calendar, to.year, code, 0);
    span.years = to.year - from.year;
    if (calendar_passed(codes, days, clock, direction) ||
        calendar_passed(months, days, clock, direction)) {
      span.years -= direction;
    }
  }
  int year = from.year + span.years;
  span.months = to.month - calendar_month(calendar, year, code, 0);
  for (; year < to.year; year++) {
    span.months += calendar_months(calendar, year);
  }
  for (; year > to.year; year--) {
    span.months -= calendar_months(calendar, year - 1);
  }
  if (span.months && calendar_passed(0, days, clock, direction)) {
    span.months -= direction;
  }
  return span;
}

static IsoDate calendar_after(IsoTime start, CalendarSpan span) {
  return calendar_add(start.calendar, start.date, span.years, span.months, 0);
}

/* Months rounded up to the end of a year become that year. */
static CalendarSpan calendar_carry(IsoTime start, CalendarSpan span, int direction) {
  CalendarSpan next = {span.years + direction, 0};
  if (calendar_own_months(start.calendar) ? (iso_day(calendar_after(start, span)) -
                                             iso_day(calendar_after(start, next))) *
                                                    direction >=
                                                0
                                          : abs(span.months) >= 12) {
    return next;
  }
  return span;
}
