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
