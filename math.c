#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zx.h>
#include "../math/sum.h"
#include "../math/scalar.h"
#include "../math/random.h"
#include "../math/decimal.h"

/* This is ECMAScript policy, above the value-free numeric core. The realm
 * supplies its iterator key; this module neither creates a second Symbol
 * registry nor imports a host Math implementation. */
static int object(Value value) {
  int type = zxv_value_type(value);
  if (type == ZXV_ARRAY || type == ZXV_OBJECT || type == ZXV_FUNCTION ||
      type == ZXV_TABLE || type == ZXV_PROMISE) {
    return 1;
  }
  if (type == ZXV_USERDATA) {
    Value name = zxv_userdata_class(value);
    return !zx_equal(name, "Symbol") && !zx_equal(name, "BigInt");
  }
  return 0;
}

static void type_error(const char *message) {
  zxv_throw(zxv_type_error(zx(message)));
}

static Value invoke(Value method, Value receiver) {
  if (zxv_value_type(method) != ZXV_FUNCTION) {
    type_error("iterator method is not callable");
  }
  return zxv_call_receiver(method, receiver, zx_array());
}

static Value close_iterator(Value iterator, Value unused) {
  (void)unused;
  Value finish = zx_get(iterator, "return");
  if (!zxv_same(finish, zx_undefined()) && !zxv_same(finish, zx_null())) {
    Value result = invoke(finish, iterator);
    if (!object(result)) {
      type_error("iterator return must return an object");
    }
  }
  return zx_undefined();
}

static void close_and_throw(Value iterator, Value error) {
  /* IteratorClose preserves the original throw even if return fails. */
  zxv_protect(zxv_bind(close_iterator, iterator));
  zxv_throw(error);
}

static Value sum_iterator(Value iterator, Value next, uint64_t count) {
  ZiranSum sum;
  ziran_sum_init(&sum);
  int negative_zero = 1;
  double exceptional = 0;
  for (;;) {
    /* A failed next/done/value read does not close its own iterator. */
    Value step = invoke(next, iterator);
    if (!object(step)) {
      type_error("iterator next must return an object");
    }
    if (zx_truth(zx_get(step, "done"))) {
      break;
    }
    Value value = zx_get(step, "value");
    if (++count > UINT64_C(9007199254740991)) {
      close_and_throw(iterator,
                      zxv_range_error(zx("too many numbers for Math.sumPrecise")));
    }
    if (!zxv_is_number(value)) {
      Value error = zxv_type_error(zx("Math.sumPrecise requires numbers"));
      close_and_throw(iterator, error);
    }
    double number = zxv_as_number(value);
    if (!isfinite(number)) {
      exceptional += number;
    } else {
      negative_zero &= number == 0 && signbit(number);
      ziran_sum_add(&sum, number);
    }
  }
  return zx(exceptional != 0 ? exceptional : ziran_sum_result(&sum, negative_zero));
}

static Value sum_precise(Value iterator_key, Value arguments) {
  Value input = zx_get(arguments, 0);
  if (zxv_same(input, zx_null()) || zxv_same(input, zx_undefined())) {
    type_error("Math.sumPrecise requires an iterable");
  }
  Value iterator = invoke(zxv_get(input, iterator_key), input);
  if (!object(iterator)) {
    type_error("iterator method must return an object");
  }
  return sum_iterator(iterator, zx_get(iterator, "next"), 0);
}

static Value createSumPrecise(Value iteratorKey) {
  return zxv_bind(sum_precise, iteratorKey);
}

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
  if (object(input)) {
    Value exotic = zxv_get(input, primitive_key);
    if (!zxv_same(exotic, zx_null()) && !zxv_same(exotic, zx_undefined())) {
      if (zxv_value_type(exotic) != ZXV_FUNCTION) {
        type_error("Symbol.toPrimitive is not callable");
      }
      input = zxv_call_receiver(exotic, input, zx_list("number"));
      if (object(input)) {
        type_error("Cannot convert object to primitive value");
      }
    } else {
      Value receiver = input;
      int converted = 0;
      for (int i = 0; i < 2; i++) {
        Value method = zx_get(receiver, i ? "toString" : "valueOf");
        if (zxv_value_type(method) == ZXV_FUNCTION) {
          Value result = zxv_call_receiver(method, receiver, zx_array());
          if (!object(result)) {
            input = result;
            converted = 1;
            break;
          }
        }
      }
      if (!converted) {
        type_error("Cannot convert object to primitive value");
      }
    }
  }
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

static ZxRandom random_state;

enum { M_MIN = ZIRAN_POW + 1, M_MAX, M_HYPOT, M_RANDOM };

static Value numeric_method(Value context, Value args) {
  unsigned operation = (unsigned)zx_number(zx_get(context, 0));
  Value key = zx_get(context, 1);
  size_t count = (size_t)zx_length(args);
  if (operation == M_RANDOM) {
    return zx(zx_random_unit(&random_state));
  }
  if (operation >= M_MIN) {
    double result = operation == M_MIN ? INFINITY : operation == M_MAX ? -INFINITY : 0;
    for (size_t i = 0; i < count; i++) {
      double value = to_number(zx_get(args, i), key);
      result = ziran_scalar(operation, result, value);
    }
    return zx(result);
  }
  double x = count ? to_number(zx_get(args, 0), key) : NAN;
  double y =
      operation >= ZIRAN_ATAN2 && count > 1 ? to_number(zx_get(args, 1), key) : NAN;
  if (operation == ZIRAN_POW && (isnan(y) || ((x == 1 || x == -1) && isinf(y)))) {
    return zx(NAN);
  }
  return zx(ziran_scalar(operation, x, y));
}

static void define_method(Value math, const char *name, int length, Value function) {
  zxv_define_property(function, zx("name"), zx_props("value", name, "configurable", 1));
  zxv_define_property(function, zx("length"),
                      zx_props("value", length, "configurable", 1));
  zxv_define_property(math, zx(name),
                      zx_props("value", function, "writable", 1, "configurable", 1));
}

static int installed;
static Value math_namespace;

static Value getMath(void) {
  return math_namespace;
}

static void installMath(Value iteratorKey, Value primitiveKey, Value tagKey) {
  if (installed) {
    return;
  }
  Value math = math_namespace;
  static const char *const names[] = {
      "abs",      "acos",  "acosh", "asin",  "asinh", "atan",  "atanh", "cbrt",
      "ceil",     "clz32", "cos",   "cosh",  "exp",   "expm1", "floor", "fround",
      "f16round", "log",   "log10", "log1p", "log2",  "round", "sign",  "sin",
      "sinh",     "sqrt",  "tan",   "tanh",  "trunc", "atan2", "imul",  "pow",
      "min",      "max",   "hypot", "random"};
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    Value context = zx_list(i, primitiveKey);
    define_method(math, names[i],
                  i == M_RANDOM      ? 0
                  : i >= ZIRAN_ATAN2 ? 2
                                     : 1,
                  zxv_bind(numeric_method, context));
  }
  define_method(math, "sumPrecise", 1, createSumPrecise(iteratorKey));
  static const char *const constants[] = {"E",     "LN10", "LN2",     "LOG10E",
                                          "LOG2E", "PI",   "SQRT1_2", "SQRT2"};
  static const double values[] = {
      2.718281828459045,  2.302585092994046, 0.6931471805599453, 0.4342944819032518,
      1.4426950408889634, 3.141592653589793, 0.7071067811865476, 1.4142135623730951};
  for (unsigned i = 0; i < sizeof constants / sizeof *constants; i++) {
    zxv_define_property(math, zx(constants[i]), zx_props("value", values[i]));
  }
  zxv_define_property(math, tagKey, zx_props("value", "Math", "configurable", 1));
  Value entropy = zxv_random_id();
  uint64_t seed = 0;
  for (int i = 0; i < 16; i++) {
    seed = seed * 31 + (unsigned)zx_char_code(entropy, i);
  }
  zx_random_seed(&random_state, seed);
  installed = 1;
}

static void zx_module_init(void) {
  math_namespace = zx_object();
  zxv_export("getMath", zxv_callback(getMath));
  zxv_export("createSumPrecise", zxv_callback(createSumPrecise));
  zxv_export("installMath", zxv_callback(installMath));
}
