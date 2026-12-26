/* Temporal keeps local fields and an exact offset in seconds. TZif transitions
 * occur on integral UTC seconds. Keep fractional nanoseconds in IsoTime. */
#include "../time/tzif.h"

static Value temporal_zones;

static void invalid_zone(void) {
  temporal_range("invalid time zone data");
}

static Value temporal_zone_data(const char *id) {
  Value key = zx(id);
  Value zone = zxv_get(temporal_zones, key);
  if (!absent(zone) && zxv_value_type(zone) == ZXV_OBJECT &&
      zx_equal(zx_get(zone, "key"), key)) {
    return zone;
  }
  Value bytes = zxv_call1(zxv_native("time.zoneFile"), key);
  if (!zxv_is_string(bytes)) {
    Value canonical = zxv_locale(DATA_ZONE, zx_list(key));
    if (!absent(canonical)) {
      char buffer[128];
      const char *name = temporal_ascii(canonical, buffer, sizeof buffer);
      for (size_t i = 0; buffer[i]; i++) {
        if (buffer[i] >= 'A' && buffer[i] <= 'Z') {
          buffer[i] += 'a' - 'A';
        }
      }
      bytes = zxv_call1(zxv_native("time.zoneFile"), canonical);
      if (iso_identifier(id, name)) {
        key = canonical;
      }
    }
    if (!zxv_is_string(bytes)) {
      temporal_range("unknown time zone");
    }
  }
  zone = zx_props("key", key);
  load_tzif(zone, bytes);
  zxv_set(temporal_zones, key, zone);
  return zone;
}

static double iso_seconds(IsoTime t) {
  return iso_day(t.date) * 86400.0 + (double)(t.time / NS_SECOND);
}

static int iso_same_zone(IsoTime a, IsoTime b) {
  if (a.region || b.region) {
    if (a.region && b.region && zx_equal(a.zone, b.zone)) {
      return 1;
    }
    if (!(a.region || a.utc) || !(b.region || b.utc)) {
      return 0;
    }
    Value left =
        zxv_locale(DATA_ZONE, zx_list(a.utc ? zx("UTC") : zx_get(a.zone, "key")));
    Value right =
        zxv_locale(DATA_ZONE, zx_list(b.utc ? zx("UTC") : zx_get(b.zone, "key")));
    return !absent(left) && zx_equal(left, right);
  }
  return a.utc == b.utc && a.offset == b.offset;
}

/* The system clock supplies the current offset and zone name directly.
 * Read its transition table only when projecting another instant or wall time. */
static void iso_load_zone(IsoTime *t) {
  if (absent(zx_get(t->zone, "at"))) {
    char key[128];
    t->zone =
        temporal_zone_data(temporal_ascii(zx_get(t->zone, "key"), key, sizeof key));
  }
}

/* Project UTC fields into the selected zone. */
static void iso_project(IsoTime *t) {
  if (t->region) {
    iso_load_zone(t);
    t->offset = (int)zone_offset(&t->zone, iso_seconds(*t));
  }
  iso_shift(t, t->offset * NS_SECOND);
}

static int iso_minute_offset(int seconds) {
  return (seconds < 0 ? -1 : 1) * ((abs(seconds) + 30) / 60) * 60;
}

/* For gaps, subtracting the old offset advances the clock across the gap.
 * For folds, an explicit matching offset takes precedence over disambiguation. */
static void iso_wall(IsoTime *t, Value disambiguation, int supplied, int64_t ns,
                     Value mode, int match_minutes) {
  if (!t->region) {
    return;
  }
  if (supplied && named(mode, "use")) {
    iso_shift(t, -ns);
    iso_project(t);
    return;
  }
  iso_load_zone(t);
  double local = iso_seconds(*t), first, last;
  int count = ziran_zone_instants(local, zone_offset, &t->zone, &first, &last);
  if (supplied && !named(mode, "ignore")) {
    for (int i = 0; i < count; i++) {
      int off = (int)(local - (i ? last : first));
      if (ns == off * NS_SECOND ||
          (match_minutes && ns == iso_minute_offset(off) * NS_SECOND)) {
        t->offset = off;
        return;
      }
    }
    if (!named(mode, "prefer")) {
      temporal_range("time zone offset mismatch");
    }
  }
  if (count != 1 && named(disambiguation, "reject")) {
    temporal_range("ambiguous or missing local time");
  }
  if (count) {
    t->offset = (int)(local - (named(disambiguation, "later") ? last : first));
  } else {
    double side = named(disambiguation, "earlier") ? 86400 : -86400;
    iso_shift(t, -(int64_t)zone_offset(&t->zone, local + side) * NS_SECOND);
    iso_project(t);
  }
}

static void iso_compatible(IsoTime *t) {
  iso_wall(t, zx_undefined(), 0, 0, zx_undefined(), 0);
}

static void iso_midnight(IsoTime *t) {
  t->time = 0;
  iso_compatible(t);
  if (t->region && t->time) {
    double utc = iso_seconds(*t) - t->offset;
    double at = tz_transition(t->zone, utc + 1, 0);
    if (at == at) {
      iso_shift(t, ((int64_t)(at - utc) - t->offset) * NS_SECOND);
      iso_project(t);
    }
  }
}

static int64_t iso_elapsed(IsoTime a, IsoTime b) {
  return (iso_day(b.date) - iso_day(a.date)) * NS_DAY + b.time - a.time +
         (a.offset - b.offset) * NS_SECOND;
}
