/* Duration balances the time fields only. Retain the calendar components for
 * serialization and for totals relative to a particular ISO calendar date. */

static int temporal_unit(Value name) {
  char text[32];
  temporal_ascii(name, text, sizeof text);
  size_t n = strlen(text);
  for (int i = 0; i < 10; i++) {
    const char *plural = duration_fields[i];
    if (!strcmp(plural, text) ||
        (strlen(plural) == n + 1 && !strncmp(plural, text, n))) {
      return i;
    }
  }
  temporal_range("unknown Temporal unit");
}

static int temporal_required_unit(Value options, const char *key) {
  Value name = zxv_is_string(options) ? options : temporal_string_option(options, key);
  if (!absent(options) && absent(name)) {
    temporal_range("missing required Temporal unit");
  }
  return temporal_unit(name);
}

static TemporalDuration temporal_fields(Value);

static TemporalDuration duration_from(Value value) {
  if (temporal_kind(value) == T_DURATION) {
    return temporal_fields(value);
  }
  if (zxv_is_string(value)) {
    char text[512];
    return duration_parse(temporal_ascii(value, text, sizeof text));
  }
  return duration_fields_from(value, (TemporalDuration){0});
}

static int duration_largest(const TemporalDuration *d) {
  for (int i = 0; i < 9; i++) {
    if (d->fields[i]) {
      return i;
    }
  }
  return 9;
}

/* Split the exact total before converting the largest field to a double. */
static TemporalDuration duration_balance(Span ns, int largest) {
  TemporalDuration result = {0};
  SpanQuotient whole = span_divide(ns, temporal_sizes[largest]);
  result.fields[largest] = span_ratio(whole.quotient, 0, 1) * whole.sign + 0.0;
  int64_t rem = whole.sign * (int64_t)whole.remainder;
  for (int i = largest + 1; i < 10; i++) {
    result.fields[i] = (double)(rem / temporal_sizes[i]);
    rem %= temporal_sizes[i];
  }
  return result;
}

static TemporalDuration duration_add(const TemporalDuration *a,
                                     const TemporalDuration *b, int subtract) {
  int largest = duration_largest(a), other = duration_largest(b);
  if (other < largest) {
    largest = other;
  }
  if (largest < 3) {
    temporal_range("cannot add calendar durations without a relative date");
  }
  Span other_ns = duration_ns(b, 3);
  Span ns = span_add(duration_ns(a, 3), subtract ? span_negate(other_ns) : other_ns);
  TemporalDuration d = duration_balance(ns, largest);
  duration_validate(&d);
  return d;
}

/* Round a signed duration away from or toward zero. Wall-clock rounding
 * uses the same tie rules on a nonnegative count from midnight. */
static int temporal_round_direction(Value mode, int negative, int odd, int comparison) {
  if (named(mode, "ceil")) {
    return !negative;
  }
  if (named(mode, "floor")) {
    return negative;
  }
  if (named(mode, "expand")) {
    return 1;
  }
  if (named(mode, "trunc")) {
    return 0;
  }
  int tie;
  if (named(mode, "halfExpand")) {
    tie = 1;
  } else if (named(mode, "halfTrunc")) {
    tie = 0;
  } else if (named(mode, "halfCeil")) {
    tie = !negative;
  } else if (named(mode, "halfFloor")) {
    tie = negative;
  } else if (named(mode, "halfEven")) {
    tie = odd;
  } else {
    temporal_range("invalid roundingMode");
  }
  return comparison > 0 || (!comparison && tie);
}

static int temporal_round_up(Value mode, int negative, int odd, int64_t remainder,
                             int64_t step) {
  int64_t other = step - remainder;
  return temporal_round_direction(mode, negative, odd,
                                  (remainder > other) - (remainder < other));
}

static Span duration_round_ns(Span ns, int64_t step, Value mode) {
  SpanQuotient parts = span_divide(ns, step);
  int64_t rem = (int64_t)parts.remainder;
  int up =
      temporal_round_up(mode, parts.sign < 0, (int)(parts.quotient.low & 1), rem, step);
  int64_t delta = parts.sign * ((up && rem ? step : 0) - rem);
  return span_add(ns, span_of(0, delta));
}

static void temporal_fraction_text(char *out, int ns, int digits) {
  *out = 0;
  if (digits == 0 || (digits < 0 && !ns)) {
    return;
  }
  snprintf(out, 16, ".%09d", ns);
  if (digits >= 0) {
    out[digits + 1] = 0;
  } else {
    size_t end = strlen(out);
    while (end && out[end - 1] == '0') {
      out[--end] = 0;
    }
  }
}

static Value duration_string(const TemporalDuration *d, int digits, int64_t step,
                             Value mode) {
  TemporalDuration balanced;
  if (step > 1) {
    int largest = duration_largest(d);
    if (largest < 3) {
      largest = 3;
    }
    if (largest > 6) {
      largest = 6;
    }
    Span rounded = duration_round_ns(duration_ns(d, 3), step, mode);
    balanced = duration_balance(rounded, largest);
    for (int i = 0; i < 3; i++) {
      balanced.fields[i] = d->fields[i];
    }
    duration_validate(&balanced);
    d = &balanced;
  }
  int sign = duration_sign(d);
  int show_seconds = !sign || digits >= 0 || d->fields[6] || d->fields[7] ||
                     d->fields[8] || d->fields[9];
  char text[192];
  size_t used = snprintf(text, sizeof text, "%sP", sign < 0 ? "-" : "");
  const char *units = "YMWDHM";
  for (int i = 0; i < 6; i++) {
    if (i == 4 && (d->fields[4] || d->fields[5] || show_seconds)) {
      text[used++] = 'T';
      text[used] = 0;
    }
    if (d->fields[i]) {
      used += snprintf(text + used, sizeof text - used, "%.0f%c", fabs(d->fields[i]),
                       units[i]);
    }
  }
  if (show_seconds) {
    SpanQuotient parts = span_divide(duration_ns(d, 6), NS_SECOND);
    int64_t seconds = (int64_t)parts.quotient.low;
    int fraction = (int)parts.remainder;
    char tail[16];
    temporal_fraction_text(tail, fraction, digits);
    snprintf(text + used, sizeof text - used, "%lld%sS", (long long)seconds, tail);
  }
  return zx(text);
}

typedef struct {
  IsoTime start;
  int present, zoned;
} DurationRelative;

static DurationRelative duration_relative(Value options) {
  DurationRelative result = {.start = {.date = {1970, 1, 1}}};
  Value value = temporal_option(options, "relativeTo");
  if (absent(value)) {
    return result;
  }
  result.present = 1;
  int kind = temporal_kind(value);
  if (zxv_is_string(value)) {
    char text[1024];
    const char *p = strchr(temporal_ascii(value, text, sizeof text), '[');
    result.zoned = p && p[strcspn(p, "=]")] == ']';
    result.start = iso_parse(text, result.zoned ? T_ZONED : T_DATE, zx_undefined());
  } else if (kind == T_ZONED || kind == T_DATE || kind == T_DATETIME) {
    result.zoned = kind == T_ZONED;
    result.start = temporal_from_iso(result.zoned ? T_ZONED : T_DATE, value);
  } else {
    result.start = temporal_bag(T_RELATIVE, value, zx_undefined(), NULL, &result.zoned);
  }
  return result;
}

/* Resolve calendar units against the original date. Keep the time part as
 * integer nanoseconds so the last tick at either epoch limit stays exact. */
static Span duration_relative_ns(const TemporalDuration *d, DurationRelative relative,
                                 int unit) {
  if (!relative.present) {
    if (unit < 3 || duration_largest(d) < 3) {
      temporal_range("calendar units require relativeTo");
    }
    return duration_ns(d, 3);
  }
  IsoTime start = relative.start, end = start;
  int sign = duration_sign(d);
  if (!relative.zoned && sign && unit >= 0 && iso_day(start.date) == -100000001) {
    temporal_range("relative date-time outside the Temporal range");
  }
  end.date = calendar_add(start.calendar, start.date, (int64_t)d->fields[0],
                          (int64_t)d->fields[1], 0);
  if (relative.zoned && start.region && (unit < 0 || unit >= 3)) {
    int64_t calendar_days = (int64_t)d->fields[2] * 7 + (int64_t)d->fields[3];
    end.date = iso_date(iso_day(end.date) + calendar_days);
    if (duration_largest(d) < 4) {
      iso_compatible(&end);
    }
    Span date_span =
        span_of(iso_day(end.date) - iso_day(start.date),
                end.time - start.time + (start.offset - end.offset) * NS_SECOND);
    return span_add(date_span, duration_ns(d, 4));
  }
  Span ns = duration_ns(d, 2);
  int days = iso_day(end.date) - iso_day(start.date);
  if (days) {
    ns.days += days;
    ns = span_of(ns.days, ns.ns);
  }
  if (relative.zoned || duration_largest(d) < 3 || (unit >= 0 && unit < 3)) {
    int64_t whole = ns.days, rem = ns.ns;
    end.date = iso_date(iso_day(start.date) + whole);
    iso_shift(&end, rem);
    if (relative.zoned) {
      iso_utc(end);
      /* Adjacent local times measure fractional days. */
      if (unit >= 0 && unit <= 3) {
        IsoTime boundary = start;
        boundary.date = iso_date(iso_day(start.date) + whole + (sign < 0 ? -1 : 1));
        iso_utc(boundary);
      }
    }
  }
  return ns;
}

static int duration_compare(const TemporalDuration *a, const TemporalDuration *b,
                            Value options) {
  DurationRelative relative = duration_relative(options);
  int i = 0;
  while (i < 10 && a->fields[i] == b->fields[i]) {
    i++;
  }
  if (i == 10) {
    return 0;
  }
  /* Time-only differences need no date arithmetic, even when relativeTo
   * is the last nanosecond of the instant range. */
  if (duration_largest(a) > 3 && duration_largest(b) > 3) {
    relative.present = 0;
  }
  if (!relative.present && (duration_largest(a) < 3 || duration_largest(b) < 3)) {
    temporal_range("calendar units require relativeTo");
  }
  int unit = relative.present ? -1 : 3;
  Span left = duration_relative_ns(a, relative, unit);
  Span right = duration_relative_ns(b, relative, unit);
  return span_compare(left, right);
}

/* Calendar days keep the original wall clock. The remaining hours are
 * measured between instants, including both occurrences of a folded hour. */
static IsoTime duration_day_anchor(IsoTime start, int days) {
  if (days) {
    start.date = iso_date(iso_day(start.date) + days);
    iso_compatible(&start);
  }
  iso_utc(start);
  return start;
}

static int duration_whole_days(IsoTime start, IsoTime end, int sign, int64_t *rest) {
  int days = iso_day(end.date) - iso_day(start.date);
  /* Compare the wall clocks before resolving a gap. A skipped hour can
   * otherwise move the anchor onto the endpoint and add a whole day. */
  if (days && sign * (end.time - start.time) < 0) {
    days -= sign;
  }
  *rest = iso_elapsed(duration_day_anchor(start, days), end);
  while (days && sign * *rest < 0) {
    days -= sign;
    *rest = iso_elapsed(duration_day_anchor(start, days), end);
  }
  return days;
}
