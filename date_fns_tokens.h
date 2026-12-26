/* Numeric tokens and English names. Pattern scanning is shared by format and
 * lightFormat so quoted literals and fractional precision work identically. */
static Value fns_token(Value d, int c, int w, int light) {
  double y = part(d, YEAR, 0), h = part(d, HOUR, 0), m = part(d, MONTH, 0), n = 0;
  switch (c) {
  case 'G':
    return zx(y > 0 ? (w == 4   ? "Anno Domini"
                       : w == 5 ? "A"
                                : "AD")
                    : (w == 4   ? "Before Christ"
                       : w == 5 ? "B"
                                : "BC"));
  case 'Y':
    y = week_year(d, 0); /* fall through */
  case 'y':
    n = y > 0 ? y : 1 - y;
    if (w == 2) {
      n = fmod(n, 100);
    }
    break;
  case 'R':
    n = week_year(d, 1);
    break;
  case 'u':
    n = y;
    break;
  case 'Q':
  case 'q':
    n = floor(m / 3) + 1;
    if (w == 3) {
      return zx_join("Q", padded(n, 1));
    }
    if (w == 4) {
      return zx_join(padded(n, 1), n == 1   ? "st quarter"
                                   : n == 2 ? "nd quarter"
                                   : n == 3 ? "rd quarter"
                                            : "th quarter");
    }
    if (w >= 5) {
      w = 1;
    }
    break;
  case 'L':
  case 'M':
    if (!light && w >= 3) {
      return english_name(d, 1, 0, w == 5 ? 1 : w);
    }
    n = m + 1;
    if (w > 2) {
      w = 2;
    }
    break;
  case 'w':
  case 'I':
    n = week_number(d, c == 'I');
    break;
  case 'd':
    n = part(d, DAY, 0);
    break;
  case 'D':
    n = civil_day(d) - ziran_days_from_civil(y, 1, 1) + 1;
    break;
  case 'E':
  case 'c':
  case 'e':
  case 'i':
    if (c == 'E' || w >= 3) {
      return english_name(d, 0, 0, w == 5 ? 1 : w == 6 ? 2 : w < 3 ? 3 : w);
    }
    n = c == 'i' ? fmod(weekday_of(d) + 6, 7) + 1
                 : civil_day(d) - week_start(civil_day(d), 0) + 1;
    break;
  case 'b':
    if (h == 0 || h == 12) {
      return zx(h == 0 ? (w == 5 ? "mi" : "midnight")
                       : (w == 5 ? "n" : "noon")); /* fall through */
    }
  case 'a':
    return zx(h < 12 ? (w <= 2   ? "AM"
                        : w == 3 ? "am"
                        : w == 5 ? "a"
                                 : "a.m.")
                     : (w <= 2   ? "PM"
                        : w == 3 ? "pm"
                        : w == 5 ? "p"
                                 : "p.m."));
  case 'B':
    return zx(h < 4    ? "at night"
              : h < 12 ? "in the morning"
              : h < 17 ? "in the afternoon"
                       : "in the evening");
  case 'h':
    n = fmod(h + 11, 12) + 1;
    break;
  case 'H':
    n = h;
    break;
  case 'K':
    n = fmod(h, 12);
    break;
  case 'k':
    n = h == 0 ? 24 : h;
    break;
  case 'm':
    n = part(d, MINUTE, 0);
    break;
  case 's':
    n = part(d, SECOND, 0);
    break;
  case 'S':
    return zx_method(zxv_units(padded(part(d, MS, 0), 3), 0, w < 3 ? w : 3), "padEnd",
                     w, "0");
  case 'X':
  case 'x':
    if (c == 'X' && !offset_minutes(d, 0)) {
      return zx("Z");
    }
    if (w == 1 && !fmod(offset_minutes(d, 0), 60)) {
      return zxv_units(offset_text(d, 0, 0), 0, 3);
    }
    return offset_text(d, 0, w != 1 && w != 2 && w != 4);
  case 'O':
  case 'z': {
    double minutes = offset_minutes(d, 0);
    if (w >= 4) {
      return zx_join("GMT", offset_text(d, 0, 1));
    }
    return zx_join(minutes < 0 ? "GMT-" : "GMT+", padded(floor(fabs(minutes) / 60), 1),
                   fmod(minutes, 60) ? zxv_units(offset_text(d, 0, 1), 3, 3) : zx(""));
  }
  case 't':
    n = trunc(millis(d) / 1000);
    break;
  case 'T':
    n = millis(d);
    break;
  }
  return n < 0 ? zx_join("-", padded(-n, w)) : padded(n, w);
}

static const char fns_full_keys[] = "GyYRuQqMLwIdDEeciabBhHKkmsSXxOztT",
                  fns_light_keys[] = "yMdahHmsS";

static Value fns_pattern(Value input, Value pattern, int light) {
  Value d = fns_valid(input), out = zx(""),
        keys = zx(light ? fns_light_keys : fns_full_keys);
  int literal = 0, len = zx_length(pattern);
  for (int i = 0; i < len;) {
    int start = i, c = zxv_char_code(pattern, i++);
    if (c == '\'') {
      if (i < len && zxv_char_code(pattern, i) == '\'') {
        i++;
        out = zx_join(out, "'");
      } else {
        literal = !literal;
      }
      continue;
    }
    Value key = zxv_units(pattern, start, 1);
    if (literal || !zx_truth(zx_method(keys, "includes", key))) {
      if (!literal && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
        zxv_throw(zxv_range_error(
            zx_join("Format string contains an unescaped latin alphabet character `",
                    key, "`")));
      }
      out = zx_join(out, key);
      continue;
    }
    while (i < len && zxv_char_code(pattern, i) == c) {
      i++;
    }
    out = zx_join(out, fns_token(d, c, i - start, light));
  }
  return out;
}

static Value lightFormat(Value input, Value pattern) {
  return fns_pattern(input, pattern, 1);
}

static Value format(Value input, Value pattern) {
  return fns_pattern(input, pattern, 0);
}

static Value fns_bound_token(Value ctx, Value args) {
  return fns_token(zx_get(args, 0), zxv_char_code(zx_get(ctx, 0), 0),
                   zx_length(zx_get(args, 1)), zx_truth(zx_get(ctx, 1)));
}

static Value fns_registry(int light) {
  Value out = zx_object(), keys = zx(light ? fns_light_keys : fns_full_keys);
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zxv_units(keys, i, 1);
    zxv_set(out, key, zxv_bind(fns_bound_token, zx_list(key, light)));
  }
  return out;
}

static Value fns_width(int w) {
  return zx_props("width", w == 1   ? "short"
                           : w == 2 ? "medium"
                           : w == 3 ? "long"
                                    : "full");
}

static Value fns_long_time(Value pattern, Value localize) {
  return zx_method(localize, "time", fns_width(zx_length(pattern)));
}

static Value fns_long_date(Value pattern, Value localize) {
  int i = 0, len = zx_length(pattern);
  while (i < len && zxv_char_code(pattern, i) == 'P') {
    i++;
  }
  Value opts = fns_width(i), date = zx_method(localize, "date", opts);
  if (i == len) {
    return date;
  }
  Value both = zx_method(localize, "dateTime", opts),
        clock = zx_method(localize, "time", fns_width(len - i));
  return zx_method(zx_method(both, "replace", "{{date}}", date), "replace", "{{time}}",
                   clock);
}
