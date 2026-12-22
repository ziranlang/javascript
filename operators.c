/* ECMAScript's operators for operands that are not two numbers: conversion of
 * objects, strings, BigInts and symbols. Two numbers never need this module. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "number.h"

static Value primitive_key, to_bigint;

/* The value's class for these rules. BIG and SYMBOL are userdata underneath. */
enum { PLAIN, TEXT, BIG, SYMBOL };

static int class_of(Value value) {
  int kind = zxv_value_type(value);
  if (kind == ZXV_STRING) {
    return TEXT;
  }
  if (kind == ZXV_USERDATA) {
    Value name = zxv_userdata_class(value);
    return zx_equal(name, "BigInt") ? BIG : zx_equal(name, "Symbol") ? SYMBOL : PLAIN;
  }
  return PLAIN;
}

/* ToNumeric: a BigInt stays, anything else becomes a number. */
static Value to_numeric(Value input) {
  input = to_primitive(input, primitive_key, HINT_NUMBER);
  return class_of(input) == BIG ? input : zx(to_number(input, primitive_key));
}

/* 1 for two BigInts, 0 for two numbers. */
static int both_big(Value left, Value right) {
  int a = class_of(left) == BIG, b = class_of(right) == BIG;
  if (a != b) {
    type_error("Cannot mix BigInt and other types, use explicit conversions");
  }
  return a;
}

static unsigned word(Value value) {
  double number = zxv_as_number(value);
  if (!isfinite(number)) {
    return 0;
  }
  number = fmod(trunc(number), 4294967296.0);
  return (unsigned)(number < 0 ? number + 4294967296.0 : number);
}

static Value signed_word(unsigned value) {
  return zx(value < 0x80000000u ? (double)value : (double)value - 4294967296.0);
}

static Value text_of(Value value) {
  int kind = class_of(value);
  if (kind == SYMBOL) {
    type_error("Cannot convert a Symbol value to a string");
  }
  if (kind == TEXT) {
    return value;
  }
  return zxv_value_type(value) == ZXV_NUMBER ? number_text(zxv_as_number(value))
                                             : zxv_to_string(value);
}

static Value add(Value left, Value right) {
  left = to_primitive(left, primitive_key, HINT_DEFAULT);
  right = to_primitive(right, primitive_key, HINT_DEFAULT);
  if (class_of(left) == TEXT || class_of(right) == TEXT) {
    left = text_of(left);
    return zxv_concat(left, text_of(right));
  }
  left = to_numeric(left);
  right = to_numeric(right);
  return both_big(left, right) ? zxv_integer_add(left, right)
                               : zx(zxv_as_number(left) + zxv_as_number(right));
}

#define NUMERIC(NAME, INTEGER, NUMBER)                                                 \
  static Value NAME(Value left, Value right) {                                         \
    left = to_numeric(left);                                                           \
    right = to_numeric(right);                                                         \
    if (both_big(left, right)) {                                                       \
      return INTEGER(left, right);                                                     \
    }                                                                                  \
    return NUMBER;                                                                     \
  }

static double power_of(double base, double exponent) {
  return isnan(exponent) || (isinf(exponent) && fabs(base) == 1) ? NAN
                                                                 : pow(base, exponent);
}

NUMERIC(subtract, zxv_integer_subtract, zx(zxv_as_number(left) - zxv_as_number(right)))
NUMERIC(multiply, zxv_integer_multiply, zx(zxv_as_number(left) * zxv_as_number(right)))
NUMERIC(divide, zxv_integer_divide, zx(zxv_as_number(left) / zxv_as_number(right)))
NUMERIC(remainder_of, zxv_integer_remainder,
        zx(fmod(zxv_as_number(left), zxv_as_number(right))))
NUMERIC(power, zxv_integer_power,
        zx(power_of(zxv_as_number(left), zxv_as_number(right))))
NUMERIC(bit_and, zxv_integer_and, signed_word(word(left) & word(right)))
NUMERIC(bit_or, zxv_integer_or, signed_word(word(left) | word(right)))
NUMERIC(bit_xor, zxv_integer_xor, signed_word(word(left) ^ word(right)))
NUMERIC(shift_left, zxv_integer_shift_left,
        signed_word(word(left) << (word(right) & 31)))

static unsigned arithmetic_right(unsigned value, unsigned count) {
  unsigned moved = value >> count;
  return count && value >> 31 ? moved | ~0u << (32 - count) : moved;
}

NUMERIC(shift_right, zxv_integer_shift_right,
        signed_word(arithmetic_right(word(left), word(right) & 31)))

static Value unsigned_right(Value left, Value right) {
  left = to_numeric(left);
  right = to_numeric(right);
  if (both_big(left, right)) {
    type_error("BigInts have no unsigned right shift, use >> instead");
  }
  return zx((double)(word(left) >> (word(right) & 31)));
}

/* StringToBigInt. undefined for text that is no integer literal. */
static Value text_integer(Value text) {
  size_t start = 0, end = (size_t)zx_length(text);
  while (start < end && numeric_space((unsigned)zx_char_code(text, start))) {
    start++;
  }
  while (end > start && numeric_space((unsigned)zx_char_code(text, end - 1))) {
    end--;
  }
  if (start == end) {
    return zxv_call1(to_bigint, zx(0));
  }
  size_t at = start;
  int first = zx_char_code(text, at), base = 10;
  if (first == '+' || first == '-') {
    at++;
  } else if (first == '0' && end - at > 2) {
    int mark = (int)zx_char_code(text, at + 1) | 32;
    base = mark == 'x' ? 16 : mark == 'o' ? 8 : mark == 'b' ? 2 : 10;
    at += base == 10 ? 0 : 2;
  }
  if (at == end) {
    return zx_undefined();
  }
  for (; at < end; at++) {
    int c = zx_char_code(text, at);
    int digit = c >= '0' && c <= '9'                 ? c - '0'
                : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10
                                                     : 99;
    if (digit >= base) {
      return zx_undefined();
    }
  }
  return zxv_call1(to_bigint, zxv_units(text, start, end - start));
}

/* The order of a BigInt and any other primitive: -1, 0, 1, or 2 for neither. */
static int integer_order(Value integer, Value other) {
  if (class_of(other) == TEXT) {
    other = text_integer(other);
    if (zxv_same(other, zx_undefined())) {
      return 2;
    }
  } else if (class_of(other) != BIG) {
    double number = to_number(other, primitive_key);
    if (isnan(number)) {
      return 2;
    }
    if (isinf(number)) {
      return number > 0 ? -1 : 1;
    }
    Value whole = zxv_call1(to_bigint, zx(trunc(number)));
    if (zxv_same(integer, whole) || zxv_equal(integer, whole)) {
      return number > trunc(number) ? -1 : number < trunc(number);
    }
    other = whole;
  }
  return zxv_integer_less(integer, other) ? -1 : !zxv_equal(integer, other);
}

static int text_before(Value left, Value right) {
  size_t a = (size_t)zx_length(left), b = (size_t)zx_length(right);
  for (size_t i = 0; i < a && i < b; i++) {
    int x = zx_char_code(left, i), y = zx_char_code(right, i);
    if (x != y) {
      return x < y ? -1 : 1;
    }
  }
  return a < b ? -1 : a > b;
}

/* IsLessThan for both directions at once: -1, 0, 1, or 2 for neither. */
static int order(Value left, Value right) {
  left = to_primitive(left, primitive_key, HINT_NUMBER);
  right = to_primitive(right, primitive_key, HINT_NUMBER);
  int a = class_of(left), b = class_of(right);
  if (a == TEXT && b == TEXT) {
    return text_before(left, right);
  }
  if (a == SYMBOL || b == SYMBOL) {
    type_error("Cannot convert a Symbol value to a number");
  }
  if (a == BIG) {
    return integer_order(left, right);
  }
  if (b == BIG) {
    int reversed = integer_order(right, left);
    return reversed == 2 ? 2 : -reversed;
  }
  double x = to_number(left, primitive_key), y = to_number(right, primitive_key);
  return x < y ? -1 : x > y ? 1 : x == y ? 0 : 2;
}

static Value less(Value left, Value right) {
  return zx_bool(order(left, right) == -1);
}

static Value less_equal(Value left, Value right) {
  return zx_bool(order(left, right) <= 0);
}

static Value greater(Value left, Value right) {
  return zx_bool(order(left, right) == 1);
}

static Value greater_equal(Value left, Value right) {
  int result = order(left, right);
  return zx_bool(result == 0 || result == 1);
}

static int nothing(Value value) {
  int kind = zxv_value_type(value);
  return kind == ZXV_NULL || kind == ZXV_UNDEFINED;
}

/* IsLooselyEqual. */
static Value equal(Value left, Value right) {
  if (nothing(left) || nothing(right)) {
    return zx_bool(nothing(left) && nothing(right));
  }
  if (object(left) && object(right)) {
    return zx_bool(zxv_equal(left, right));
  }
  left = to_primitive(left, primitive_key, HINT_DEFAULT);
  right = to_primitive(right, primitive_key, HINT_DEFAULT);
  if (nothing(left) || nothing(right)) {
    return zx_bool(nothing(left) && nothing(right));
  }
  int a = class_of(left), b = class_of(right);
  if (a == b && (a != PLAIN || zxv_value_type(left) == zxv_value_type(right))) {
    return zx_bool(zxv_equal(left, right));
  }
  if (a == SYMBOL || b == SYMBOL) {
    return zx_bool(0);
  }
  if (a == BIG || b == BIG) {
    return zx_bool(
        !(a == BIG ? integer_order(left, right) : integer_order(right, left)));
  }
  return zx_bool(to_number(left, primitive_key) == to_number(right, primitive_key));
}

static Value negate(Value value) {
  value = to_numeric(value);
  return class_of(value) == BIG
             ? zxv_integer_subtract(zxv_call1(to_bigint, zx(0)), value)
             : zx(-zxv_as_number(value));
}

static Value numeric(Value value) {
  return zx(to_number(value, primitive_key));
}

static Value invert(Value value) {
  value = to_numeric(value);
  return class_of(value) == BIG ? zxv_integer_xor(value, zxv_call1(to_bigint, zx(-1)))
                                : signed_word(~word(value));
}

static void installOperators(Value primitiveKey, Value bigint) {
  primitive_key = primitiveKey;
  to_bigint = bigint;
}

static void zx_module_init(void) {
  primitive_key = to_bigint = zx_undefined();
  zxv_export("installOperators", zxv_callback(installOperators));
  zxv_export("add", zxv_callback(add));
  zxv_export("subtract", zxv_callback(subtract));
  zxv_export("multiply", zxv_callback(multiply));
  zxv_export("divide", zxv_callback(divide));
  zxv_export("remainder", zxv_callback(remainder_of));
  zxv_export("power", zxv_callback(power));
  zxv_export("bitAnd", zxv_callback(bit_and));
  zxv_export("bitOr", zxv_callback(bit_or));
  zxv_export("bitXor", zxv_callback(bit_xor));
  zxv_export("shiftLeft", zxv_callback(shift_left));
  zxv_export("shiftRight", zxv_callback(shift_right));
  zxv_export("unsignedRight", zxv_callback(unsigned_right));
  zxv_export("less", zxv_callback(less));
  zxv_export("lessEqual", zxv_callback(less_equal));
  zxv_export("greater", zxv_callback(greater));
  zxv_export("greaterEqual", zxv_callback(greater_equal));
  zxv_export("equal", zxv_callback(equal));
  zxv_export("negate", zxv_callback(negate));
  zxv_export("numeric", zxv_callback(numeric));
  zxv_export("invert", zxv_callback(invert));
}
