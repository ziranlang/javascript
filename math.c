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

#include "common.h"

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
  return zxv_bind_method(sum_precise, iteratorKey);
}

#include "number.h"

/* Math.random ignores both the receiver and all supplied arguments. Seed
 * the realm's generator only when the method is actually invoked. */
static ZxRandom random_state;
static int seeded;

static Value random_method(Value context, Value args) {
  (void)context;
  (void)args;
  if (!seeded) {
    Value entropy = zxv_random_id();
    uint64_t seed = 0;
    for (int i = 0; i < 16; i++) {
      seed = seed * 31 + (unsigned)zx_char_code(entropy, i);
    }
    zx_random_seed(&random_state, seed);
    seeded = 1;
  }
  return zx(zx_random_unit(&random_state));
}

static Value numeric_method(Value context, Value args) {
  unsigned operation = (unsigned)zx_number(zx_get(context, 0));
  Value key = zx_get(context, 1);
  size_t count = (size_t)zx_length(args);
  if (operation >= ZIRAN_MINIMUM) {
    double result = operation == ZIRAN_MINIMUM   ? INFINITY
                    : operation == ZIRAN_MAXIMUM ? -INFINITY
                                                 : 0;
    for (size_t i = 0; i < count; i++) {
      double value = to_number(zx_get(args, i), key);
      result = ziran_scalar(operation, result, value);
    }
    return zx(result);
  }
  double x = count ? to_number(zx_get(args, 0), key) : NAN;
  double y = ziran_scalar_arity(operation) == 2 && count > 1
                 ? to_number(zx_get(args, 1), key)
                 : NAN;
  if (operation == ZIRAN_POW && (isnan(y) || ((x == 1 || x == -1) && isinf(y)))) {
    return zx(NAN);
  }
  return zx(ziran_scalar(operation, x, y));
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
      "abs",   "acos",   "acosh",    "asin", "asinh", "atan",  "atanh",
      "cbrt",  "ceil",   "clz32",    "cos",  "cosh",  "exp",   "expm1",
      "floor", "fround", "f16round", "log",  "log10", "log1p", "log2",
      "round", "sign",   "sin",      "sinh", "sqrt",  "tan",   "tanh",
      "trunc", "atan2",  "imul",     "pow",  "min",   "max",   "hypot"};
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    Value context = zx_list(i, primitiveKey);
    define_method(math, names[i], ziran_scalar_arity(i),
                  zxv_bind_method(numeric_method, context));
  }
  define_method(math, "random", 0, zxv_bind_method(random_method, zx_undefined()));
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
  installed = 1;
}

static void zx_module_init(void) {
  math_namespace = zx_object();
  zxv_export("getMath", zxv_callback(getMath));
  zxv_export("createSumPrecise", zxv_callback(createSumPrecise));
  zxv_export("installMath", zxv_callback(installMath));
}
