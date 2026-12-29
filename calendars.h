#ifndef ZIRAN_CALENDARS_H
#define ZIRAN_CALENDARS_H

#include "../time/gregorian.h"

/* Calendars whose months differ from the Gregorian ones. Dates use an
 * arithmetic year, a month counted from 1 in its own year and a day. Days are
 * counted from 1970-01-01. The caller limits years to about 300000. */
typedef enum {
  ZIRAN_COPTIC,
  ZIRAN_ETHIOPIC,
  ZIRAN_ETHIOPIC_AMETE_ALEM,
  ZIRAN_INDIAN,
  ZIRAN_PERSIAN,
  ZIRAN_HEBREW,
  ZIRAN_ISLAMIC_CIVIL,
  ZIRAN_ISLAMIC_TABULAR,
  ZIRAN_ISLAMIC_UMALQURA,
  ZIRAN_CHINESE,
  ZIRAN_DANGI
} ZiranCalendar;

typedef struct {
  int year, month, day;
} ZiranCalendarDate;

/* Chinese years follow the Hong Kong Observatory. Korean years use new moons and
 * solar terms in Korean time, and Chinese years until 1911. Each value holds the days
 * of the new year after January 19 (bits 17 up), the position of a leap month (bits 13
 * to 16, 0 for none) and one bit for each month of 30 days. */
enum { ZIRAN_LUNAR_FIRST = 1900, ZIRAN_LUNAR_LAST = 2100 };

static const int ziran_chinese_years[] = {
    0x1936d2, 0x3e0752, 0x280ea5, 0x14d64a, 0x38064b, 0x200a9b, 0xcb556,  0x32056a,
    0x1c0b59, 0x67752,  0x2c0752, 0x16fb25, 0x3c0b25, 0x240a4b, 0xed4ab,  0x3402ad,
    0x1e056b, 0x86b69,  0x2e0da9, 0x1b1d92, 0x400e92, 0x280d25, 0x12da4d, 0x380a56,
    0x2202b6, 0xab5b5,  0x3206d4, 0x1c0ea9, 0x87e92,  0x2c0e92, 0x16ed26, 0x3a052b,
    0x240a57, 0xed2b6,  0x340b5a, 0x2006d4, 0xa8ec9,  0x2e0749, 0x191693, 0x3e0a93,
    0x28052b, 0x10ea5b, 0x360aad, 0x22056a, 0xcbb55,  0x320ba4, 0x1c0b49, 0x67a93,
    0x2c0a95, 0x15152d, 0x3a0536, 0x240aad, 0x10d5aa, 0x3405b2, 0x1e0da5, 0xa9d4a,
    0x300d4a, 0x192a95, 0x3c0a97, 0x280556, 0x12eab5, 0x360ad5, 0x2206d2, 0xcaea5,
    0x320ea5, 0x1c064a, 0x48c97,  0x2a0a9b, 0x17155a, 0x3a056a, 0x240b69, 0x10d752,
    0x360b52, 0x1e0b25, 0x8b64b,  0x2e0a4b, 0x1934ab, 0x3c02ad, 0x26056d, 0x12eb69,
    0x380da9, 0x220d92, 0xcbd25,  0x320d25, 0x1d7a4d, 0x400a56, 0x2a02b6, 0x14e5b5,
    0x3a06d5, 0x240ea9, 0x10de92, 0x360e92, 0x200d26, 0x88a56,  0x2c0a57, 0x1934d6,
    0x3e035a, 0x2606d5, 0x12d6c9, 0x380749, 0x220693, 0xab52b,  0x30052b, 0x1a0a5b,
    0x6755a,  0x2a056a, 0x151b55, 0x3c0ba4, 0x260b49, 0xeda93,  0x340a95, 0x1e052d,
    0x8aaad,  0x2c0ab5, 0x1955aa, 0x3e05d2, 0x280da5, 0x12fd4a, 0x380d4a, 0x220c95,
    0xcb52e,  0x300556, 0x1a0ab5, 0x675b2,  0x2c06d2, 0x14eea5, 0x3a0725, 0x24064b,
    0xecc97,  0x320cab, 0x1e055a, 0x88ad6,  0x2e0b69, 0x199752, 0x3e0b52, 0x280b25,
    0x12fa4b, 0x360a4b, 0x2004ab, 0xac55b,  0x3005ad, 0x1a0b6a, 0x67b52,  0x2c0d92,
    0x171d25, 0x3a0d25, 0x240a55, 0xed4ad,  0x3404b6, 0x1c05b5, 0x88daa,  0x2e0ec9,
    0x1b3e92, 0x3e0e92, 0x280d26, 0x12ea56, 0x360a57, 0x200556, 0xaa6d5,  0x300755,
    0x1c0749, 0x48e93,  0x2a0693, 0x15152b, 0x3a052b, 0x220a5b, 0xed55a,  0x34056a,
    0x1e0b65, 0x8b74a,  0x2e0b4a, 0x193a95, 0x3e0a95, 0x26052d, 0x10eaad, 0x360ab5,
    0x2205aa, 0xaaba5,  0x300da5, 0x1c0d4a, 0x69c95,  0x2a0c96, 0x15194e, 0x3a0556,
    0x240ab5, 0xed5b2,  0x3406d2, 0x1e0ea5, 0xaae4a,  0x2c068b, 0x172c97, 0x3c04ab,
    0x26055b, 0x10ead6, 0x360b6a, 0x220752, 0xcb725,  0x300b45, 0x1a0a8b, 0x4749b,
    0x2a04ab};
static const int ziran_dangi_years[] = {
    0x1936d2, 0x3e0752, 0x280ea5, 0x14d64a, 0x38064b, 0x200a9b, 0xcb556,  0x32056a,
    0x1c0b59, 0x67752,  0x2c0752, 0x16fb25, 0x3c0b25, 0x240a4b, 0xed29b,  0x340aad,
    0x20056a, 0x86b69,  0x2e0ba9, 0x1b1b52, 0x400d92, 0x280d25, 0x12da4d, 0x380956,
    0x2202b5, 0xab5ad,  0x3206d4, 0x1c0da9, 0x87d92,  0x2c0e92, 0x16ed26, 0x3a0527,
    0x240a57, 0xed2b6,  0x340ada, 0x2006d4, 0xa8ea9,  0x2e0749, 0x191693, 0x3e0a93,
    0x28052b, 0x10ea5b, 0x36096d, 0x220b6a, 0xebb54,  0x320ba4, 0x1c0b49, 0x67a93,
    0x2c0a95, 0x15152b, 0x3a052d, 0x240aad, 0x10d56a, 0x340db2, 0x200da4, 0xa9d49,
    0x300d4a, 0x193a95, 0x3e0a96, 0x280556, 0x12eab5, 0x360ad5, 0x2206d2, 0xcaea5,
    0x320ea5, 0x1c0e4a, 0x68c96,  0x2a0a9b, 0x171556, 0x3a056a, 0x240b59, 0x10d752,
    0x360752, 0x1e0725, 0x8b64b,  0x2e0a4b, 0x1932ab, 0x3c02ad, 0x26056b, 0x12eb69,
    0x380da9, 0x220d92, 0xcbb25,  0x320d25, 0x1d7a4d, 0x400a56, 0x2a02b6, 0x14f5ad,
    0x3c06d4, 0x240da9, 0x10dd92, 0x360e92, 0x200d26, 0x88a56,  0x2c0a57, 0x1932b6,
    0x3e0b5a, 0x2806d4, 0x12cec9, 0x380749, 0x220693, 0xab527,  0x30052b, 0x1a0a5b,
    0x6755a,  0x2a036a, 0x151b55, 0x3c0ba4, 0x260b49, 0xeda93,  0x340a95, 0x1e052d,
    0x88a5d,  0x2c0aad, 0x1955aa, 0x3e05d2, 0x280da5, 0x12dd4a, 0x380d4a, 0x220a95,
    0xcb52d,  0x300556, 0x1a0ab5, 0x675aa,  0x2c06d2, 0x14eea5, 0x3a0ea5, 0x260e4a,
    0x10cc96, 0x320c9b, 0x1e055a, 0x88ad5,  0x2e0b69, 0x199752, 0x3e0752, 0x280b25,
    0x12f64b, 0x360a4b, 0x2004ab, 0xac55b,  0x30056d, 0x1a0b69, 0x67b52,  0x2c0d92,
    0x171d25, 0x3a0d25, 0x240a4d, 0xed4ad,  0x3402b6, 0x1c05b5, 0x88da9,  0x2e0ea9,
    0x1b3d92, 0x3e0e92, 0x280d26, 0x12ea56, 0x360a57, 0x2004d6, 0xaa6b5,  0x3006d5,
    0x1c0ec9, 0x68e92,  0x2a0693, 0x15152b, 0x3a052b, 0x220a5b, 0xed55a,  0x34056a,
    0x1e0b55, 0x8b749,  0x2e0b49, 0x193a93, 0x3e0a95, 0x26052d, 0x10eaad, 0x360ab5,
    0x2205aa, 0xaaba5,  0x300da5, 0x1c0d4a, 0x69a95,  0x2a0c95, 0x15152e, 0x3a0556,
    0x240ab5, 0xed5b2,  0x3406d2, 0x1e0ea5, 0xabe4a,  0x2e064a, 0x172c97, 0x3c0cab,
    0x28055a, 0x10ead5, 0x360b69, 0x220752, 0xcb6a5,  0x300b25, 0x1a064b, 0x49497,
    0x2a04ab};
static const short ziran_umalqura_years[] = {
    0x555, 0x2ab, 0x937, 0x2b6, 0x576, 0x36c, 0xb55, 0xaaa, 0x956, 0x49e, 0x95d, 0x2ba,
    0x5b5, 0x3aa, 0xb4b, 0xa96, 0x52e, 0x2ad, 0x56d, 0xb5a, 0x752, 0xf25, 0xe8a, 0xd16,
    0xa56, 0xab5, 0x6b4, 0xda9, 0xb92, 0xb25, 0x64b, 0xa9b, 0x35a, 0x6d9, 0x5d4, 0xda5,
    0xd4a, 0xa95, 0x536, 0x975, 0x2f4, 0x6e9, 0x6d4, 0x6a9, 0x535, 0x25d, 0x4bd, 0x9ba,
    0x3b4, 0xb69, 0xb2a, 0xa55, 0x4ad, 0xa5d, 0x2da, 0x6d9, 0xeaa, 0xe94, 0xd2a, 0xc56,
    0x4ae, 0xa6d, 0x56a, 0xd55, 0xd4a, 0xa93, 0x52b, 0xa5b, 0x53a, 0x6b5, 0xea9, 0xd52,
    0xd29, 0xa55, 0x4ad, 0x56d, 0xaea, 0x6e4, 0xed1, 0xda2, 0xaaa, 0x95a, 0x2da, 0x5b9,
    0xbb2, 0x764, 0x6c9, 0x555, 0x2ab, 0x4db, 0xaba, 0x5b4, 0xda9, 0xd52, 0xaa5, 0x92d,
    0x26d, 0x8ed, 0x2da, 0xad5, 0xaa5, 0xa4b, 0x497, 0x937, 0x2b6, 0x975, 0xd69, 0xd52,
    0xc95, 0x92b, 0x25b, 0x4db, 0x9d5, 0x5d2, 0xda5, 0xd4a, 0xa95, 0x54d, 0xaad, 0x3aa,
    0xbd2, 0xbc4, 0xb89, 0xa95, 0x52d, 0x5ad, 0xb6a, 0x6d4, 0xdc9, 0xd92, 0xaa6, 0x956,
    0x2ae, 0x56d, 0x36a, 0xb55, 0xaaa, 0x94d, 0x49d, 0x95d, 0x2ba, 0x5b5, 0x5aa, 0xd55,
    0xa9a, 0x92e, 0x26e, 0x55d, 0xada, 0x6d4, 0x6a5, 0xb27, 0xa4d, 0x4ad, 0x56d, 0xb5a,
    0x754, 0xf49, 0xe92, 0xd26, 0xa56, 0x356, 0x6b5, 0xbaa, 0xb92, 0xb25, 0x68b, 0xa9b,
    0x55a, 0xada, 0x5b4, 0xda9, 0xb52, 0xa9a, 0x536, 0x276, 0x575, 0xaf2, 0x6d4, 0x6a9,
    0x555, 0x2ad, 0x4bd, 0x9ba, 0x574, 0xb69, 0xb52, 0xa95, 0x52d, 0xa5d, 0x4da, 0xad9,
    0x6b2, 0xe95, 0xe2a, 0xc96, 0x92e, 0xaad, 0x56a, 0xd65, 0xd4a, 0xd15, 0x62b, 0xc5b,
    0x53a, 0x6b5, 0xdb2, 0xd64, 0xd29, 0xa55, 0x4ad, 0x96d, 0xaea, 0x6e8, 0xed1, 0xda4,
    0xd4a, 0xa6a, 0x2da, 0x5b9, 0xb72, 0xb68, 0x6d1, 0x655, 0x4ab, 0x95b, 0x2ba, 0x5b5,
    0xda9, 0xd52, 0xca6, 0x94e, 0x46e, 0x95d, 0x4da, 0xad5, 0xaaa, 0xa4d, 0x49b, 0x937,
    0x4b6, 0x975, 0xd6a, 0xd52, 0xaa5, 0x94b, 0x2ab, 0x55b, 0xad9, 0x5d2, 0xdc5, 0xd92,
    0xb25, 0x555, 0xab5, 0x5b4, 0xba9, 0x7a2, 0x745, 0x593, 0xaab, 0x4d6, 0x9d6, 0x5d2,
    0xba5, 0xb4a, 0xa95, 0x4ad, 0x15d, 0x2dd, 0x9da, 0x5b4, 0x5a9, 0x52d, 0x25b, 0x8b7,
    0x176, 0x56d, 0xb6a, 0xaca, 0xa96, 0x52b, 0x15b, 0x2bb, 0x5b6, 0xdaa, 0xb94, 0xd46,
    0xa8d, 0x52d, 0xa9d, 0x55a, 0x755, 0x749, 0xf13, 0xe4a, 0xa96, 0x556, 0x6b5, 0xbaa,
    0xb94};

/* Umm al-Qura years 1300 to 1600 hold one bit for each month of 30 days. Other
 * years follow the civil tabular calendar. */
enum { ZIRAN_UMALQURA_FIRST = 1300, ZIRAN_UMALQURA_LAST = 1600 };

#define ZIRAN_UMALQURA_EPOCH -31826LL /* 1882-11-12 */

static inline long long ziran_floor_div(long long a, long long b) {
  return a / b - (a % b < 0);
}

static inline int ziran_set_bits(unsigned bits) {
  int count = 0;
  for (; bits; bits &= bits - 1) {
    count++;
  }
  return count;
}

/* The solar calendar runs 8 leap days in 33 years. In these years the observed
 * equinox moves the leap day to the following year. */
static inline int ziran_persian_shifted(int year) {
  static const short years[] = {
      1502, 1601, 1634, 1667, 1700, 1733, 1766, 1799, 1832, 1865, 1898, 1931, 1964,
      1997, 2030, 2059, 2063, 2096, 2129, 2158, 2162, 2191, 2195, 2224, 2228, 2257,
      2261, 2290, 2294, 2323, 2327, 2356, 2360, 2389, 2393, 2422, 2426, 2455, 2459,
      2488, 2492, 2521, 2525, 2554, 2558, 2587, 2591, 2620, 2624, 2653, 2657, 2686,
      2690, 2719, 2723, 2748, 2752, 2756, 2781, 2785, 2789, 2818, 2822, 2847, 2851,
      2855, 2880, 2884, 2888, 2913, 2917, 2921, 2946, 2950, 2954, 2979, 2983, 2987};
  int low = 0, high = (int)(sizeof years / sizeof years[0]);
  while (low < high) {
    int middle = (low + high) / 2;
    if (years[middle] < year) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return low < (int)(sizeof years / sizeof years[0]) && years[low] == year;
}

static inline long long ziran_hebrew_elapsed(long long year) {
  long long months = ziran_floor_div(235 * year - 234, 19);
  long long day = 29 * months + ziran_floor_div(12084 + 13753 * months, 25920);
  long long weekday = (3 * (day + 1)) % 7;
  return day + ((weekday + 7) % 7 < 3);
}

/* Outside the observed years, mean lunar months and mean solar terms give the
 * same structure: the month of the winter solstice is the eleventh, and a year
 * with 13 lunations repeats the first month without a major solar term. */
typedef struct {
  long long eleventh; /* lunation holding the previous winter solstice */
  int leap;           /* lunations after it of the leap month, or 0 */
} ZiranSui;

static inline double ziran_lunar_offset(ZiranCalendar calendar) {
  return calendar == ZIRAN_DANGI ? 9 / 24.0 : 8 / 24.0;
}

static inline long long ziran_mean_moon(ZiranCalendar calendar, long long lunation) {
  return (long long)floor(10962.59766 + ziran_lunar_offset(calendar) +
                          29.530588861 * (double)lunation);
}

static inline double ziran_mean_term(ZiranCalendar calendar, int year, int term) {
  return 11312.5679 + ziran_lunar_offset(calendar) + 365.2425 * ((double)year - 2000) +
         365.2425 / 12 * term;
}

static inline long long ziran_solstice_moon(ZiranCalendar calendar, int year) {
  long long day = (long long)floor(ziran_mean_term(calendar, year, 0));
  long long lunation = (long long)floor((double)(day - 10962) / 29.530588861) + 1;
  while (ziran_mean_moon(calendar, lunation) > day) {
    lunation--;
  }
  return lunation;
}

static inline ZiranSui ziran_sui(ZiranCalendar calendar, int year) {
  ZiranSui sui = {ziran_solstice_moon(calendar, year - 1), 0};
  if (ziran_solstice_moon(calendar, year) - sui.eleventh == 13) {
    int term = 1;
    for (int i = 1; i < 13 && !sui.leap; i++) {
      long long day = (long long)floor(ziran_mean_term(calendar, year - 1, term));
      if (day < ziran_mean_moon(calendar, sui.eleventh + i + 1)) {
        term++;
      } else {
        sui.leap = i;
      }
    }
  }
  return sui;
}

static inline long long ziran_mean_new_year(ZiranSui sui) {
  return sui.eleventh + 2 + (sui.leap == 1 || sui.leap == 2);
}

/* The bits above for one observed year, or 0 outside them. */
static inline int ziran_lunar_year(ZiranCalendar calendar, int year) {
  unsigned index = (unsigned)year - ZIRAN_LUNAR_FIRST;
  if (index > ZIRAN_LUNAR_LAST - ZIRAN_LUNAR_FIRST) {
    return 0;
  }
  return calendar == ZIRAN_DANGI ? ziran_dangi_years[index]
                                 : ziran_chinese_years[index];
}

/* The position of the leap month in its year, or 0. */
static inline int ziran_leap_month(ZiranCalendar calendar, int year) {
  if (calendar == ZIRAN_HEBREW) {
    return ziran_floor_div(7LL * year + 1, 19) * 19 + 7 > 7LL * year + 1 ? 6 : 0;
  }
  if (calendar != ZIRAN_CHINESE && calendar != ZIRAN_DANGI) {
    return 0;
  }
  int observed = ziran_lunar_year(calendar, year);
  if (observed) {
    return observed >> 13 & 15;
  }
  ZiranSui sui = ziran_sui(calendar, year), next = ziran_sui(calendar, year + 1);
  long long start = ziran_mean_new_year(sui);
  if (sui.leap > 2) {
    return (int)(sui.eleventh + sui.leap - start) + 1;
  }
  return next.leap == 1 || next.leap == 2 ? (int)(next.eleventh + next.leap - start) + 1
                                          : 0;
}

static inline int ziran_calendar_months(ZiranCalendar calendar, int year) {
  return calendar <= ZIRAN_ETHIOPIC_AMETE_ALEM
             ? 13
             : 12 + !!ziran_leap_month(calendar, year);
}

static inline long long ziran_calendar_new_year(ZiranCalendar calendar, int year) {
  long long y = year;
  switch (calendar) {
  case ZIRAN_COPTIC:
    return -615558 + 365 * (y - 1) + ziran_floor_div(y, 4);
  case ZIRAN_ETHIOPIC_AMETE_ALEM:
    y -= 5500;
    /* fall through */
  case ZIRAN_ETHIOPIC:
    return -716367 + 365 * (y - 1) + ziran_floor_div(y, 4);
  case ZIRAN_INDIAN:
    return ziran_ymd_to_ord(year + 78, 3, 22 - ziran_is_leap_year(year + 78)) - 719163;
  case ZIRAN_PERSIAN:
    return -492268 + 365 * (y - 1) + ziran_floor_div(8 * y + 21, 33) -
           ziran_persian_shifted(year - 1);
  case ZIRAN_HEBREW: {
    long long before = ziran_hebrew_elapsed(y - 1), day = ziran_hebrew_elapsed(y),
              after = ziran_hebrew_elapsed(y + 1);
    return -2092590 + day + (after - day == 356 ? 2 : day - before == 382);
  }
  case ZIRAN_ISLAMIC_UMALQURA:
    if (year >= ZIRAN_UMALQURA_FIRST && year <= ZIRAN_UMALQURA_LAST + 1) {
      long long day = ZIRAN_UMALQURA_EPOCH;
      for (int i = 0; i < year - ZIRAN_UMALQURA_FIRST; i++) {
        day += 348 + ziran_set_bits((unsigned)ziran_umalqura_years[i]);
      }
      return day;
    }
    /* fall through */
  case ZIRAN_ISLAMIC_CIVIL:
    return -492148 + 354 * (y - 1) + ziran_floor_div(3 + 11 * y, 30);
  case ZIRAN_ISLAMIC_TABULAR:
    return -492149 + 354 * (y - 1) + ziran_floor_div(3 + 11 * y, 30);
  case ZIRAN_CHINESE:
  case ZIRAN_DANGI:
    break;
  }
  int observed = ziran_lunar_year(calendar, year);
  if (observed) {
    return ziran_ymd_to_ord(year, 1, 19) - 719163 + (observed >> 17);
  }
  if (year == ZIRAN_LUNAR_LAST + 1) {
    observed = ziran_lunar_year(calendar, year - 1);
    return ziran_ymd_to_ord(year - 1, 1, 19) - 719163 + (observed >> 17) +
           29 * (12 + !!(observed >> 13 & 15)) +
           ziran_set_bits((unsigned)observed & 0x1fff);
  }
  return ziran_mean_moon(calendar, ziran_mean_new_year(ziran_sui(calendar, year)));
}

/* The first day of a month. One past the last month is the next new year. */
static inline long long ziran_calendar_month_start(ZiranCalendar calendar, int year,
                                                   int month) {
  if (month > ziran_calendar_months(calendar, year)) {
    return ziran_calendar_new_year(calendar, year + 1);
  }
  long long start = ziran_calendar_new_year(calendar, year);
  int before = month - 1;
  unsigned mask = (1u << before) - 1;
  switch (calendar) {
  case ZIRAN_COPTIC:
  case ZIRAN_ETHIOPIC:
  case ZIRAN_ETHIOPIC_AMETE_ALEM:
    return start + 30 * before;
  case ZIRAN_INDIAN:
    return start + 30 * before +
           (before > 6   ? 5
            : before > 1 ? before - 1
                         : 0) +
           (before && ziran_is_leap_year(year + 78));
  case ZIRAN_PERSIAN:
    return start + 30 * before + (before > 6 ? 6 : before);
  case ZIRAN_HEBREW: {
    int leap = ziran_leap_month(calendar, year);
    long long length = ziran_calendar_new_year(calendar, year + 1) - start;
    int extra = (int)(length % 10) - 4; /* 353, 354 or 355 days, 30 more in leap */
    int regular = before - (leap && before >= leap);
    return start + 29 * regular + (regular + 1) / 2 + (before > 1 && extra > 0) -
           (before > 2 && extra < 0) + (leap && before >= leap ? 30 : 0);
  }
  case ZIRAN_ISLAMIC_UMALQURA:
    if (year >= ZIRAN_UMALQURA_FIRST && year <= ZIRAN_UMALQURA_LAST) {
      unsigned bits = (unsigned)ziran_umalqura_years[year - ZIRAN_UMALQURA_FIRST];
      return start + 29 * before + ziran_set_bits(bits & mask);
    }
    /* fall through */
  case ZIRAN_ISLAMIC_CIVIL:
  case ZIRAN_ISLAMIC_TABULAR:
    return start + 29 * before + (before + 1) / 2;
  case ZIRAN_CHINESE:
  case ZIRAN_DANGI:
    break;
  }
  int observed = ziran_lunar_year(calendar, year);
  if (observed) {
    return start + 29 * before + ziran_set_bits((unsigned)observed & mask);
  }
  return before ? ziran_mean_moon(
                      calendar, ziran_mean_new_year(ziran_sui(calendar, year)) + before)
                : start;
}

static inline int ziran_calendar_month_days(ZiranCalendar calendar, int year,
                                            int month) {
  return (int)(ziran_calendar_month_start(calendar, year, month + 1) -
               ziran_calendar_month_start(calendar, year, month));
}

static inline ZiranCalendarDate ziran_calendar_from_day(ZiranCalendar calendar,
                                                        long long day) {
  long long epoch = ziran_calendar_new_year(calendar, 1);
  double length = calendar >= ZIRAN_ISLAMIC_CIVIL && calendar <= ZIRAN_ISLAMIC_UMALQURA
                      ? 354.3667
                      : 365.2425;
  ZiranCalendarDate date = {(int)floor((double)(day - epoch) / length) + 1, 1, 1};
  while (ziran_calendar_new_year(calendar, date.year) > day) {
    date.year--;
  }
  while (ziran_calendar_new_year(calendar, date.year + 1) <= day) {
    date.year++;
  }
  date.month = (int)(day - ziran_calendar_new_year(calendar, date.year)) / 32 + 1;
  long long start = ziran_calendar_month_start(calendar, date.year, date.month), next;
  while ((next = ziran_calendar_month_start(calendar, date.year, date.month + 1)) <=
         day) {
    start = next;
    date.month++;
  }
  date.day = (int)(day - start) + 1;
  return date;
}

#endif
