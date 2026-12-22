/* ECMAScript's operators for operands declared as numbers, booleans or text.
 * Such a value can still be missing at run time, as in `list[9] + 1`. Each
 * operator is its own small function, so a program links only what it uses.
 * Any other value came through a wrong type and is an error, never a result. */
#include <math.h>
#include <zx.h>

static void wrong(Value value, const char *operator) {
  zxv_throw(zxv_type_error(zxv_concat(zx(operator), zxv_typeof(value))));
}

static double number_of(Value value, const char *operator) {
  int kind = (int)zxv_value_type(value);
  if (kind == ZXV_NUMBER) {
    return zxv_as_number(value);
  }
  if (kind == ZXV_UNDEFINED) {
    return NAN;
  }
  if (kind != ZXV_NULL && kind != ZXV_BOOLEAN) {
    wrong(value, operator);
  }
  return zxv_truth(value);
}

#define OPERATOR(NAME, SYMBOL, RESULT)                                                 \
  static Value NAME(Value left, Value right) {                                         \
    double a = number_of(left, SYMBOL " on a value of type ");                         \
    double b = number_of(right, SYMBOL " on a value of type ");                        \
    return RESULT;                                                                     \
  }

OPERATOR(add, "+", zxv_number(a + b))
OPERATOR(subtract, "-", zxv_number(a - b))
OPERATOR(multiply, "*", zxv_number(a *b))
OPERATOR(divide, "/", zxv_number(a / b))
OPERATOR(remainder_of, "%", zxv_number(fmod(a, b)))
OPERATOR(less, "<", zxv_boolean(a < b))
OPERATOR(lessEqual, "<=", zxv_boolean(a <= b))
OPERATOR(greater, ">", zxv_boolean(a > b))
OPERATOR(greaterEqual, ">=", zxv_boolean(a >= b))

/* The runner's power is IEEE 754's, where 1 to any power is 1. */
OPERATOR(power, "**",
         zxv_number(isnan(b) || (isinf(b) && fabs(a) == 1) ? NAN : pow(a, b)))

static Value text_of(Value value) {
  int kind = (int)zxv_value_type(value);
  if (kind == ZXV_STRING) {
    return value;
  }
  if (kind > ZXV_BOOLEAN && kind != ZXV_NULL) {
    wrong(value, "+ on a value of type ");
  }
  return zxv_to_string(value);
}

/* `+` with an operand declared as text. If neither is text at run time, both
 * are missing or numbers, and the result is a number. */
static Value join(Value left, Value right) {
  if (!zxv_is_string(left) && !zxv_is_string(right)) {
    return add(left, right);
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
  zxv_export("less", zxv_callback(less));
  zxv_export("lessEqual", zxv_callback(lessEqual));
  zxv_export("greater", zxv_callback(greater));
  zxv_export("greaterEqual", zxv_callback(greaterEqual));
  zxv_export("join", zxv_callback(join));
}
