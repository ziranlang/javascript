/* Luxon 3.6.1 (MIT) semantics over the same locale provider as locale_date.h.
 * ICU's ISO pattern supplies the historical offset including sub-minute seconds. */
enum { LZ_BASE, LZ_INVALID, LZ_FIXED, LZ_IANA, LZ_SYSTEM };

enum { LZ_PART = 2, LZ_LIKELY = 3, LZ_ZONE = 8, LZ_DATE = 13 };

static Value lux_settings, lz_protos, lz_cache, lz_utc, lz_system, lz_defaults;

static Value lux_zone(int utc) {
  return utc ? lz_utc : lz_system;
}

static Value lz_localized(Value locale, Value pattern, Value zone, double ts) {
  return zx_get(zxv_locale(LZ_DATE, zx_list(locale, pattern, zone, ts)), 0);
}

static int lz_valid(Value name) {
  return zxv_value_type(name) == ZXV_STRING && zx_length(name) > 0 &&
         !zx_equal(name, "Etc/Unknown") && !missing(zxv_locale(LZ_ZONE, zx_list(name)));
}

static Value lz_format(double n, Value style) {
  int narrow = zx_equal(style, "narrow"), tech = zx_equal(style, "techie");
  if (!narrow && !tech && !zx_equal(style, "short")) {
    zxv_throw(zxv_range_error(zx_join("Value format ", zx_text(style),
                                      " is out of range for property format")));
  }
  double m = floor(fmod(fabs(n), 60));
  Value h = padded(floor(fabs(n) / 60), narrow ? 1 : 2);
  return zx_join(n >= 0 ? "+" : "-", h,
                 narrow && !(m > 0)
                     ? zx("")
                     : zx_join(tech ? "" : ":", padded(m, narrow ? 1 : 2)));
}

static double lz_offset(Value zone, double ts) {
  if (!isfinite(ts) || fabs(ts) > 8640000000000000.0) {
    return NAN;
  }
  Value s = lz_localized(zx("en-US"), zx("xxxxx"), zone, ts);
  if (!zx_truth(s)) {
    return NAN;
  }
  double n = zx_number(zx_method(s, "slice", 1, 3)) * 60 +
             zx_number(zx_method(s, "slice", 4, 6));
  if (zx_length(s) > 6) {
    n += zx_number(zx_method(s, "slice", 7)) / 60;
  }
  return zx_char_code(s, 0) == '-' ? -n : n;
}

static Value lz_member(Value ctx, Value args) {
  int k = zx_number(zx_get(ctx, 0));
  Value key = zx_get(ctx, 1), self = zx_get(args, 0), arg = zx_get(args, 1),
        opts = zx_get(args, 2);
  if (zx_equal(key, "ianaName") && k != LZ_FIXED) {
    return zx_get(self, "name");
  }
  if (k == LZ_BASE) {
    zxv_throw(zxv_error(zx("Zone is an abstract class")));
    return zx_undefined();
  }
  static const char *const types[] = {"", "invalid", "fixed", "iana", "system"};
  if (zx_equal(key, "type")) {
    return zx(types[k]);
  }
  if (zx_equal(key, "isUniversal")) {
    return zx_bool(k == LZ_FIXED);
  }
  if (zx_equal(key, "isValid")) {
    return k == LZ_IANA ? zx_get(self, "valid") : zx_bool(k != LZ_INVALID);
  }
  double fixed = k == LZ_FIXED ? zx_number(zx_get(self, "fixed")) : 0;
  if (zx_equal(key, "equals")) {
    if (k == LZ_INVALID || !zx_equal(zx_get(arg, "type"), types[k])) {
      return zx_bool(0);
    }
    if (k == LZ_FIXED) {
      return zx_bool(zx_equal(zx_get(arg, "fixed"), zx_get(self, "fixed")));
    }
    return zx_bool(k == LZ_SYSTEM ||
                   zx_equal(zx_get(arg, "name"), zx_get(self, "name")));
  }
  if (zx_equal(key, "ianaName")) {
    return fixed ? zx_join("Etc/GMT", lz_format(-fixed, zx("narrow"))) : zx("Etc/UTC");
  }
  if (zx_equal(key, "name")) {
    if (k == LZ_FIXED) {
      return fixed ? zx_join("UTC", lz_format(fixed, zx("narrow"))) : zx("UTC");
    }
    if (k == LZ_SYSTEM) {
      Value name = zxv_locale(LZ_ZONE, zx_array());
      return zx_equal(name, "Etc/UTC") || zx_equal(name, "Etc/GMT") ? zx("UTC") : name;
    }
    return zx_get(self, "zoneName");
  }
  if (zx_equal(key, "offsetName")) {
    if (k == LZ_INVALID) {
      return zx_null();
    }
    if (k == LZ_FIXED) {
      return zx_get(self, "name");
    }
    Value loc = zx_get(opts, "locale"), style = zx_get(opts, "format");
    if (!zx_truth(style)) {
      return zx_null();
    }
    return lz_localized(zx_truth(loc) ? loc : zx("en-US"),
                        zx(zx_equal(style, "long") ? "zzzz" : "z"),
                        zx_get(self, "name"), zx_number(arg));
  }
  if (zx_equal(key, "formatOffset")) {
    return k == LZ_INVALID ? zx("")
                           : lz_format(zx_number(zx_method(self, "offset", arg)), opts);
  }
  if (k == LZ_INVALID) {
    return zx(NAN);
  }
  if (k == LZ_FIXED) {
    return zx_get(self, "fixed");
  }
  if (k == LZ_SYSTEM) {
    return zx(offset_minutes(date_of(arg), 0));
  }
  if (!zx_truth(zx_get(self, "valid"))) {
    zxv_throw(zxv_range_error(
        zx_join("Invalid time zone specified: ", zx_get(self, "name"))));
  }
  return zx(lz_offset(zx_get(self, "name"), zx_number(arg)));
}

static Value lz_make(int k, Value arg) {
  Value obj = zx_object();
  zxv_set_prototype(obj, zx_get(lz_protos, k));
  if (k == LZ_FIXED) {
    zx_set(obj, "fixed", arg);
  }
  if (k == LZ_INVALID || k == LZ_IANA) {
    zx_set(obj, "zoneName", arg);
  }
  if (k == LZ_IANA) {
    zx_set(obj, "valid", zx_bool(lz_valid(arg)));
  }
  return obj;
}

static Value lz_constructor(Value kind, Value args) {
  return lz_make(zx_number(kind), zx_get(args, 0));
}

static Value lz_iana(Value name) {
  Value item = zx_method(lz_cache, "get", name);
  if (missing(item)) {
    item = lz_make(LZ_IANA, name);
    zx_method(lz_cache, "set", name, item);
  }
  return item;
}

static Value lz_parse(Value s) {
  if (zxv_value_type(s) != ZXV_STRING) {
    return zx_null();
  }
  s = zx_method(s, "toLowerCase");
  if (!zx_equal(zx_method(s, "slice", 0, 3), "utc")) {
    return zx_null();
  }
  int len = zx_length(s);
  if (len == 3) {
    return lz_make(LZ_FIXED, zx(0));
  }
  int sign = zx_char_code(s, 3);
  if (sign != '-' && sign != '+') {
    return zx_null();
  }
  int end = len >= 8 ? len - 3 : len;
  if (end < 5 || end > 6 || (end != len && zx_char_code(s, end) != ':')) {
    return zx_null();
  }
  for (int i = 4; i < len; i++) {
    int c = zx_char_code(s, i);
    if (i != end && (c < '0' || c > '9')) {
      return zx_null();
    }
  }
  double n = zx_number(zx_method(s, "slice", 4, end)) * 60;
  if (end != len) {
    n += zx_number(zx_method(s, "slice", end + 1));
  }
  return lz_make(LZ_FIXED, zx(sign == '-' ? -n : n));
}

static Value lz_normalize(Value input, Value base) {
  if (missing(input) || zx_equal(input, zx_null())) {
    return base;
  }
  if (zxv_value_type(input) == ZXV_STRING) {
    Value s = zx_method(input, "toLowerCase");
    if (zx_equal(s, "default")) {
      return base;
    }
    if (zx_equal(s, "local") || zx_equal(s, "system")) {
      return lz_system;
    }
    if (zx_equal(s, "utc") || zx_equal(s, "gmt")) {
      return lz_utc;
    }
    Value fixed = lz_parse(s);
    return zx_truth(fixed) ? fixed : lz_iana(input);
  }
  if (zxv_value_type(input) == ZXV_NUMBER) {
    return zx_equal(input, 0) ? lz_utc : lz_make(LZ_FIXED, input);
  }
  if (zxv_value_type(input) == ZXV_OBJECT &&
      zxv_value_type(zx_get(input, "offset")) == ZXV_FUNCTION) {
    return input;
  }
  return lz_make(LZ_INVALID, input);
}

#include "luxon_zone_info.h"

static Value lux_zones_init(void) {
  Value exports = zx_object();
  lz_cache = zxv_new_map(zx_array());
  lz_protos = zx_array();
  static const char *const classes[] = {"Zone", "InvalidZone", "FixedOffsetZone",
                                        "IANAZone", "SystemZone"};
  static const char *const keys[] = {"type",         "name",    "ianaName",
                                     "isUniversal",  "isValid", "offsetName",
                                     "formatOffset", "offset",  "equals"};
  for (int k = 0; k <= LZ_SYSTEM; k++) {
    Value cls = zxv_bind(lz_constructor, zx(k)), proto = zx_object();
    zx_set(lz_protos, k, proto);
    if (k) {
      zxv_set_prototype(proto, zx_get(lz_protos, 0));
    }
    zx_set(cls, "prototype", proto);
    zxv_define_property(proto, zx("constructor"),
                        zx_props("value", cls, "configurable", 1, "writable", 1));
    for (int j = 0; j < 9; j++) {
      if (j == 2 && k && k != LZ_FIXED) {
        continue;
      }
      Value key = zx(keys[j]);
      Value fn = zxv_bind_receiver(lz_member, zx_list(k, key), key,
                                   zx(j < 5   ? 0
                                      : j < 7 ? 2
                                              : 1));
      zxv_define_property(
          proto, key,
          j < 5 ? zx_props("get", fn, "configurable", 1)
                : zx_props("value", fn, "configurable", 1, "writable", 1));
    }
    if (k == LZ_FIXED) {
      lz_utc = lz_make(k, zx(0));
      zx_set(cls, "utcInstance", lz_utc);
      lz_add(cls, "instance");
      lz_add(cls, "parseSpecifier");
    }
    if (k == LZ_IANA) {
      lz_add(cls, "create");
      lz_add(cls, "resetCache");
      lz_add(cls, "isValidZone");
      lz_add(cls, "isValidSpecifier");
    }
    if (k == LZ_SYSTEM) {
      lz_system = lz_make(k, zx_undefined());
      zx_set(cls, "instance", lz_system);
    }
    zx_set(exports, classes[k], cls);
  }
  lz_info_init(exports);
  return exports;
}
