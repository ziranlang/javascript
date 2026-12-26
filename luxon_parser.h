/* Parse Luxon patterns as runs of equal characters, with quoted literals.
 * Reuse the locale formatter's part order for localized macro expansion. */
static Value dt_tokens(Value pattern) {
  Value tokens = zx_array();
  int quoted = 0;
  for (int i = 0; i < zx_length(pattern);) {
    int at = i, c = zxv_char_code(pattern, i++);
    if (c == '\'') {
      quoted = !quoted;
      continue;
    }
    while (i < zx_length(pattern) && zxv_char_code(pattern, i) == c) {
      i++;
    }
    zxv_append(tokens, zx_props("literal", zx_bool(quoted), "val",
                                zx_method(pattern, "slice", at, i)));
  }
  return tokens;
}

static Value dt_pattern(Value opts, Value locale) {
  Value formatter = dt_formatter(locale, opts, 1);
  Value parts = zx_method(formatter, "formatToParts", 1555555555555.0), out = zx("");
  for (int i = 0; i < zx_length(parts); i++) {
    Value p = zx_get(parts, i), key = zx_get(p, "type"), width = zx_get(opts, key),
          token = zx_get(p, "value");
    int two = zx_equal(width, "2-digit"), long_name = zx_equal(width, "long");
    if (zx_equal(key, "year")) {
      token = zx(two ? "yy" : "yyyyy");
    } else if (zx_equal(key, "month")) {
      token = zx(two                        ? "MM"
                 : long_name                ? "MMMM"
                 : zx_equal(width, "short") ? "MMM"
                                            : "M");
    } else if (zx_equal(key, "day")) {
      token = zx(two ? "dd" : "d");
    } else if (zx_equal(key, "weekday")) {
      token = zx(long_name ? "EEEE" : "EEE");
    } else if (zx_equal(key, "hour")) {
      int h24 = zx_equal(zx_get(opts, "hourCycle"), "h23") ||
                zxv_same(zx_get(opts, "hour12"), zx_bool(0));
      token = zx(h24 ? (two ? "HH" : "H") : (two ? "hh" : "h"));
    } else if (zx_equal(key, "minute")) {
      token = zx(two ? "mm" : "m");
    } else if (zx_equal(key, "second")) {
      token = zx(two ? "ss" : "s");
    } else if (zx_equal(key, "dayPeriod")) {
      token = zx("a");
    } else if (zx_equal(key, "timeZoneName")) {
      token = zx(long_name ? "ZZZZZ" : "ZZZ");
    } else if (!zx_length(zx_method(token, "trim"))) {
      token = zx(" ");
    }
    out = zx_join(out, token);
  }
  return out;
}

static Value dt_expand(Value pattern, Value locale) {
  Value tokens = dt_tokens(pattern), out = zx("");
  for (int i = 0; i < zx_length(tokens); i++) {
    Value item = zx_get(tokens, i), text = zx_get(item, "val");
    if (!zx_truth(zx_get(item, "literal"))) {
      for (int j = 0; j < PRESET_COUNT; j++) {
        if (zx_equal(text, presets[j].macro)) {
          text = dt_pattern(preset(presets[j].flags), locale);
          break;
        }
      }
    }
    out = zx_join(out, text);
  }
  return out;
}

static Value dt_explain(Value input, Value tokens) {
  Value fields = zx_object(), matches = zx_object(), raw = zx_list(input);
  int pos = 0, ok = 1, count = zx_length(input), pm = -1;
  for (int i = 0; i < zx_length(tokens) && ok; i++) {
    Value token = zx_get(tokens, i), text = zx_get(token, "val");
    int c = zxv_char_code(text, 0), width = zx_length(text), start = pos;
    int k = c == 'y'               ? YEAR
            : c == 'M' || c == 'L' ? MONTH
            : c == 'd'             ? DAY
            : c == 'H' || c == 'h' ? HOUR
            : c == 'm'             ? MINUTE
            : c == 's'             ? SECOND
            : c == 'S' || c == 'u' ? MS
                                   : -1;
    if (zx_truth(zx_get(token, "literal")) || (k == -1 && c != 'a')) {
      pos += width;
      ok = zx_equal(zx_method(input, "slice", start, pos), text);
    } else if (c == 'a') {
      Value meridian =
          zx_method(zx_method(input, "slice", pos, pos + 2), "toLowerCase");
      pm = zx_equal(meridian, "pm");
      ok = pm || zx_equal(meridian, "am");
      pos += 2;
    } else {
      double value = 0;
      if (k == MONTH && width >= 3) {
        for (int j = 0; j < 12; j++) {
          Value word = zx(english_months[j]);
          if (width == 3) {
            word = zx_method(word, "slice", 0, 3);
          }
          if (zx_equal(zx_method(zx_method(input, "slice", pos, pos + zx_length(word)),
                                 "toLowerCase"),
                       zx_method(word, "toLowerCase"))) {
            value = j + 1;
            pos += zx_length(word);
            break;
          }
        }
        ok = value > 0;
      } else {
        int limit = width == 1 ? (k == YEAR ? 6 : k == MS ? 3 : 2) : width;
        while (pos < count && pos - start < limit) {
          int digit = zxv_char_code(input, pos) - '0';
          if (digit < 0 || digit > 9) {
            break;
          }
          value = value * 10 + digit;
          pos++;
        }
        ok = pos - start > 0 && (width == 1 || width == 5 || pos - start == width);
        if (k == YEAR && width == 2) {
          value += value > 60 ? 1900 : 2000;
        }
        if (c == 'u') {
          for (int j = pos - start; j < 3; j++) {
            value *= 10;
          }
        }
      }
      zx_set(fields, units[k], value);
      zx_set(matches, zx_method(text, "charAt", 0), value);
    }
    zxv_append(raw, zx_method(input, "slice", start, pos));
  }
  ok = ok && pos == count;
  if (pm >= 0) {
    zx_set(fields, "hour", fmod(zx_number(zx_get(fields, "hour")), 12) + 12 * pm);
  }
  return zx_props("input", input, "tokens", tokens, "matches",
                  ok ? matches : zx_object(), "result", ok ? fields : zx_object(),
                  "rawMatches", ok ? raw : zx_null(), "zone", zx_null());
}

static Value dt_cache;

static Value dt_parse(Value op, Value args) {
  Value a = zx_get(args, 0), b = zx_get(args, 1), opts = zx_get(args, 2);
  Value locale = option(b, "locale", zx("en-US"));
  if (zx_equal(op, "resetCache")) {
    dt_cache = zx_undefined();
    return zx_undefined();
  }
  if (zx_equal(op, "parseFormatForOpts")) {
    return dt_pattern(a, locale);
  }
  if (zx_equal(op, "expandFormat")) {
    return dt_expand(a, locale);
  }
  if (zx_equal(op, "fromSQL")) {
    Value text = zx_method(a, "replace", " ", "T");
    text = zx_method(text, "replace", " ", "");
    return create(zx(FROM_ISO), zx_list(text, b));
  }
  if (zx_equal(op, "fromHTTP") || zx_equal(op, "fromRFC2822")) {
    /* Normalize a numeric RFC 2822 offset to the GMT form accepted by Date. */
    int n = zx_length(a);
    if (n > 5 && (zxv_char_code(a, n - 5) == '+' || zxv_char_code(a, n - 5) == '-')) {
      double h = zx_number(zx_method(a, "slice", n - 4, n - 2)),
             m = zx_number(zx_method(a, "slice", n - 2));
      double offset = (h * 60 + m) * (zxv_char_code(a, n - 5) == '-' ? -1 : 1);
      Value base = date_of(zx_join(zx_method(a, "slice", 0, n - 5), "GMT"));
      a = zx(millis(base) - offset * 60000);
    }
    return create(zx(FROM_DATE), zx_list(a, b));
  }
  int build = zx_equal(op, "buildFormatParser"),
      reuse = zx_equal(op, "fromFormatParser");
  Value pattern = build ? a : reuse ? zx_get(b, "format") : b;
  Value tokens;
  if (reuse) {
    tokens = zx_get(b, "tokens");
  } else if (!missing(dt_cache) && zx_equal(zx_get(dt_cache, "format"), pattern)) {
    tokens = zx_get(dt_cache, "tokens");
  } else {
    tokens = dt_tokens(pattern);
    dt_cache = zx_props("format", pattern, "tokens", tokens);
  }
  if (build) {
    return zx_props("format", pattern, "tokens", tokens, "locale", locale);
  }
  Value explained = dt_explain(a, tokens);
  if (zx_equal(op, "fromFormatExplain") || zx_equal(op, "fromStringExplain")) {
    return explained;
  }
  if (!zx_truth(zx_get(explained, "rawMatches"))) {
    return create(zx(INVALID), zx_list("unparsable"));
  }
  return create(zx(FROM_OBJECT), zx_list(zx_get(explained, "result"), opts));
}

static void dt_install_parse(Value api) {
  static const char *const names[] = {"fromSQL",           "fromHTTP",
                                      "fromRFC2822",       "fromFormat",
                                      "fromString",        "buildFormatParser",
                                      "fromFormatParser",  "fromFormatExplain",
                                      "fromStringExplain", "parseFormatForOpts",
                                      "expandFormat",      "resetCache"};
  dt_cache = zx_undefined();
  for (int i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
    zx_set(api, names[i], zxv_bind_method(dt_parse, zx(names[i])));
  }
}
