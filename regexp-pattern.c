/* Translates JavaScript patterns that a program makes while it runs. The compiler
 * translates literals with the same code. */
#include <stdlib.h>
#include <string.h>
#include <zx.h>

#include "regexp_escape.h"
#include "regexp_pattern.h"

/* A RxScan over the engine's matcher. */
static int scan_points(void *context, const uint16_t *pattern, size_t length,
                       int caseless, uint32_t first, uint32_t last, RxSet *out) {
  Rx *rx = context;
  Value text = zxv_concat(zxv_units_from(pattern, (unsigned)length), zx("+"));
  Value compiled =
      zxv_pattern_compile(text, COMPILE_POINTS | (caseless ? COMPILE_CASELESS : 0));
  if (zxv_is_string(compiled)) {
    return 0;
  }
  int width = first > 0xffff ? 2 : 1;
  while (first <= last) {
    uint32_t count = last - first + 1 > 0x8000 ? 0x8000 : last - first + 1;
    uint16_t *units = malloc(count * width * sizeof *units);
    if (!units) {
      return 0;
    }
    for (uint32_t i = 0; i < count; i++) {
      uint32_t point = first + i;
      if (width == 1) {
        units[i] = (uint16_t)point;
      } else {
        units[2 * i] = (uint16_t)(0xd800 + ((point - 0x10000) >> 10));
        units[2 * i + 1] = (uint16_t)(0xdc00 + ((point - 0x10000) & 1023));
      }
    }
    text = zxv_units_from(units, count * width);
    free(units);
    double at = 0;
    for (;;) {
      Value found = zxv_pattern_match(compiled, text, at, 0);
      if (zxv_same(found, zx_null())) {
        break;
      }
      double start = zx_number(zx_get(found, 0));
      at = zx_number(zx_get(found, 1));
      rx_set_push(rx, out, first + (uint32_t)(start / width),
                  first + (uint32_t)(at / width) - 1);
    }
    first += count;
  }
  return 1;
}

static Value escaped_source(const uint16_t *units, unsigned length) {
  size_t size = js_regexp_escape_units(units, length, NULL, 1);
  uint16_t *text = malloc(size * sizeof *text);
  if (!text) {
    zxv_throw(zxv_range_error(zx("regular expression is too large")));
  }
  js_regexp_escape_units(units, length, text, 1);
  Value result = zxv_units_from(text, (unsigned)size);
  free(text);
  return result;
}

/* The hidden state that regexp.c describes, or the reason why SOURCE is no pattern. */
static Value makeState(Value source, Value given) {
  int mode = (int)zx_number(given);
  unsigned length = (unsigned)zx_length(source);
  uint16_t *units = malloc((length + 1) * sizeof *units);
  if (!units) {
    zxv_throw(zxv_range_error(zx("regular expression is too large")));
  }
  zxv_unit_data(source, units, length);
  Rx rx;
  rx_translate(&rx, units, length, (unsigned)mode & RX_TEXT_FLAGS, scan_points, &rx);
  if (rx.error) {
    Value reason = zx(rx.error);
    rx_free(&rx);
    free(units);
    return reason;
  }
  source = escaped_source(units, length);
  free(units);
  Value groups = zx_undefined(), parents = zx_undefined(), names = zx_undefined();
  if (rx_renumbered(&rx)) {
    groups = zx_list(0);
    for (size_t i = 1; i <= rx.total; i++) {
      zxv_append(groups, zx((double)rx.group[i]));
    }
  }
  if (rx_nested(&rx)) {
    parents = zx_list(0);
    for (size_t i = 1; i <= rx.engine; i++) {
      zxv_append(parents, zx((double)rx.parent[i]));
    }
  }
  if (rx.name_count) {
    names = zx_array();
    for (size_t i = 0; i < rx.name_count; i++) {
      Value name =
          zxv_units_from(rx.names + rx.name[i].start, (unsigned)rx.name[i].length);
      zxv_append(names, zx_list(name, (double)rx.name[i].group));
    }
  }
  Value text = zxv_units_from(rx.out, (unsigned)rx.count);
  double whole = mode + (rx.leading ? LEADING_BIT : 0) + (double)rx.total * COUNT_BIT;
  rx_free(&rx);
  Value pattern = zxv_pattern_compile(text, RX_OPTIONS(mode));
  if (zxv_is_string(pattern)) {
    return pattern;
  }
  return zx_list(pattern, whole, source,
                 zx_list(groups, parents, names, (double)rx.engine));
}

static void zx_module_init(void) {
  zxv_export("makeState", zxv_callback(makeState));
}
