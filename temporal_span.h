#define NS_SECOND INT64_C(1000000000)
#define NS_MINUTE (60 * NS_SECOND)
#define NS_HOUR (60 * NS_MINUTE)
#define NS_DAY (24 * NS_HOUR)

/* Exact nanosecond totals beyond 64 bits: whole days, and nanoseconds of the
 * same sign that make up less than a day. */
typedef struct {
  int64_t days, ns;
} Span;

/* The value high * 2^64 + low. */
typedef struct {
  uint64_t high, low;
} SpanCount;

typedef struct {
  SpanCount quotient;
  uint64_t remainder;
  int sign;
} SpanQuotient;

static Span span_of(int64_t days, int64_t ns) {
  days += ns / NS_DAY;
  ns %= NS_DAY;
  if (days > 0 && ns < 0) {
    days--;
    ns += NS_DAY;
  } else if (days < 0 && ns > 0) {
    days++;
    ns -= NS_DAY;
  }
  Span span = {days, ns};
  return span;
}

static Span span_add(Span a, Span b) {
  return span_of(a.days + b.days, a.ns + b.ns);
}

static Span span_negate(Span a) {
  Span span = {-a.days, -a.ns};
  return span;
}

static int span_sign(Span a) {
  int64_t part = a.days ? a.days : a.ns;
  return (part > 0) - (part < 0);
}

static Span span_magnitude(Span a) {
  return span_sign(a) < 0 ? span_negate(a) : a;
}

static int span_compare(Span a, Span b) {
  return span_sign(span_add(a, span_negate(b)));
}

/* COUNT whole units of SIZE nanoseconds. The remainder of a division of
 * integral doubles is exact, and rounding restores the exact quotient. */
static Span span_from(double count, int64_t size) {
  if (size >= NS_DAY) {
    return span_of((int64_t)count * (size / NS_DAY), 0);
  }
  double units = (double)(NS_DAY / size);
  double rest = fmod(count, units);
  return span_of((int64_t)round((count - rest) / units), (int64_t)rest * size);
}

/* The magnitude of A divided by SIZE, one bit of the day count at a time.
 * SIZE is at most the largest whole number of days below 2^63 ns. */
static SpanQuotient span_divide(Span a, int64_t size) {
  SpanQuotient out = {{0, 0}, 0, span_sign(a)};
  uint64_t step = (uint64_t)size, rest = 0;
  a = span_magnitude(a);
  uint64_t days = (uint64_t)a.days;
  for (int bit = 63; bit >= 0; bit--) {
    out.quotient.high = out.quotient.high << 1 | out.quotient.low >> 63;
    out.quotient.low <<= 1;
    rest <<= 1;
    if (days >> bit & 1) {
      rest += (uint64_t)NS_DAY;
    }
    uint64_t low = out.quotient.low + rest / step;
    out.quotient.high += low < out.quotient.low;
    out.quotient.low = low;
    rest %= step;
  }
  rest += (uint64_t)a.ns;
  uint64_t low = out.quotient.low + rest / step;
  out.quotient.high += low < out.quotient.low;
  out.quotient.low = low;
  out.remainder = rest % step;
  return out;
}

/* COUNT + REST / SIZE as the nearest double: 64 significant bits, the lowest
 * of which also stands for everything below it, round only once. */
static double span_ratio(SpanCount count, uint64_t rest, uint64_t size) {
  int exponent = 0;
  if (!count.high && !count.low && !rest) {
    return 0;
  }
  int lost = 0;
  while (count.high) {
    lost |= (int)(count.low & 1);
    count.low = count.low >> 1 | count.high << 63;
    count.high >>= 1;
    exponent++;
  }
  while (!exponent && !(count.low >> 63)) {
    rest <<= 1;
    int bit = rest >= size;
    rest -= bit ? size : 0;
    count.low = count.low << 1 | (uint64_t)bit;
    exponent--;
    if (exponent < 0) {
      while (!(count.low >> 63)) {
        rest <<= 1;
        bit = rest >= size;
        rest -= bit ? size : 0;
        count.low = count.low << 1 | (uint64_t)bit;
        exponent--;
      }
    }
  }
  count.low |= (uint64_t)(lost || rest);
  return ldexp((double)count.low, exponent);
}

/* The decimal digits of A in nanoseconds. */
static const char *span_text(Span a, char text[48]) {
  SpanQuotient parts = span_divide(a, NS_SECOND);
  snprintf(text, 48, "%s%llu%09llu", parts.sign < 0 ? "-" : "",
           (unsigned long long)parts.quotient.low, (unsigned long long)parts.remainder);
  return text;
}

/* Temporal and Intl.DurationFormat use the same duration record, property
 * order and exact bound on the total number of nanoseconds. */
typedef struct {
  double fields[10];
} TemporalDuration;

static const char *const duration_fields[] = {
    "years",   "months",  "weeks",        "days",         "hours",
    "minutes", "seconds", "milliseconds", "microseconds", "nanoseconds"};
static const int64_t temporal_sizes[] = {
    0, 0, 7 * NS_DAY, NS_DAY, NS_HOUR, NS_MINUTE, NS_SECOND, 1000000, 1000, 1};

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
      range_error(zx("invalid duration component"));
    }
  }
  /* The exclusive upper bound is 2^53 seconds, including subsecond fields. */
  int64_t seconds = INT64_C(1) << 53;
  Span limit = {seconds / 86400, seconds % 86400 * NS_SECOND};
  if (span_compare(span_magnitude(duration_ns(d, 3)), limit) >= 0) {
    range_error(zx("duration exceeds the supported time range"));
  }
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
      d.fields[i] = to_number(v, primitive_key) + 0.0;
      if (!isfinite(d.fields[i]) || trunc(d.fields[i]) != d.fields[i]) {
        range_error(zx("expected an integral duration field"));
      }
      supplied = 1;
    }
  }
  if (!supplied) {
    type_error("duration fields are required");
  }
  duration_validate(&d);
  return d;
}

enum { TEXT_LIMIT = 1024 };

static void temporal_range(const char *message) {
  zxv_throw(zxv_range_error(zx(message)));
}

static const char *temporal_ascii(Value value, char *text, unsigned capacity) {
  if (!zxv_is_string(value)) {
    type_error("Temporal requires a string");
  }
  unsigned length = (unsigned)zx_length(value);
  if (length >= capacity || length >= TEXT_LIMIT) {
    temporal_range("Temporal input too long");
  }
  unsigned short units[TEXT_LIMIT];
  zxv_unit_data(value, units, length);
  for (unsigned i = 0; i < length; i++) {
    if (!units[i] || units[i] > 127) {
      temporal_range("invalid ISO character");
    }
    text[i] = (char)units[i];
  }
  text[length] = 0;
  return text;
}

static int64_t iso_fraction(const char **p) {
  int64_t fraction = 0;
  if (**p == '.' || **p == ',') {
    (*p)++;
    int digits = 0;
    while (**p >= '0' && **p <= '9') {
      if (++digits > 9) {
        temporal_range("more than nine fractional digits");
      }
      fraction = fraction * 10 + *(*p)++ - '0';
    }
    if (!digits) {
      temporal_range("missing fractional digits");
    }
    while (digits++ < 9) {
      fraction *= 10;
    }
  }
  return fraction;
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
