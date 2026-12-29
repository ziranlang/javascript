/* The hidden state of a Temporal object: [kind, year, month, day, time in
 * nanoseconds, offset, whether UTC, calendar and zone] for all but durations. The
 * date is an ISO date. */
enum {
  T_DATE,
  T_TIME,
  T_DATETIME,
  T_MONTH_DAY,
  T_YEAR_MONTH,
  T_INSTANT,
  T_ZONED,
  T_DURATION,
  T_ZONE_ID,
  T_RELATIVE
};

/* The first five share ISO months and leap days. The others are in the order
 * of ZiranCalendar. */
enum {
  CAL_ISO,
  CAL_GREGORY,
  CAL_BUDDHIST,
  CAL_ROC,
  CAL_JAPANESE,
  CAL_COPTIC,
  CAL_ETHIOPIC,
  CAL_ETHIOAA,
  CAL_INDIAN,
  CAL_PERSIAN,
  CAL_HEBREW,
  CAL_ISLAMIC_CIVIL,
  CAL_ISLAMIC_TBLA,
  CAL_ISLAMIC_UMALQURA,
  CAL_CHINESE,
  CAL_DANGI
};

static const char *const calendar_names[] = {
    "iso8601",      "gregory",          "buddhist", "roc",
    "japanese",     "coptic",           "ethiopic", "ethioaa",
    "indian",       "persian",          "hebrew",   "islamic-civil",
    "islamic-tbla", "islamic-umalqura", "chinese",  "dangi"};
