/* Temporal keeps local fields and an exact offset in seconds. TZif transitions
 * occur on integral UTC seconds. Keep fractional nanoseconds in IsoTime. */
#include "../time/tzif.h"

static Value temporal_zones;

static void invalid_zone(void) {
  temporal_range("invalid time zone data");
}

#include "temporal_zone_ids.h"

static int temporal_fold(int c) {
  return c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c;
}

/* Look up the identifier itself. Its spelling, TZif file and identity for
 * ZonedDateTime.equals can all differ. */
static int temporal_zone_index(const char *id) {
  int low = 0, high = sizeof temporal_zone_ids / sizeof temporal_zone_ids[0];
  while (low < high) {
    int mid = low + (high - low) / 2;
    const char *name = temporal_zone_ids[mid].name;
    size_t i = 0;
    while (id[i] && temporal_fold(id[i]) == temporal_fold(name[i])) {
      i++;
    }
    int order = temporal_fold(id[i]) - temporal_fold(name[i]);
    if (order == 0) {
      return mid;
    }
    if (order < 0) {
      high = mid;
    } else {
      low = mid + 1;
    }
  }
  return -1;
}

static Value temporal_zone_data(const char *id) {
  int index = temporal_zone_index(id);
  if (index < 0) {
    temporal_range("unknown time zone");
  }
  Value key = zx(temporal_zone_ids[index].name);
  Value zone = zxv_get(temporal_zones, key);
  if (!absent(zone) && zxv_value_type(zone) == ZXV_OBJECT &&
      zx_equal(zx_get(zone, "key"), key)) {
    return zone;
  }
  const char *file = temporal_zone_ids[temporal_zone_ids[index].file].name;
  Value bytes = zxv_call1(zxv_native("time.zoneFile"), zx(file));
  if (!zxv_is_string(bytes)) {
    temporal_range("missing time zone data");
  }
  zone = zx_props("key", key);
  load_tzif(zone, bytes);
  zxv_set(temporal_zones, key, zone);
  return zone;
}

static double iso_seconds(IsoTime t) {
  return iso_day(t.date) * 86400.0 + (double)(t.time / NS_SECOND);
}

/* Temporal.Now can supply a zone key before the first transition lookup. */
static int temporal_primary_zone(IsoTime t) {
  char buffer[128];
  const char *id =
      t.utc ? "UTC" : temporal_ascii(zx_get(t.zone, "key"), buffer, sizeof buffer);
  int index = temporal_zone_index(id);
  return index < 0 ? -1 : temporal_zone_ids[index].primary;
}

static int iso_same_zone(IsoTime a, IsoTime b) {
  if (a.region || b.region) {
    if (a.region && b.region && zx_equal(a.zone, b.zone)) {
      return 1;
    }
    if (!(a.region || a.utc) || !(b.region || b.utc)) {
      return 0;
    }
    int left = temporal_primary_zone(a);
    return left >= 0 && left == temporal_primary_zone(b);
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
