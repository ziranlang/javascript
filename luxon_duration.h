/* Luxon 3.6.1 (MIT) defines pairwise calendar conversions. Reuse the
 * JavaScript date adapter's unit names, padding and bound method ABI. */
static const char *const dur_names[] = {"years",   "quarters", "months",
                                        "weeks",   "days",     "hours",
                                        "minutes", "seconds",  "milliseconds"};
static const char *const dur_single[] = {"year",   "quarter", "month",
                                         "week",   "day",     "hour",
                                         "minute", "second",  "millisecond"};

static int dur_index(Value v) {
  if (zxv_value_type(v) != ZXV_STRING) {
    return -1;
  }
  v = zx_method(v, "toLowerCase");
  for (int i = 0; i < 9; i++) {
    if (zx_equal(v, dur_names[i]) || zx_equal(v, dur_single[i])) {
      return i;
    }
  }
  return -1;
}

static double dur_ratio(int i, int j, int precise) {
  static const double ms[] = {365. * 86400000, 91. * 86400000, 30. * 86400000,
                              604800000,       86400000,       3600000,
                              60000,           1000,           1};
  static const double months[] = {12, 3, 1};
  static const double weeks[] = {52, 13, 4};
  if (j < 3) {
    return months[i] / months[j];
  }
  if (i < 3) {
    if (precise) {
      return (146097. / 4800) * months[i] * 86400000 / ms[j];
    }
    if (j == 3) {
      return weeks[i];
    }
  }
  return ms[i] / ms[j];
}

static double dur_ms(double *v, int precise) {
  double n = v[8];
  for (int i = 7; i >= 0; i--) {
    n += v[i] * dur_ratio(i, 8, precise);
  }
  return n;
}

static void dur_normalize(double *v, int mask, int precise) {
  int sign = dur_ms(v, precise) < 0 ? -1 : 1, last = -1;
  for (int i = 8; i >= 0; i--) {
    if (mask & (1 << i)) {
      if (last >= 0) {
        double r = dur_ratio(i, last, precise),
               carry = sign * floor(sign * v[last] / r);
        v[i] += carry;
        v[last] -= carry * r;
      }
      last = i;
    }
  }
  last = -1;
  for (int i = 0; i < 9; i++) {
    if (mask & (1 << i)) {
      if (last >= 0) {
        double frac = fmod(v[last], 1);
        v[last] -= frac;
        v[i] += frac * dur_ratio(last, i, precise);
      }
      last = i;
    }
  }
}

/* Keep fractions until the next requested unit, so a year can become
 * twelve months or 365 days depending on the requested representation. */
static void dur_shift(double *v, int mask, int precise) {
  int last = -1;
  double rest = 0;
  for (int i = 0; i < 9; i++) {
    if (mask & (1 << i)) {
      double n = 0;
      for (int j = last < 0 ? 0 : last; j < i; j++) {
        n += (j == last ? rest : v[j]) * dur_ratio(j, i, precise);
        if (j != last) {
          v[j] = 0;
        }
      }
      n += v[i];
      v[i] = trunc(n);
      rest = (n * 1000 - v[i] * 1000) / 1000;
      last = i;
    }
  }
  if (last < 0) {
    return;
  }
  v[last] += rest;
  for (int i = last + 1; i < 9; i++) {
    v[last] += v[i] / dur_ratio(last, i, precise);
    v[i] = 0;
  }
  dur_normalize(v, mask, precise);
}

static int dur_read(Value obj, double *v) {
  int mask = 0;
  if (zxv_value_type(obj) == ZXV_NUMBER) {
    v[8] = zx_number(obj);
    return 256;
  }
  if (marked(obj, "isLuxonDuration")) {
    obj = zx_get(obj, "values");
  }
  for (int i = 0; i < 9; i++) {
    Value x = zx_get(obj, dur_names[i]);
    if (missing(x)) {
      x = zx_get(obj, dur_single[i]);
    }
    if (!missing(x) && zxv_value_type(x) != ZXV_NULL) {
      v[i] = zx_number(x);
      mask |= 1 << i;
    }
  }
  return mask;
}

static Value dur_record(double *v, int mask) {
  Value out = zx_object();
  for (int i = 0; i < 9; i++) {
    if (mask & (1 << i)) {
      zx_set(out, dur_names[i], v[i]);
    }
  }
  return out;
}

static Value dur_iso(double *v) {
  Value out = zx("P");
  const char *const labels[] = {"Y", "", "M", "W", "D", "H", "M", "S"};
  for (int i = 0; i < 8; i++) {
    if (i == 1) {
      continue;
    }
    if (i == 5 && (v[5] || v[6] || v[7] || v[8])) {
      out = zx_method(out, "concat", "T");
    }
    if (v[i] || (i == 2 && v[1]) || (i == 7 && v[8])) {
      double n = i == 2   ? v[2] + 3 * v[1]
                 : i == 7 ? floor((v[7] + v[8] / 1000) * 1000 + .5) / 1000
                          : v[i];
      out = zx_method(out, "concat", n, labels[i]);
    }
  }
  return zx_equal(out, "P") ? zx("PT0S") : out;
}

static Value dur_time(double n, Value opts) {
  if (missing(opts)) {
    opts = zx_object();
  }
  if (n < 0 || n >= 86400000) {
    return zx_null();
  }
  n = floor(n);
  const char *sep = zx_equal(zx_get(opts, "format"), "basic") ? "" : ":";
  Value s = zx_method(zx(zx_truth(zx_get(opts, "includePrefix")) ? "T" : ""), "concat",
                      padded(floor(n / 3600000), 2), sep,
                      padded(fmod(floor(n / 60000), 60), 2));
  if (fmod(n, 60000) || !zx_truth(zx_get(opts, "suppressSeconds"))) {
    s = zx_method(s, "concat", sep, padded(fmod(floor(n / 1000), 60), 2));
    if (fmod(n, 1000) || !zx_truth(zx_get(opts, "suppressMilliseconds"))) {
      s = zx_method(s, "concat", ".", padded(fmod(n, 1000), 3));
    }
  }
  return s;
}

static int dur_token(int c) {
  const char *tokens = "y MwdhmsS";
  for (int i = 0; i < 9; i++) {
    if (i != 1 && tokens[i] == c) {
      return i;
    }
  }
  return -1;
}

static Value dur_format(double *v, Value fmt, Value opts, int precise) {
  if (missing(opts)) {
    opts = zx_object();
  }
  int mask = 0;
  Value out = zx("");
  for (int pass = 0; pass < 2; pass++) {
    int quote = 0;
    for (int i = 0; i < zx_length(fmt);) {
      int start = i, c = zxv_char_code(fmt, i++);
      if (c == '\'') {
        quote = !quote;
        continue;
      }
      int k = quote ? -1 : dur_token(c);
      if (k < 0) {
        if (pass) {
          out = zx_method(out, "concat", zx_method(fmt, "charAt", start));
        }
        continue;
      }
      while (i < zx_length(fmt) && zxv_char_code(fmt, i) == c) {
        i++;
      }
      mask |= 1 << k;
      if (pass) {
        double n = v[k];
        if (!zx_equal(zx_get(opts, "floor"), zx_bool(0)) &&
            !zx_equal(zx_get(opts, "round"), zx_bool(0))) {
          n = floor(n);
        }
        out = zx_method(out, "concat", n < 0 ? "-" : "", padded(fabs(n), i - start));
      }
    }
    if (!pass) {
      dur_shift(v, mask, precise);
    }
  }
  return out;
}

static Value dur_human(double *v, int mask, Value opts) {
  if (missing(opts)) {
    opts = zx_object();
  }
  Value out = zx("");
  int count = 0;
  for (int i = 0; i < 9; i++) {
    if (mask & (1 << i)) {
      int last = !(mask >> (i + 1));
      const char *sep = count ? ", " : "";
      if (count && last && zx_equal(zx_get(opts, "listStyle"), "long")) {
        sep = count > 1 ? ", and " : " and ";
      }
      out = zx_method(out, "concat", sep, v[i], " ",
                      fabs(v[i]) == 1 ? dur_single[i] : dur_names[i]);
      count++;
    }
  }
  return out;
}

static Value dur_make(Value fields, Value opts, Value reason, Value explanation);

static Value dur_method(Value ctx, Value args) {
  Value self = zx_get(ctx, 0), op = zx_get(ctx, 1), a = zx_get(args, 0),
        b = zx_get(args, 1);
  int valid = zx_truth(zx_get(self, "isValid")),
      precise = zx_equal(zx_get(self, "conversionAccuracy"), "longterm");
  double v[9] = {0};
  int mask = dur_read(self, v);
  if (zx_equal(op, "toObject")) {
    return dur_record(v, mask);
  }
  if (zx_equal(op, "toMillis") || zx_equal(op, "valueOf")) {
    return zx(valid ? dur_ms(v, precise) : NAN);
  }
  if (zx_equal(op, "toISO") || zx_equal(op, "toJSON") || zx_equal(op, "toString")) {
    return valid ? dur_iso(v) : zx_null();
  }
  if (zx_equal(op, "toISOTime")) {
    return valid ? dur_time(dur_ms(v, precise), a) : zx_null();
  }
  if (zx_equal(op, "toFormat")) {
    return valid ? dur_format(v, a, b, precise) : zx("Invalid Duration");
  }
  if (zx_equal(op, "toHuman")) {
    return valid ? dur_human(v, mask, a) : zx("Invalid Duration");
  }
  if (zx_equal(op, "get") || zx_equal(op, "as")) {
    int k = dur_index(a);
    if (!valid || k < 0) {
      return zx(NAN);
    }
    if (zx_equal(op, "as")) {
      dur_shift(v, 1 << k, precise);
    }
    return zx(v[k]);
  }
  if (zx_equal(op, "equals")) {
    if (!valid || !marked(a, "isLuxonDuration") || !zx_truth(zx_get(a, "isValid")) ||
        !zx_equal(zx_get(a, "locale"), zx_get(self, "locale")) ||
        !zx_equal(zx_get(a, "numberingSystem"), zx_get(self, "numberingSystem"))) {
      return zx_bool(0);
    }
    for (int i = 0; i < 9; i++) {
      if (v[i] != zx_number(zx_get(a, dur_names[i]))) {
        return zx_bool(0);
      }
    }
    return zx_bool(1);
  }
  if (!valid) {
    return self;
  }
  Value options = self;
  if (zx_equal(op, "reconfigure")) {
    options = zx_object();
    const char *keys[] = {"locale", "numberingSystem", "conversionAccuracy"};
    for (int i = 0; i < 3; i++) {
      Value x = zx_get(a, keys[i]);
      zx_set(options, keys[i], missing(x) ? zx_get(self, keys[i]) : x);
    }
  } else if (zx_equal(op, "normalize")) {
    dur_normalize(v, mask, precise);
  } else if (zx_equal(op, "shiftTo") || zx_equal(op, "shiftToAll") ||
             zx_equal(op, "rescale")) {
    int rescale = zx_equal(op, "rescale");
    if (rescale) {
      dur_normalize(v, mask, precise);
    }
    mask = 511 - 2;
    if (zx_equal(op, "shiftTo")) {
      mask = 0;
      for (int i = 0; i < zx_length(args); i++) {
        int k = dur_index(zx_get(args, i));
        if (k >= 0) {
          mask |= 1 << k;
        }
      }
      if (!mask) {
        return self;
      }
    }
    dur_shift(v, mask, precise);
    if (rescale) {
      for (int i = 0; i < 9; i++) {
        if (!v[i]) {
          mask &= ~(1 << i);
        }
      }
    }
  } else if (zx_equal(op, "negate") || zx_equal(op, "mapUnits")) {
    for (int i = 0; i < 9; i++) {
      if (mask & (1 << i)) {
        v[i] =
            zx_equal(op, "negate") ? -v[i] : zx_number(zx_call(a, v[i], dur_names[i]));
      }
    }
  } else {
    double rhs[9] = {0};
    int bits = dur_read(a, rhs);
    mask |= bits;
    for (int i = 0; i < 9; i++) {
      if (bits & (1 << i)) {
        v[i] = zx_equal(op, "set") ? rhs[i]
                                   : v[i] + (zx_equal(op, "minus") ? -rhs[i] : rhs[i]);
      }
    }
  }
  return dur_make(dur_record(v, mask), options, zx_null(), zx_null());
}

static Value dur_make(Value fields, Value opts, Value reason, Value explanation) {
  Value self = zx_object();
  double v[9] = {0};
  int mask = dur_read(fields, v), valid = zxv_value_type(reason) == ZXV_NULL;
  zx_set(self, "values", dur_record(v, mask));
  zx_set(self, "isLuxonDuration", zx_bool(1));
  zx_set(self, "isValid", zx_bool(valid));
  zx_set(self, "invalidReason", reason);
  zx_set(self, "invalidExplanation", explanation);
  Value loc = zx_get(opts, "locale"), nums = zx_get(opts, "numberingSystem");
  zx_set(self, "locale", !valid ? zx_null() : missing(loc) ? zx("en-US") : loc);
  zx_set(self, "numberingSystem", !valid || missing(nums) ? zx_null() : nums);
  zx_set(self, "conversionAccuracy",
         zx_equal(zx_get(opts, "conversionAccuracy"), "longterm") ? "longterm"
                                                                  : "casual");
  for (int i = 0; i < 9; i++) {
    zx_set(self, dur_names[i], valid ? v[i] : NAN);
  }
  static const char *const methods[] = {
      "toObject",    "toMillis",  "valueOf", "toISO",      "toJSON",  "toString",
      "toISOTime",   "toFormat",  "toHuman", "get",        "as",      "equals",
      "reconfigure", "normalize", "shiftTo", "shiftToAll", "rescale", "negate",
      "mapUnits",    "set",       "plus",    "minus"};
  for (int i = 0; i < 22; i++) {
    zx_set(self, methods[i], zxv_bind_method(dur_method, zx_list(self, methods[i])));
  }
  return self;
}

static Value lux_duration(Value fields) {
  return dur_make(fields, zx_object(), zx_null(), zx_null());
}

static int dur_char(Value s, int i) {
  return i < zx_length(s) ? zxv_char_code(s, i) : 0;
}

static int dur_digit(int c) {
  return c >= '0' && c <= '9';
}

static int dur_parse(Value s, int clock, double *v) {
  int i = 0, mask = 0, time = clock, last = -1, sign = 1;
  if (clock) {
    if (dur_char(s, i) == 'T') {
      i++;
    }
  } else {
    if (dur_char(s, i) == '-') {
      sign = -1;
      i++;
    }
    if (dur_char(s, i++) != 'P') {
      return -1;
    }
  }
  while (i < zx_length(s)) {
    if (!time && dur_char(s, i) == 'T') {
      time = 1;
      i++;
      if (i == zx_length(s)) {
        break;
      }
    }
    int neg = !clock && dur_char(s, i) == '-';
    if (neg) {
      i++;
    }
    int start = i;
    double n = 0;
    while (dur_digit(dur_char(s, i)) && (!clock || i - start < 2)) {
      n = n * 10 + dur_char(s, i++) - '0';
    }
    if (i == start || (clock && i - start != 2)) {
      return -1;
    }
    int frac = 0, digits = 0;
    if (dur_char(s, i) == '.' || dur_char(s, i) == ',') {
      i++;
      while (dur_digit(dur_char(s, i))) {
        if (digits < 3) {
          frac = frac * 10 + dur_char(s, i) - '0';
        }
        digits++;
        i++;
      }
      if (!digits) {
        return -1;
      }
      for (int j = digits; j < 3; j++) {
        frac *= 10;
      }
    }
    int k;
    if (clock) {
      k = last < 0 ? 5 : last + 1;
      if (dur_char(s, i) == ':') {
        i++;
        if (i == zx_length(s)) {
          return -1;
        }
      }
    } else {
      int c = dur_char(s, i++);
      k = time ? (c == 'H'   ? 5
                  : c == 'M' ? 6
                  : c == 'S' ? 7
                             : -1)
               : (c == 'Y'   ? 0
                  : c == 'M' ? 2
                  : c == 'W' ? 3
                  : c == 'D' ? 4
                             : -1);
    }
    if (k <= last || k > 7 || (digits && k != 7)) {
      return -1;
    }
    last = k;
    v[k] = sign * (neg ? -n : n);
    mask |= 1 << k;
    if (digits) {
      v[8] = sign * (neg ? -frac : frac);
      mask |= 256;
    }
  }
  return clock && !mask ? -1 : mask;
}

static Value dur_factory(Value op, Value args) {
  Value a = zx_get(args, 0), b = zx_get(args, 1);
  if (zx_equal(op, "isDuration")) {
    return zx_bool(marked(a, "isLuxonDuration"));
  }
  if (zx_equal(op, "normalizeUnit")) {
    int i = dur_index(a);
    return i < 0 ? zx_undefined() : zx(dur_names[i]);
  }
  if (zx_equal(op, "invalid")) {
    return dur_make(zx_object(), zx_object(), a, missing(b) ? zx_null() : b);
  }
  if (zx_equal(op, "fromDurationLike") && marked(a, "isLuxonDuration")) {
    return a;
  }
  if (zx_equal(op, "fromISO") || zx_equal(op, "fromISOTime")) {
    double v[9] = {0};
    int clock = zx_equal(op, "fromISOTime"), mask = dur_parse(a, clock, v);
    if (mask < 0) {
      return dur_make(
          zx_object(), zx_object(), zx("unparsable"),
          zx_method(zx("the input \""), "concat", a, "\" can't be parsed as ISO 8601"));
    }
    a = dur_record(v, mask);
  }
  if (missing(a)) {
    a = zx_object();
  }
  return missing(b) ? lux_duration(a) : dur_make(a, b, zx_null(), zx_null());
}

static Value lux_duration_init(void) {
  Value api = zx_object();
  static const char *const names[] = {"fromObject",    "fromMillis",       "fromISO",
                                      "fromISOTime",   "fromDurationLike", "invalid",
                                      "normalizeUnit", "isDuration"};
  for (int i = 0; i < 8; i++) {
    zx_set(api, names[i], zxv_bind_method(dur_factory, zx(names[i])));
  }
  return api;
}
