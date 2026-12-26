/* date-fns 4.1.0 (MIT) token semantics. Keep parsing in this adapter and
 * delegate calendar normalization and DST resolution to the Date module. */
static Value fp_registry, fp_regexp;

static Value fp_re(Value text, Value pattern) {
  return zx_method(zx_call(fp_regexp, zx_list(pattern)), "exec", text);
}

static Value parseJSON(Value text) {
  Value m = fp_re(text, zx("([0-9]{4})-([0-9]{2})-([0-9]{2})[T "
                           "]([0-9]{2}):([0-9]{2}):([0-9]{2})(?:\\.([0-9]{0,7}))?(?:Z|("
                           ".)([0-9]{2}):?([0-9]{2})?)?"));
  if (!zx_truth(m)) {
    return date_of(zx(NAN));
  }
  int sign = zx_equal(zx_get(m, 8), "-") ? -1 : 1;
  double y = zx_number(zx_get(m, 1)), h = zx_number(zx_get(m, 4)),
         min = zx_number(zx_get(m, 5));
  if (y < 100) {
    y += 1900;
  }
  if (zx_truth(zx_get(m, 9))) {
    h -= sign * zx_number(zx_get(m, 9));
  }
  if (zx_truth(zx_get(m, 10))) {
    min -= sign * zx_number(zx_get(m, 10));
  }
  Value frac = zx_get(m, 7), date = date_of(zx(0));
  double ms =
      zx_truth(frac) ? zx_number(zx_method(zx_join(frac, "00"), "slice", 0, 3)) : 0;
  zx_method(date, "setUTCFullYear", y, zx_number(zx_get(m, 2)) - 1,
            zx_number(zx_get(m, 3)));
  zx_method(date, "setUTCHours", h, min, zx_number(zx_get(m, 6)), ms);
  return date;
}

static int fp_has(const char *set, int c) {
  for (int i = 0; set[i]; i++) {
    if (set[i] == c) {
      return 1;
    }
  }
  return 0;
}

static Value fp_result(Value text, int n, Value v) {
  return zx_props("value", v, "rest", zx_method(text, "slice", n));
}

static Value fp_name(Value text, int month, int width, int iso) {
  Value lower = zx_method(text, "toLowerCase");
  int max = width == 5 ? 1 : width == 3 ? 3 : !month && width == 6 ? 2 : 10;
  for (int size = max; size > 0; size--) {
    if (size > 3 && size != 10) {
      continue;
    }
    if (month && size == 2) {
      continue;
    }
    for (int i = 0; i < (month ? 12 : 7); i++) {
      Value name = zx(month ? english_months[i] : english_days[i]);
      name = zx_method(zx_method(name, "slice", 0, size), "toLowerCase");
      if (zx_truth(zx_method(lower, "startsWith", name))) {
        return fp_result(text, zx_length(name), zx(iso && !i ? 7 : i));
      }
    }
  }
  return zx_null();
}

static Value fp_zone(Value text, int n) {
  if (zx_char_code(text, 0) == 'Z') {
    return fp_result(text, 1, zx(0));
  }
  Value pattern = zx(n == 1   ? "^([+-])([0-9]{2})([0-9]{2})?"
                     : n == 2 ? "^([+-])([0-9]{2})([0-9]{2})"
                     : n == 4 ? "^([+-])([0-9]{2})([0-9]{2})([0-9]{2})?"
                     : n == 5 ? "^([+-])([0-9]{2}):([0-9]{2})(?::([0-9]{2}))?"
                              : "^([+-])([0-9]{2}):([0-9]{2})");
  Value m = fp_re(text, pattern);
  if (!zx_truth(m)) {
    return zx_null();
  }
  double ms = zx_number(zx_get(m, 2)) * 3600000;
  if (zx_truth(zx_get(m, 3))) {
    ms += zx_number(zx_get(m, 3)) * 60000;
  }
  if (zx_truth(zx_get(m, 4))) {
    ms += zx_number(zx_get(m, 4)) * 1000;
  }
  return fp_result(text, zx_length(zx_get(m, 0)),
                   zx(zx_equal(zx_get(m, 1), "-") ? -ms : ms));
}

static Value fp_read(Value key, Value args) {
  Value text = zx_get(args, 0), tok = zx_get(args, 1), opts = zx_get(args, 3);
  int c = zx_char_code(key, 0), n = zx_length(tok),
      ord = n == 2 && zx_char_code(tok, 1) == 'o';
  if (c == 'X' || c == 'x') {
    return fp_zone(text, n);
  }
  if (fp_has("ML", c) && n >= 3) {
    return fp_name(text, 1, n, 0);
  }
  if (c == 'E' || (fp_has("eci", c) && n >= 3)) {
    return fp_name(text, 0, c == 'E' && n <= 3 ? 3 : n, c == 'i');
  }
  if (fp_has("abBG", c)) {
    Value lower = zx_method(text, "toLowerCase");
    Value m = fp_re(
        lower, zx(c == 'G' ? "^(before christ|before common era|anno domini|common "
                             "era|b\\.?\\s?c\\.?e?\\.?|a\\.?\\s?d\\.?|c\\.?e\\.?|a|b)"
                           : "^(midnight|noon|a\\.?\\s?m\\.?|p\\.?\\s?m\\.?|(?:in the "
                             "|at )?(morning|afternoon|evening|night)|a|p|mi|n)"));
    if (!zx_truth(m)) {
      return zx_null();
    }
    Value word = zx_get(m, 0);
    int ch = zx_char_code(word, 0);
    if (c == 'G') {
      return fp_result(text, zx_length(word), zx(ch == 'b' ? 0 : 1));
    }
    Value period = zx_truth(zx_get(m, 2)) ? zx_get(m, 2)
                                          : zx(ch == 'a'   ? "am"
                                               : ch == 'p' ? "pm"
                                               : ch == 'm' ? "midnight"
                                                           : "noon");
    return fp_result(text, zx_length(word), period);
  }
  if (fp_has("Qq", c) && n >= 3) {
    Value m = fp_re(zx_method(text, "toLowerCase"),
                    zx(n == 5   ? "^([1-4])"
                       : n == 3 ? "^q?([1-4])"
                                : "^q?([1-4])(?:(?:st|nd|rd|th) quarter)?"));
    return zx_truth(m)
               ? fp_result(text, zx_length(zx_get(m, 0)), zx(zx_number(zx_get(m, 1))))
               : zx_null();
  }
  int len = zx_length(text), i = 0, limit = n, maximum = 0;
  if (ord || c == 't' || c == 'T') {
    limit = len;
  } else if (n == 1 || (c == 'D' && n == 2)) {
    if (fp_has("yYRu", c)) {
      limit = 4;
    }
    if (fp_has("MLh", c)) {
      maximum = 12;
    }
    if (c == 'd') {
      maximum = 31;
    }
    if (c == 'D') {
      maximum = 366;
    }
    if (c == 'w' || c == 'I') {
      maximum = 53;
    }
    if (c == 'H') {
      maximum = 23;
    }
    if (c == 'k') {
      maximum = 24;
    }
    if (c == 'K') {
      maximum = 11;
    }
    if (c == 'm' || c == 's') {
      maximum = 59;
    }
    if (maximum) {
      limit = c == 'D' ? 3 : 2;
    }
  }
  if (fp_has("RutT", c) && zx_char_code(text, 0) == '-') {
    i++;
  }
  int start = i;
  double num = 0;
  while (i < len && i - start < limit) {
    int digit = zx_char_code(text, i) - '0';
    if (digit < 0 || digit > 9 || (maximum && num * 10 + digit > maximum)) {
      break;
    }
    num = num * 10 + digit;
    i++;
  }
  if (i == start) {
    return zx_null();
  }
  if (start) {
    num = -num;
  }
  if (ord) {
    Value suffix = zx_method(zx_method(text, "slice", i, i + 2), "toLowerCase");
    if (zx_equal(suffix, "st") || zx_equal(suffix, "nd") || zx_equal(suffix, "rd") ||
        zx_equal(suffix, "th")) {
      i += 2;
    }
  }
  if (c == 'y' || c == 'Y') {
    return fp_result(text, i,
                     zx_props("year", num, "isTwoDigitYear", zx_bool(n == 2 && !ord)));
  }
  if (c == 'M' || c == 'L') {
    num--;
  }
  if (c == 'S') {
    num = trunc(num * pow(10, 3 - n));
  }
  if (c == 'e' || c == 'c') {
    num = fmod(num + option_number(opts, "weekStartsOn", 0) + 6, 7) +
          floor((num - 1) / 7) * 7;
  }
  return fp_result(text, i, zx(num));
}

static double fp_start(double day, int first) {
  return day - (ziran_days_weekday(day) + 7 - first) % 7;
}

static double fp_week(double year, int first, int contains) {
  return fp_start(ziran_days_from_civil(year, 1, contains), first);
}

static double fp_year(double year, double current) {
  double absYear = current > 0 ? current : 1 - current, end = absYear + 50;
  double result = absYear <= 50 ? (year ? year : 100)
                                : year + floor(end / 100) * 100 -
                                      (year >= fmod(end, 100) ? 100 : 0);
  return current > 0 ? result : 1 - result;
}

static void fp_civil(Value date, double day) {
  double year;
  int month, d;
  ziran_civil_from_days(day, &year, &month, &d);
  zx_method(date, "setFullYear", year, month - 1, d);
}

static int fp_valid(int c, double v, Value date) {
  if (c == 'M' || c == 'L') {
    return v >= 0 && v <= 11;
  }
  if (c == 'Q' || c == 'q') {
    return v >= 1 && v <= 4;
  }
  if (c == 'I' || c == 'w') {
    return v >= 1 && v <= 53;
  }
  if (c == 'd') {
    return v >= 1 && v <= month_length(date);
  }
  if (c == 'D') {
    return v >= 1 && v <= 365 + ziran_is_leap_year(part(date, YEAR, 0));
  }
  if (c == 'i') {
    return v >= 1 && v <= 7;
  }
  if (fp_has("ecE", c)) {
    return v >= 0 && v <= 6;
  }
  if (c == 'h') {
    return v >= 1 && v <= 12;
  }
  if (c == 'k') {
    return v >= 1 && v <= 24;
  }
  if (c == 'K') {
    return v >= 0 && v <= 11;
  }
  if (c == 'H') {
    return v >= 0 && v <= 23;
  }
  if (c == 'm' || c == 's') {
    return v >= 0 && v <= 59;
  }
  return 1;
}

static Value fp_apply(Value date, Value fields, int first, int contains) {
  Value keys = zxv_keys(fp_registry);
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i), value = zx_get(fields, key);
    if (missing_field(value)) {
      continue;
    }
    int c = zx_char_code(key, 0);
    double v = fp_has("abByY", c) ? 0 : zx_number(value);
    if (!fp_valid(c, v, date)) {
      return date_of(zx(NAN));
    }
    if (c == 't' || c == 'T') {
      return date_of(zx(v * (c == 't' ? 1000 : 1)));
    }
    if (c == 'X' || c == 'x') {
      double wall = civil_day(date) * 86400000.0 + part(date, HOUR, 0) * 3600000 +
                    part(date, MINUTE, 0) * 60000 + part(date, SECOND, 0) * 1000 +
                    part(date, MS, 0);
      return date_of(zx(wall - v));
    }
    if (c == 'G') {
      zx_method(date, "setFullYear", v, 0, 1);
    }
    if (fp_has("yYRu", c)) {
      if (c == 'R') {
        first = 1;
        contains = 4;
      }
      if (c == 'y' || c == 'Y') {
        v = zx_number(zx_get(value, "year"));
        double current = part(date, YEAR, 0);
        if (c == 'Y') {
          current += civil_day(date) < fp_week(current, first, contains)        ? -1
                     : civil_day(date) >= fp_week(current + 1, first, contains) ? 1
                                                                                : 0;
        }
        if (zx_truth(zx_get(value, "isTwoDigitYear"))) {
          v = fp_year(v, current);
        } else if (v == 0) {
          return date_of(zx(NAN));
        } else if (zx_equal(zx_get(fields, "G"), 0)) {
          v = 1 - v;
        }
      }
      if (fabs(v) > 275761) {
        return date_of(zx(NAN));
      }
      if (c == 'R' || c == 'Y') {
        fp_civil(date, fp_week(v, first, contains));
      } else {
        zx_method(date, "setFullYear", v, 0, 1);
      }
    }
    if (c == 'Q' || c == 'q') {
      zx_method(date, "setMonth", (v - 1) * 3, 1);
    }
    if (c == 'M' || c == 'L') {
      zx_method(date, "setMonth", v, 1);
    }
    if (c == 'w' || c == 'I') {
      if (c == 'I') {
        first = 1;
        contains = 4;
      }
      double year = part(date, YEAR, 0), day = civil_day(date);
      year += day < fp_week(year, first, contains)        ? -1
              : day >= fp_week(year + 1, first, contains) ? 1
                                                          : 0;
      fp_civil(date, fp_week(year, first, contains) + 7 * (v - 1));
    }
    if (c == 'd') {
      zx_method(date, "setDate", v);
    }
    if (c == 'D') {
      zx_method(date, "setMonth", 0, v);
    }
    if (fp_has("Eeci", c)) {
      if (!missing_field(zx_get(fields, "d"))) {
        continue;
      }
      int start = c == 'i' ? 1 : first;
      fp_civil(date, fp_start(civil_day(date), start) + fmod(v + 7 - start, 7));
    }
    if (fp_has("GyYRuQqMLwIdDEeci", c)) {
      zx_method(date, "setHours", 0, 0, 0, 0);
    }
    if (fp_has("abB", c)) {
      int hour = zx_equal(value, "morning")   ? 4
                 : zx_equal(value, "evening") ? 17
                 : zx_equal(value, "pm") || zx_equal(value, "noon") ||
                         zx_equal(value, "afternoon")
                     ? 12
                     : 0;
      zx_method(date, "setHours", hour, 0, 0, 0);
    }
    if (fp_has("hHKk", c)) {
      if (c == 'h' || c == 'K') {
        v = fmod(v, 12) + (part(date, HOUR, 0) >= 12 ? 12 : 0);
      }
      zx_method(date, "setHours", fmod(v, 24), 0, 0, 0);
    }
    if (c == 'm') {
      zx_method(date, "setMinutes", v, 0, 0);
    }
    if (c == 's') {
      zx_method(date, "setSeconds", v, 0);
    }
    if (c == 'S') {
      zx_method(date, "setMilliseconds", v);
    }
    if (!isfinite(millis(date))) {
      return date;
    }
  }
  return date;
}

static Value fp_expand(Value fmt) {
  Value out = zx("");
  int quoted = 0;
  static const char *const dates[] = {"MM/dd/yyyy", "MMM d, y", "MMMM do, y",
                                      "EEEE, MMMM do, y"};
  static const char *const times[] = {"h:mm a", "h:mm:ss a", "h:mm:ss a z",
                                      "h:mm:ss a zzzz"};
  for (int i = 0; i < zx_length(fmt);) {
    int c = zx_char_code(fmt, i), start = i++;
    if (c == '\'') {
      quoted = !quoted;
    }
    if (!quoted && (c == 'P' || c == 'p')) {
      while (i < zx_length(fmt) && zx_char_code(fmt, i) == c) {
        i++;
      }
      int n = i - start > 4 ? 3 : i - start - 1;
      out = zx_join(out, c == 'P' ? dates[n] : times[n]);
      if (c == 'P' && i < zx_length(fmt) && zx_char_code(fmt, i) == 'p') {
        out = zx_join(out, n < 2 ? ", " : " 'at' ");
      }
    } else {
      out = zx_join(out, zx_method(fmt, "slice", start, i));
    }
  }
  return out;
}

static void fp_check(Value tok, Value parser, Value used, Value opts, Value fmt,
                     Value rest) {
  int c = zx_char_code(tok, 0);
  if (((zx_equal(tok, "YY") || zx_equal(tok, "YYYY")) &&
       !option_number(opts, "useAdditionalWeekYearTokens", 0)) ||
      ((zx_equal(tok, "D") || zx_equal(tok, "DD")) &&
       !option_number(opts, "useAdditionalDayOfYearTokens", 0))) {
    zxv_throw(zxv_range_error(zx_join(
        "Use `", zx_method(tok, "toLowerCase"), "` instead of `", tok, "` (in `", fmt,
        "`) for formatting ", c == 'D' ? "days of the month" : "years",
        " to the input `", rest,
        "`; see: "
        "https://github.com/date-fns/date-fns/blob/master/docs/unicodeTokens.md")));
  }
  Value conflicts = zx_get(parser, "incompatibleTokens");
  for (int j = 0; j < zx_length(used); j++) {
    Value old = zx_get(used, j);
    if (zx_equal(conflicts, "*")) {
      zxv_throw(zxv_range_error(zx_join("The format string mustn't contain `", tok,
                                        "` and any other token at the same time")));
    }
    if (c == zx_char_code(old, 0) ||
        zx_truth(zx_method(conflicts, "includes", zx_method(old, "slice", 0, 1)))) {
      zxv_throw(zxv_range_error(zx_join("The format string mustn't contain `", old,
                                        "` and `", tok, "` at the same time")));
    }
  }
  zx_set(used, zx_length(used), tok);
}

static Value parse(Value text, Value formatString, Value reference, Value opts) {
  Value date = date_of(reference);
  if (!zx_length(formatString)) {
    return zx_length(text) ? date_of(zx(NAN)) : date;
  }
  int first = option_number(opts, "weekStartsOn",
                            option_number(fns_defaults, "weekStartsOn", 0));
  int contains = option_number(opts, "firstWeekContainsDate",
                               option_number(fns_defaults, "firstWeekContainsDate", 1));
  Value config = zx_props("weekStartsOn", first, "firstWeekContainsDate", contains);
  Value fmt = fp_expand(formatString), fields = zx_object(), used = zx_array();
  int quoted = 0, len = zx_length(fmt);
  for (int i = 0; i < len;) {
    int start = i++, c = zx_char_code(fmt, start);
    if (c == '\'') {
      if (i < len && zx_char_code(fmt, i) == '\'') {
        i++;
      } else {
        quoted = !quoted;
        continue;
      }
    }
    if (quoted || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
      if (!zx_length(text) || zx_char_code(text, 0) != c) {
        return date_of(zx(NAN));
      }
      text = zx_method(text, "slice", 1);
      continue;
    }
    Value key = zx_method(fmt, "slice", start, i), parser = zx_get(fp_registry, key);
    if (missing_field(parser)) {
      zxv_throw(zxv_range_error(zx_join(
          "Format string contains an unescaped latin alphabet character `", key, "`")));
    }
    if (i < len && zx_char_code(fmt, i) == 'o' && fp_has("yYQqMLwIdDecihHKkms", c)) {
      i++;
    } else {
      while (i < len && zx_char_code(fmt, i) == c) {
        i++;
      }
    }
    Value tok = zx_method(fmt, "slice", start, i);
    fp_check(tok, parser, used, opts, formatString, text);
    Value result = zx_method(parser, "parse", text, tok, zx_undefined(), config);
    if (!zx_truth(result)) {
      return date_of(zx(NAN));
    }
    text = zx_get(result, "rest");
    zx_set(fields, key, zx_get(result, "value"));
  }
  if (zx_length(zx_method(text, "trim")) || !isfinite(millis(date))) {
    return date_of(zx(NAN));
  }
  return fp_apply(date, fields, first, contains);
}

static Value isMatch(Value text, Value pattern, Value opts) {
  return zx_bool(isfinite(millis(parse(text, pattern, zx(zxv_now()), opts))));
}

/* Parser methods and the ValueSetter returned by run share the same
 * validation and assignment logic as the full pattern parser. */
static Value fp_action(Value ctx, Value args) {
  Value key = zx_get(ctx, 0), date = zx_get(args, 0), flags = zx_get(args, 1);
  int set = zx_number(zx_get(ctx, 1)), bound = zx_length(ctx) > 2,
      c = zx_char_code(key, 0);
  Value v = bound ? zx_get(ctx, 2) : zx_get(args, set ? 2 : 1);
  if (!set) {
    if (c == 'y' || c == 'Y') {
      return zx_bool(zx_truth(zx_get(v, "isTwoDigitYear")) ||
                     zx_number(zx_get(v, "year")) > 0);
    }
    return zx_bool(fp_valid(c, zx_number(v), date));
  }
  Value opts = zx_get(args, bound ? 2 : 3), fields = zx_object();
  if (c == 'G') {
    zx_set(flags, "era", v);
  }
  if ((c == 'x' || c == 'X') && zx_truth(zx_get(flags, "timestampIsSet"))) {
    return date;
  }
  if ((c == 'y' || c == 'Y') && zx_equal(zx_get(flags, "era"), 0)) {
    zx_set(fields, "G", 0);
  }
  zx_set(fields, key, v);
  Value out = fp_apply(date, fields, option_number(opts, "weekStartsOn", 0),
                       option_number(opts, "firstWeekContainsDate", 1));
  return c == 't' || c == 'T' ? zx_list(out, zx_props("timestampIsSet", zx_bool(1)))
                              : out;
}

static void fp_methods(Value obj, Value key, Value value, int bound) {
  for (int i = 0; i < 2; i++) {
    Value ctx = bound ? zx_list(key, i, value) : zx_list(key, i);
    zxv_define_property(obj, zx(i ? "set" : "validate"),
                        zx_props("value", zxv_bind_method(fp_action, ctx),
                                 "configurable", 1, "writable", 1));
  }
}

static Value fp_run(Value key, Value args) {
  Value result = fp_read(key, args);
  if (!zx_truth(result)) {
    return zx_null();
  }
  Value value = zx_get(result, "value"), parser = zx_get(fp_registry, key);
  Value setter =
      zx_props("value", value, "priority", zx_get(parser, "priority"), "subPriority",
               zx_equal(key, "d") ? 1 : 0, "validateValue", zx_get(parser, "validate"),
               "setValue", zx_get(parser, "set"));
  fp_methods(setter, key, value, 1);
  return zx_props("setter", setter, "rest", zx_get(result, "rest"));
}

static void fp_register(const char *key, int priority, const char *incompatible) {
  Value k = zx(key), s = zx(incompatible);
  Value record = zx_props("priority", priority, "incompatibleTokens",
                          zx_equal(s, "*") ? s : zx_method(s, "split", ""));
  if (zx_equal(k, "d")) {
    zx_set(record, "subPriority", 1);
  }
  zxv_define_property(
      record, zx("parse"),
      zx_props("value", zxv_bind_method(fp_read, k), "writable", 1, "configurable", 1));
  if (zx_equal(k, "D")) {
    zx_set(record, "subpriority", 1);
  }
  zxv_define_property(
      record, zx("run"),
      zx_props("value", zxv_bind_method(fp_run, k), "writable", 1, "configurable", 1));
  fp_methods(record, k, zx_undefined(), 0);
  zx_set(fp_registry, k, record);
}

static void init_fns_parsers(void) {
  fp_registry = zx_object();
  zx_call(zx_import("./regexp.c", "installRegExp"));
  zx_call(zx_import("./regexp.c", "installGroups"));
  zx_call(zx_import("./regexp.c", "installExec"));
  zx_call(zx_import("./regexp.c", "installTranslator"));
  fp_regexp = zx_import("./regexp.c", "newRegExp");
  /* Registry order is also setter order. Timestamps exclude every other token. */
  fp_register("G", 140, "RutT");
  fp_register("y", 130, "YRuwIiectT");
  fp_register("Y", 130, "yRuQqMLIdDitT");
  fp_register("R", 130, "GyYuQqMLwdDectT");
  fp_register("u", 130, "GyYRwIiectT");
  fp_register("Q", 120, "YRqMLwIdDiectT");
  fp_register("q", 120, "YRQMLwIdDiectT");
  fp_register("M", 110, "YRqQLwIDiectT");
  fp_register("L", 110, "YRqQMwIDiectT");
  fp_register("w", 100, "yRuqQMLIdDitT");
  fp_register("I", 100, "yYuqQMLwdDectT");
  fp_register("d", 90, "YRqQwIDiectT");
  fp_register("D", 90, "YRqQMLwIdEiectT");
  fp_register("E", 90, "DiectT");
  fp_register("e", 90, "yRuqQMLIdDEictT");
  fp_register("c", 90, "yRuqQMLIdDEietT");
  fp_register("i", 90, "yYuqQMLwdDEectT");
  fp_register("a", 80, "bBHktT");
  fp_register("b", 80, "aBHktT");
  fp_register("B", 80, "abtT");
  fp_register("h", 70, "HKktT");
  fp_register("H", 70, "abhKktT");
  fp_register("K", 70, "hHktT");
  fp_register("k", 70, "abhHKtT");
  fp_register("m", 60, "tT");
  fp_register("s", 50, "tT");
  fp_register("S", 30, "tT");
  fp_register("X", 10, "tTx");
  fp_register("x", 10, "tTX");
  fp_register("t", 40, "*");
  fp_register("T", 20, "*");
}
