/* The operand rules of String.prototype's methods. The engine's operations take
 * texts and numbers. Any other receiver or operand comes here, is converted as
 * ECMAScript requires, and goes back to the same method. */
#include <zx.h>

#include "common.h"

static Value match_key, state_name;

static void installText(Value matchKey, Value stateName) {
  match_key = matchKey;
  state_name = stateName;
}

/* An omitted position stays omitted. */
static Value to_position(Value value) {
  int type = zxv_value_type(value);
  if (type == ZXV_NUMBER || type == ZXV_UNDEFINED) {
    return value;
  }
  return zx(zx_number(value));
}

/* The arguments are a fresh array, so positions are converted in their place. */
static void positions(Value args, int first) {
  for (int i = first; i < zx_length(args); i++) {
    zx_set(args, i, to_position(zx_get(args, i)));
  }
}

static Value numberOperands(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  positions(args, 0);
  return zxv_call_this(method, receiver, args);
}

static Value textOperand(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  zx_set(args, 0, to_text(zx_get(args, 0)));
  positions(args, 1);
  return zxv_call_this(method, receiver, args);
}

/* A search for a part refuses a pattern, which would never be found as text. */
static Value partOperand(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value part = zx_get(args, 0);
  int type = zxv_value_type(part);
  if (type == ZXV_OBJECT || type == ZXV_USERDATA || type == ZXV_FUNCTION ||
      type == ZXV_ARRAY) {
    Value matcher = zx_get(part, match_key);
    if (zxv_value_type(matcher) == ZXV_UNDEFINED
            ? zx_equal(zxv_call1(state_name, part), "RegExp")
            : zx_truth(matcher)) {
      zxv_throw(zxv_type_error(zx("a regular expression is not a text to search for")));
    }
  }
  return textOperand(receiver, args, method);
}

static Value padOperands(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value width = to_position(zx_get(args, 0)), fill = zx_get(args, 1);
  if (zxv_value_type(fill) != ZXV_UNDEFINED) {
    fill = to_text(fill);
  }
  return zxv_call_this(method, receiver, zx_list(width, fill));
}

static Value textOperands(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  for (int i = 0; i < zx_length(args); i++) {
    zx_set(args, i, to_text(zx_get(args, i)));
  }
  return zxv_call_this(method, receiver, args);
}

static Value textReceiver(Value receiver, Value args, Value method) {
  return zxv_call_this(method, to_text(receiver), args);
}

/* One language tag or a list of them, of which the first one counts. */
static Value languageOperand(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value tags = zx_get(args, 0), first = zx_undefined();
  int type = zxv_value_type(tags), count = 0;
  if (type == ZXV_STRING) {
    zxv_throw(zxv_range_error(zx("Incorrect locale information provided")));
  }
  if (type == ZXV_NULL) {
    zxv_throw(zxv_type_error(zx("Cannot convert undefined or null to object")));
  }
  if (type == ZXV_OBJECT && zx_equal(zxv_call1(state_name, tags), "Intl.Locale")) {
    tags = zx_list(tags);
    count = 1;
  } else if (type == ZXV_OBJECT || type == ZXV_ARRAY || type == ZXV_USERDATA) {
    /* An object without a length is an empty list. */
    Value size = zx_get(tags, "length");
    double length = zxv_is_number(size) ? zx_number(size) : 0;
    count = length > 0 ? (int)(length < 0x7fffffff ? length : 0x7fffffff) : 0;
  }
  for (int i = 0; i < count; i++) {
    Value tag = zx_get(tags, i);
    int kind = zxv_value_type(tag);
    if (kind != ZXV_STRING && kind != ZXV_OBJECT && kind != ZXV_USERDATA) {
      zxv_throw(zxv_type_error(zx("Language ID should be string or object.")));
    }
    tag = to_text(tag);
    zxv_call_this(method, zx(""), zx_list(tag));
    first = i ? first : tag;
  }
  return zxv_call_this(method, receiver, zx_list(first));
}

static Value fixedText(Value receiver, Value args, Value method) {
  (void)args;
  (void)method;
  return zx_join(zx("<tt>"), to_text(receiver), "</tt>");
}

static void zx_module_init(void) {
  zxv_export("installText", zxv_callback(installText));
  zxv_export("numberOperands", zxv_callback(numberOperands));
  zxv_export("textOperand", zxv_callback(textOperand));
  zxv_export("partOperand", zxv_callback(partOperand));
  zxv_export("padOperands", zxv_callback(padOperands));
  zxv_export("textOperands", zxv_callback(textOperands));
  zxv_export("textReceiver", zxv_callback(textReceiver));
  zxv_export("languageOperand", zxv_callback(languageOperand));
  zxv_export("fixedText", zxv_callback(fixedText));
}
