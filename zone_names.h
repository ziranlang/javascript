/* The IANA time zone names. */
#ifndef ZONE_NAMES_H
#define ZONE_NAMES_H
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

#endif
