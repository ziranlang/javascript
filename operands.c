/* ECMAScript's operators for operands declared as numbers, booleans or text.
 * Such a value can still be missing at run time, as in `list[9] + 1`. Each
 * operator is its own small function, so a program links only what it uses.
 * Any other value came through a wrong type and is an error, never a result. */
#include <math.h>
#include <zx.h>

static int primitive(Value value) {
  int kind = (int)zxv_value_type(value);
  return kind == ZXV_NUMBER || kind == ZXV_UNDEFINED || kind == ZXV_NULL ||
         kind == ZXV_BOOLEAN;
}

static double number_of(Value value) {
  int kind = (int)zxv_value_type(value);
  return kind == ZXV_NUMBER      ? zxv_as_number(value)
         : kind == ZXV_UNDEFINED ? NAN
                                 : (double)zxv_truth(value);
}

/* The runner's operation on the first wrong value, which reports its type. */
#define REPORT(OPERATION) OPERATION(primitive(left) ? right : left, zx_undefined())

#define OPERATOR(NAME, OPERATION, RESULT)                                              \
  static double NAME(Value left, Value right) {                                        \
    if (!primitive(left) || !primitive(right)) {                                       \
      REPORT(OPERATION);                                                               \
    }                                                                                  \
    double a = number_of(left), b = number_of(right);                                  \
    return RESULT;                                                                     \
  }

OPERATOR(add, zxv_integer_add, a + b)
OPERATOR(subtract, zxv_integer_subtract, a - b)
OPERATOR(multiply, zxv_integer_multiply, a *b)
OPERATOR(divide, zxv_integer_divide, a / b)
OPERATOR(remainder_of, zxv_integer_remainder, fmod(a, b))

/* The runner's power is IEEE 754's, where 1 to any power is 1. */
OPERATOR(power, zxv_integer_power,
         isnan(b) || (isinf(b) && fabs(a) == 1) ? NAN : pow(a, b))

/* The runner takes each number modulo 2^32. */
#define BITS(NAME, OPERATION)                                                          \
  OPERATOR(NAME, OPERATION, zxv_as_number(OPERATION(zx(a), zx(b))))

BITS(bit_and, zxv_integer_and)
BITS(bit_or, zxv_integer_or)
BITS(bit_xor, zxv_integer_xor)
BITS(shift_left, zxv_integer_shift_left)
BITS(shift_right, zxv_integer_shift_right)

static double unsigned_right(Value left, Value right) {
  double word = bit_or(left, zx(0)), count = bit_and(right, zx(31));
  return floor((word < 0 ? word + 4294967296.0 : word) / pow(2, count));
}

/* Text with nothing has no order. */
static int unordered(Value left, Value right) {
  int a = (int)zxv_value_type(left), b = (int)zxv_value_type(right);
  return (a == ZXV_STRING && b == ZXV_UNDEFINED) ||
         (b == ZXV_STRING && a == ZXV_UNDEFINED);
}

#define ORDER(NAME, RESULT)                                                            \
  static Value NAME(Value left, Value right) {                                         \
    if (unordered(left, right)) {                                                      \
      return zxv_boolean(0);                                                           \
    }                                                                                  \
    if (!primitive(left) || !primitive(right)) {                                       \
      REPORT(zxv_integer_less);                                                        \
    }                                                                                  \
    double a = number_of(left), b = number_of(right);                                  \
    return zxv_boolean(RESULT);                                                        \
  }

ORDER(less, a < b)
ORDER(less_equal, a <= b)
ORDER(greater, a > b)
ORDER(greater_equal, a >= b)

static double negate(Value value) {
  return -add(value, zx_null());
}

static double numeric(Value value) {
  return add(value, zx_null());
}

static double invert(Value value) {
  return -1 - bit_or(value, zx_null());
}

static Value text_of(Value value) {
  if (zxv_is_string(value)) {
    return value;
  }
  if (!primitive(value)) {
    zxv_integer_add(value, zx_undefined());
  }
  return zxv_to_string(value);
}

/* `+` with an operand declared as text. If neither is text at run time, both
 * are missing or numbers, and the result is a number. */
static Value join(Value left, Value right) {
  if (!zxv_is_string(left) && !zxv_is_string(right)) {
    return zx(add(left, right));
  }
  left = text_of(left);
  return zxv_concat(left, text_of(right));
}

static void zx_module_init(void) {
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
  zxv_export("negate", zxv_callback(negate));
  zxv_export("numeric", zxv_callback(numeric));
  zxv_export("invert", zxv_callback(invert));
  zxv_export("less", zxv_callback(less));
  zxv_export("lessEqual", zxv_callback(less_equal));
  zxv_export("greater", zxv_callback(greater));
  zxv_export("greaterEqual", zxv_callback(greater_equal));
  zxv_export("join", zxv_callback(join));
}
