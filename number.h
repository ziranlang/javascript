/* Shared ECMAScript numeric conversion; include common.h first. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../math/decimal.h"

/* The module that reads any other number text, as the file that includes this
   header names it; a file outside this folder gives its own path. */
#ifndef JS_STRING_NUMBER_IMPORT
#define JS_STRING_NUMBER_IMPORT "./string-number.c"
#endif

/* ECMAScript owns the decimal point, exponent thresholds and special values.
 * The shared numeric core supplies only the shortest round-trip digits. */
static Value number_text(double value) {
  if (isnan(value)) {
    return zx("NaN");
  }
  if (isinf(value)) {
    return zx(value < 0 ? "-Infinity" : "Infinity");
  }
  if (value == 0) {
    return zx("0");
  }
  char digits[18], text[40];
  int point, count = ziran_shortest_digits(fabs(value), digits, &point);
  unsigned at = 0;
  if (value < 0) {
    text[at++] = '-';
  }
  if (point > 21 || point <= -6) {
    text[at++] = digits[0];
    if (count > 1) {
      text[at++] = '.';
      for (int i = 1; i < count; i++) {
        text[at++] = digits[i];
      }
    }
    text[at++] = 'e';
    text[at++] = point > 0 ? '+' : '-';
    unsigned exponent = (unsigned)abs(point - 1);
    char reversed[3];
    int length = 0;
    do {
      reversed[length++] = (char)('0' + exponent % 10);
      exponent /= 10;
    } while (exponent);
    while (length) {
      text[at++] = reversed[--length];
    }
  } else if (point <= 0) {
    text[at++] = '0';
    text[at++] = '.';
    for (int i = 0; i < -point; i++) {
      text[at++] = '0';
    }
    for (int i = 0; i < count; i++) {
      text[at++] = digits[i];
    }
  } else {
    for (int i = 0; i < point || i < count; i++) {
      if (i == point) {
        text[at++] = '.';
      }
      text[at++] = i < count ? digits[i] : '0';
    }
  }
  return zxv_string_from_utf8(text, at);
}

static int numeric_space(unsigned c) {
  return (c >= 9 && c <= 13) || c == 32 || c == 0xa0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
         c == 0x205f || c == 0x3000 || c == 0xfeff;
}

/* Reads plain decimal text of up to 15 digits, such as "12" or "-0.25". The digits
 * and the power of ten are exact numbers, so one division rounds correctly. */
static int short_number(Value input, size_t count, double *result) {
  static const double powers[] = {1e0, 1e1, 1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
                                  1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
  int negative = 0, digits = 0, places = -1;
  double value = 0;
  if (count == 0 || count > 17) {
    return 0;
  }
  for (size_t i = 0; i < count; i++) {
    int c = (int)zx_char_code(input, i);
    if (c >= '0' && c <= '9') {
      if (++digits > 15) {
        return 0;
      }
      value = value * 10 + (c - '0');
      places += places >= 0;
    } else if (c == '.' && places < 0) {
      places = 0;
    } else if (c == '-' && i == 0) {
      negative = 1;
    } else {
      return 0;
    }
  }
  if (!digits) {
    return 0;
  }
  if (places > 0) {
    value /= powers[places];
  }
  *result = negative ? -value : value;
  return 1;
}

#ifdef ZX_STRING_NUMBER_MODULE
/* StringNumericLiteral syntax and Unicode whitespace belong to this adapter.
 * Only string-number.c compiles this reader; every other module calls it. */
static double string_number_literal(Value input) {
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
#endif

/* Short plain decimals are read here; every other string goes to the one
 * reader in string-number.c. */
static double string_number(Value input) {
  double quick;
  if (short_number(input, (size_t)zx_length(input), &quick)) {
    return quick;
  }
#ifdef ZX_STRING_NUMBER_MODULE
  return string_number_literal(input);
#else
  return zxv_as_number(zx_call(zx_import(JS_STRING_NUMBER_IMPORT, "stringNumber"), input));
#endif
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
