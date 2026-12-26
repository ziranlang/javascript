/* Luxon presets are Intl.DateTimeFormat option records. Build fresh records
 * for each preset, preserving insertion order for callers that enumerate. */
enum {
  F_DATE = 1,
  F_MED = 2,
  F_FULL = 4,
  F_WEEKDAY = 8,
  F_TIME = 16,
  F_SECONDS = 32,
  F_24 = 64,
  F_SHORT_ZONE = 128,
  F_LONG_ZONE = 256
};

static const struct {
  const char *name;
  int flags;
  const char *macro;
} presets[] = {
    {"DATE_SHORT", F_DATE, "D"},
    {"DATE_MED", F_DATE | F_MED, "DD"},
    {"DATE_MED_WITH_WEEKDAY", F_DATE | F_MED | F_WEEKDAY, ""},
    {"DATE_FULL", F_DATE | F_FULL, "DDD"},
    {"DATE_HUGE", F_DATE | F_FULL | F_WEEKDAY, "DDDD"},
    {"TIME_SIMPLE", F_TIME, "t"},
    {"TIME_WITH_SECONDS", F_TIME | F_SECONDS, "tt"},
    {"TIME_WITH_SHORT_OFFSET", F_TIME | F_SECONDS | F_SHORT_ZONE, "ttt"},
    {"TIME_WITH_LONG_OFFSET", F_TIME | F_SECONDS | F_LONG_ZONE, "tttt"},
    {"TIME_24_SIMPLE", F_TIME | F_24, "T"},
    {"TIME_24_WITH_SECONDS", F_TIME | F_24 | F_SECONDS, "TT"},
    {"TIME_24_WITH_SHORT_OFFSET", F_TIME | F_24 | F_SECONDS | F_SHORT_ZONE, "TTT"},
    {"TIME_24_WITH_LONG_OFFSET", F_TIME | F_24 | F_SECONDS | F_LONG_ZONE, "TTTT"},
    {"DATETIME_SHORT", F_DATE | F_TIME, "f"},
    {"DATETIME_SHORT_WITH_SECONDS", F_DATE | F_TIME | F_SECONDS, "F"},
    {"DATETIME_MED", F_DATE | F_MED | F_TIME, "ff"},
    {"DATETIME_MED_WITH_SECONDS", F_DATE | F_MED | F_TIME | F_SECONDS, "FF"},
    {"DATETIME_MED_WITH_WEEKDAY", F_DATE | F_MED | F_TIME | F_WEEKDAY, ""},
    {"DATETIME_FULL", F_DATE | F_FULL | F_TIME | F_SHORT_ZONE, "fff"},
    {"DATETIME_FULL_WITH_SECONDS", F_DATE | F_FULL | F_TIME | F_SHORT_ZONE | F_SECONDS,
     "FFF"},
    {"DATETIME_HUGE", F_DATE | F_FULL | F_TIME | F_WEEKDAY | F_LONG_ZONE, "ffff"},
    {"DATETIME_HUGE_WITH_SECONDS",
     F_DATE | F_FULL | F_TIME | F_WEEKDAY | F_LONG_ZONE | F_SECONDS, "FFFF"}};

#define PRESET_COUNT (sizeof(presets) / sizeof(presets[0]))

static Value preset(int flags) {
  Value out = zx_object();
  if (flags & F_DATE) {
    zx_set(out, "year", "numeric");
    zx_set(out, "month", flags & F_MED ? "short" : flags & F_FULL ? "long" : "numeric");
    zx_set(out, "day", "numeric");
    if (flags & F_WEEKDAY) {
      zx_set(out, "weekday", flags & F_MED ? "short" : "long");
    }
  }
  if (flags & F_TIME) {
    zx_set(out, "hour", "numeric");
    zx_set(out, "minute", "numeric");
    if (flags & F_SECONDS) {
      zx_set(out, "second", "numeric");
    }
    if (flags & F_24) {
      zx_set(out, "hourCycle", "h23");
    }
    if (flags & (F_SHORT_ZONE | F_LONG_ZONE)) {
      zx_set(out, "timeZoneName", flags & F_LONG_ZONE ? "long" : "short");
    }
  }
  return out;
}

static Value lux_intl;

static void install_formats(Value api) {
  zx_call(zx_import("./intl.c", "installIntl"));
  lux_intl = zx_call(zx_import("./intl.c", "getIntl"));
  for (int i = 0; i < PRESET_COUNT; i++) {
    zx_set(api, presets[i].name, preset(presets[i].flags));
  }
}

static Value option(Value opts, const char *key, Value otherwise) {
  if (zxv_value_type(opts) != ZXV_OBJECT) {
    return otherwise;
  }
  Value v = zx_get(opts, key);
  return missing(v) ? otherwise : v;
}

static Value dt_formatter(Value locale, Value opts, int utc) {
  if (missing(opts)) {
    opts = preset(F_DATE);
  }
  Value result = zx_object();
  zxv_set_prototype(result, opts);
  if (utc) {
    zx_set(result, "timeZone", "UTC");
  }
  return zx_method(lux_intl, "DateTimeFormat", locale, result);
}
