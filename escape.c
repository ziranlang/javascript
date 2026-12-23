/* escape and unescape, which older programs still use for texts of bytes. */
#include <zx.h>
#include "common.h"

static int hex_digit(int c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}

/* The text of the first argument, after the receiver. */
static Value argument_text(Value args) {
  Value value = zx_get(args, 1);
  return to_text(object(value) ? to_primitive(value, WELL_KNOWN("toPrimitive"), 1)
                               : value);
}

static Value escape_text(Value unused, Value args) {
  (void)unused;
  static const char digits[] = "0123456789ABCDEF";
  Value text = argument_text(args), out = zx_array();
  int length = zx_length(text), start = 0;
  for (int i = 0; i < length; i++) {
    int c = zx_char_code(text, i);
    if ((c >= '0' && c <= '9') || (c >= '@' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        c == '*' || c == '_' || c == '+' || c == '-' || c == '.' || c == '/') {
      continue;
    }
    zxv_append(out, zxv_units(text, start, i - start));
    start = i + 1;
    Value code = zxv_concat(zxv_char(digits[c >> 4 & 15]), zxv_char(digits[c & 15]));
    zxv_append(out, c < 256 ? zx_join("%", code)
                            : zx_join("%u", zxv_char(digits[c >> 12]),
                                      zxv_char(digits[c >> 8 & 15]), code));
  }
  if (!start) {
    return text;
  }
  zxv_append(out, zxv_units_after(text, start));
  return zxv_join_items(out, zx(""));
}

/* The unit of WIDTH digits at AT, or -1. */
static int hex_unit(Value text, int at, int width) {
  int unit = 0;
  if (at + width > zx_length(text)) {
    return -1;
  }
  for (int i = 0; i < width; i++) {
    int digit = hex_digit(zx_char_code(text, at + i));
    if (digit < 0) {
      return -1;
    }
    unit = unit << 4 | digit;
  }
  return unit;
}

static Value unescape_text(Value unused, Value args) {
  (void)unused;
  Value text = argument_text(args), out = zx_array();
  int length = zx_length(text), start = 0;
  for (int i = 0; i < length; i++) {
    if (zx_char_code(text, i) != '%') {
      continue;
    }
    int wide = i + 1 < length && zx_char_code(text, i + 1) == 'u';
    int digits = wide ? 4 : 2, size = digits + 1 + wide;
    int unit = hex_unit(text, i + 1 + wide, digits);
    if (unit < 0) {
      continue;
    }
    zxv_append(out, zxv_units(text, start, i - start));
    zxv_append(out, zxv_char((unsigned)unit));
    start = i + size;
    i = start - 1;
  }
  if (!start) {
    return text;
  }
  zxv_append(out, zxv_units_after(text, start));
  return zxv_join_items(out, zx(""));
}

static void zx_module_init(void) {
  Value none = zx_undefined();
  zxv_export("escape", zxv_bind_receiver(escape_text, none, zx("escape"), zx(1)));
  zxv_export("unescape", zxv_bind_receiver(unescape_text, none, zx("unescape"), zx(1)));
}
