/* The operand rule of Number.prototype's text methods. The engine formats a
 * number with a number of digits or a radix. Any other operand comes here,
 * is converted as ECMAScript's ToNumber requires, and goes back to METHOD. */
#include <zx.h>

static Value number_function;

static void installNumber(Value numberFunction) {
  number_function = numberFunction;
}

static Value numberOperand(Value receiver, Value args, Value method) {
  Value value = zx_get(args, 0);
  /* Number() accepts a BigInt, ToNumber does not. */
  if (zxv_value_type(value) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(value), "BigInt")) {
    zxv_throw(zxv_type_error(zx("Cannot convert a BigInt to a number")));
  }
  return zxv_call_this(method, receiver, zx_list(zxv_call1(number_function, value)));
}

static void zx_module_init(void) {
  zxv_export("installNumber", zxv_callback(installNumber));
  zxv_export("numberOperand", zxv_callback(numberOperand));
}
