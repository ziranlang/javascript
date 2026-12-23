#include <math.h>
#include <zx.h>
#include "common.h"

static int installed;
static Value primitive_key;
static Value object_constructor;
static Value object_descriptor;

static Value property_key(Value input) {
  Value key = to_primitive(input, primitive_key, 1);
  if (zxv_value_type(key) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(key), "Symbol")) {
    return key;
  }
  return zx_text(key);
}

static Value accessor_receiver(Value receiver) {
  if (zxv_same(receiver, zx_null()) || zxv_same(receiver, zx_undefined())) {
    type_error("accessor method requires an object receiver");
  }
  return object(receiver) ? receiver : zxv_call1(object_constructor, receiver);
}

static Value define_accessor(Value setter, Value args) {
  Value receiver = accessor_receiver(zx_get(args, 0));
  Value callback = zx_get(args, 2);
  if (zxv_value_type(callback) != ZXV_FUNCTION) {
    type_error("accessor must be callable");
  }
  Value key = property_key(zx_get(args, 1));
  Value descriptor = zx_props("enumerable", 1, "configurable", 1);
  zxv_set_prototype(descriptor, zx_null());
  zx_set(descriptor, zx_truth(setter) ? "set" : "get", callback);
  if (!zx_truth(zxv_define_property(receiver, key, descriptor))) {
    type_error("cannot define accessor");
  }
  return zx_undefined();
}

static Value lookup_accessor(Value setter, Value args) {
  Value receiver = accessor_receiver(zx_get(args, 0));
  Value key = property_key(zx_get(args, 1));
  while (!zxv_same(receiver, zx_null())) {
    Value descriptor = zxv_call2(object_descriptor, receiver, key);
    if (!zxv_same(descriptor, zx_undefined())) {
      /* This is a fresh descriptor record, not the target's property value.
       * Missing get/set fields must not read Object.prototype pollution. */
      zxv_set_prototype(descriptor, zx_null());
      return zx_get(descriptor, zx_truth(setter) ? "set" : "get");
    }
    receiver = zxv_get_prototype(receiver);
  }
  return zx_undefined();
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
    return zx_bool(x == y || (x != x && y != y));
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

/* A program gets only the functions that its code can reach. */
static int first_time(int part) {
  int first = !(installed & part);
  installed |= part;
  if (first) {
    object_constructor = ENGINE_OBJECT;
    object_descriptor = ENGINE_OWN;
    primitive_key = WELL_KNOWN("toPrimitive");
  }
  return first;
}

static void installFromEntries(void) {
  if (first_time(1)) {
    define_method(object_constructor, "fromEntries", 1,
                  zxv_bind_method(from_entries, WELL_KNOWN("iterator")));
  }
}

static void installSameValue(void) {
  if (first_time(2)) {
    define_method(object_constructor, "is", 2,
                  zxv_bind_method(same_value, zx_undefined()));
  }
}

static void installHasOwn(void) {
  if (first_time(4)) {
    define_method(object_constructor, "hasOwn", 2,
                  zxv_bind_method(has_own, object_descriptor));
  }
}

static void installAccessors(void) {
  if (!first_time(8)) {
    return;
  }
  Value prototype = SHARED("Object");
  const char *names[] = {"__defineGetter__", "__defineSetter__", "__lookupGetter__",
                         "__lookupSetter__"};
  for (int i = 0; i < 4; i++) {
    Value function;
    if (i < 2) {
      function =
          zxv_bind_receiver(define_accessor, zx_bool(i & 1), zx(names[i]), zx(2));
    } else {
      function =
          zxv_bind_receiver(lookup_accessor, zx_bool(i & 1), zx(names[i]), zx(1));
    }
    define_method(prototype, names[i], i < 2 ? 2 : 1, function);
  }
}

static void zx_module_init(void) {
  zxv_export("installFromEntries", zxv_callback(installFromEntries));
  zxv_export("installSameValue", zxv_callback(installSameValue));
  zxv_export("installHasOwn", zxv_callback(installHasOwn));
  zxv_export("installAccessors", zxv_callback(installAccessors));
}
