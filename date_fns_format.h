/* ISO, RFC and English date-fns 4.1 formatting share the Date host's local offset. */
static Value fns_option(Value opts, const char *key) {
  return missing_field(opts) ? zx_undefined() : zx_get(opts, key);
}

static Value fns_valid(Value input) {
  Value d = date_of(input);
  if (!isfinite(millis(d))) {
    zxv_throw(zxv_range_error(zx("Invalid time value")));
  }
  return d;
}

static Value fns_iso(Value input, Value opts, int sql, int rfc) {
  Value d = fns_valid(input), mode = fns_option(opts, "representation");
  int basic = !rfc && zx_equal(fns_option(opts, "format"), "basic");
  Value date = render(d, zx(basic ? "yyyyMMdd" : "yyyy-MM-dd"), 0, 0);
  if (!rfc && zx_equal(mode, "date")) {
    return date;
  }
  Value clock = render(d, zx(basic ? "HHmmss" : "HH:mm:ss"), 0, 0);
  double digits = rfc ? option_number(opts, "fractionDigits", 0) : 0;
  if (digits >= 1 && digits <= 3) {
    clock = zx_join(clock, ".", zxv_units(padded(part(d, MS, 0), 3), 0, (int)digits));
  }
  if (!sql) {
    clock = zx_join(clock, offset_minutes(d, 0) == 0 ? zx("Z") : offset_text(d, 0, 1));
  }
  return !rfc && zx_equal(mode, "time") ? clock : zx_join(date, sql ? " " : "T", clock);
}

static Value formatISO(Value input, Value opts) {
  return fns_iso(input, opts, 0, 0);
}

static Value formatISO9075(Value input, Value opts) {
  return fns_iso(input, opts, 1, 0);
}

static Value formatRFC3339(Value input, Value opts) {
  return fns_iso(input, opts, 0, 1);
}

static Value formatRFC7231(Value input) {
  return zx_method(fns_valid(input), "toUTCString");
}

static Value formatISODuration(Value span) {
  Value out = zx("P");
  const char *suffix[] = {"Y", "M", "", "DT", "H", "M", "S"};
  for (int i = 0; i < 7; i++) {
    if (i != 2) {
      out =
          zx_method(out, "concat", option_number(span, duration_keys[i], 0), suffix[i]);
    }
  }
  return out;
}

static Value fns_count(double count, Value singular) {
  return zx_method(zx(""), "concat", count, " ", singular, count == 1 ? "" : "s");
}

static Value formatDuration(Value span, Value opts) {
  Value fields = fns_option(opts, "format"), sep = fns_option(opts, "delimiter"),
        out = zx_array();
  int zero = zx_truth(fns_option(opts, "zero")), all = missing_field(fields);
  for (int i = 0; i < (all ? 7 : zx_length(fields)); i++) {
    Value key = all ? zx(duration_keys[i]) : zx_get(fields, i), v = zxv_get(span, key);
    if (!missing_field(v) && (zero || zx_truth(v))) {
      zxv_append(out, fns_count(zx_number(v), zx_method(key, "slice", 0, -1)));
    }
  }
  return zx_method(out, "join", missing_field(sep) ? zx(" ") : sep);
}

static Value formatRelative(Value input, Value base) {
  Value d = fns_valid(input);
  double n = civil_day(d) - civil_day(fns_valid(base));
  if (n < -6 || n > 6) {
    return render(d, zx("MM/dd/yyyy"), 0, 0);
  }
  Value label = n == 0    ? zx("today")
                : n == -1 ? zx("yesterday")
                : n == 1  ? zx("tomorrow")
                          : zx_join(n < 0 ? "last " : "", english_name(d, 0, 0, 4));
  return zx_join(label, " at ", render(d, zx("h:mm A"), 1, 0));
}

static Value intlFormat(Value input, Value opts, Value locales) {
  if (!missing_field(fns_option(opts, "locale"))) {
    locales = opts;
    opts = zx_undefined();
  }
  Value locale = fns_option(locales, "locale");
  return zx_call(zx_import("./date-locale.c", "formatDate"), millis(fns_valid(input)),
                 missing_field(locale) ? zx("en-US") : locale, opts, 1);
}

static const char *const fns_units[] = {"second", "minute", "hour",    "day",
                                        "week",   "month",  "quarter", "year"};

static int fns_unit(Value unit, int fallback) {
  for (int i = 0; i < 8; i++) {
    if (zx_equal(unit, fns_units[i])) {
      return i;
    }
  }
  return fallback;
}

static Value intlFormatDistance(Value input, Value base, Value opts) {
  Value a = fns_valid(input), b = fns_valid(base);
  double seconds = trunc((millis(a) - millis(b)) / 1000), s = fabs(seconds),
         days = civil_day(a) - civil_day(b),
         q = zx_number(differenceInCalendarQuarters(a, b));
  int unit =
      fns_unit(fns_option(opts, "unit"), s < 60                                 ? 0
                                         : s < 3600                             ? 1
                                         : s < 86400 && !days                   ? 2
                                         : s < 604800 && days && fabs(days) < 7 ? 3
                                         : s < 2592000                          ? 4
                                         : s < 7776000                          ? 5
                                         : s < 31536000 && q < 4                ? 6
                                                                                : 7);
  double values[] = {seconds,
                     trunc(seconds / 60),
                     trunc(seconds / 3600),
                     days,
                     zx_number(differenceInCalendarWeeks(a, b)),
                     month_index(a) - month_index(b),
                     q,
                     part(a, YEAR, 0) - part(b, YEAR, 0)};
  Value numeric = fns_option(opts, "numeric"), locale = fns_option(opts, "locale");
  Value config = zx_props("numeric", missing_field(numeric) ? zx("auto") : numeric,
                          "style", fns_option(opts, "style"), "localeMatcher",
                          fns_option(opts, "localeMatcher"));
  zx_call(zx_import("./intl.c", "installIntl"));
  Value intl = zx_call(zx_import("./intl.c", "getIntl")),
        ctor = zx_get(intl, "RelativeTimeFormat");
  Value formatter = zxv_construct(
      ctor, zx_list(missing_field(locale) ? zx("en-US") : locale, config), ctor);
  return zx_method(formatter, "format", values[unit], fns_units[unit]);
}

static Value fns_distance(Value input, Value base, Value opts, int strict) {
  Value a = fns_valid(input), b = fns_valid(base);
  int future = millis(a) > millis(b);
  Value later = future ? a : b, earlier = future ? b : a;
  double seconds = (millis(later) - millis(earlier)) / 1000, minutes = seconds / 60,
         local = minutes + offset_minutes(later, 0) - offset_minutes(earlier, 0);
  Value text;
  if (strict) {
    Value forced = fns_option(opts, "unit");
    int u = fns_unit(forced, minutes < 1      ? 0
                             : minutes < 60   ? 1
                             : minutes < 1440 ? 2
                             : local < 43200  ? 3
                             : local < 525600 ? 5
                                              : 7);
    double sizes[] = {seconds,       minutes,       minutes / 60,   local / 1440,
                      local / 10080, local / 43200, local / 129600, local / 525600};
    double n = rounded_unit(fns_option(opts, "roundingMethod"), sizes[u]);
    if (u == 5 && n == 12 && missing_field(forced)) {
      n = 1;
      u = 7;
    }
    text = fns_count(n, zx(fns_units[u]));
  } else {
    double m = floor(local + 0.5);
    if (m < 2 && zx_truth(fns_option(opts, "includeSeconds"))) {
      text = zx(seconds < 5    ? "less than 5 seconds"
                : seconds < 10 ? "less than 10 seconds"
                : seconds < 20 ? "less than 20 seconds"
                : seconds < 40 ? "half a minute"
                : seconds < 60 ? "less than a minute"
                               : "1 minute");
    } else if (m < 1) {
      text = zx("less than a minute");
    } else if (m < 45) {
      text = fns_count(m, zx("minute"));
    } else if (m < 1440) {
      text = zx_join("about ", fns_count(floor(m / 60 + 0.5), zx("hour")));
    } else if (m < 43200) {
      text = fns_count(m < 2520 ? 1 : floor(m / 1440 + 0.5), zx("day"));
    } else {
      double months = zx_number(differenceInMonths(later, earlier)),
             rem = fmod(months, 12);
      if (months < 12) {
        text = zx_join(m < 86400 ? "about " : "",
                       fns_count(floor(m / 43200 + 0.5), zx("month")));
      } else {
        text = zx_join(rem < 3   ? "about "
                       : rem < 9 ? "over "
                                 : "almost ",
                       fns_count(floor(months / 12) + (rem >= 9), zx("year")));
      }
    }
  }
  if (zx_truth(fns_option(opts, "addSuffix"))) {
    return future ? zx_join("in ", text) : zx_join(text, " ago");
  }
  return text;
}

static Value formatDistance(Value input, Value base, Value opts) {
  return fns_distance(input, base, opts, 0);
}

static Value formatDistanceStrict(Value input, Value base, Value opts) {
  return fns_distance(input, base, opts, 1);
}

static Value formatDistanceToNow(Value input, Value opts) {
  return formatDistance(input, zxv_number(zxv_now()), opts);
}

static Value formatDistanceToNowStrict(Value input, Value opts) {
  return formatDistanceStrict(input, zxv_number(zxv_now()), opts);
}
