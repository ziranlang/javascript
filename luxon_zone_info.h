static Value lz_option(Value opts, const char *key, const char *setting) {
  Value v = zx_truth(opts) ? zx_get(opts, key) : zx_undefined();
  return zx_truth(v) ? v : zx_get(lux_settings, setting);
}

static Value lz_locale(Value opts) {
  Value loc = lz_option(opts, "locale", "defaultLocale");
  return zx_truth(loc) ? loc : zx("en-US");
}

static int lz_region(Value region, const char *group) {
  return zx_truth(zx_method(zx(group), "includes", zx_join(" ", region, " ")));
}

/* CLDR territory overrides for the ISO weekday numbering used by Luxon. */
static Value lz_week(Value key, Value opts) {
  Value settings = zx_get(lux_settings, "defaultWeekSettings");
  int first = 1, minimal = 1;
  Value weekend = zx_list(6, 7);
  if (zx_truth(settings)) {
    first = zx_number(zx_get(settings, "firstDay"));
    minimal = zx_number(zx_get(settings, "minimalDays"));
    weekend = zx_method(zx_get(settings, "weekend"), "slice");
  } else {
    Value tag = zxv_locale(LZ_LIKELY, zx_list(lz_locale(opts), 1));
    Value r = zxv_locale(LZ_PART, zx_list(tag, 3));
    if (lz_region(r,
                  " AG AS BD BR BS BT BW BZ CA CO DM DO ET GT GU HK HN ID IL IN IS JM "
                  "JP KE KH KR LA MH MM MO MT MX MZ NI NP PA PE PH PK PR PT PY SA "
                  "SG SV TH TT TW UM US VE VI WS YE ZA ZW ")) {
      first = 7;
    }
    if (lz_region(r, " AF BH DJ DZ EG IQ IR JO KW LY OM QA SD SY ")) {
      first = 6;
    }
    if (zx_equal(r, "MV")) {
      first = 5;
    }
    if (lz_region(r,
                  " AD AT AX BE BG CH CZ DE DK EE ES FI FJ FO FR GB GF GG GI GP GR HU "
                  "IE IM IS IT JE LI LT LU MC MQ NL NO PL PT RE RU SE SJ SK SM VA ")) {
      minimal = 4;
    }
    if (lz_region(r, " BH DZ EG IL IQ JO KW LY OM QA SA SD SY YE ")) {
      weekend = zx_list(5, 6);
    }
    if (zx_equal(r, "AF")) {
      weekend = zx_list(4, 5);
    }
    if (zx_equal(r, "IR")) {
      weekend = zx_list(5);
    }
    if (zx_equal(r, "IN") || zx_equal(r, "UG")) {
      weekend = zx_list(7);
    }
  }
  if (zx_equal(key, "getWeekendWeekdays")) {
    return weekend;
  }
  return zx(zx_equal(key, "getStartOfWeek") ? first : minimal);
}

static Value lz_names(Value key, Value width, Value opts) {
  int month = zx_equal(key, "months") || zx_equal(key, "monthsFormat"),
      era = zx_equal(key, "eras"), ampm = zx_equal(key, "meridiems");
  if (ampm) {
    opts = width;
  }
  Value loc = lz_locale(opts);
  Value digits = lz_option(opts, "numberingSystem", "defaultNumberingSystem");
  Value cal = zx_truth(opts) ? zx_get(opts, "outputCalendar") : zx_undefined();
  if (zx_truth(digits) || zx_truth(cal)) {
    loc = zx_join(loc, "-u");
    if (zx_truth(cal)) {
      loc = zx_join(loc, "-ca-", cal);
    }
    if (zx_truth(digits)) {
      loc = zx_join(loc, "-nu-", digits);
    }
  }
  int size = zx_equal(width, "narrow")                             ? 5
             : zx_equal(width, "short") || (era && missing(width)) ? 3
             : zx_equal(width, "numeric")                          ? 1
             : zx_equal(width, "2-digit")                          ? 2
                                                                   : 4;
  Value symbol = zx(ampm    ? "a"
                    : era   ? "G"
                    : month ? (zx_equal(key, "months") ? "L" : "M")
                            : (zx_equal(key, "weekdays") ? "c" : "E"));
  Value pattern = zx_method(symbol, "repeat", ampm ? 1 : size), out = zx_array();
  for (int i = 0; i < (month ? 12 : era || ampm ? 2 : 7); i++) {
    double day = month ? ziran_days_from_civil(2009, i + 1, 1)
                 : era ? ziran_days_from_civil(i ? 2017 : -40, 1, 1)
                       : ziran_days_from_civil(2016, 11, 14) + i;
    zx_set(out, i,
           lz_localized(loc, pattern, zx("UTC"),
                        day * 86400000.0 + (ampm ? i * 43200000.0 : 0)));
  }
  return out;
}

static Value lz_static(Value key, Value args) {
  Value arg = zx_get(args, 0);
  if (zx_equal(key, "now")) {
    return zx(zxv_now());
  }
  if (zx_equal(key, "create")) {
    return lz_iana(arg);
  }
  if (zx_equal(key, "instance")) {
    return zx_equal(arg, 0) ? lz_utc : lz_make(LZ_FIXED, arg);
  }
  if (zx_equal(key, "parseSpecifier")) {
    return lz_parse(arg);
  }
  if (zx_equal(key, "resetCache") || zx_equal(key, "resetCaches")) {
    lz_cache = zxv_new_map(zx_array());
    return zx_undefined();
  }
  if (zx_equal(key, "isValidSpecifier") || zx_equal(key, "isValidZone") ||
      zx_equal(key, "isValidIANAZone")) {
    return zx_bool(lz_valid(arg));
  }
  if (zx_equal(key, "features")) {
    return zx_props("relative", zx_bool(1), "localeWeek", zx_bool(1));
  }
  if (zx_equal(key, "normalizeZone") || zx_equal(key, "hasDST")) {
    Value z = lz_normalize(arg, zx_get(lux_settings, "defaultZone"));
    if (zx_equal(key, "normalizeZone")) {
      return z;
    }
    if (zx_truth(zx_get(z, "isUniversal"))) {
      return zx_bool(0);
    }
    if (!zx_truth(zx_get(z, "isValid"))) {
      return zx_bool(1);
    }
    Value now = date_of(zx_call(zx_get(lux_settings, "now")));
    int year = part(now, YEAR, 1), day = part(now, DAY, 1);
    double june = ziran_days_from_civil(year, 6, day > 30 ? 30 : day) * 86400000.0;
    double dec = ziran_days_from_civil(year, 12, day) * 86400000.0;
    return zx_bool(
        !zx_equal(zx_method(z, "offset", june), zx_method(z, "offset", dec)));
  }
  if (zx_truth(zx_method(key, "startsWith", "get"))) {
    return lz_week(key, arg);
  }
  return lz_names(key, arg, zx_get(args, 1));
}

static void lz_add(Value obj, const char *name) {
  zx_set(obj, name, zxv_bind_method(lz_static, zx(name)));
}

static int lz_day(Value v) {
  double n = zx_number(v);
  return zxv_value_type(v) == ZXV_NUMBER && n >= 1 && n <= 7 && floor(n) == n;
}

static Value lz_setting(Value key, Value args) {
  if (zx_length(args) == 0) {
    Value stored = zx_get(lz_defaults, key);
    return zx_equal(key, "defaultZone") ? lz_normalize(stored, lz_system) : stored;
  }
  Value v = zx_get(args, 0);
  if (zx_equal(key, "twoDigitCutoffYear")) {
    v = zx(fmod(zx_number(v), 100));
  }
  if (zx_equal(key, "defaultWeekSettings")) {
    if (missing(v) || zx_equal(v, zx_null())) {
      v = zx_null();
    } else {
      if (zxv_value_type(v) != ZXV_OBJECT) {
        zxv_throw(zxv_error(zx("Week settings must be an object")));
      }
      Value days = zx_get(v, "weekend"), first = zx_get(v, "firstDay"),
            min = zx_get(v, "minimalDays");
      int valid = lz_day(first) && lz_day(min) && zxv_is_array(days);
      for (int i = 0; valid && i < zx_length(days); i++) {
        valid = lz_day(zx_get(days, i));
      }
      if (!valid) {
        zxv_throw(zxv_error(zx("Invalid week settings")));
      }
      v = zx_props("firstDay", first, "minimalDays", min, "weekend", days);
    }
  }
  zx_set(lz_defaults, key, v);
  return zx_undefined();
}

static void lz_info_init(Value exports) {
  Value info = zx_object();
  static const char *const methods[] = {"hasDST",
                                        "isValidIANAZone",
                                        "normalizeZone",
                                        "getStartOfWeek",
                                        "getMinimumDaysInFirstWeek",
                                        "getWeekendWeekdays",
                                        "months",
                                        "monthsFormat",
                                        "weekdays",
                                        "weekdaysFormat",
                                        "meridiems",
                                        "eras",
                                        "features"};
  for (int i = 0; i < 13; i++) {
    lz_add(info, methods[i]);
  }
  lux_settings = zx_object();
  lz_defaults = zx_props("defaultZone", lz_system, "twoDigitCutoffYear", 60,
                         "defaultWeekSettings", zx_null());
  static const char *const props[] = {"defaultZone", "twoDigitCutoffYear",
                                      "defaultWeekSettings"};
  for (int i = 0; i < 3; i++) {
    Value fn = zxv_bind_method(lz_setting, zx(props[i]));
    zxv_define_property(lux_settings, zx(props[i]),
                        zx_props("get", fn, "set", fn, "configurable", 1));
  }
  zx_set(lux_settings, "defaultLocale", zx_null());
  zx_set(lux_settings, "defaultNumberingSystem", zx_null());
  zx_set(lux_settings, "defaultOutputCalendar", zx_null());
  zx_set(lux_settings, "throwOnInvalid", zx_undefined());
  lz_add(lux_settings, "now");
  lz_add(lux_settings, "resetCaches");
  zx_set(exports, "Info", info);
  zx_set(exports, "Settings", lux_settings);
}
