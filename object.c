#include <math.h>
#include <zx.h>
#include "common.h"

static int installed;
static Value primitive_key;

static Value property_key(Value input) {
  Value key = to_primitive(input, primitive_key, 1);
  if (zxv_value_type(key) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(key), "Symbol")) {
    return key;
  }
  return zx_text(key);
}

static Value has_own(Value descriptor, Value args) {
  Value target = zx_get(args, 0);
  if (zxv_same(target, zx_null()) || zxv_same(target, zx_undefined())) {
    type_error("Object.hasOwn requires an object");
  }
  Value key = property_key(zx_get(args, 1));
  Value own = zxv_call2(descriptor, target, key);
  return zx_bool(!zxv_same(own, zx_undefined()));
}

static Value same_value(Value unused, Value args) {
  (void)unused;
  Value a = zx_get(args, 0), b = zx_get(args, 1);
  if (zxv_is_number(a) && zxv_is_number(b)) {
    double x = zx_number(a), y = zx_number(b);
    if (x == 0 && y == 0) {
      return zx_bool(signbit(x) == signbit(y));
    }
    return zx_bool(x == y || (isnan(x) && isnan(y)));
  }
  /* BigInts are primitive values even on engines with heap-backed limbs. */
  if (zxv_value_type(a) == ZXV_USERDATA && zxv_value_type(b) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(a), "BigInt") &&
      zx_equal(zxv_userdata_class(b), "BigInt")) {
    return zx_bool(zxv_same(zx_text(a), zx_text(b)));
  }
  return zx_bool(zxv_same(a, b));
}

static Value add_entry(Value state, Value unused) {
  (void)unused;
  Value result = zx_get(state, 0);
  Value entry = zx_get(state, 1);
  if (!object(entry)) {
    type_error("expected a key-value entry");
  }
  Value input = zx_get(entry, "0");
  Value value = zx_get(entry, "1");
  Value key = property_key(input);
  Value data =
      zx_props("value", value, "enumerable", 1, "writable", 1, "configurable", 1);
  if (!zx_truth(zxv_define_property(result, key, data))) {
    type_error("cannot define entry");
  }
  return zx_undefined();
}

static Value from_entries(Value iterator_key, Value args) {
  Value input = zx_get(args, 0);
  if (!object(input) && !zxv_is_string(input)) {
    type_error("expected an iterable or iterator");
  }
  Value iterator = invoke(zxv_get(input, iterator_key), input);
  if (!object(iterator)) {
    type_error("expected an iterator object");
  }
  Value next = zx_get(iterator, "next");
  Value result = zx_object();
  Value state = zx_list(result, zx_undefined());
  Value add = zxv_bind(add_entry, state);
  for (;;) {
    Value step = invoke(next, iterator);
    if (!object(step)) {
      type_error("iterator next must return an object");
    }
    if (zx_truth(zx_get(step, "done"))) {
      return result;
    }
    /* As in iterator_read, failed next/done/value reads leave no active
     * record to close. Protect only the consumer of a successful step. */
    zx_set(state, 1, zx_get(step, "value"));
    Value outcome = zxv_protect(add);
    if (!zx_truth(zx_get(outcome, 0))) {
      close_and_throw(iterator, zx_get(outcome, 1));
    }
  }
}

static void installObject(Value target, Value descriptor, Value iteratorKey,
                          Value primitiveKey) {
  if (installed) {
    return;
  }
  primitive_key = primitiveKey;
  define_method(target, "fromEntries", 1, zxv_bind_method(from_entries, iteratorKey));
  define_method(target, "is", 2, zxv_bind_method(same_value, zx_undefined()));
  define_method(target, "hasOwn", 2, zxv_bind_method(has_own, descriptor));
  installed = 1;
}

static void zx_module_init(void) {
  zxv_export("installObject", zxv_callback(installObject));
}
