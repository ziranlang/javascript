/* Half-open ranges. Keep the original DateTime endpoints (including their
 * zones) during set operations, comparing only the represented instants. */
static Value lux_interval(Value a, Value b);

static double iv_ms(Value d) {
  return zx_number(zx_method(d, "valueOf"));
}

static Value iv_start(Value i) {
  return zx_get(i, "start");
}

static Value iv_end(Value i) {
  return zx_get(i, "end");
}

static int iv_valid(Value i) {
  return marked(i, "isValid");
}

static Value iv_invalid(Value reason, Value explanation) {
  return zx_props("isLuxonInterval", zx_bool(1), "isValid", zx_bool(0), "invalidReason",
                  reason, "invalidExplanation",
                  missing(explanation) ? zx_null() : explanation, "start", zx_null(),
                  "end", zx_null(), "lastDateTime", zx_null());
}

static void iv_insert(Value points, Value point) {
  int i = zx_length(points);
  double t = iv_ms(point);
  while (i > 0 && iv_ms(zx_get(points, i - 1)) > t) {
    zx_set(points, i, zx_get(points, i - 1));
    i--;
  }
  zx_set(points, i, point);
}

/* Sweep unique endpoints. Union keeps positive coverage, exclusive-or
 * keeps exactly one interval, difference clips exclusions to the source. */
static Value iv_ranges(Value list, int mode, Value a, Value b) {
  Value points = zx_array(), out = zx_array();
  if (mode == 2) {
    iv_insert(points, a);
    iv_insert(points, b);
  }
  for (int j = 0; j < zx_length(list); j++) {
    Value i = zx_get(list, j);
    if (!iv_valid(i)) {
      continue;
    }
    iv_insert(points, iv_start(i));
    iv_insert(points, iv_end(i));
  }
  Value open = zx_undefined();
  for (int j = 0; j < zx_length(points); j++) {
    Value point = zx_get(points, j);
    double t = iv_ms(point);
    if (j && iv_ms(zx_get(points, j - 1)) == t) {
      continue;
    }
    int active = 0;
    for (int n = 0; n < zx_length(list); n++) {
      Value i = zx_get(list, n);
      if (iv_valid(i) && iv_ms(iv_start(i)) <= t && t < iv_ms(iv_end(i))) {
        active++;
      }
    }
    int keep = mode == 2   ? t >= iv_ms(a) && t < iv_ms(b) && !active
               : mode == 1 ? active == 1
                           : active > 0;
    if (keep && missing(open)) {
      open = point;
    }
    if (!keep && !missing(open)) {
      zxv_append(out, lux_interval(open, point));
      open = zx_undefined();
    }
  }
  return out;
}

static Value iv_split(Value a, Value b, Value args, int mode) {
  Value out = zx_array(), start = a, step = zx_get(args, 0);
  double end = iv_ms(b);
  if (mode == 0) {
    Value points = zx_array();
    for (int j = 0; j < zx_length(args); j++) {
      Value p = zx_get(args, j);
      if (iv_ms(p) >= iv_ms(a) && iv_ms(p) < end) {
        iv_insert(points, p);
      }
    }
    for (int j = 0; j < zx_length(points); j++) {
      Value p = zx_get(points, j);
      zxv_append(out, lux_interval(start, p));
      start = p;
    }
    if (iv_ms(start) < end) {
      zxv_append(out, lux_interval(start, b));
    }
    return out;
  }
  if (mode == 2) {
    if (!(zx_number(step) > 0)) {
      return out;
    }
    step = zx((end - iv_ms(a)) / zx_number(step));
  }
  for (int n = 1; iv_ms(start) < end; n++) {
    Value scaled;
    if (zxv_value_type(step) == ZXV_NUMBER) {
      scaled = zx(zx_number(step) * n);
    } else {
      scaled = zx_object();
      for (int k = 0; k <= MS; k++) {
        zx_set(scaled, plurals[k], quantity(step, plurals[k], units[k]) * n);
      }
      zx_set(scaled, "weeks", quantity(step, "weeks", "week") * n);
      zx_set(scaled, "quarters", quantity(step, "quarters", "quarter") * n);
    }
    Value next = zx_method(a, "plus", scaled);
    if (!(iv_ms(next) > iv_ms(start))) {
      break;
    }
    if (iv_ms(next) >= end) {
      next = b;
    }
    zxv_append(out, lux_interval(start, next));
    start = next;
  }
  return out;
}

static Value iv_method(Value ctx, Value args) {
  Value a = zx_get(ctx, 0), b = zx_get(ctx, 1), op = zx_get(ctx, 2),
        v = zx_get(args, 0);
  double left = iv_ms(a), right = iv_ms(b);
#define IV(NAME) zx_equal(op, NAME)
  if (IV("isEmpty")) {
    return zx_bool(left == right);
  }
  if (IV("contains")) {
    return zx_bool(left <= iv_ms(v) && iv_ms(v) < right);
  }
  if (IV("isAfter")) {
    return zx_bool(left > iv_ms(v));
  }
  if (IV("isBefore")) {
    return zx_bool(right <= iv_ms(v));
  }
  if (IV("hasSame")) {
    return zx_bool(left == right ||
                   zx_truth(zx_method(zx_method(b, "minus", 1), "hasSame", a, v)));
  }
  if (IV("length") || IV("toDuration") || IV("count")) {
    if (missing(v)) {
      v = zx("milliseconds");
    }
    if (IV("count")) {
      Value x = zx_method(a, "startOf", v), y = zx_method(b, "startOf", v);
      return zx(floor(zx_number(zx_method(zx_method(y, "diff", x, v), "get", v))) +
                (iv_ms(y) != right));
    }
    Value dur = zx_method(b, "diff", a, v);
    return IV("toDuration") ? dur : zx_method(dur, "get", v);
  }
  if (IV("set")) {
    return lux_interval(option(v, "start", a), option(v, "end", b));
  }
  if (IV("mapEndpoints")) {
    return lux_interval(zxv_call1(v, a), zxv_call1(v, b));
  }
  if (IV("splitAt") || IV("splitBy") || IV("divideEqually")) {
    return iv_split(a, b, args, IV("splitAt") ? 0 : IV("splitBy") ? 1 : 2);
  }
  if (IV("difference")) {
    return iv_ranges(args, 2, a, b);
  }
  if (IV("toString")) {
    return zx_method(zx("["), "concat", zx_method(a, "toISO"), " – ",
                     zx_method(b, "toISO"), ")");
  }
  if (IV("toFormat")) {
    return zx_method(zx_method(a, "toFormat", v), "concat",
                     option(zx_get(args, 1), "separator", zx(" – ")),
                     zx_method(b, "toFormat", v));
  }
  if (IV("toLocaleString")) {
    return zx_method(dt_formatter(option(zx_get(args, 1), "locale", zx("en-US")), v,
                                  marked(a, "isOffsetFixed")),
                     "formatRange", left, right);
  }
  if (IV("toISO") || IV("toISODate") || IV("toISOTime")) {
    return zx_method(zxv_call0(zx_get(a, op)), "concat", "/", zxv_call0(zx_get(b, op)));
  }
  Value c = iv_start(v), d = iv_end(v);
  double other = iv_ms(c), until = iv_ms(d);
  if (IV("abutsStart")) {
    return zx_bool(right == other);
  }
  if (IV("abutsEnd")) {
    return zx_bool(left == until);
  }
  if (IV("overlaps")) {
    return zx_bool(left < until && right > other);
  }
  if (IV("engulfs")) {
    return zx_bool(left <= other && right >= until);
  }
  if (IV("equals")) {
    return zx_bool(zx_truth(zx_method(a, "equals", c)) &&
                   zx_truth(zx_method(b, "equals", d)));
  }
  if (IV("intersection")) {
    return left >= until || right <= other
               ? zx_null()
               : lux_interval(left >= other ? a : c, right <= until ? b : d);
  }
  return lux_interval(left <= other ? a : c, right >= until ? b : d);
}

static Value lux_interval(Value a, Value b) {
  if (!iv_valid(a) || !iv_valid(b)) {
    return iv_invalid(
        zx(!iv_valid(a) ? "missing or invalid start" : "missing or invalid end"),
        zx_null());
  }
  if (iv_ms(a) > iv_ms(b)) {
    return iv_invalid(zx("end before start"), zx_null());
  }
  Value out = zx_props("isLuxonInterval", zx_bool(1), "isValid", zx_bool(1), "start", a,
                       "end", b, "invalidReason", zx_null(), "invalidExplanation",
                       zx_null(), "lastDateTime", zx_method(b, "minus", 1));
  static const char *const methods[] = {
      "abutsEnd",      "abutsStart", "contains",  "count",     "difference",
      "divideEqually", "engulfs",    "equals",    "hasSame",   "intersection",
      "isAfter",       "isBefore",   "isEmpty",   "length",    "mapEndpoints",
      "overlaps",      "set",        "splitAt",   "splitBy",   "toDuration",
      "toFormat",      "toISO",      "toISODate", "toISOTime", "toLocaleString",
      "toString",      "union"};
  for (int j = 0; j < sizeof(methods) / sizeof(methods[0]); j++) {
    zx_set(out, methods[j], zxv_bind_method(iv_method, zx_list(a, b, methods[j])));
  }
  return out;
}

static Value iv_factory(Value op, Value args) {
  Value a = zx_get(args, 0), b = zx_get(args, 1);
  if (IV("isInterval")) {
    return zx_bool(marked(a, "isLuxonInterval"));
  }
  if (IV("invalid")) {
    return iv_invalid(a, b);
  }
  if (IV("merge") || IV("xor")) {
    return iv_ranges(a, IV("xor"), zx_undefined(), zx_undefined());
  }
  if (IV("after")) {
    return lux_interval(a, zx_method(a, "plus", b));
  }
  if (IV("before")) {
    return lux_interval(zx_method(a, "minus", b), a);
  }
  if (IV("fromISO")) {
    Value pair = zx_method(a, "split", "/");
    if (zx_length(pair) != 2) {
      return iv_invalid(zx("unparsable"), zx_null());
    }
    Value x = zx_get(pair, 0), y = zx_get(pair, 1);
    int start_duration = zxv_char_code(x, 0) == 'P',
        end_duration = zxv_char_code(y, 0) == 'P';
    Value start = start_duration ? dur_factory(zx("fromISO"), zx_list(x))
                                 : create(zx(FROM_ISO), zx_list(x, b));
    Value end = end_duration ? dur_factory(zx("fromISO"), zx_list(y))
                             : create(zx(FROM_ISO), zx_list(y, b));
    if (start_duration && !end_duration) {
      return lux_interval(zx_method(end, "minus", start), end);
    }
    if (end_duration && !start_duration) {
      return lux_interval(start, zx_method(start, "plus", end));
    }
    return lux_interval(start, end);
  }
  return lux_interval(a, b);
}

#undef IV

static Value lux_interval_init(void) {
  Value api = zx_object();
  static const char *const names[] = {"fromDateTimes", "fromISO",    "invalid", "after",
                                      "before",        "isInterval", "merge",   "xor"};
  for (int i = 0; i < 8; i++) {
    zx_set(api, names[i], zxv_bind_method(iv_factory, zx(names[i])));
  }
  return api;
}
