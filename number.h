/* Shared ECMAScript numeric conversion; include common.h first. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../math/decimal.h"

static int numeric_space(unsigned c) {
  return (c >= 9 && c <= 13) || c == 32 || c == 0xa0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
         c == 0x205f || c == 0x3000 || c == 0xfeff;
}

/* StringNumericLiteral syntax and Unicode whitespace belong to this adapter. */
static double string_number(Value input) {
  size_t start = 0, end = (size_t)zx_length(input);
  while (start < end && numeric_space((unsigned)zx_char_code(input, start))) {
    start++;
  }
  while (end > start && numeric_space((unsigned)zx_char_code(input, end - 1))) {
    end--;
  }
  if (start == end) {
    return 0;
  }
  size_t count = end - start;
  char *text = malloc(count + 1);
  if (!text) {
    zxv_throw(zxv_range_error(zx("numeric text allocation failed")));
  }
  for (size_t i = 0; i < count; i++) {
    unsigned c = (unsigned)zx_char_code(input, start + i);
    if (!c || c > 127) {
      free(text);
      return NAN;
    }
    text[i] = (char)c;
  }
  text[count] = 0;
  size_t at = text[0] == '+' || text[0] == '-' ? 1 : 0;
  int negative = text[0] == '-';
  if (count - at == 8 && !memcmp(text + at, "Infinity", 8)) {
    free(text);
    return negative ? -INFINITY : INFINITY;
  }
  unsigned base = !at && count >= 2 && text[0] == '0'
                      ? text[1] == 'x' || text[1] == 'X'   ? 16
                        : text[1] == 'o' || text[1] == 'O' ? 8
                        : text[1] == 'b' || text[1] == 'B' ? 2
                                                           : 0
                      : 0;
  if (base) {
    double result = ziran_radix_integer(text + 2, count - 2,
                                        base == 16  ? 4
                                        : base == 8 ? 3
                                                    : 1);
    free(text);
    return result;
  }
  size_t digits = 0;
  int point = 0;
  int64_t exponent = 0;
  while (at < count) {
    char c = text[at];
    if (c >= '0' && c <= '9') {
      text[digits++] = c;
      exponent -= point;
    } else if (c == '.' && !point) {
      point = 1;
    } else {
      break;
    }
    at++;
  }
  int valid = digits != 0;
  if (at < count && (text[at] == 'e' || text[at] == 'E')) {
    at++;
    int minus = at < count && text[at] == '-';
    if (at < count && (text[at] == '+' || text[at] == '-')) {
      at++;
    }
    size_t first = at;
    int64_t power = 0;
    while (at < count && text[at] >= '0' && text[at] <= '9') {
      if (power <= (int64_t)count + 10000) {
        power = power * 10 + (text[at] - '0');
      }
      at++;
    }
    valid &= first != at;
    exponent += minus ? -power : power;
  }
  double result = valid && at == count ? ziran_decimal(text, digits, exponent) : NAN;
  free(text);
  return negative ? -result : result;
}

/* ToPrimitive ordering and primitive conversion are adapter policy. */
static double to_number(Value input, Value primitive_key) {
  input = to_primitive(input, primitive_key, 0);
  int kind = zxv_value_type(input);
  if (kind == ZXV_UNDEFINED) {
    return NAN;
  }
  if (kind == ZXV_NULL) {
    return 0;
  }
  if (kind == ZXV_BOOLEAN) {
    return zx_truth(input) ? 1 : 0;
  }
  if (kind == ZXV_STRING) {
    return string_number(input);
  }
  if (kind == ZXV_USERDATA) {
    Value name = zxv_userdata_class(input);
    if (zx_equal(name, "Symbol") || zx_equal(name, "BigInt")) {
      type_error("Cannot convert Symbol or BigInt to number");
    }
  }
  if (kind != ZXV_NUMBER) {
    type_error("Cannot convert value to number");
  }
  return zxv_as_number(input);
}
