/* Duration balances the time fields only. Retain the calendar components for
 * serialization and for totals relative to a particular ISO calendar date. */

typedef struct {
  double fields[10];
} TemporalDuration;

static const char *const duration_fields[] = {
    "years",   "months",  "weeks",        "days",         "hours",
    "minutes", "seconds", "milliseconds", "microseconds", "nanoseconds"};
static const int64_t temporal_sizes[] = {
    0, 0, 7 * NS_DAY, NS_DAY, NS_HOUR, NS_MINUTE, NS_SECOND, 1000000, 1000, 1};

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

static int duration_sign(const TemporalDuration *d) {
  for (int i = 0; i < 10; i++) {
    if (d->fields[i]) {
      return d->fields[i] < 0 ? -1 : 1;
    }
  }
  return 0;
}

/* Every field is an integer. A nanosecond count can pass 2^63, so each field
 * splits into days and the rest before the sum. */
static Span duration_ns(const TemporalDuration *d, int first) {
  Span total = {0, 0};
  for (int i = first; i < 10; i++) {
    total = span_add(total, span_from(d->fields[i], temporal_sizes[i]));
  }
  return total;
}

static void duration_validate(const TemporalDuration *d) {
  int sign = duration_sign(d);
  for (int i = 0; i < 10; i++) {
    double x = d->fields[i];
    if (!isfinite(x) || x != trunc(x) || x * sign < 0 ||
        (i < 3 && fabs(x) >= 4294967296.0) ||
        (i > 2 &&
         fabs(x) >= 9007199254740992.0 * (NS_SECOND / (double)temporal_sizes[i]))) {
      temporal_range("invalid Temporal duration component");
    }
  }
  /* The exclusive upper bound is 2^53 seconds, including subsecond fields. */
  int64_t seconds = INT64_C(1) << 53;
  Span limit = {seconds / 86400, seconds % 86400 * NS_SECOND};
  if (span_compare(span_magnitude(duration_ns(d, 3)), limit) >= 0) {
    temporal_range("duration exceeds the supported time range");
  }
}

static TemporalDuration duration_parse(const char *p) {
  TemporalDuration d = {0};
  int sign = *p == '-' ? -1 : 1;
  if (*p == '-' || *p == '+') {
    p++;
  }
  if (*p != 'P' && *p != 'p') {
    temporal_range("expected an ISO duration");
  }
  p++;
  int time = 0, last = -1;
  while (*p) {
    if (!time && (*p == 'T' || *p == 't')) {
      time = 1;
      p++;
    }
    if (*p < '0' || *p > '9') {
      temporal_range("invalid ISO duration");
    }
    double value = 0;
    do {
      value = value * 10 + (*p++ - '0');
    } while (*p >= '0' && *p <= '9');
    int fractional = *p == '.' || *p == ',';
    int64_t fraction = iso_fraction(&p);
    const char *letters = time ? "HMS" : "YMWD";
    const char *unit =
        *p ? strchr(letters, *p >= 'a' && *p <= 'z' ? *p - 'a' + 'A' : *p) : NULL;
    if (!unit || (fractional && (!time || p[1]))) {
      temporal_range("invalid duration unit");
    }
    int index = (int)(unit - letters) + (time ? 4 : 0);
    if (index <= last) {
      temporal_range("duration fields out of order");
    }
    d.fields[index] = value ? sign * value : 0;
    int64_t nanos = fraction * (temporal_sizes[index] / NS_SECOND);
    for (int i = index + 1; nanos && i < 10; i++) {
      d.fields[i] = sign * (nanos / temporal_sizes[i]);
      nanos %= temporal_sizes[i];
    }
    last = index;
    p++;
  }
  if (last < 0) {
    temporal_range("empty ISO duration");
  }
  duration_validate(&d);
  return d;
}

static TemporalDuration duration_fields_from(Value value, TemporalDuration d) {
  if (!object(value)) {
    type_error("expected a duration property bag");
  }
  /* ToTemporalPartialDurationRecord gets properties in alphabetical order. */
  static const int order[] = {3, 4, 8, 7, 5, 1, 9, 6, 2, 0};
  int supplied = 0;
  for (int j = 0; j < 10; j++) {
    int i = order[j];
    Value v = zx_get(value, duration_fields[i]);
    if (!absent(v)) {
      d.fields[i] = number_of(v) + 0.0;
      supplied = 1;
    }
  }
  if (!supplied) {
    type_error("duration fields are required");
  }
  duration_validate(&d);
  return d;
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

static IsoDate iso_add_months(IsoDate start, int64_t months) {
  int64_t index = start.year * 12 + start.month - 1 + months;
  int64_t year = index / 12 - (index % 12 < 0);
  if (year < -271821 || year > 275760) {
    temporal_range("duration outside the date range");
  }
  int month = (int)(index - year * 12 + 1), last = iso_days((int)year, month);
  IsoDate date = {(int)year, month, start.day < last ? start.day : last};
  iso_validate(date);
  return date;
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
  end.date =
      iso_add_months(start.date, (int64_t)d->fields[0] * 12 + (int64_t)d->fields[1]);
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
      /* Nonzero spans use adjacent local times to measure fractional days. */
      if (sign && unit >= 0 && unit <= 3) {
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

static Value duration_total(const TemporalDuration *d, Value options) {
  DurationRelative relative =
      duration_relative(zxv_is_string(options) ? zx_undefined() : options);
  int unit = temporal_required_unit(options, "unit");
  Span nanos = duration_relative_ns(d, relative, unit);
  if (unit == 3 && relative.zoned && relative.start.region) {
    IsoTime start = relative.start, end = start;
    end.date = iso_date(iso_day(start.date) + nanos.days);
    iso_shift(&end, nanos.ns - start.offset * NS_SECOND);
    iso_project(&end);
    int direction = span_sign(nanos) < 0 ? -1 : 1;
    int64_t rest;
    int days = duration_whole_days(start, end, direction, &rest);
    IsoTime anchor = duration_day_anchor(start, days);
    IsoTime next = duration_day_anchor(start, days + direction);
    int64_t length = direction * iso_elapsed(anchor, next);
    if (length <= 0) {
      temporal_range("invalid calendar day length");
    }
    SpanCount count = {0, (uint64_t)abs(days)};
    return zxv_number(direction * span_ratio(count, direction * rest, length) + 0.0);
  }
  if (unit >= 2) {
    SpanQuotient parts = span_divide(nanos, temporal_sizes[unit]);
    return zxv_number(
        parts.sign * span_ratio(parts.quotient, parts.remainder, temporal_sizes[unit]) +
        0.0);
  }
  IsoDate start = relative.start.date;
  int sign = duration_sign(d);
  if (!sign) {
    return zxv_number(0);
  }
  IsoDate destination = iso_date(iso_day(start) + nanos.days);
  int step = unit == 0 ? 12 : 1;
  int whole =
      ((destination.year - start.year) * 12 + destination.month - start.month) / step;
  int anchor = iso_day(iso_add_months(start, whole * step)) - iso_day(start);
  if (sign * span_sign(span_add(nanos, span_of(-(int64_t)anchor, 0))) < 0) {
    whole -= sign;
    anchor = iso_day(iso_add_months(start, whole * step)) - iso_day(start);
  }
  int next = iso_day(iso_add_months(start, (whole + sign) * step)) - iso_day(start);
  Span rest = span_magnitude(span_add(nanos, span_of(-(int64_t)anchor, 0)));
  SpanCount count = {0, (uint64_t)abs(whole)};
  return zxv_number(sign * span_ratio(count, (uint64_t)(rest.days * NS_DAY + rest.ns),
                                      (uint64_t)abs(next - anchor) * NS_DAY) +
                    0.0);
}
