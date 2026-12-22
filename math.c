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
    return zx(ziran_canonical_nan(NAN));
  }
  return zx(ziran_scalar(operation, x, y));
}

static int installed;
static Value math_namespace, primitive_key, original_random;

/* The compiler calls these for Math.name(x) without building an argument list.
 * A program may still replace the method, so each call compares it with the
 * original first. The host functions run the shared scalar core, so results have
 * the same bits as numeric_method; the rest is written out for speed. */
static Value replaced(Value method, Value args) {
  if (zxv_value_type(method) != ZXV_FUNCTION) {
    type_error("value is not callable");
  }
  return zxv_call_receiver(method, math_namespace, args);
}

#define NUMBER(value)                                                                  \
  (zxv_is_number(value) ? zxv_as_number(value) : to_number(value, primitive_key))
/* ToUint32, with a short path for the usual range. */
#define WORD(x)                                                                        \
  ((x) >= 0 && (x) <= 4294967295.0    ? (uint32_t)(x)                                  \
   : (x) >= -2147483648.0 && (x) <= 0 ? (uint32_t)(int32_t)(x)                         \
                                      : ziran_modulo_u32(x))

/* NAN itself can be negative, depending on the host. */
#define QUIET_NAN ziran_canonical_nan(NAN)

#define UNARY_METHODS(X)                                                               \
  X(abs, x != x ? QUIET_NAN : fabs(x))                                                 \
  X(acos, acos(x))                                                                     \
  X(acosh, acosh(x))                                                                   \
  X(asin, asin(x))                                                                     \
  X(asinh, asinh(x))                                                                   \
  X(atan, atan(x))                                                                     \
  X(atanh, atanh(x))                                                                   \
  X(cbrt, cbrt(x))                                                                     \
  X(ceil, ceil(x))                                                                     \
  X(clz32, ziran_clz32(WORD(x)))                                                       \
  X(cos, cos(x))                                                                       \
  X(cosh, cosh(x))                                                                     \
  X(exp, exp(x))                                                                       \
  X(expm1, expm1(x))                                                                   \
  X(floor, floor(x))                                                                   \
  X(fround, x != x ? QUIET_NAN : (double)(float)x)                                     \
  X(f16round, ziran_scalar(ZIRAN_F16ROUND, x, NAN))                                    \
  X(log, log(x))                                                                       \
  X(log10, log10(x))                                                                   \
  X(log1p, log1p(x))                                                                   \
  X(log2, log2(x))                                                                     \
  X(round, x != x ? QUIET_NAN : ziran_round_half_up(x))                                \
  X(sign, x != x ? QUIET_NAN : x > 0 ? 1 : x < 0 ? -1 : x)                             \
  X(sin, sin(x))                                                                       \
  X(sinh, sinh(x))                                                                     \
  X(sqrt, sqrt(x))                                                                     \
  X(tan, tan(x))                                                                       \
  X(tanh, tanh(x))                                                                     \
  X(trunc, trunc(x))

#define BINARY_METHODS(X)                                                              \
  X(atan2, atan2(x, y))                                                                \
  X(hypot, hypot(x, y))                                                                \
  X(imul, (double)(int32_t)(WORD(x) * WORD(y)))                                        \
  X(max, x != x || y != y                             ? QUIET_NAN                      \
         : x > y || (x == 0 && y == 0 && !signbit(x)) ? x                              \
                                                      : y)                             \
  X(min, x != x || y != y                            ? QUIET_NAN                       \
         : x < y || (x == 0 && y == 0 && signbit(x)) ? x                               \
                                                     : y)                              \
  X(pow, y != y || ((x == 1 || x == -1) && isinf(y)) ? QUIET_NAN : pow(x, y))

#define DIRECT_UNARY(name, result)                                                     \
  static Value original_##name;                                                        \
  static Value direct_##name(Value input) {                                            \
    Value method = zx_get(math_namespace, #name);                                      \
    if (!zxv_same(method, original_##name)) {                                          \
      return replaced(method, zx_list(input));                                         \
    }                                                                                  \
    double x = NUMBER(input);                                                          \
    return zx(result);                                                                 \
  }

#define DIRECT_BINARY(name, result)                                                    \
  static Value original_##name;                                                        \
  static Value direct_##name(Value first, Value second) {                              \
    Value method = zx_get(math_namespace, #name);                                      \
    if (!zxv_same(method, original_##name)) {                                          \
      return replaced(method, zx_list(first, second));                                 \
    }                                                                                  \
    double x = NUMBER(first);                                                          \
    double y = NUMBER(second);                                                         \
    return zx(result);                                                                 \
  }

UNARY_METHODS(DIRECT_UNARY)
BINARY_METHODS(DIRECT_BINARY)

static Value direct_random(void) {
  Value method = zx_get(math_namespace, "random");
  if (!zxv_same(method, original_random)) {
    return replaced(method, zx_array());
  }
  return random_method(zx_undefined(), zx_undefined());
}

static Value getMath(void) {
  return math_namespace;
}

static void installMath(Value iteratorKey, Value primitiveKey, Value tagKey) {
  if (installed) {
    return;
  }
  Value math = math_namespace;
  primitive_key = primitiveKey;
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
#define KEEP_ORIGINAL(name, result) original_##name = zx_get(math, #name);
  UNARY_METHODS(KEEP_ORIGINAL)
  BINARY_METHODS(KEEP_ORIGINAL)
  original_random = zx_get(math, "random");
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
#define EXPORT_DIRECT(name, result)                                                    \
  zxv_export("direct_" #name, zxv_callback(direct_##name));
  UNARY_METHODS(EXPORT_DIRECT)
  BINARY_METHODS(EXPORT_DIRECT)
  zxv_export("direct_random", zxv_callback(direct_random));
}
