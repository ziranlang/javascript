/* ECMA-402 locale information. Only the canonical tag is stored on an instance.
 * Materialize new arrays and records for each call, including the weekend. */
#include "locale_info_data.h"
#include "locale_week.h"

static const char *const info_names[] = {
    "getCalendars", "getCollations", "getHourCycles", "getNumberingSystems",
    "getTimeZones", "getTextInfo",   "getWeekInfo"};

enum {
  INFO_CALENDAR,
  INFO_COLLATION,
  INFO_HOUR,
  INFO_DIGITS,
  INFO_ZONE,
  INFO_TEXT,
  INFO_WEEK
};

static const char *locale_group(const LocaleGroup *groups, Value key) {
  if (!absent(key)) {
    for (int i = 0; groups[i].keys; i++) {
      if (listed(key, groups[i].keys)) {
        return groups[i].value;
      }
    }
  }
  return NULL;
}

static Value locale_keyword(Value tag, const char *key) {
  Value value = zxv_locale(DATA_PART, zx_list(tag, key));
  return named(value, "true") ? zx("") : value;
}

/* Unicode subdivisions start with a two-letter or three-digit territory and
 * have a nonempty suffix. Canonicalize aliases through the tag service. */
static Value subdivision(Value tag, const char *key) {
  Value part = locale_keyword(tag, key);
  if (absent(part) || zx_length(part) < 3 || zxv_find(part, zx("-"), 0) >= 0) {
    return zx_undefined();
  }
  int digits = zx_char_code(part, 0) < 'a';
  int size = digits ? 3 : 2;
  if (zx_length(part) <= size) {
    return zx_undefined();
  }
  for (int i = 0; i < size; i++) {
    if ((zx_char_code(part, i) < 'a') != digits) {
      return zx_undefined();
    }
  }
  Value id = zxv_concat(zx("und-"), zxv_units(part, 0, size));
  Value canonical = zxv_locale(DATA_TAG, zx_list(id));
  return absent(canonical) ? canonical
                           : zxv_locale(DATA_PART, zx_list(canonical, PART_REGION));
}

static Value locale_region(Value tag) {
  Value region = zxv_locale(DATA_PART, zx_list(tag, PART_REGION));
  if (absent(region)) {
    region = subdivision(tag, "sd");
  }
  if (absent(region)) {
    Value likely = zxv_locale(DATA_LIKELY, zx_list(tag, 1));
    if (!absent(likely)) {
      region = zxv_locale(DATA_PART, zx_list(likely, PART_REGION));
    }
  }
  return absent(region) ? zx("001") : region;
}

static Value locale_info(Value context, Value call) {
  int method = (int)zx_number(context);
  Value tag = locale_tag(argument(call, 0), info_names[method]);
  if (method <= INFO_DIGITS) {
    static const char *const keys[] = {"ca", "co", "hc", "nu"};
    Value explicit_type = locale_keyword(tag, keys[method]);
    if (!absent(explicit_type)) {
      return zx_list(explicit_type);
    }
  }
  if (method == INFO_ZONE) {
    Value region = zxv_locale(DATA_PART, zx_list(tag, PART_REGION));
    if (absent(region)) {
      return zx_undefined();
    }
    const char *zones = locale_group(zone_groups, region);
    return zones ? zxv_split(zx(zones), zx(" ")) : zx_array();
  }
  if (method == INFO_TEXT) {
    Value script = zxv_locale(DATA_PART, zx_list(tag, PART_SCRIPT));
    if (absent(script)) {
      Value likely = zxv_locale(DATA_LIKELY, zx_list(tag, 1));
      if (!absent(likely)) {
        script = zxv_locale(DATA_PART, zx_list(likely, PART_SCRIPT));
      }
    }
    const char *direction = locale_group(script_groups, script);
    return zx_props("direction", direction ? zx(direction) : zx_undefined());
  }
  Value language = zxv_locale(DATA_PART, zx_list(tag, PART_LANGUAGE));
  if (method == INFO_DIGITS) {
    Value base = zxv_locale(DATA_AVAILABLE, zx_list(tag, GENERAL_LOCALES));
    if (absent(base) || named(language, "und")) {
      return zx_list("latn");
    }
    return zx_list(zx_get(zxv_locale(DATA_DEFAULTS, zx_list(base)), 1));
  }
  if (method == INFO_COLLATION) {
    Value base = zxv_locale(DATA_AVAILABLE, zx_list(tag, COLLATION_LOCALES));
    const char *names = locale_group(collation_groups, base);
    if (!names && !absent(base)) {
      names = locale_group(collation_groups,
                           zxv_locale(DATA_PART, zx_list(base, PART_LANGUAGE)));
    }
    return zxv_split(zx(names && !named(language, "und") ? names : "emoji eor"),
                     zx(" "));
  }
  Value region = locale_region(tag), override = subdivision(tag, "rg");
  if (method == INFO_WEEK) {
    int first, minimal;
    Value weekend;
    region_week(absent(override) ? region : override, &first, &minimal, &weekend);
    int day = word_index(locale_keyword(tag, "fw"), "mon tue wed thu fri sat sun");
    return zx_props("firstDay", day < 0 ? first : day + 1, "weekend", weekend);
  }
  const LocaleGroup *groups = method == INFO_HOUR ? hour_groups : calendar_groups;
  const char *names = locale_group(groups, override);
  if (!names && method == INFO_HOUR) {
    names = locale_group(groups, zx_join(language, "-", region));
  }
  if (!names) {
    names = locale_group(groups, region);
  }
  return zxv_split(zx(names ? names : locale_group(groups, zx("001"))), zx(" "));
}
