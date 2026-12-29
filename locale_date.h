/* Date formatting: the options of Intl.DateTimeFormat as a pattern for the
 * locale data. Include locale_options.h first. */
#include "zone_names.h"

static const char *const date_owner = "Intl.DateTimeFormat";

/* One field option and the skeleton letters of each of its words. */
typedef struct {
  const char *key, *words;
  const char *marks[6];
} DateOption;

static const DateOption date_options[] = {
    {"weekday", "narrow short long", {"EEEEE", "EEE", "EEEE"}},
    {"era", "narrow short long", {"GGGGG", "GGG", "GGGG"}},
    {"year", "2-digit numeric", {"yy", "y"}},
    {"month", "2-digit numeric narrow short long", {"MM", "M", "MMMMM", "MMM", "MMMM"}},
    {"day", "2-digit numeric", {"dd", "d"}},
    {"dayPeriod", "narrow short long", {"BBBBB", "B", "BBBB"}},
    {"hour", "2-digit numeric", {"jj", "j"}},
    {"minute", "2-digit numeric", {"mm", "m"}},
    {"second", "2-digit numeric", {"ss", "s"}},
    {"timeZoneName",
     "short long shortOffset longOffset shortGeneric longGeneric",
     {"z", "zzzz", "O", "OOOO", "v", "vvvv"}}};

enum {
  DATE_WEEKDAY,
  DATE_ERA,
  DATE_YEAR,
  DATE_MONTH,
  DATE_DAY,
  DATE_PERIOD,
  DATE_HOUR,
  DATE_MINUTE,
  DATE_SECOND,
  DATE_ZONE_NAME,
  DATE_OPTIONS
};

/* Which fields a call needs, and which it adds when none is given. */
enum { NEEDS_DATE = 1, NEEDS_TIME = 2, NEEDS_ZONE = 4 };

/* "+05:30" and similar, as the locale data names it; undefined otherwise. */
static Value offset_zone(Value name, Value *report) {
  int length = zx_length(name);
  char digits[4] = {'0', '0', '0', '0'}, text[8];
  int sign = length ? (int)zx_char_code(name, 0) : 0, at = 0;
  if ((sign != '+' && sign != '-') || (length != 3 && length != 5 && length != 6)) {
    return zx_undefined();
  }
  for (int i = 1; i < length; i++) {
    int c = (int)zx_char_code(name, i);
    if (length == 6 && i == 3) {
      if (c != ':') {
        return zx_undefined();
      }
      continue;
    }
    if (c < '0' || c > '9') {
      return zx_undefined();
    }
    digits[at++] = (char)c;
  }
  int hours = (digits[0] - '0') * 10 + digits[1] - '0';
  int minutes = (digits[2] - '0') * 10 + digits[3] - '0';
  if (hours > 23 || minutes > 59) {
    return zx_undefined();
  }
  snprintf(text, sizeof text, "%c%02d:%02d", hours || minutes ? sign : '+', hours,
           minutes);
  *report = zx(text);
  return zxv_concat(zx("GMT"), *report);
}

static Value zone_option(Value options, Value *report) {
  Value name = option_of(options, "timeZone");
  int given = !absent(name);
  if (given) {
    name = string_of(name);
    Value offset = offset_zone(name, report);
    if (!absent(offset)) {
      return offset;
    }
  }
  if (!given) {
    name = zxv_locale(DATA_ZONE, zx_array());
    name = listed(name, "Etc/UTC Etc/GMT GMT Etc/Unknown") ? zx("UTC") : name;
    *report = name;
    return name;
  }
  /* The locale data also accepts zones that are no IANA names, and gives some names
   * for others. */
  char text[64] = "";
  int length = zx_length(name);
  for (int i = 0; i < length && length < (int)sizeof text; i++) {
    int unit = (int)zx_char_code(name, i);
    text[i] = (char)(unit < 128 ? unit : '?');
    text[i + 1] = 0;
  }
  int index = temporal_zone_index(text);
  Value zone = zx_undefined();
  if (index >= 0) {
    *report = zx(temporal_zone_ids[index].name);
    index = temporal_zone_ids[index].primary;
    zone = !strcmp(temporal_zone_ids[index].name, "UTC")
               ? zx("UTC")
               : zxv_locale(DATA_ZONE, zx_list(*report));
  }
  if (absent(zone)) {
    range_error(zxv_concat(zx("Invalid time zone specified: "), name));
  }
  return zone;
}

/* The first hour letter of a pattern outside quoted text, or 0. */
static int hour_letter(Value pattern) {
  int quoted = 0, length = zx_length(pattern);
  for (int i = 0; i < length; i++) {
    int c = (int)zx_char_code(pattern, i);
    if (c == '\'') {
      quoted = !quoted;
    } else if (!quoted && (c == 'h' || c == 'H' || c == 'K' || c == 'k')) {
      return c;
    }
  }
  return 0;
}

static Value with_hour_letter(Value pattern, int letter) {
  int quoted = 0, length = zx_length(pattern);
  Value parts = zx_array();
  char mark[2] = {(char)letter, 0};
  for (int i = 0; i < length; i++) {
    int c = (int)zx_char_code(pattern, i);
    if (c == '\'') {
      quoted = !quoted;
    }
    int hour = !quoted && (c == 'h' || c == 'H' || c == 'K' || c == 'k');
    zxv_append(parts, hour ? zx(mark) : zxv_units(pattern, i, 1));
  }
  return zxv_join_items(parts, zx(""));
}

static const char *const cycle_words = "h11 h12 h23 h24";
static const char cycle_letters[] = "KhHk";

/* The hour letter to use, or 0 for the locale's own. */
static int hour_cycle(Resolved *locale, Value hour12, Value cycle, int common) {
  if (absent(hour12)) {
    Value own = resolve_key(locale, "hc", cycle, cycle_words);
    return absent(own) ? 0 : cycle_letters[word_index(own, cycle_words)];
  }
  if (!zx_truth(hour12)) {
    return 'H';
  }
  Value region = zxv_locale(DATA_PART, zx_list(locale->base, PART_REGION));
  Value language = zxv_locale(DATA_PART, zx_list(locale->base, PART_LANGUAGE));
  int japan = absent(region) ? named(language, "ja") : named(region, "JP");
  return common == 'K' || common == 'h' ? common : japan ? 'K' : 'h';
}

/* Reports the fields a pattern has, in the order of the table. */
static void pattern_fields(Value record, Value pattern) {
  int counts[DATE_OPTIONS] = {0}, letters[DATE_OPTIONS] = {0}, fraction = 0;
  int quoted = 0, length = zx_length(pattern);
  for (int i = 0; i < length; i++) {
    int c = (int)zx_char_code(pattern, i);
    if (c == '\'') {
      quoted = !quoted;
    }
    if (quoted) {
      continue;
    }
    int at = c == 'E' || c == 'c'                           ? DATE_WEEKDAY
             : c == 'G'                                     ? DATE_ERA
             : c == 'y'                                     ? DATE_YEAR
             : c == 'M' || c == 'L'                         ? DATE_MONTH
             : c == 'd'                                     ? DATE_DAY
             : c == 'B' || c == 'b'                         ? DATE_PERIOD
             : c == 'h' || c == 'H' || c == 'K' || c == 'k' ? DATE_HOUR
             : c == 'm'                                     ? DATE_MINUTE
             : c == 's'                                     ? DATE_SECOND
             : c == 'z' || c == 'O' || c == 'v'             ? DATE_ZONE_NAME
                                                            : -1;
    fraction += c == 'S';
    if (at >= 0) {
      counts[at]++;
      letters[at] = c;
    }
  }
  for (int i = 0; i < DATE_OPTIONS; i++) {
    int count = counts[i];
    if (i == DATE_ZONE_NAME && fraction) {
      put(record, "fractionalSecondDigits", zx(fraction));
    }
    if (!count) {
      continue;
    }
    const char *word;
    if (i == DATE_ZONE_NAME) {
      word = letters[i] == 'z'   ? count > 3 ? "long" : "short"
             : letters[i] == 'O' ? count > 3 ? "longOffset" : "shortOffset"
                                 : (count > 3 ? "longGeneric" : "shortGeneric");
    } else if (i == DATE_WEEKDAY || i == DATE_ERA || i == DATE_PERIOD ||
               (i == DATE_MONTH && count > 2)) {
      word = count == 5 ? "narrow" : count == 4 ? "long" : "short";
    } else {
      word = count == 2 ? "2-digit" : "numeric";
    }
    put(record, date_options[i].key, zx(word));
  }
}

/* The pattern of a dateStyle and timeStyle, or -1 without one. */
static Value style_pattern(Value tag, int date, int time, int letter) {
  Value pattern = zxv_locale(DATA_STYLE_PATTERN, zx_list(tag, date, time));
  int used = hour_letter(pattern), narrow = letter == 'h' || letter == 'K';
  if (used && (used == 'h' || used == 'K') != narrow) {
    Value fields =
        with_hour_letter(zxv_locale(DATA_SKELETON, zx_list(pattern)), letter);
    pattern = zxv_locale(DATA_PATTERN, zx_list(tag, fields));
  }
  return pattern;
}

/* A formatter is [tag, resolved options, pattern, zone, skeleton, tag of a range
 * and source]. The source is [requested fields, date style, time style, hour
 * letter]. */
static Value date_format(Value locales, Value options, int required, int defaults) {
  static const char *const styles = "full long medium short";
  char skeleton[96] = "";
  Value requested = canonical_locales(locales);
  options = coerced_options(options);
  matcher_option(options, date_owner, "localeMatcher", "lookup");
  Resolved locale = resolve_locale(requested);
  Value calendar = type_option(options, "calendar");
  Value digits = digits_option(options);
  Value hour12 = option_of(options, "hour12");
  Value cycle = choice_option(options, date_owner, "hourCycle", cycle_words, NULL);
  calendar = resolve_key(&locale, "ca", calendar, NULL);
  digits = resolve_key(&locale, "nu", digits, NULL);
  if ((defaults & NEEDS_ZONE) && !absent(option_of(options, "timeZone"))) {
    type_error("ZonedDateTime already specifies a time zone");
  }
  Value zone_name, zone = zone_option(options, &zone_name);
  Value tag = data_tag(&locale);
  int common = hour_letter(zxv_locale(DATA_PATTERN, zx_list(tag, "j")));
  int letter =
      hour_cycle(&locale, hour12, absent(hour12) ? cycle : zx_undefined(), common);
  if (!letter) {
    letter = common;
  }

  int given = 0, has_date = 0, has_time = 0;
  double fraction = 0;
  for (int i = 0; i < DATE_OPTIONS; i++) {
    const DateOption *field = &date_options[i];
    if (i == DATE_ZONE_NAME) {
      fraction = number_in(option_of(options, "fractionalSecondDigits"),
                           "fractionalSecondDigits", 1, 3, 0);
      for (int k = 0; k < fraction; k++) {
        strcat(skeleton, "S");
      }
      has_time |= fraction > 0;
    }
    Value value = choice_option(options, date_owner, field->key, field->words, NULL);
    if (absent(value)) {
      continue;
    }
    given = 1;
    has_date |= i == DATE_WEEKDAY || i == DATE_YEAR || i == DATE_MONTH || i == DATE_DAY;
    has_time |= i >= DATE_PERIOD && i <= DATE_SECOND;
    strcat(skeleton, field->marks[word_index(value, field->words)]);
  }
  given |= fraction > 0;
  matcher_option(options, date_owner, "formatMatcher", "basic");
  Value date_style = choice_option(options, date_owner, "dateStyle", styles, NULL);
  Value time_style = choice_option(options, date_owner, "timeStyle", styles, NULL);
  int styled = !absent(date_style) || !absent(time_style);
  if (styled && given) {
    type_error("Can't set explicit date-time fields when dateStyle or timeStyle is "
               "used");
  }
  if ((required == NEEDS_DATE && !absent(time_style)) ||
      (required == NEEDS_TIME && !absent(date_style))) {
    type_error(required == NEEDS_DATE ? "Invalid option : timeStyle"
                                      : "Invalid option : dateStyle");
  }
  Value pattern;
  int narrow = letter == 'h' || letter == 'K';
  int date_index = word_index(date_style, styles);
  int time_index = word_index(time_style, styles);
  for (char *mark = skeleton; *mark; mark++) {
    if (*mark == 'j') {
      *mark = (char)letter;
    }
  }
  Value source = zx_list(skeleton, date_index, time_index, letter);
  if (styled) {
    pattern = style_pattern(tag, date_index, time_index, letter);
  } else {
    if (!((required & NEEDS_DATE) && has_date) &&
        !((required & NEEDS_TIME) && has_time)) {
      strcat(skeleton, defaults & NEEDS_DATE ? "yMd" : "");
      strcat(skeleton, defaults & NEEDS_TIME ? "jms" : "");
      if ((defaults & NEEDS_ZONE) && !given) {
        strcat(skeleton, "z");
      }
    }
    for (char *mark = skeleton; *mark; mark++) {
      if (*mark == 'j') {
        *mark = (char)letter;
      }
    }
    pattern = zxv_locale(DATA_PATTERN, zx_list(tag, skeleton));
  }
  if (absent(pattern)) {
    range_error(zx("the locale data has no such date pattern"));
  }
  pattern = with_hour_letter(pattern, letter);

  Value known = zxv_locale(DATA_DEFAULTS, zx_list(tag));
  Value record = zx_object();
  put(record, "locale", locale.report);
  put(record, "calendar", absent(calendar) ? zx_get(known, 2) : calendar);
  put(record, "numberingSystem", absent(digits) ? zx_get(known, 1) : digits);
  put(record, "timeZone", zone_name);
  char cycle_word[4] = "";
  if (hour_letter(pattern)) {
    snprintf(cycle_word, sizeof cycle_word, "h%s",
             letter == 'K'   ? "11"
             : letter == 'h' ? "12"
             : letter == 'H' ? "23"
                             : "24");
    put(record, "hourCycle", zx(cycle_word));
    put(record, "hour12", zxv_boolean(narrow));
  }
  if (styled) {
    put(record, "dateStyle", date_style);
    put(record, "timeStyle", time_style);
  } else {
    pattern_fields(record, pattern);
  }
  /* A range finds its own patterns, so its locale also names the cycle. */
  if (*cycle_word) {
    zxv_append(locale.keys, zx("hc"));
    zxv_append(locale.keys, zx(cycle_word));
  }
  return zx_list(tag, record, pattern, zone,
                 zxv_locale(DATA_SKELETON, zx_list(pattern)), data_tag(&locale),
                 source);
}

/* TimeClip of a Date, a number or anything that converts to one. */
static double date_time_of(Value value) {
  double time = absent(value) ? floor(zxv_now()) : to_number(value, primitive_key);
  if (!(fabs(time) <= 8640000000000000.0)) {
    range_error(zx("Invalid time value"));
  }
  return trunc(time) + 0.0;
}

static Value format_date(Value format, double time) {
  Value zone = zx_get(format, 3);
  Value result =
      zxv_locale(DATA_DATE, zx_list(zx_get(format, 0), zx_get(format, 2), zone, time));
  // Older English locale data extends night past midnight until 06:00.
  // Node 26 starts morning at midnight. Use the formatter's local hour,
  // keeping the run boundaries in sync for formatToParts as well.
  Value record = zx_get(format, 1);
  if (!absent(result) && !absent(zx_get(record, "dayPeriod")) &&
      zx_equal(zxv_units(zx_get(record, "locale"), 0, 2), "en")) {
    Value text = zx_get(result, 0), night = zx("at night");
    int start = zxv_find(text, night, 0);
    if (start >= 0) {
      Value hour = plain_text(zxv_locale(DATA_DATE, zx_list("en-US", "H", zone, time)));
      if (zx_number(hour) < 6) {
        Value morning = zx("in the morning"), runs = zx_get(result, 1);
        zx_set(result, 0, zxv_replace_all(text, night, morning));
        int delta = zx_length(morning) - zx_length(night);
        for (int i = 0; i < zx_length(runs); i += 3) {
          int end = (int)zx_number(zx_get(runs, i));
          if (end > start) {
            zx_set(runs, i, end + delta);
          }
        }
      }
    }
  }
  return result;
}

/* One date as text has plain spaces, as programs that read it back expect. */
static Value date_text(Value format, double time) {
  Value text = plain_text(format_date(format, time)), narrow = zx("\xe2\x80\xaf");
  return zxv_find(text, narrow, 0) < 0 ? text : zxv_replace_all(text, narrow, zx(" "));
}

/* Whether the ends of a formatted range differ. Dates that look the same are
 * formatted as one. */
static int two_dates(Value result) {
  Value runs = absent(result) ? zx_array() : zx_get(result, 1);
  int count = zx_length(runs);
  for (int i = 2; i < count; i += 3) {
    if (zx_number(zx_get(runs, i))) {
      return 1;
    }
  }
  return 0;
}

static Value format_dates(Value format, double start, double end) {
  return zxv_locale(DATA_DATES, zx_list(zx_get(format, 5), zx_get(format, 4),
                                        zx_get(format, 3), start, end));
}
