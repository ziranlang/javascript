#include <math.h>
#include <zx.h>
#include "common.h"

static int installed;
static Value primitive_key;
static Value object_constructor;
static Value object_descriptor;

static Value property_key(Value input) {
  if (zxv_is_string(input)) {
    return input;
  }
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

static int same_value(Value a, Value b) {
  if (zxv_is_number(a) && zxv_is_number(b)) {
    double x = zx_number(a), y = zx_number(b);
    if (x == 0 && y == 0) {
      return signbit(x) == signbit(y);
    }
    return x == y || (x != x && y != y);
  }
  /* BigInts are primitive values even on engines with heap-backed limbs. */
  if (zxv_value_type(a) == ZXV_USERDATA && zxv_value_type(b) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(a), "BigInt") &&
      zx_equal(zxv_userdata_class(b), "BigInt")) {
    return zxv_same(zx_text(a), zx_text(b));
  }
  return zxv_same(a, b);
}

/* The operations that descriptor.h names. */
#define engine_get ENGINE_GET
#define engine_has ENGINE_HAS
#define engine_own ENGINE_OWN
#include "descriptor.h"

static Value is(Value unused, Value args) {
  (void)unused;
  return zx_bool(same_value(zx_get(args, 0), zx_get(args, 1)));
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

/* Calls TAKE for each value that INPUT gives, which it finds in STATE at place 1. */
static void each_value(Value input, Value iterator_key, Value state, Value take) {
  Value iterator = invoke(zxv_get(input, iterator_key), input);
  if (!object(iterator)) {
    type_error("expected an iterator object");
  }
  Value next = zx_get(iterator, "next");
  for (;;) {
    Value step = invoke(next, iterator);
    if (!object(step)) {
      type_error("iterator next must return an object");
    }
    if (zx_truth(zx_get(step, "done"))) {
      return;
    }
    /* As in iterator_read, failed next/done/value reads leave no active
     * record to close. Protect only the consumer of a successful step. */
    zx_set(state, 1, zx_get(step, "value"));
    Value outcome = zxv_protect(take);
    if (!zx_truth(zx_get(outcome, 0))) {
      close_and_throw(iterator, zx_get(outcome, 1));
    }
  }
}

static Value from_entries(Value iterator_key, Value args) {
  Value input = zx_get(args, 0);
  if (!object(input) && !zxv_is_string(input)) {
    type_error("expected an iterable or iterator");
  }
  Value result = zx_object();
  Value state = zx_list(result, zx_undefined());
  each_value(input, iterator_key, state, zxv_bind(add_entry, state));
  return result;
}

/* STATE is [groups, value, callback, position]. */
static Value add_to_group(Value state, Value unused) {
  (void)unused;
  Value groups = zx_get(state, 0), value = zx_get(state, 1);
  double position = zx_number(zx_get(state, 3));
  zx_set(state, 3, position + 1);
  Value key = property_key(zxv_call2(zx_get(state, 2), value, zx(position)));
  Value group = zxv_get(groups, key);
  if (zxv_same(group, zx_undefined())) {
    zxv_set(groups, key, zx_list(value));
  } else {
    zxv_append(group, value);
  }
  return zx_undefined();
}

static Value group_by(Value iterator_key, Value args) {
  Value input = zx_get(args, 0), callback = zx_get(args, 1);
  if (zxv_same(input, zx_null()) || zxv_same(input, zx_undefined()) ||
      !callable(callback)) {
    type_error("Object.groupBy requires items and a callback");
  }
  Value groups = zx_object();
  zxv_set_prototype(groups, zx_null());
  Value state = zx_list(groups, zx_undefined(), callback, 0);
  each_value(input, iterator_key, state, zxv_bind(add_to_group, state));
  return groups;
}

static Value to_object(Value input) {
  if (zxv_same(input, zx_null()) || zxv_same(input, zx_undefined())) {
    type_error("Cannot convert undefined or null to object");
  }
  return object(input) ? input : zxv_call1(object_constructor, input);
}

static Value own_keys(Value object) {
  return zxv_call1(ENGINE_KEYS, object);
}

/* Object.getOwnPropertyNames, or Object.getOwnPropertySymbols for a true STATE. */
static Value own_names(Value symbols, Value args) {
  Value keys = own_keys(to_object(zx_get(args, 0))), result = zx_array();
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    if (zxv_is_string(key) != zx_truth(symbols)) {
      zxv_append(result, key);
    }
  }
  return result;
}

static Value own_descriptors(Value unused, Value args) {
  (void)unused;
  Value source = to_object(zx_get(args, 0)), keys = own_keys(source),
        result = zx_object();
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    Value descriptor = zxv_call2(object_descriptor, source, key);
    if (!zxv_same(descriptor, zx_undefined())) {
      zxv_define_property(result, key,
                          zx_props("value", descriptor, "writable", 1, "enumerable", 1,
                                   "configurable", 1));
    }
  }
  return result;
}

static Value define_properties(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 0);
  if (!object(target)) {
    type_error("Object.defineProperties requires an object");
  }
  Value source = to_object(zx_get(args, 1)), keys = own_keys(source);
  Value ready = zx_array();
  for (int i = 0; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i);
    Value own = zxv_call2(object_descriptor, source, key);
    if (!zxv_same(own, zx_undefined()) && zx_truth(zx_get(own, "enumerable"))) {
      Value descriptor = from_descriptor(to_descriptor(zxv_get(source, key)));
      zxv_set_prototype(descriptor, zx_null());
      zxv_append(ready, key);
      zxv_append(ready, descriptor);
    }
  }
  /* No property is defined until all conversions have succeeded. */
  for (int i = 0; i < zx_length(ready); i += 2) {
    if (!zx_truth(
            zxv_define_property(target, zx_get(ready, i), zx_get(ready, i + 1)))) {
      type_error("cannot define property");
    }
  }
  return target;
}

static Value seal(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 0);
  if (!object(target)) {
    return target;
  }
  int done = zx_truth(zxv_call1(ENGINE_PREVENT, target));
  Value keys = done ? own_keys(target) : zx_array();
  Value fixed = zx_props("configurable", 0);
  zxv_set_prototype(fixed, zx_null());
  for (int i = 0; done && i < zx_length(keys); i++) {
    done = zx_truth(zxv_define_property(target, zx_get(keys, i), fixed));
  }
  if (!done) {
    type_error("cannot set object integrity level");
  }
  return target;
}

/* Object.isSealed, or Object.isFrozen for a true STATE. */
static Value is_closed(Value frozen, Value args) {
  Value target = zx_get(args, 0);
  if (!object(target)) {
    return zx_bool(1);
  }
  if (zx_truth(zxv_call1(ENGINE_EXTENSIBLE, target))) {
    return zx_bool(0);
  }
  Value keys = own_keys(target);
  for (int i = 0; i < zx_length(keys); i++) {
    Value own = zxv_call2(object_descriptor, target, zx_get(keys, i));
    if (zxv_same(own, zx_undefined())) {
      continue;
    }
    zxv_set_prototype(own, zx_null());
    if (zx_truth(zx_get(own, "configurable")) ||
        (zx_truth(frozen) && zx_truth(zx_get(own, "writable")))) {
      return zx_bool(0);
    }
  }
  return zx_bool(1);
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
    define_method(object_constructor, "is", 2, zxv_bind_method(is, zx_undefined()));
  }
}

static void installHasOwn(void) {
  if (first_time(4)) {
    define_method(object_constructor, "hasOwn", 2,
                  zxv_bind_method(has_own, object_descriptor));
  }
}

/* A browser has these functions already and keeps its own. */
static void add(const char *name, int length, Value function) {
  if (!zxv_property_has(object_constructor, zx(name))) {
    define_method(object_constructor, name, length, function);
  }
}

static void installGroupBy(void) {
  if (first_time(16)) {
    add("groupBy", 2, zxv_bind_method(group_by, WELL_KNOWN("iterator")));
  }
}

static void installDescriptors(void) {
  if (first_time(32)) {
    add("getOwnPropertyDescriptors", 1,
        zxv_bind_method(own_descriptors, zx_undefined()));
  }
}

static void installDefineProperties(void) {
  if (first_time(64)) {
    add("defineProperties", 2, zxv_bind_method(define_properties, zx_undefined()));
  }
}

static void installSeal(void) {
  if (first_time(128)) {
    add("seal", 1, zxv_bind_method(seal, zx_undefined()));
  }
}

static void installClosed(void) {
  if (first_time(256)) {
    add("isFrozen", 1, zxv_bind_method(is_closed, zx_bool(1)));
    add("isSealed", 1, zxv_bind_method(is_closed, zx_bool(0)));
  }
}

static void installNames(void) {
  if (first_time(512)) {
    add("getOwnPropertyNames", 1, zxv_bind_method(own_names, zx_bool(0)));
    add("getOwnPropertySymbols", 1, zxv_bind_method(own_names, zx_bool(1)));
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
  zxv_export("installGroupBy", zxv_callback(installGroupBy));
  zxv_export("installDescriptors", zxv_callback(installDescriptors));
  zxv_export("installDefineProperties", zxv_callback(installDefineProperties));
  zxv_export("installSeal", zxv_callback(installSeal));
  zxv_export("installClosed", zxv_callback(installClosed));
  zxv_export("installNames", zxv_callback(installNames));
}
