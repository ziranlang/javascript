/* Translates an ECMAScript pattern into the PCRE2 syntax of the engine's
 * pattern operations. Plain C without engine calls: the compiler runs it on
 * literals while building, the RegExp module on patterns made at run time.
 *
 * Groups are numbered for PCRE2, which may need more of them than the program
 * wrote: group[i] is the engine's number for the program's group i. A group
 * whose nearest enclosing group did not span it belongs to an earlier
 * repetition and is unset; parent[] names that group by engine number. */
#ifndef ZIRAN_JAVASCRIPT_REGEXP_PATTERN_H
#define ZIRAN_JAVASCRIPT_REGEXP_PATTERN_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "regexp_emoji.h"
#include "regexp_shape.h"

enum { RX_LAST_POINT = 0x10ffff, RX_MAX_REPEAT = 65535, RX_MAX_DEPTH = 240 };

/* Sorted, separate, inclusive ranges. */
typedef struct {
  uint32_t *range;
  size_t count, capacity;
} RxSet;

/* Adds to OUT the code points FIRST to LAST that the engine's PATTERN matches;
 * options as for PATTERN_COMPILE. Zero when the pattern does not compile. */
typedef int (*RxScan)(void *context, const uint16_t *pattern, size_t length,
                      int caseless, uint32_t first, uint32_t last, RxSet *out);

typedef struct {
  size_t start, length; /* The name in names, as decoded units. */
  uint32_t group, branch;
} RxName;

typedef struct {
  uint32_t parent, split; /* The branch around this one and its alternation. */
} RxBranch;

/* What the first pass learns about a quantified group. A loop that holds
 * groups or may match nothing needs a group for its repetition. JavaScript
 * refuses a repetition that matches nothing, except the first of "+". */
enum {
  RX_LOOP = 1,
  RX_LOOP_ONCE = 2,
  RX_LOOP_PLUS = 4,
  RX_HOLDS = 8,     /* A repeated group with others inside. */
  RX_LEFTWARDS = 16 /* A lookbehind for regexp_behind.h. */
};

/* The length of a lookbehind may vary this much for the engine to do it itself. */
enum { RX_LOOK_BACK = 40 };

typedef struct {
  const uint16_t *text;
  size_t length, at;
  unsigned mode;
  RxScan scan;
  void *context;
  const char *error;
  char message[96];
  uint16_t *out;
  size_t count, capacity;
  uint16_t *names;
  size_t names_count, names_capacity;
  RxName *name;
  size_t name_count, name_capacity;
  RxBranch *branch;
  size_t branch_count, branch_capacity;
  /* Per opening parenthesis, how a quantifier repeats the group: RX_LOOP... */
  unsigned char *repeated;
  size_t open_count, open_capacity;
  uint32_t *group, *parent; /* Program group -> engine group -> its parent. */
  unsigned char *closed;    /* Per program group. */
  size_t groups, total, engine, group_capacity, parent_capacity;
  uint32_t outer, here, splits;
  int depth, pass, behind, named;
  int leading, no_leading, forward;
  int shy;                 /* How many parts so far would rather match nothing. */
  uint32_t varying;        /* The sum of what quantifiers so far leave open, limited. */
  int choices, references; /* How many "|" and references came so far. */
  RxSet cased;             /* The points with a case, once rx_fold needs them. */
  int uncertain; /* Whether a counted repetition can end earlier than it should. */
} Rx;

static void rx_fail(Rx *rx, const char *message) {
  if (!rx->error) {
    rx->error = message;
  }
  rx->at = rx->length;
}

static void *rx_grow(Rx *rx, void *items, size_t count, size_t *capacity, size_t size) {
  if (count < *capacity) {
    return items;
  }
  size_t next = count < 8 ? 16 : count * 2;
  void *more = realloc(items, next * size);
  if (!more) {
    rx_fail(rx, "out of memory");
    return items;
  }
  *capacity = next;
  return more;
}

static void rx_unit(Rx *rx, unsigned unit) {
  rx->out = rx_grow(rx, rx->out, rx->count, &rx->capacity, sizeof *rx->out);
  if (rx->count < rx->capacity) {
    rx->out[rx->count++] = (uint16_t)unit;
  }
}

static void rx_emit(Rx *rx, const char *text) {
  while (*text) {
    rx_unit(rx, (unsigned char)*text++);
  }
}

static void rx_number(Rx *rx, uint32_t value, unsigned base) {
  char digits[16];
  int count = 0;
  do {
    digits[count++] = "0123456789abcdef"[value % base];
    value /= base;
  } while (value);
  while (count) {
    rx_unit(rx, (unsigned char)digits[--count]);
  }
}

static int rx_points(const Rx *rx) {
  return (rx->mode & (RX_UNICODE | RX_SETS)) != 0;
}

static int rx_folds(const Rx *rx) {
  return rx_points(rx) && (rx->mode & RX_IGNORE);
}

static int rx_more(const Rx *rx) {
  return rx->at < rx->length;
}

static unsigned rx_peek(const Rx *rx, size_t ahead) {
  return rx->at + ahead < rx->length ? rx->text[rx->at + ahead] : 0;
}

static int rx_is(const Rx *rx, size_t ahead, char c) {
  return rx->at + ahead < rx->length && rx->text[rx->at + ahead] == (unsigned char)c;
}

static int rx_take(Rx *rx, char c) {
  if (!rx_is(rx, 0, c)) {
    return 0;
  }
  rx->at++;
  return 1;
}

static int rx_among(unsigned c, const char *set) {
  return c && c < 128 && strchr(set, (int)c) != NULL;
}

static int rx_digit(unsigned c) {
  return c >= '0' && c <= '9';
}

static int rx_letter(unsigned c) {
  return (c | 32) >= 'a' && (c | 32) <= 'z';
}

static int rx_hex(unsigned c) {
  return rx_digit(c)                          ? (int)(c - '0')
         : (c | 32) >= 'a' && (c | 32) <= 'f' ? (int)((c | 32) - 'a' + 10)
                                              : -1;
}

static int rx_surrogate(uint32_t c) {
  return c >= 0xd800 && c <= 0xdfff;
}

/* ---- Sets of code points ---- */

static void rx_set_push(Rx *rx, RxSet *set, uint32_t first, uint32_t last) {
  if (set->count && first <= set->range[2 * set->count - 1] + 1) {
    if (last > set->range[2 * set->count - 1]) {
      set->range[2 * set->count - 1] = last;
    }
    return;
  }
  set->range =
      rx_grow(rx, set->range, set->count, &set->capacity, 2 * sizeof(uint32_t));
  if (set->count < set->capacity) {
    set->range[2 * set->count] = first;
    set->range[2 * set->count++ + 1] = last;
  }
}

/* OPERATION: 0 union, 1 intersection, 2 left without right. */
static void rx_set_combine(Rx *rx, RxSet *left, const RxSet *right, int operation) {
  RxSet out = {0};
  size_t i = 0, j = 0;
  uint32_t at = 0;
  while (at <= RX_LAST_POINT) {
    while (i < left->count && left->range[2 * i + 1] < at) {
      i++;
    }
    while (j < right->count && right->range[2 * j + 1] < at) {
      j++;
    }
    int a = i < left->count && left->range[2 * i] <= at;
    int b = j < right->count && right->range[2 * j] <= at;
    /* Both answers hold up to the next edge. */
    uint32_t end = RX_LAST_POINT;
    if (i < left->count) {
      uint32_t edge = a ? left->range[2 * i + 1] : left->range[2 * i] - 1;
      end = edge < end ? edge : end;
    }
    if (j < right->count) {
      uint32_t edge = b ? right->range[2 * j + 1] : right->range[2 * j] - 1;
      end = edge < end ? edge : end;
    }
    if (operation == 0 ? a || b : operation == 1 ? a && b : a && !b) {
      rx_set_push(rx, &out, at, end);
    }
    at = end + 1;
  }
  free(left->range);
  *left = out;
}

static void rx_set_add(Rx *rx, RxSet *set, uint32_t first, uint32_t last) {
  if (!set->count || first >= set->range[2 * set->count - 2]) {
    rx_set_push(rx, set, first, last);
    return;
  }
  uint32_t range[] = {first, last};
  RxSet one = {range, 1, 1};
  rx_set_combine(rx, set, &one, 0);
}

static void rx_set_invert(Rx *rx, RxSet *set) {
  uint32_t range[] = {0, RX_LAST_POINT};
  RxSet all = {0};
  rx_set_push(rx, &all, range[0], range[1]);
  rx_set_combine(rx, &all, set, 2);
  free(set->range);
  *set = all;
}

static int rx_set_has(const RxSet *set, uint32_t point) {
  size_t low = 0, high = set->count;
  while (low < high) {
    size_t middle = low + (high - low) / 2;
    if (set->range[2 * middle + 1] < point) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return low < set->count && set->range[2 * low] <= point;
}

static void rx_point(Rx *rx, uint32_t point) {
  if (point < 128 && (rx_letter(point) || rx_digit(point) || point == '_')) {
    rx_unit(rx, point);
    return;
  }
  rx_emit(rx, "\\x{");
  rx_number(rx, point, 16);
  rx_emit(rx, "}");
}

static void rx_ranges(Rx *rx, const RxSet *set, uint32_t limit) {
  for (size_t i = 0; i < set->count && set->range[2 * i] <= limit; i++) {
    uint32_t first = set->range[2 * i], last = set->range[2 * i + 1];
    last = last > limit ? limit : last;
    rx_point(rx, first);
    if (last > first) {
      if (last > first + 1) {
        rx_unit(rx, '-');
      }
      rx_point(rx, last);
    }
  }
}

/* The engine reads a lone surrogate as U+FFFD; a callout sees the unit. */
static void rx_units(Rx *rx, uint32_t first, uint32_t last) {
  rx_emit(rx, "(?C'U");
  rx_number(rx, first, 10);
  rx_unit(rx, '-');
  rx_number(rx, last, 10);
  rx_emit(rx, "')\\x{fffd}");
}

static void rx_any(Rx *rx) {
  rx_emit(rx, rx_points(rx) ? "[\\x{0}-\\x{10ffff}]" : "[\\x{0}-\\x{ffff}]");
}

/* Without code points, JavaScript compares upper case letters, and a letter
 * whose upper case has another length stays itself. Pattern matching folds
 * instead, which makes FIRST equal to the others in these groups. */
static const uint16_t rx_case_groups[][4] = {
    {0x212b, 0xc5, 0xe5, 0},      {0x1e9e, 0xdf, 0, 0},      {0x1fd3, 0x390, 0, 0},
    {0x3f4, 0x398, 0x3b8, 0x3d1}, {0x2126, 0x3a9, 0x3c9, 0}, {0x1fe3, 0x3b0, 0, 0},
    {0x1fbc, 0x1fb3, 0, 0},       {0x1fcc, 0x1fc3, 0, 0},    {0x1ffc, 0x1ff3, 0, 0},
    {0xfb06, 0xfb05, 0, 0}};

static int rx_case_group(size_t index, uint16_t group[4]) {
  size_t listed = sizeof rx_case_groups / sizeof *rx_case_groups;
  if (index < listed) {
    memcpy(group, rx_case_groups[index], sizeof rx_case_groups[index]);
    return 1;
  }
  /* 1F80 to 1FAF: eight small letters, then the same with a capital. */
  index -= listed;
  group[1] = (uint16_t)(0x1f80 + index / 8 * 16 + index % 8);
  group[0] = (uint16_t)(group[1] + 8);
  group[2] = group[3] = 0;
  return index < 24;
}

/* Moves the members of such groups that SET holds only in part to EXACT, with
 * the letters that JavaScript makes equal to them. */
static void rx_split_case(Rx *rx, RxSet *set, RxSet *exact) {
  uint16_t group[4];
  for (size_t i = 0; rx_case_group(i, group); i++) {
    int first = rx_set_has(set, group[0]), others = 0;
    for (int j = 1; j < 4; j++) {
      others |= group[j] && rx_set_has(set, group[j]);
    }
    if (first == others) {
      continue;
    }
    RxSet all = {0};
    for (int j = 0; j < 4 && (!j || group[j]); j++) {
      rx_set_add(rx, &all, group[j], group[j]);
      if ((j == 0) == first) {
        rx_set_add(rx, exact, group[j], group[j]);
      }
    }
    rx_set_combine(rx, set, &all, 2);
    free(all.range);
  }
}

/* One character of SET, or of its complement after case folding. PROPERTIES
 * are escapes that belong to the set and need no expansion. */
static void rx_class_plain(Rx *rx, const RxSet *set, const uint16_t *properties,
                           size_t property_length, int negated) {
  static const uint32_t surrogate_range[] = {0xd800, 0xdfff};
  uint32_t limit = rx_points(rx) ? RX_LAST_POINT : 0xffff;
  if (!set->count && !property_length) {
    if (negated) {
      rx_any(rx);
    } else {
      rx_emit(rx, "(?!)");
    }
    return;
  }
  RxSet lone = {0}, plain = {0};
  int replacement = 0;
  if (rx_points(rx)) {
    RxSet surrogates = {(uint32_t *)surrogate_range, 1, 1};
    rx_set_combine(rx, &plain, set, 0);
    rx_set_combine(rx, &lone, set, 0);
    rx_set_combine(rx, &lone, &surrogates, 1);
    rx_set_combine(rx, &plain, &surrogates, 2);
    replacement = rx_set_has(set, 0xfffd);
    int whole = lone.count == 1 && lone.range[0] == 0xd800 && lone.range[1] == 0xdfff;
    if (whole && replacement) {
      lone.count = 0;
      replacement = 0;
    } else if (replacement) {
      uint32_t point[] = {0xfffd, 0xfffd};
      RxSet one = {point, 1, 1};
      rx_set_combine(rx, &plain, &one, 2);
    }
    set = &plain;
  }
  int split = lone.count || replacement;
  if (split && negated) {
    rx_emit(rx, "(?:(?!");
  }
  if (split) {
    rx_emit(rx, "(?:");
  }
  if (set->count || property_length) {
    rx_emit(rx, negated && !split ? "[^" : "[");
    rx_ranges(rx, set, limit);
    for (size_t i = 0; i < property_length; i++) {
      rx_unit(rx, properties[i]);
    }
    rx_emit(rx, "]");
  }
  for (size_t i = 0; i < lone.count; i++) {
    if (i || set->count || property_length) {
      rx_unit(rx, '|');
    }
    rx_units(rx, lone.range[2 * i], lone.range[2 * i + 1]);
  }
  if (replacement) {
    if (lone.count || set->count || property_length) {
      rx_unit(rx, '|');
    }
    rx_units(rx, 0xfffd, 0xfffd);
  }
  if (split) {
    rx_unit(rx, ')');
  }
  if (split && negated) {
    rx_unit(rx, ')');
    rx_any(rx);
    rx_unit(rx, ')');
  }
  free(lone.range);
  free(plain.range);
}

static void rx_class(Rx *rx, const RxSet *set, const uint16_t *properties,
                     size_t property_length, int negated) {
  RxSet rest = {0}, exact = {0};
  if (!rx_points(rx) && (rx->mode & RX_IGNORE)) {
    rx_set_combine(rx, &rest, set, 0);
    rx_split_case(rx, &rest, &exact);
  }
  if (!exact.count) {
    rx_class_plain(rx, set, properties, property_length, negated);
  } else {
    rx_emit(rx, negated ? "(?:(?!" : "(?:");
    if (rest.count) {
      rx_class_plain(rx, &rest, NULL, 0, 0);
      rx_unit(rx, '|');
    }
    rx_emit(rx, "(?-i:");
    rx_class_plain(rx, &exact, NULL, 0, 0);
    rx_emit(rx, "))");
    if (negated) {
      rx_any(rx);
      rx_unit(rx, ')');
    }
  }
  free(rest.range);
  free(exact.range);
}

/* Scans for the pattern after START in rx->out. The planes 4 to 13 have no
 * characters and 15 and 16 only private ones, so their first point answers for
 * all but the last two, which are no characters in any plane. */
static int rx_scan(Rx *rx, size_t start, int caseless, RxSet *out) {
  static const uint32_t parts[] = {0,       0xd7ff,  0xe000,  0xffff, 0x10000,
                                   0x3ffff, 0xe0000, 0xeffff, 0};
  const uint16_t *pattern = rx->out + start;
  size_t length = rx->count - start;
  RxSet found = {0};
  int valid = 1;
  for (int i = 0; valid && (!i || parts[i]); i += 2) {
    valid = rx->scan(rx->context, pattern, length, caseless, parts[i], parts[i + 1],
                     &found);
  }
  for (uint32_t plane = 4; valid && plane < 17; plane++) {
    uint32_t base = plane << 16;
    RxSet sample = {0};
    if (plane != 14) {
      valid = rx->scan(rx->context, pattern, length, caseless, base, base, &sample) &&
              rx->scan(rx->context, pattern, length, caseless, base + 0xfffe,
                       base + 0xffff, &sample);
      for (size_t j = 0; j < sample.count; j++) {
        uint32_t last = sample.range[2 * j + 1];
        rx_set_add(rx, &found, sample.range[2 * j],
                   last == base ? base + 0xfffd : last);
      }
    }
    free(sample.range);
  }
  rx_set_combine(rx, out, &found, 0);
  free(found.range);
  return valid;
}

/* The set with every character that the engine's case rule makes equal. */
static void rx_close_case(Rx *rx, RxSet *set) {
  if (!set->count || rx->error) {
    return;
  }
  size_t start = rx->count;
  rx_unit(rx, '[');
  RxSet surrogates = {0}, plain = {0};
  rx_set_push(rx, &surrogates, 0xd800, 0xdfff);
  rx_set_combine(rx, &plain, set, 0);
  rx_set_combine(rx, &plain, &surrogates, 2);
  rx_ranges(rx, &plain, RX_LAST_POINT);
  rx_unit(rx, ']');
  RxSet closed = {0};
  if (plain.count && !rx_scan(rx, start, 1, &closed)) {
    rx_fail(rx, "character class too large");
  }
  rx->count = start;
  rx_set_combine(rx, set, &closed, 0);
  free(closed.range);
  free(plain.range);
  free(surrogates.range);
}

/* ---- Escapes ---- */

static void rx_spaces(Rx *rx, RxSet *set) {
  static const uint32_t spaces[] = {
      0x09,   0x0d,   0x20,   0x20,   0xa0,   0xa0,   0x1680, 0x1680, 0x2000, 0x200a,
      0x2028, 0x2029, 0x202f, 0x202f, 0x205f, 0x205f, 0x3000, 0x3000, 0xfeff, 0xfeff};
  for (size_t i = 0; i < sizeof spaces / sizeof *spaces; i += 2) {
    rx_set_push(rx, set, spaces[i], spaces[i + 1]);
  }
}

/* The characters of \d, \s or \w; the last gains two letters when the mode
 * folds by code point. */
static void rx_escape_set(Rx *rx, unsigned c, RxSet *set) {
  unsigned kind = c | 32;
  if (kind == 's') {
    rx_spaces(rx, set);
  } else {
    rx_set_push(rx, set, '0', '9');
    if (kind == 'w') {
      rx_set_push(rx, set, 'A', 'Z');
      rx_set_push(rx, set, '_', '_');
      rx_set_push(rx, set, 'a', 'z');
      if (rx_folds(rx)) {
        rx_set_push(rx, set, 0x17f, 0x17f);
        rx_set_push(rx, set, 0x212a, 0x212a);
      }
    }
  }
  if (c < 'a') {
    rx_set_invert(rx, set);
  }
}

static int rx_hex_run(Rx *rx, size_t digits, uint32_t *value) {
  uint32_t result = 0;
  for (size_t i = 0; i < digits; i++) {
    int digit = rx->at + i < rx->length ? rx_hex(rx->text[rx->at + i]) : -1;
    if (digit < 0) {
      return 0;
    }
    result = result * 16 + (uint32_t)digit;
  }
  rx->at += digits;
  *value = result;
  return 1;
}

/* After "\u". A name uses the forms of the u flag in every mode. */
static int rx_unicode_escape(Rx *rx, int points, uint32_t *value) {
  size_t start = rx->at;
  if (points && rx_take(rx, '{')) {
    uint32_t result = 0;
    size_t digits = 0;
    while (rx_more(rx) && rx_hex(rx->text[rx->at]) >= 0 && result <= RX_LAST_POINT) {
      result = result * 16 + (uint32_t)rx_hex(rx->text[rx->at++]);
      digits++;
    }
    if (digits && result <= RX_LAST_POINT && rx_take(rx, '}')) {
      *value = result;
      return 1;
    }
    rx->at = start;
    return 0;
  }
  if (!rx_hex_run(rx, 4, value)) {
    return 0;
  }
  uint32_t low;
  if (points && *value >= 0xd800 && *value < 0xdc00 && rx_is(rx, 0, '\\') &&
      rx_is(rx, 1, 'u')) {
    size_t high_end = rx->at;
    rx->at += 2;
    if (rx_hex_run(rx, 4, &low) && low >= 0xdc00 && low <= 0xdfff) {
      *value = 0x10000 + ((*value - 0xd800) << 10) + (low - 0xdc00);
    } else {
      rx->at = high_end;
    }
  }
  return 1;
}

static uint32_t rx_literal(Rx *rx, int points) {
  uint32_t c = rx->text[rx->at++];
  if (points && c >= 0xd800 && c < 0xdc00 && rx_more(rx)) {
    uint32_t low = rx->text[rx->at];
    if (low >= 0xdc00 && low <= 0xdfff) {
      rx->at++;
      return 0x10000 + ((c - 0xd800) << 10) + (low - 0xdc00);
    }
  }
  return c;
}

/* A character escape after its backslash. */
static uint32_t rx_character_escape(Rx *rx, int in_class) {
  int points = rx_points(rx);
  unsigned c = rx->text[rx->at++];
  uint32_t value;
  static const char names[] = "tnvfr", codes[] = {9, 10, 11, 12, 13};
  for (int i = 0; i < 5; i++) {
    if (c == (unsigned char)names[i]) {
      return (uint32_t)codes[i];
    }
  }
  if (in_class && c == 'b') {
    return 8;
  }
  if (c == 'c') {
    unsigned next = rx_peek(rx, 0);
    if (rx_letter(next) ||
        (in_class && !points && (rx_digit(next) || (rx_more(rx) && next == '_')))) {
      rx->at++;
      return next & 31;
    }
    if (points) {
      rx_fail(rx, "invalid control escape");
      return 0;
    }
    rx->at--;
    return '\\';
  }
  if (c == '0' && !rx_digit(rx_peek(rx, 0))) {
    return 0;
  }
  if (rx_digit(c)) {
    if (points) {
      rx_fail(rx, in_class ? "invalid class escape" : "invalid decimal escape");
      return 0;
    }
    if (c >= '8') {
      return c;
    }
    value = c - '0';
    for (int i = 0; i < 2 && rx_peek(rx, 0) >= '0' && rx_peek(rx, 0) <= '7' &&
                    value * 8 + rx_peek(rx, 0) - '0' <= 255;
         i++) {
      value = value * 8 + rx->text[rx->at++] - '0';
    }
    return value;
  }
  if (c == 'x') {
    if (rx_hex_run(rx, 2, &value)) {
      return value;
    }
  } else if (c == 'u') {
    if (rx_unicode_escape(rx, points, &value)) {
      return value;
    }
  }
  if (!points) {
    if (c == 'k' && rx->named) {
      rx_fail(rx, "invalid named reference");
    }
    return c;
  }
  if (rx_among(c, "^$\\.*+?()[]{}|/") || (in_class && c == '-') ||
      (in_class && (rx->mode & RX_SETS) && rx_among(c, "&-!#%,:;<=>@`~"))) {
    return c;
  }
  rx_fail(rx, "invalid escape");
  return 0;
}

/* ---- Unicode properties ---- */

/* General_Category values: short name, then the long ones. */
static const char *const rx_categories[] = {"C\0Other\0",
                                            "Cc\0Control\0cntrl\0",
                                            "Cf\0Format\0",
                                            "Cn\0Unassigned\0",
                                            "Co\0Private_Use\0",
                                            "Cs\0Surrogate\0",
                                            "L\0Letter\0",
                                            "LC\0Cased_Letter\0",
                                            "Ll\0Lowercase_Letter\0",
                                            "Lm\0Modifier_Letter\0",
                                            "Lo\0Other_Letter\0",
                                            "Lt\0Titlecase_Letter\0",
                                            "Lu\0Uppercase_Letter\0",
                                            "M\0Mark\0Combining_Mark\0",
                                            "Mc\0Spacing_Mark\0",
                                            "Me\0Enclosing_Mark\0",
                                            "Mn\0Nonspacing_Mark\0",
                                            "N\0Number\0",
                                            "Nd\0Decimal_Number\0digit\0",
                                            "Nl\0Letter_Number\0",
                                            "No\0Other_Number\0",
                                            "P\0Punctuation\0punct\0",
                                            "Pc\0Connector_Punctuation\0",
                                            "Pd\0Dash_Punctuation\0",
                                            "Pe\0Close_Punctuation\0",
                                            "Pf\0Final_Punctuation\0",
                                            "Pi\0Initial_Punctuation\0",
                                            "Po\0Other_Punctuation\0",
                                            "Ps\0Open_Punctuation\0",
                                            "S\0Symbol\0",
                                            "Sc\0Currency_Symbol\0",
                                            "Sk\0Modifier_Symbol\0",
                                            "Sm\0Math_Symbol\0",
                                            "So\0Other_Symbol\0",
                                            "Z\0Separator\0",
                                            "Zl\0Line_Separator\0",
                                            "Zp\0Paragraph_Separator\0",
                                            "Zs\0Space_Separator\0"};

/* The binary properties of ECMA-262, except Any, ASCII and Assigned. */
static const char rx_binary[] =
    " AHex ASCII_Hex_Digit Alpha Alphabetic Bidi_C Bidi_Control Bidi_M Bidi_Mirrored"
    " CI Case_Ignorable Cased CWCF Changes_When_Casefolded CWCM Changes_When_Casemapped"
    " CWL Changes_When_Lowercased CWT Changes_When_Titlecased CWU"
    " Changes_When_Uppercased Dash DI Default_Ignorable_Code_Point Dep Deprecated Dia"
    " Diacritic Emoji EComp Emoji_Component EMod Emoji_Modifier EBase"
    " Emoji_Modifier_Base EPres Emoji_Presentation ExtPict Extended_Pictographic Ext"
    " Extender Gr_Base Grapheme_Base Gr_Ext Grapheme_Extend Hex Hex_Digit IDSB"
    " IDS_Binary_Operator IDST IDS_Trinary_Operator IDC ID_Continue IDS ID_Start Ideo"
    " Ideographic Join_C Join_Control LOE Logical_Order_Exception Lower Lowercase Math"
    " NChar Noncharacter_Code_Point Pat_Syn Pattern_Syntax Pat_WS Pattern_White_Space"
    " QMark Quotation_Mark Radical RI Regional_Indicator STerm Sentence_Terminal SD"
    " Soft_Dotted Term Terminal_Punctuation UIdeo Unified_Ideograph Upper Uppercase VS"
    " Variation_Selector space White_Space XIDC XID_Continue XIDS XID_Start ";

static const char *rx_category(const char *name) {
  for (size_t i = 0; i < sizeof rx_categories / sizeof *rx_categories; i++) {
    for (const char *alias = rx_categories[i]; *alias; alias += strlen(alias) + 1) {
      if (!strcmp(alias, name)) {
        return rx_categories[i];
      }
    }
  }
  return NULL;
}

/* PCRE2 compares names loosely; every script name has this one spelling. */
static int rx_script(const char *name) {
  if (!strcmp(name, "SignWriting")) {
    return 1;
  }
  int start = 1, length = 0;
  for (; *name; name++) {
    if (*name == '_' && !start) {
      start = 1;
      continue;
    }
    if (start ? *name < 'A' || *name > 'Z' : *name < 'a' || *name > 'z') {
      return 0;
    }
    start = 0;
    length++;
  }
  return length > 0 && !start;
}

static void rx_bad_property(Rx *rx, const char *name) {
  static const char text[] = "unsupported Unicode property ";
  if (rx->error) {
    return;
  }
  size_t used = sizeof text - 1, length = strlen(name);
  memcpy(rx->message, text, used);
  length =
      length > sizeof rx->message - used - 1 ? sizeof rx->message - used - 1 : length;
  memcpy(rx->message + used, name, length);
  rx->message[used + length] = 0;
  rx_fail(rx, rx->message);
}

typedef struct {
  RxSet set;
  uint16_t *properties; /* Escapes such as \p{L}, which belong to the set too. */
  size_t property_length, property_capacity;
  RxSet *strings; /* Strings of a v class as lists of points, see rx_string. */
  size_t string_count, string_capacity;
} RxClass;

static void rx_class_free(RxClass *value) {
  for (size_t i = 0; i < value->string_count; i++) {
    free(value->strings[i].range);
  }
  free(value->strings);
  free(value->set.range);
  free(value->properties);
}

static void rx_property_text(Rx *rx, RxClass *out, const char *text) {
  for (; *text; text++) {
    out->properties = rx_grow(rx, out->properties, out->property_length,
                              &out->property_capacity, sizeof *out->properties);
    if (out->property_length < out->property_capacity) {
      out->properties[out->property_length++] = (unsigned char)*text;
    }
  }
}

/* Turns the escapes of a class into ranges. */
static void rx_class_expand(Rx *rx, RxClass *value) {
  if (!value->property_length || rx->error) {
    return;
  }
  size_t start = rx->count;
  rx_unit(rx, '[');
  for (size_t i = 0; i < value->property_length; i++) {
    rx_unit(rx, value->properties[i]);
  }
  rx_unit(rx, ']');
  if (!rx_scan(rx, start, 0, &value->set)) {
    rx_fail(rx, "unsupported Unicode property");
  }
  rx->count = start;
  value->property_length = 0;
}

/* A string keeps its points in order; adding never joins them. */
static void rx_string_point(Rx *rx, RxSet *string, uint32_t point) {
  string->range = rx_grow(rx, string->range, string->count, &string->capacity,
                          2 * sizeof(uint32_t));
  if (string->count < string->capacity) {
    string->range[string->count++] = point;
  }
}

/* The least of the points that compare equal to POINT. */
static uint32_t rx_fold(Rx *rx, uint32_t point) {
  if (!(rx->mode & RX_IGNORE) || point >= 0x1f000) { /* Emoji have no case. */
    return point;
  }
  if (point < 128 && !rx_among(point, "kKsS")) {
    return point >= 'A' && point <= 'Z' ? point + 32 : point;
  }
  /* Closing a set looks at every point. Do that only for those with a case. */
  if (!rx->cased.count) {
    size_t start = rx->count;
    rx_emit(rx, "[\\p{CWCF}\\p{CWCM}]");
    if (!rx_scan(rx, start, 0, &rx->cased)) {
      rx_fail(rx, "unsupported Unicode property");
    }
    rx->count = start;
  }
  if (!rx_set_has(&rx->cased, point)) {
    return point;
  }
  RxSet one = {0};
  rx_set_push(rx, &one, point, point);
  rx_close_case(rx, &one);
  uint32_t least = one.count ? one.range[0] : point;
  free(one.range);
  return least;
}

static int rx_string_same(Rx *rx, const RxSet *a, const RxSet *b) {
  if (a->count != b->count) {
    return 0;
  }
  for (size_t i = 0; i < a->count; i++) {
    if (a->range[i] != b->range[i] &&
        rx_fold(rx, a->range[i]) != rx_fold(rx, b->range[i])) {
      return 0;
    }
  }
  return 1;
}

static int rx_string_in(Rx *rx, const RxClass *value, const RxSet *string) {
  for (size_t i = 0; i < value->string_count; i++) {
    if (rx_string_same(rx, &value->strings[i], string)) {
      return 1;
    }
  }
  return 0;
}

/* Takes over STRING, which can be in VALUE already. */
static void rx_string_add(Rx *rx, RxClass *value, RxSet string) {
  value->strings = rx_grow(rx, value->strings, value->string_count,
                           &value->string_capacity, sizeof *value->strings);
  if (value->string_count < value->string_capacity) {
    value->strings[value->string_count++] = string;
  } else {
    free(string.range);
  }
}

/* Takes over STRING. A string of one point is an ordinary member. */
static void rx_string(Rx *rx, RxClass *value, RxSet string) {
  if (string.count != 1 && !rx_string_in(rx, value, &string)) {
    rx_string_add(rx, value, string);
    return;
  }
  if (string.count == 1) {
    rx_set_add(rx, &value->set, string.range[0], string.range[0]);
  }
  free(string.range);
}

/* The second letters of the flags of Unicode 17, by first letter. */
static const char rx_flags[] = "CDEFGILMOQRSTUWXZ\0"
                               "ABDEFGHIJLMNOQRSTVWYZ\0"
                               "ACDFGHIKLMNOPQRUVWXYZ\0"
                               "EGJKMOZ\0"
                               "ACEGHRSTU\0"
                               "IJKMOR\0"
                               "ABDEFGHILMNPQRSTUWY\0"
                               "KMNRTU\0"
                               "CDELMNOQRST\0"
                               "EMOP\0"
                               "EGHIMNPRWYZ\0"
                               "ABCIKRSTUVY\0"
                               "ACDEFGHKLMNOPQRSTUVWXYZ\0"
                               "ACEFGILOPRUZ\0"
                               "M\0"
                               "AEFGHKLMNRSTWY\0"
                               "A\0"
                               "EOSUW\0"
                               "ABCDEGHIJKLMNORSTVXYZ\0"
                               "ACDFGHJKLMNORTVWZ\0"
                               "AGMNSYZ\0"
                               "ACEGINU\0"
                               "FS\0"
                               "K\0"
                               "ET\0"
                               "AMW\0";

/* Adds a string without a search for it: a class can hold thousands of these. */
static void rx_sequence(Rx *rx, RxClass *out, const uint32_t *points, size_t count) {
  RxSet string = {0};
  for (size_t i = 0; i < count; i++) {
    rx_string_point(rx, &string, points[i]);
  }
  rx_string_add(rx, out, string);
}

/* Adds the emoji that ITEM of rx_joined_emoji stands for. POINTS holds COUNT points so
 * far, with FIRST as their skin tone. */
static void rx_joined(Rx *rx, RxClass *out, const uint32_t *item, uint32_t *points,
                      size_t count, uint32_t first) {
  while (*item > 5) {
    points[count++] = *item++;
  }
  if (!*item) {
    rx_sequence(rx, out, points, count);
    return;
  }
  for (uint32_t tone = 0x1f3fb; tone <= 0x1f3ff; tone++) {
    if (*item != 2 || tone != first) {
      points[count] = tone;
      rx_joined(rx, out, item + 1, points, count + 1, tone);
    }
  }
  if (*item > 3) {
    points[count] = 0xfe0f;
    rx_joined(rx, out, item + 1, points, count + (*item == 5), first);
  }
}

/* The points with one property and without others, both as escapes. */
static void rx_emoji_set(Rx *rx, RxClass *out, const char *with, const char *without) {
  RxClass others = {0};
  rx_property_text(rx, out, with);
  rx_class_expand(rx, out);
  rx_property_text(rx, &others, without);
  rx_class_expand(rx, &others);
  rx_set_combine(rx, &out->set, &others.set, 2);
  rx_class_free(&others);
}

/* Adds the strings of the property NAME to OUT. Zero when it has none. */
static int rx_sequences(Rx *rx, const char *name, RxClass *out) {
  if (!strcmp(name, "Emoji_Keycap_Sequence")) {
    for (const char *key = "#*0123456789"; *key; key++) {
      uint32_t points[] = {(unsigned char)*key, 0xfe0f, 0x20e3};
      rx_sequence(rx, out, points, 3);
    }
  } else if (!strcmp(name, "RGI_Emoji_Flag_Sequence")) {
    const char *second = rx_flags;
    for (uint32_t first = 0; first < 26; first++, second++) {
      for (; *second; second++) {
        uint32_t points[] = {0x1f1e6 + first, 0x1f1e6 + (uint32_t)(*second - 'A')};
        rx_sequence(rx, out, points, 2);
      }
    }
  } else if (!strcmp(name, "RGI_Emoji_Tag_Sequence")) {
    static const char *const regions[] = {"gbeng", "gbsct", "gbwls"};
    for (size_t i = 0; i < 3; i++) {
      uint32_t points[7] = {0x1f3f4};
      for (size_t j = 0; j < 5; j++) {
        points[j + 1] = 0xe0000 + (uint32_t)regions[i][j];
      }
      points[6] = 0xe007f;
      rx_sequence(rx, out, points, 7);
    }
  } else if (!strcmp(name, "RGI_Emoji_Modifier_Sequence")) {
    RxClass bases = {0};
    rx_property_text(rx, &bases, "\\p{EBase}");
    rx_class_expand(rx, &bases);
    for (size_t i = 0; i < bases.set.count; i++) {
      for (uint32_t base = bases.set.range[2 * i]; base <= bases.set.range[2 * i + 1];
           base++) {
        for (uint32_t tone = 0x1f3fb; tone <= 0x1f3ff; tone++) {
          uint32_t points[] = {base, tone};
          rx_sequence(rx, out, points, 2);
        }
      }
    }
    rx_class_free(&bases);
  } else if (!strcmp(name, "RGI_Emoji_ZWJ_Sequence")) {
    uint32_t points[16];
    size_t size = sizeof rx_joined_emoji / sizeof *rx_joined_emoji;
    for (size_t i = 0; i < size; i++) {
      rx_joined(rx, out, rx_joined_emoji + i, points, 0, 0);
      while (rx_joined_emoji[i]) {
        i++;
      }
    }
  } else if (!strcmp(name, "Basic_Emoji")) {
    /* An emoji that is text by default needs U+FE0F. */
    RxClass shown = {0}, text = {0};
    rx_emoji_set(rx, &shown, "\\p{EPres}", "\\p{RI}");
    rx_emoji_set(rx, &text, "\\p{Emoji}", "\\p{EPres}\\p{RI}#*0-9");
    rx_set_combine(rx, &out->set, &shown.set, 0);
    for (size_t i = 0; i < text.set.count; i++) {
      for (uint32_t point = text.set.range[2 * i]; point <= text.set.range[2 * i + 1];
           point++) {
        uint32_t points[] = {point, 0xfe0f};
        rx_sequence(rx, out, points, 2);
      }
    }
    rx_class_free(&shown);
    rx_class_free(&text);
  } else if (!strcmp(name, "RGI_Emoji")) {
    static const char *const parts[] = {"Basic_Emoji",
                                        "Emoji_Keycap_Sequence",
                                        "RGI_Emoji_Flag_Sequence",
                                        "RGI_Emoji_Modifier_Sequence",
                                        "RGI_Emoji_Tag_Sequence",
                                        "RGI_Emoji_ZWJ_Sequence"};
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) {
      rx_sequences(rx, parts[i], out);
    }
  } else {
    return 0;
  }
  return 1;
}

/* Reads "{Name}" or "{Name=Value}" after \p or \P into OUT. */
static void rx_property(Rx *rx, int negated, RxClass *out) {
  char name[64], escape[80];
  size_t length = 0, equals = 0;
  if (!rx_take(rx, '{')) {
    rx_fail(rx, "invalid property name");
    return;
  }
  while (rx_more(rx) && !rx_is(rx, 0, '}')) {
    unsigned c = rx->text[rx->at++];
    if (length + 1 == sizeof name ||
        !(rx_letter(c) || rx_digit(c) || c == '_' || (c == '=' && !equals))) {
      rx_fail(rx, "invalid property name");
      return;
    }
    equals = c == '=' ? length : equals;
    name[length++] = (char)c;
  }
  name[length] = 0;
  if (!rx_take(rx, '}') || !length) {
    rx_fail(rx, "invalid property name");
    return;
  }
  if ((rx->mode & RX_SETS) && !negated && rx_sequences(rx, name, out)) {
    return;
  }
  RxClass one = {0};
  int surrogates = 0, exact = 0;
  const char *category = NULL;
  strcpy(escape, "\\p{");
  if (equals) {
    name[equals] = 0;
    const char *value = name + equals + 1;
    if (!strcmp(name, "General_Category") || !strcmp(name, "gc")) {
      category = rx_category(value);
    } else if ((!strcmp(name, "Script") || !strcmp(name, "sc") ||
                !strcmp(name, "Script_Extensions") || !strcmp(name, "scx")) &&
               rx_script(value)) {
      strcat(escape, !strcmp(name, "Script") || !strcmp(name, "sc") ? "sc=" : "scx=");
      strcat(escape, value);
      surrogates = !strcmp(value, "Unknown") || !strcmp(value, "Zzzz");
      exact = surrogates || !strcmp(value, "Common") || !strcmp(value, "Zyyy");
    } else {
      escape[0] = 0;
    }
    name[equals] = '=';
  } else {
    category = rx_category(name);
    char spaced[68] = " ";
    strcat(spaced, name);
    strcat(spaced, " ");
    if (!strcmp(name, "Any")) {
      rx_set_push(rx, &one.set, 0, RX_LAST_POINT);
    } else if (!strcmp(name, "ASCII")) {
      rx_set_push(rx, &one.set, 0, 127);
    } else if (!strcmp(name, "Assigned")) {
      category = "Cn";
      negated = !negated;
    } else if (!category && strstr(rx_binary, spaced)) {
      strcat(escape, name);
      exact = !strcmp(name, "Gr_Base") || !strcmp(name, "Grapheme_Base");
    } else if (!category) {
      escape[0] = 0;
    }
  }
  if (category) {
    strcat(escape, category);
    surrogates = !strcmp(category, "C") || !strcmp(category, "Cs");
    exact = surrogates || !strcmp(category, "S") || !strcmp(category, "So");
  }
  if (!one.set.count && !escape[escape[0] ? 3 : 0]) {
    rx_bad_property(rx, name);
    return;
  }
  if (!one.set.count) {
    strcat(escape, "}");
    /* U+FFFD stands for a lone surrogate, so a property that treats the two
     * differently needs ranges. So does one that takes part in folding. */
    if (!exact && !rx_folds(rx)) {
      escape[1] = negated ? 'P' : 'p';
      rx_property_text(rx, out, escape);
      return;
    }
    rx_property_text(rx, &one, escape);
    rx_class_expand(rx, &one);
    if (rx->error) {
      rx->error = NULL;
      rx_bad_property(rx, name);
    }
    RxSet lone = {0};
    rx_set_push(rx, &lone, 0xd800, 0xdfff);
    rx_set_combine(rx, &one.set, &lone, surrogates ? 0 : 2);
    free(lone.range);
  }
  if ((rx->mode & RX_SETS) && (rx->mode & RX_IGNORE)) {
    rx_close_case(rx, &one.set);
  }
  if (negated) {
    rx_set_invert(rx, &one.set);
  }
  rx_set_combine(rx, &out->set, &one.set, 0);
  rx_class_free(&one);
}

/* ---- Classes ---- */

/* \q{a|bc} after "\q". */
static void rx_strings(Rx *rx, RxClass *out) {
  if (!rx_take(rx, '{')) {
    rx_fail(rx, "invalid class string");
    return;
  }
  RxSet string = {0};
  for (;;) {
    if (!rx_more(rx)) {
      rx_fail(rx, "unterminated class string");
      free(string.range);
      return;
    }
    int end = rx_is(rx, 0, '}');
    if (end || rx_is(rx, 0, '|')) {
      rx->at++;
      rx_string(rx, out, string);
      if (end) {
        return;
      }
      string = (RxSet){0};
      continue;
    }
    uint32_t point;
    if (rx_take(rx, '\\')) {
      if (!rx_more(rx)) {
        rx_fail(rx, "trailing backslash");
        continue;
      }
      point = rx_character_escape(rx, 1);
    } else {
      if (rx_among(rx_peek(rx, 0), "()[]{/-")) {
        rx_fail(rx, "invalid character in class string");
        continue;
      }
      point = rx_literal(rx, 1);
    }
    rx_string_point(rx, &string, point);
  }
}

static void rx_class_body(Rx *rx, RxClass *out, int depth);

/* One member of a class. Gives 1 and the point when it can begin a range. */
static int rx_member(Rx *rx, RxClass *out, uint32_t *point, int depth) {
  int sets = rx->mode & RX_SETS;
  if (sets && rx_is(rx, 0, '[')) {
    RxClass inner = {0};
    rx->at++;
    rx_class_body(rx, &inner, depth + 1);
    /* Escapes stay escapes in a union; both sides mean the same set. */
    for (size_t i = 0; i < inner.property_length; i++) {
      char unit[] = {(char)inner.properties[i], 0};
      rx_property_text(rx, out, unit);
    }
    rx_set_combine(rx, &out->set, &inner.set, 0);
    for (size_t i = 0; i < inner.string_count; i++) {
      rx_string(rx, out, inner.strings[i]);
    }
    inner.string_count = 0;
    rx_class_free(&inner);
    return 0;
  }
  if (!rx_take(rx, '\\')) {
    unsigned c = rx_peek(rx, 0);
    if (sets && (rx_among(c, "()[]{}/-|") ||
                 (rx_among(c, "&!#$%*+,.:;<=>?@^`~") && c == rx_peek(rx, 1)))) {
      rx_fail(rx, "invalid character in character class");
      return 0;
    }
    *point = rx_literal(rx, rx_points(rx));
    return 1;
  }
  if (!rx_more(rx)) {
    rx_fail(rx, "trailing backslash");
    return 0;
  }
  unsigned c = rx_peek(rx, 0);
  if (rx_among(c, "dDsSwW")) {
    RxSet set = {0};
    rx->at++;
    rx_escape_set(rx, c, &set);
    rx_set_combine(rx, &out->set, &set, 0);
    free(set.range);
    return 0;
  }
  if (rx_points(rx) && rx_among(c, "pP")) {
    rx->at++;
    rx_property(rx, c == 'P', out);
    return 0;
  }
  if (sets && c == 'q') {
    rx->at++;
    rx_strings(rx, out);
    return 0;
  }
  *point = rx_character_escape(rx, 1);
  return 1;
}

static void rx_class_ready(Rx *rx, RxClass *value) {
  rx_class_expand(rx, value);
  if (rx->mode & RX_IGNORE) {
    rx_close_case(rx, &value->set);
  }
}

static void rx_class_operation(Rx *rx, RxClass *left, RxClass *right, int intersect) {
  rx_class_ready(rx, right);
  rx_set_combine(rx, &left->set, &right->set, intersect ? 1 : 2);
  size_t kept = 0;
  for (size_t i = 0; i < left->string_count; i++) {
    if (rx_string_in(rx, right, &left->strings[i]) == intersect) {
      left->strings[kept++] = left->strings[i];
    } else {
      free(left->strings[i].range);
    }
  }
  left->string_count = kept;
}

/* The inside of a class after "[", with its "]". A nested or negated class
 * comes back as an ordinary set. At depth 0 the caller handles "^". */
static void rx_class_body(Rx *rx, RxClass *out, int depth) {
  int sets = rx->mode & RX_SETS, negated = depth && rx_take(rx, '^');
  size_t operands = 0;
  int operation = 0;
  if (depth > RX_MAX_DEPTH) {
    rx_fail(rx, "character class nested too deeply");
  }
  while (!rx_is(rx, 0, ']')) {
    if (!rx_more(rx)) {
      rx_fail(rx, "unterminated character class");
      return;
    }
    unsigned c = rx_peek(rx, 0);
    if (sets && (c == '&' || c == '-') && rx_is(rx, 1, (char)c)) {
      if (operands != 1 || (operation && operation != (int)c) ||
          rx_is(rx, 2, (char)c) || rx_is(rx, 2, ']')) {
        rx_fail(rx, "invalid set operation in character class");
        return;
      }
      rx->at += 2;
      if (!operation) {
        rx_class_ready(rx, out);
      }
      operation = (int)c;
      RxClass right = {0};
      uint32_t point;
      if (rx_member(rx, &right, &point, depth)) {
        rx_set_add(rx, &right.set, point, point);
      }
      rx_class_operation(rx, out, &right, c == '&');
      rx_class_free(&right);
      continue;
    }
    if (operation) {
      rx_fail(rx, "invalid set operation in character class");
      return;
    }
    operands++;
    uint32_t first, last;
    if (!rx_member(rx, out, &first, depth)) {
      /* A dash after \d is an error in u mode and a dash otherwise. */
      if (rx_is(rx, 0, '-') && !sets && rx_points(rx) && rx->at + 1 < rx->length &&
          !rx_is(rx, 1, ']')) {
        rx_fail(rx, "invalid character class");
      }
      continue;
    }
    last = first;
    if (rx_is(rx, 0, '-') && rx->at + 1 < rx->length && !rx_is(rx, 1, ']') &&
        !(sets && rx_is(rx, 1, '-'))) {
      rx->at++;
      operands++;
      if (!rx_member(rx, out, &last, depth)) {
        if (rx_points(rx)) {
          rx_fail(rx, "invalid character class");
          return;
        }
        rx_set_add(rx, &out->set, '-', '-');
        last = first;
      }
      if (last < first) {
        rx_fail(rx, "range out of order in character class");
        return;
      }
    }
    rx_set_add(rx, &out->set, first, last);
  }
  rx->at++;
  if (negated) {
    if (out->string_count) {
      rx_fail(rx, "negated character class may contain strings");
    }
    rx_class_ready(rx, out);
    rx_set_invert(rx, &out->set);
  }
}

/* Matches one member of VALUE and gives whether that can be the empty string. */
static int rx_class_match(Rx *rx, RxClass *value, int negated) {
  int empty = 0;
  if (value->string_count) {
    rx_emit(rx, "(?:");
    int any = 0;
    /* Longer strings first; the set stands for all strings of one point. */
    for (;;) {
      size_t best = value->string_count;
      for (size_t i = 0; i < value->string_count; i++) {
        if (value->strings[i].count &&
            (best == value->string_count ||
             value->strings[i].count > value->strings[best].count)) {
          best = i;
        }
        empty |= !value->strings[i].count && !any;
      }
      if (best == value->string_count) {
        break;
      }
      if (any++) {
        rx_unit(rx, '|');
      }
      for (size_t i = 0; i < value->strings[best].count; i++) {
        uint32_t range[] = {value->strings[best].range[i],
                            value->strings[best].range[i]};
        RxSet one = {range, 1, 1};
        if (rx_surrogate(range[0]) || range[0] == 0xfffd) {
          rx_class(rx, &one, NULL, 0, 0);
        } else {
          rx_point(rx, range[0]);
        }
      }
      value->strings[best].count = 0;
    }
    if (value->set.count || value->property_length) {
      if (any++) {
        rx_unit(rx, '|');
      }
      rx_class(rx, &value->set, value->properties, value->property_length, 0);
    }
    if (empty && any) {
      rx_unit(rx, '|');
    }
    rx_unit(rx, ')');
  } else {
    rx_class(rx, &value->set, value->properties, value->property_length, negated);
  }
  return empty;
}

/* Gives whether it can match nothing, as a string of a v class. STRINGS tells whether
 * it can match more than one character. */
static int rx_class_atom(Rx *rx, int *strings) {
  RxClass value = {0};
  int negated = rx_take(rx, '^');
  rx_class_body(rx, &value, 0);
  if (rx->error) {
    rx_class_free(&value);
    return 0;
  }
  if (value.string_count && negated) {
    rx_fail(rx, "negated character class may contain strings");
  }
  *strings = value.string_count != 0;
  int empty = rx_class_match(rx, &value, negated);
  rx_class_free(&value);
  return empty;
}

/* ---- Groups and names ---- */

/* Reads a name up to ">" and appends its units to rx->names. */
static int rx_group_name(Rx *rx, size_t *start, size_t *length) {
  *start = rx->names_count;
  for (int first = 1;; first = 0) {
    if (!rx_more(rx) || (first && rx_is(rx, 0, '>'))) {
      rx_fail(rx, "invalid capture group name");
      return 0;
    }
    if (rx_take(rx, '>')) {
      *length = rx->names_count - *start;
      return 1;
    }
    uint32_t c;
    if (rx_take(rx, '\\')) {
      if (!rx_take(rx, 'u') || !rx_unicode_escape(rx, 1, &c)) {
        rx_fail(rx, "invalid capture group name");
        return 0;
      }
    } else {
      c = rx_literal(rx, 1);
    }
    int valid = c == '$' || c == '_' || rx_letter(c) || (!first && rx_digit(c)) ||
                (!first && (c == 0x200c || c == 0x200d));
    if (!valid && c >= 128 && !rx_surrogate(c)) {
      size_t from = rx->count;
      RxSet found = {0};
      rx_emit(rx, first ? "\\p{ID_Start}" : "\\p{ID_Continue}");
      valid =
          rx->scan(rx->context, rx->out + from, rx->count - from, 0, c, c, &found) &&
          found.count;
      free(found.range);
      rx->count = from;
    }
    if (!valid) {
      rx_fail(rx, "invalid capture group name");
      return 0;
    }
    for (int i = c > 0xffff ? 0 : 1; i < 2; i++) {
      uint32_t unit = c <= 0xffff ? c
                      : i         ? 0xdc00 + ((c - 0x10000) & 1023)
                                  : 0xd800 + ((c - 0x10000) >> 10);
      rx->names = rx_grow(rx, rx->names, rx->names_count, &rx->names_capacity,
                          sizeof *rx->names);
      if (rx->names_count < rx->names_capacity) {
        rx->names[rx->names_count++] = (uint16_t)unit;
      }
    }
  }
}

static int rx_same_name(const Rx *rx, const RxName *name, size_t start, size_t length) {
  return name->length == length && !memcmp(rx->names + name->start, rx->names + start,
                                           length * sizeof *rx->names);
}

/* Two groups may share a name when no match can go through both: some
 * alternation holds them in different branches. */
static int rx_apart(const Rx *rx, uint32_t a, uint32_t b) {
  for (uint32_t i = a; i; i = rx->branch[i].parent) {
    for (uint32_t j = b; j; j = rx->branch[j].parent) {
      if (rx->branch[i].split == rx->branch[j].split) {
        return i != j;
      }
    }
  }
  return 0;
}

static void rx_open_group(Rx *rx) {
  uint32_t engine = (uint32_t)++rx->engine;
  rx->parent = rx_grow(rx, rx->parent, engine, &rx->parent_capacity, sizeof(uint32_t));
  if (engine < rx->parent_capacity) {
    rx->parent[engine] = rx->outer;
  }
  rx->outer = engine;
}

static uint32_t rx_new_branch(Rx *rx, uint32_t parent, uint32_t split) {
  uint32_t index = (uint32_t)rx->branch_count++;
  rx->branch = rx_grow(rx, rx->branch, index, &rx->branch_capacity, sizeof *rx->branch);
  if (index < rx->branch_capacity) {
    rx->branch[index] = (RxBranch){parent, split};
  }
  return index;
}

static int rx_disjunction(Rx *rx);

/* Emits a reference to any of COUNT groups: the one set in this repetition.
 * An unset group matches the empty string. */
static void rx_reference(Rx *rx, const uint32_t *groups, size_t count) {
  if (!count) {
    rx_emit(rx, "(?:)");
    return;
  }
  rx_emit(rx, "(?:");
  for (size_t i = 0; i < count; i++) {
    if (count > 1) {
      rx_emit(rx, i ? "|(?C'G" : "(?C'G");
      rx_number(rx, groups[i], 10);
      for (size_t j = 0; j < count; j++) {
        if (j != i) {
          rx_unit(rx, ',');
          rx_number(rx, groups[j], 10);
        }
      }
      rx_emit(rx, "')");
    }
    rx_emit(rx, "(?(");
    rx_number(rx, groups[i], 10);
    rx_emit(rx, ")\\");
    rx_number(rx, groups[i], 10);
    rx_unit(rx, ')');
  }
  rx_unit(rx, ')');
}

/* A reference before its group closes is always unset, except inside a
 * lookbehind, which runs from right to left. */
static int rx_referable(const Rx *rx, uint32_t group) {
  return rx->pass && ((group <= rx->groups && rx->closed[group]) || rx->behind);
}

static void rx_named_reference(Rx *rx) {
  size_t start, length;
  rx->references++;
  if (!rx_take(rx, '<') || !rx_group_name(rx, &start, &length)) {
    rx_fail(rx, "invalid named reference");
    return;
  }
  uint32_t groups[64];
  size_t count = 0, known = 0;
  for (size_t i = 0; i < rx->name_count; i++) {
    if (rx_same_name(rx, &rx->name[i], start, length)) {
      known++;
      if (rx_referable(rx, rx->name[i].group) && count < 64) {
        groups[count++] = rx->group[rx->name[i].group];
        rx->forward |= rx->name[i].group > rx->groups;
      }
    }
  }
  rx->names_count = start;
  if (rx->pass && !known) {
    rx_fail(rx, "invalid named capture referenced");
  }
  rx_reference(rx, groups, count);
}

#define RX_NO_GROUP SIZE_MAX

typedef struct {
  size_t open;     /* The parenthesis of a group, or RX_NO_GROUP. */
  uint32_t marker; /* The first empty group before a "+" loop. */
  int captures, empty, allowed;
  int shy; /* The number of shy parts before it. */
} RxAtom;

/* What stands after "(" and before the content of the group. */
typedef struct {
  uint32_t group; /* The program's number, or 0. */

  enum { RX_NO_ASSERTION, RX_LOOKS_BEHIND, RX_LOOKS_AHEAD } assertion;

  int negative;
} RxHead;

static RxHead rx_head(Rx *rx) {
  size_t open = rx->open_count++;
  RxHead head = {0};
  uint32_t group = 0;
  rx->repeated = rx_grow(rx, rx->repeated, open, &rx->open_capacity, 1);
  if (open >= rx->open_capacity) {
    return head;
  }
  if (!rx->pass) {
    rx->repeated[open] = 0;
  }
  if (!rx_take(rx, '?')) {
    group = (uint32_t)++rx->groups;
  } else if (rx_take(rx, ':')) {
    /* Below. */
  } else if (rx_is(rx, 0, '=') || rx_is(rx, 0, '!')) {
    head.assertion = RX_LOOKS_AHEAD;
    head.negative = rx->text[rx->at++] == '!';
  } else if (rx_is(rx, 0, '<') && (rx_is(rx, 1, '=') || rx_is(rx, 1, '!'))) {
    head.assertion = RX_LOOKS_BEHIND;
    head.negative = rx->text[rx->at + 1] == '!';
    rx->at += 2;
  } else if (rx_take(rx, '<')) {
    RxName name = {0};
    group = (uint32_t)++rx->groups;
    if (!rx_group_name(rx, &name.start, &name.length)) {
      return head;
    }
    name.group = group;
    name.branch = rx->here;
    if (rx->pass) {
      rx->names_count = name.start;
    } else {
      for (size_t i = 0; i < rx->name_count; i++) {
        if (rx_same_name(rx, &rx->name[i], name.start, name.length) &&
            !rx_apart(rx, rx->name[i].branch, name.branch)) {
          rx_fail(rx, "duplicate capture group name");
        }
      }
      rx->name =
          rx_grow(rx, rx->name, rx->name_count, &rx->name_capacity, sizeof *rx->name);
      if (rx->name_count < rx->name_capacity) {
        rx->name[rx->name_count++] = name;
      }
    }
  } else {
    unsigned seen = 0;
    int removing = 0;
    while (rx_more(rx) && !rx_is(rx, 0, ':')) {
      unsigned c = rx->text[rx->at++];
      unsigned bit = c == 'i' ? RX_IGNORE : c == 'm' ? RX_MULTI : c == 's' ? RX_DOT : 0;
      if (c == '-' && !removing) {
        removing = 1;
      } else if (!bit || (seen & bit)) {
        rx_fail(rx, "invalid group");
        return head;
      } else {
        seen |= bit;
        rx->mode = removing ? rx->mode & ~bit : rx->mode | bit;
      }
    }
    if (!rx_take(rx, ':') || !seen) {
      rx_fail(rx, "invalid group");
      return head;
    }
  }
  if (group) {
    rx->group = rx_grow(rx, rx->group, group, &rx->group_capacity, sizeof *rx->group);
    unsigned char *closed = realloc(rx->closed, rx->group_capacity + 1);
    if (!closed || group >= rx->group_capacity) {
      rx_fail(rx, "out of memory");
      return head;
    }
    rx->closed = closed;
    rx->closed[group] = 0;
  }
  head.group = group;
  return head;
}

/* Turns case folding on or off, as the mode says, up to a ")". */
static void rx_folding(Rx *rx) {
  rx_emit(rx, !(rx->mode & RX_IGNORE) ? "(?-i:" : rx_points(rx) ? "(?i:" : "(?ir:");
}

static int rx_escape(Rx *rx);
static int rx_plain_atom(Rx *rx, unsigned c);
static int rx_braces(Rx *rx, uint32_t *low, uint32_t *high);

#include "regexp_behind.h"

/* The atom after "(". Its ALLOWED is 0 for an assertion that no quantifier may
 * follow and 2 for one that it may. */
static void rx_group(Rx *rx, RxAtom *atom) {
  size_t open = atom->open = rx->open_count, before = rx->groups;
  uint32_t outer = rx->outer, varying = rx->varying;
  unsigned mode = rx->mode;
  int behind = rx->behind, parts = rx->choices, references = rx->references;
  RxHead head = rx_head(rx);
  uint32_t group = head.group;
  if (rx->error) {
    return;
  }
  int assertion =
      head.assertion == RX_LOOKS_AHEAD && !rx_points(rx) ? 2 : head.assertion != 0;
  int leftwards = rx->pass && head.assertion == RX_LOOKS_BEHIND &&
                  (rx->repeated[open] & RX_LEFTWARDS);
  if (assertion) {
    rx->behind = head.assertion == RX_LOOKS_BEHIND;
    if (!leftwards) {
      rx_emit(rx, rx->behind ? "(?<" : "(?");
      rx_unit(rx, head.negative ? '!' : '=');
    }
  }
  /* A repeated group that holds others becomes one itself, so that a match
   * can tell which of them belong to its last repetition. */
  int counted = group || (rx->pass && rx->repeated[open] && !assertion);
  int folding = (rx->mode ^ mode) & RX_IGNORE;
  if (counted && (rx->repeated[open] & RX_LOOP_ONCE)) {
    rx_open_group(rx);
    rx->outer = outer;
    atom->marker = (uint32_t)rx->engine;
    if (rx->repeated[open] & RX_LOOP_PLUS) {
      /* The comment tells a runner over another matcher what this is. */
      rx_open_group(rx);
      rx->outer = outer;
      rx_emit(rx, "(?:()|()(?#+))(?:");
    } else {
      rx_emit(rx, "()(?:");
    }
  }
  if (assertion) {
    rx->outer = 0;
  } else if (counted) {
    rx_open_group(rx);
    if (group) {
      rx->group[group] = (uint32_t)rx->engine;
    }
    rx_unit(rx, '(');
  }
  if (folding) {
    rx_folding(rx);
  } else if (!assertion && !counted) {
    rx_emit(rx, "(?:");
  }
  if (leftwards) {
    rx_behind(rx, head.negative);
  } else {
    atom->empty = rx_disjunction(rx);
  }
  if (!rx_take(rx, ')')) {
    rx_fail(rx, "unterminated group");
  }
  if (!leftwards) {
    rx_unit(rx, ')');
  }
  int held = rx->groups > before;
  if (!rx->pass && head.assertion == RX_LOOKS_BEHIND && !rx->error &&
      (rx->varying - varying > RX_LOOK_BACK || rx->references > references ||
       (held && (rx->varying > varying || rx->choices > parts)))) {
    rx->repeated[open] |= RX_LEFTWARDS;
    rx->varying += RX_LOOK_BACK + 1; /* For one around it. */
  }
  if (folding && counted) {
    rx_unit(rx, ')');
  }
  if (group && !rx->error) {
    rx->closed[group] = 1;
  }
  rx->mode = mode;
  rx->outer = outer;
  rx->behind = behind;
  atom->captures = held;
  atom->allowed = assertion == 1 ? 0 : assertion == 2 ? 2 : 1;
  atom->empty |= assertion != 0;
}

/* ---- Terms ---- */

static void rx_insert(Rx *rx, size_t at, const char *text) {
  size_t length = strlen(text), count = rx->count;
  rx_emit(rx, text);
  if (rx->count == count + length) {
    memmove(rx->out + at + length, rx->out + at, (count - at) * sizeof *rx->out);
    for (size_t i = 0; i < length; i++) {
      rx->out[at + i] = (unsigned char)text[i];
    }
  }
}

/* {n}, {n,} or {n,m} at the current place; numbers stop at a huge one. */
static int rx_braces(Rx *rx, uint32_t *low, uint32_t *high) {
  size_t at = rx->at + 1;
  uint32_t value[2] = {0, UINT32_MAX};
  size_t digits = 0;
  int bounds = 0;
  for (; at < rx->length; at++) {
    unsigned c = rx->text[at];
    if (rx_digit(c)) {
      if (!digits++) {
        value[bounds] = 0;
      }
      value[bounds] = value[bounds] > 400000000 ? 4000000001u + (uint32_t)digits
                                                : value[bounds] * 10 + c - '0';
    } else if (c == ',' && !bounds && digits) {
      bounds = 1;
      digits = 0;
    } else {
      break;
    }
  }
  if (at >= rx->length || rx->text[at] != '}' || (!bounds && !digits)) {
    return 0;
  }
  *low = value[0];
  *high = bounds ? value[1] : value[0];
  rx->at = at + 1;
  return 1;
}

/* Gives whether the whole term can match nothing. */
static int rx_quantifier(Rx *rx, size_t start, const RxAtom *atom) {
  uint32_t low, high;
  if (rx_take(rx, '*')) {
    low = 0;
    high = UINT32_MAX;
  } else if (rx_take(rx, '+')) {
    low = 1;
    high = UINT32_MAX;
  } else if (rx_take(rx, '?')) {
    low = 0;
    high = 1;
  } else if (!rx_is(rx, 0, '{') || !rx_braces(rx, &low, &high)) {
    return atom->empty;
  }
  if (!atom->allowed) {
    rx_fail(rx, "nothing to repeat");
    return 1;
  }
  if (high < low) {
    rx_fail(rx, "numbers out of order in quantifier");
    return 1;
  }
  int lazy = rx_take(rx, '?');
  rx->varying += high - low > RX_LOOK_BACK ? RX_LOOK_BACK + 1 : high - low;
  rx->varying += atom->captures && high > 1; /* Which round comes last? */
  /* Repeating a reference that matches nothing changes nothing. */
  int group = atom->open != RX_NO_GROUP && atom->allowed == 1;
  int empty = group && atom->empty, again = empty && high > 1;
  /* A top-level loop starts with an unset trailing marker. Inside another
   * loop a previous iteration can leave that marker at the very same offset. */
  int fresh = rx->depth == 1 && low == 1 && high <= RX_MAX_REPEAT;
  /* When a mandatory repetition matches nothing, the engine cannot tell it from the
   * start of the loop. That matters where the body tries nothing first. */
  if (!fresh && again && low && rx->shy > atom->shy &&
      (lazy || low > 1 || high <= RX_MAX_REPEAT)) {
    rx->uncertain = 1;
  }
  rx->shy += lazy && !low;
  if (!rx->pass && group && (atom->captures || (empty && !low) || again)) {
    int plus = !lazy && high > RX_MAX_REPEAT ? RX_LOOP_PLUS : 0;
    rx->repeated[atom->open] =
        (low == 1 && again ? RX_LOOP | RX_LOOP_ONCE | plus : RX_LOOP) |
        (atom->captures ? RX_HOLDS : 0);
  }
  if (low > RX_MAX_REPEAT) {
    if (low <= (1u << 28)) {
      rx_fail(rx, "quantifier is too large");
      return 1;
    }
    /* No string is that long, so nothing matches. */
    rx_emit(rx, "{0}(?!)");
    return 1;
  }
  if (atom->allowed == 2) {
    /* An assertion matches nothing, and an optional repetition that matches
     * nothing does not count. */
    rx_insert(rx, start, "(?:");
    rx_emit(rx, low ? ")" : "){0}");
    return 1;
  }
  if (empty && !low) {
    /* End such a repetition while the engine can still go back. */
    rx_insert(rx, start, "(?:");
    rx_emit(rx, "(?C1))");
  } else if (atom->marker && rx->repeated[atom->open] & RX_LOOP_PLUS) {
    /* The engine leaves a loop after a repetition that matches nothing, where
     * ECMAScript goes on with one that matches something. So all repetitions
     * must match something, and only when that fails, one matches nothing. The
     * group before the loop that was set last tells which of the two it is. */
    rx_emit(rx, "(?(?=(?C'G");
    rx_number(rx, atom->marker + 1, 10);
    rx_unit(rx, ',');
    rx_number(rx, atom->marker, 10);
    rx_emit(rx, "'))(?(?=(?C1))(?!))|(?C1)))");
  } else if (atom->marker) {
    /* A fresh trailing marker distinguishes an empty first iteration from
     * subsequent ones. Otherwise only a strictly later offset proves progress. */
    uint32_t outer = rx->outer;
    rx_open_group(rx);
    rx->outer = outer;
    uint32_t end = (uint32_t)rx->engine;
    rx_emit(rx, fresh ? "(?(?=(?C'G" : "(?(?!(?C'G");
    rx_number(rx, fresh ? end : atom->marker, 10);
    rx_unit(rx, ',');
    rx_number(rx, fresh ? atom->marker : end, 10);
    rx_emit(rx, "'))(?C1))())");
  }
  if (!low && high == 1) {
    rx_unit(rx, '?');
  } else if (high > RX_MAX_REPEAT && low < 2) {
    rx_unit(rx, low ? '+' : '*');
  } else {
    rx_unit(rx, '{');
    rx_number(rx, low, 10);
    if (high != low) {
      rx_unit(rx, ',');
      if (high <= RX_MAX_REPEAT) {
        rx_number(rx, high, 10);
      }
    }
    rx_unit(rx, '}');
  }
  if (lazy) {
    rx_unit(rx, '?');
  }
  return !low || atom->empty;
}

static void rx_character(Rx *rx, uint32_t point) {
  if (rx_points(rx) && (rx_surrogate(point) || point == 0xfffd)) {
    rx_emit(rx, "(?:");
    rx_units(rx, point, point);
    rx_unit(rx, ')');
  } else if (point > 127 && !rx_points(rx) && (rx->mode & RX_IGNORE)) {
    uint32_t range[] = {point, point};
    RxSet one = {range, 1, 1};
    rx_class(rx, &one, NULL, 0, 0);
  } else {
    rx_point(rx, point);
  }
}

/* Whether a match stands between a word character and another one, when two
 * letters outside ASCII count as word characters. */
static void rx_boundary(Rx *rx, int inside) {
  static const char word[] = "[0-9A-Z_a-z\\x{17f}\\x{212a}]";
  rx_emit(rx, "(?:(?<=");
  rx_emit(rx, word);
  rx_emit(rx, inside ? ")(?=" : ")(?!");
  rx_emit(rx, word);
  rx_emit(rx, ")|(?<!");
  rx_emit(rx, word);
  rx_emit(rx, inside ? ")(?!" : ")(?=");
  rx_emit(rx, word);
  rx_emit(rx, "))");
}

/* An escape outside a class, after its backslash. Gives 0 for \b and \B. */
static int rx_escape(Rx *rx) {
  if (!rx_more(rx)) {
    rx_fail(rx, "trailing backslash");
    return 0;
  }
  unsigned c = rx_peek(rx, 0);
  if (c == 'b' || c == 'B') {
    rx->at++;
    if (rx_folds(rx)) {
      rx_boundary(rx, c == 'B');
    } else {
      rx_emit(rx, c == 'b' ? "\\b" : "\\B");
    }
    return 0;
  }
  if (rx_among(c, "dDwW") && !(rx_folds(rx) && (c | 32) == 'w')) {
    rx->at++;
    rx_unit(rx, '\\');
    rx_unit(rx, c);
    return 1;
  }
  if (rx_among(c, "sSwW")) {
    RxSet set = {0};
    rx->at++;
    rx_escape_set(rx, c | 32, &set);
    rx_class(rx, &set, NULL, 0, c < 'a');
    free(set.range);
    return 1;
  }
  if (rx_points(rx) && rx_among(c, "pP")) {
    RxClass value = {0};
    rx->at++;
    rx_property(rx, c == 'P', &value);
    if (!rx->error) {
      rx_class_match(rx, &value, 0);
    }
    rx_class_free(&value);
    return 1;
  }
  if (c == 'k' && (rx_points(rx) || rx->named)) {
    rx->at++;
    rx_named_reference(rx);
    return 1;
  }
  if (c >= '1' && c <= '9') {
    size_t end = rx->at;
    uint32_t number = 0;
    while (end < rx->length && rx_digit(rx->text[end])) {
      number = number > 1000000 ? number : number * 10 + rx->text[end] - '0';
      end++;
    }
    if (!rx->pass) {
      /* Reference or octal escape, the number of groups decides later. */
      rx->at = end;
      rx->references++;
      return 1;
    }
    if (number <= rx->total) {
      int known = rx_referable(rx, number);
      rx->at = end;
      rx->forward |= known && number > rx->groups;
      rx_reference(rx, &rx->group[number], known);
      return 1;
    }
    if (rx_points(rx)) {
      rx_fail(rx, "invalid decimal escape");
      return 0;
    }
  }
  rx_character(rx, rx_character_escape(rx, 0));
  return 1;
}

/* ^, $, . or a character of its own. Gives 0 for the first two. */
static int rx_plain_atom(Rx *rx, unsigned c) {
  static const char lines[] = "\\x{a}\\x{d}\\x{2028}\\x{2029}]";
  if (c != '^' && c != '$' && c != '.') {
    rx_character(rx, rx_literal(rx, rx_points(rx)));
    return 1;
  }
  rx->at++;
  if (c != '.' && !(rx->mode & RX_MULTI)) {
    rx_emit(rx, c == '^' ? "\\A" : "\\z");
  } else if (c != '.') {
    rx_emit(rx, c == '^' ? "(?:\\A|(?<=[" : "(?:\\z|(?=[");
    rx_emit(rx, lines);
    rx_emit(rx, "))");
  } else if (rx->mode & RX_DOT) {
    rx_any(rx);
  } else {
    rx_emit(rx, "[^");
    rx_emit(rx, lines);
  }
  return c == '.';
}

/* Alternatives up to the end or a closing parenthesis. Gives whether one can match
 * nothing. A nested group costs two calls, this and rx_group. */
static int rx_disjunction(Rx *rx) {
  int empty = 0;
  uint32_t around = rx->here, split = ++rx->splits;
  if (++rx->depth > RX_MAX_DEPTH) {
    rx_fail(rx, "pattern nested too deeply");
  }
  do {
    int nothing = 1;
    rx->here = rx_new_branch(rx, around, split);
    while (rx_more(rx) && !rx_is(rx, 0, '|') && !rx_is(rx, 0, ')')) {
      size_t start = rx->count;
      RxAtom atom = {.open = RX_NO_GROUP, .allowed = 1, .shy = rx->shy};
      unsigned c = rx_peek(rx, 0);
      if (c == '(') {
        rx->at++;
        rx_group(rx, &atom);
      } else if (c == '[') {
        rx->at++;
        int strings;
        atom.empty = rx_class_atom(rx, &strings);
      } else if (c == '\\') {
        rx->at++;
        unsigned next = rx_peek(rx, 0);
        atom.allowed = rx_escape(rx);
        atom.empty = !atom.allowed || rx_digit(next) || next == 'k';
      } else if (c == '*' || c == '+' || c == '?') {
        rx_fail(rx, "nothing to repeat");
      } else if (c == '{' || c == '}' || c == ']') {
        uint32_t low, high;
        size_t at = rx->at;
        if (rx_points(rx)) {
          rx_fail(rx, "lone quantifier brackets");
        } else if (c == '{' && rx_braces(rx, &low, &high)) {
          rx_fail(rx, "nothing to repeat");
        } else {
          rx->at = at + 1;
          rx_point(rx, c);
        }
      } else {
        atom.allowed = rx_plain_atom(rx, c);
        atom.empty = !atom.allowed;
      }
      if (!rx->error) {
        nothing &= rx_quantifier(rx, start, &atom);
      }
    }
    empty |= nothing;
    if (rx_is(rx, 0, '|')) {
      rx->choices++;
      rx->shy += nothing;
      rx_unit(rx, '|');
      if (rx->depth == 1 && rx->leading) {
        /* The other alternatives would have to start later. */
        rx->no_leading = 1;
        rx_fail(rx, "leading run");
      }
    }
  } while (rx_take(rx, '|'));
  rx->here = around;
  rx->depth--;
  return empty;
}

/* "(?<=(X+))" at the start holds a run of any length, which a lookbehind of
 * the engine cannot. Match the run forwards from its first character instead,
 * step by step, and leave the start of the match to callout 2. */
static void rx_leading_run(Rx *rx) {
  static const char head[] = "(?<=(";
  size_t at = 0;
  while (at < sizeof head - 1 && rx_is(rx, at, head[at])) {
    at++;
  }
  if (at < sizeof head - 1 || rx->no_leading) {
    return;
  }
  rx->at = at;
  size_t begin = rx->count;
  rx_emit(rx, "(?<!");
  size_t start = rx->count;
  unsigned c = rx_peek(rx, 0);
  int single = 1;
  if (rx_take(rx, '[')) {
    int strings;
    rx_class_atom(rx, &strings);
  } else if (rx_take(rx, '\\')) {
    single = !rx_digit(rx_peek(rx, 0)) && !rx_is(rx, 0, 'k') && rx_escape(rx);
  } else if (c == '.') {
    rx->at++;
    rx_emit(rx, rx->mode & RX_DOT ? "" : "[^\\x{a}\\x{d}\\x{2028}\\x{2029}]");
    single = !(rx->mode & RX_DOT);
  } else if (!rx_more(rx) || rx_among(c, "^$*+?()[]{}|")) {
    single = 0;
  } else {
    rx_character(rx, rx_literal(rx, rx_points(rx)));
  }
  size_t end = rx->count;
  unsigned repeat = rx_peek(rx, 0);
  if (rx->error || !single || (repeat != '+' && repeat != '*') || !rx_is(rx, 1, ')') ||
      !rx_is(rx, 2, ')')) {
    rx->error = NULL;
    rx->at = 0;
    rx->count = begin;
    return;
  }
  rx->at += 3;
  rx_emit(rx, ")(");
  for (size_t i = start; i < end; i++) {
    rx_unit(rx, rx->out[i]);
  }
  rx_unit(rx, repeat);
  rx_emit(rx, "?)\\K(?C2)");
  rx->leading = 1;
  rx_open_group(rx);
  rx->outer = 0;
  rx->groups = 1;
  rx->group = rx_grow(rx, rx->group, 1, &rx->group_capacity, sizeof *rx->group);
  rx->closed = realloc(rx->closed, rx->group_capacity + 1);
  if (!rx->closed || rx->group_capacity < 2) {
    rx_fail(rx, "out of memory");
    return;
  }
  rx->group[1] = 1;
  rx->closed[1] = 1;
}

static void rx_free(Rx *rx) {
  free(rx->out);
  free(rx->names);
  free(rx->name);
  free(rx->branch);
  free(rx->repeated);
  free(rx->group);
  free(rx->parent);
  free(rx->closed);
  free(rx->cased.range);
}

/* Whether the engine numbers the program's groups otherwise. */
static int rx_renumbered(const Rx *rx) {
  return rx->engine != rx->total;
}

/* Whether a group must lie in the last repetition of another one to count. */
static int rx_nested(const Rx *rx) {
  for (size_t i = 1; i <= rx->total; i++) {
    if (rx->parent[rx->group[i]]) {
      return 1;
    }
  }
  return 0;
}

/* Fills RX from TEXT; rx->error is the reason when it is not a pattern. The
 * result is out[0..count), options 1 (case) and 2 (code points) from mode,
 * groups 1..total, and leading when the engine must search from the start. */
static void rx_translate(Rx *rx, const uint16_t *text, size_t length, unsigned mode,
                         RxScan scan, void *context) {
  *rx = (Rx){.text = text, .length = length, .scan = scan, .context = context};
  /* Annex B reads \k as a name only in a pattern that has one. */
  for (size_t i = 0, in_class = 0; i + 3 < length; i++) {
    if (text[i] == '\\') {
      i++;
    } else if (in_class) {
      in_class = text[i] != ']';
    } else if (text[i] == '[') {
      in_class = 1;
    } else if (text[i] == '(' && text[i + 1] == '?' && text[i + 2] == '<' &&
               text[i + 3] != '=' && text[i + 3] != '!') {
      rx->named = 1;
    }
  }
  /* The first pass counts groups and finds the repeated ones, which settles
   * their numbers for the second. A reference to a later group needs a third. */
  for (rx->pass = 0; rx->pass < 2 + rx->forward; rx->pass++) {
    rx->mode = mode;
    rx->at = rx->count = rx->open_count = rx->groups = rx->engine = 0;
    rx->outer = rx->here = rx->splits = 0;
    rx->branch_count = 1;
    rx->depth = rx->behind = 0;
    rx->varying = 0;
    rx->choices = rx->references = 0;
    if (!rx->pass) {
      rx->name_count = rx->names_count = 0;
    }
    rx->leading = 0;
    if (!rx_points(rx) && (mode & RX_IGNORE)) {
      /* Without code points, no ASCII letter equals another character. */
      rx_emit(rx, "(?r)");
    }
    rx_leading_run(rx);
    rx_disjunction(rx);
    if (rx->leading && rx->no_leading) {
      rx->error = NULL;
      rx->pass = -1;
      continue;
    }
    if (!rx->error && rx_more(rx)) {
      rx_fail(rx, "unmatched parenthesis");
    }
    if (rx->error) {
      return;
    }
    rx->total = rx->groups;
  }
}

#endif
