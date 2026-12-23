/* The methods of Object.prototype: hasOwnProperty, isPrototypeOf,
 * propertyIsEnumerable, toLocaleString, toString and valueOf, over the
 * engine's object operations. The engine keeps no class tag of its own: an
 * object reports its kind through what the engine can tell about any value
 * (array, callable, error, wrapped plain value) and through the name that a
 * language module gave its hidden state. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "number.h"

#include "engine.h"

/* The format's numbers for the kinds of wrapped values. */
enum { KIND_STRING = 2, KIND_NUMBER = 32, KIND_BOOLEAN = 177 };

static Value realms, tag_key, is_error, state_name, object_function;

static void define(Value target, Value key, Value body) {
  if (zxv_same(zxv_call2(engine_own, target, key), zx_undefined())) {
    zxv_call3(engine_define, target, key,
              zx_props("value", body, "writable", 1, "configurable", 1));
  }
}

/* The engine needs the C function's own name at each binding. */
#define METHOD(target, name, length, function)                                         \
  define((target), zx(name),                                                           \
         zxv_bind_receiver(function, zx_undefined(), zx(name), zx(length)))

static Value receiver_of(Value args) {
  return zx_get(args, 0);
}

static Value argument(Value args, int index) {
  return zx_length(args) > index + 1 ? zx_get(args, index + 1) : zx_undefined();
}

static int nothing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

/* ToObject: undefined and null have no object. */
static Value to_object(Value value, const char *message) {
  if (nothing(value)) {
    type_error(message);
  }
  return object(value) ? value : zxv_call1(object_function, value);
}

static Value has_own_property(Value unused, Value args) {
  (void)unused;
  Value key = property_key(argument(args, 0));
  Value target = to_object(
      receiver_of(args), "Object.prototype.hasOwnProperty called on null or undefined");
  return zx_bool(!zxv_same(zxv_call2(engine_own, target, key), zx_undefined()));
}

static Value is_prototype_of(Value unused, Value args) {
  (void)unused;
  Value value = argument(args, 0);
  if (!object(value)) {
    return zx_bool(0);
  }
  Value target = to_object(
      receiver_of(args), "Object.prototype.isPrototypeOf called on null or undefined");
  for (;;) {
    value = zxv_call1(engine_prototype, value);
    if (zxv_same(value, zx_null()) || zxv_same(value, zx_undefined())) {
      return zx_bool(0);
    }
    if (zxv_same(value, target)) {
      return zx_bool(1);
    }
  }
}

static Value property_is_enumerable(Value unused, Value args) {
  (void)unused;
  Value key = property_key(argument(args, 0));
  Value target =
      to_object(receiver_of(args),
                "Object.prototype.propertyIsEnumerable called on null or undefined");
  Value descriptor = zxv_call2(engine_own, target, key);
  return zx_bool(!zxv_same(descriptor, zx_undefined()) &&
                 zx_truth(zx_get(descriptor, "enumerable")));
}

static Value to_locale_string(Value unused, Value args) {
  (void)unused;
  Value target = receiver_of(args);
  if (nothing(target)) {
    type_error("Object.prototype.toLocaleString called on null or undefined");
  }
  Value method = zx_get(target, "toString");
  if (!callable(method)) {
    type_error("toString is not a function");
  }
  return zxv_call3(engine_call, method, target, zx_array());
}

/* The tag an object reports before its Symbol.toStringTag. */
static const char *builtin_tag(Value target) {
  if (zxv_is_array(target)) {
    return "Array";
  }
  if (callable(target)) {
    return "Function";
  }
  if (zx_truth(zxv_call1(is_error, target))) {
    return "Error";
  }
  if (zxv_boxed_is(target, KIND_BOOLEAN)) {
    return "Boolean";
  }
  if (zxv_boxed_is(target, KIND_NUMBER)) {
    return "Number";
  }
  if (zxv_boxed_is(target, KIND_STRING)) {
    return "String";
  }
  return NULL;
}

static Value object_to_string(Value unused, Value args) {
  (void)unused;
  Value receiver = receiver_of(args);
  if (zxv_same(receiver, zx_undefined())) {
    return zx("[object Undefined]");
  }
  if (zxv_same(receiver, zx_null())) {
    return zx("[object Null]");
  }
  Value target = to_object(receiver, "");
  const char *known = builtin_tag(target);
  Value tag = known ? zx(known) : zxv_call1(state_name, target);
  if (!zxv_is_string(tag)) {
    tag = zx("Object");
  }
  Value custom = zxv_call3(engine_get, target, tag_key, target);
  if (zxv_is_string(custom)) {
    tag = custom;
  }
  return zxv_concat(zxv_concat(zx("[object "), tag), zx("]"));
}

static Value value_of(Value unused, Value args) {
  (void)unused;
  return to_object(receiver_of(args),
                   "Object.prototype.valueOf called on null or undefined");
}

/* Called once per realm with Object.prototype, the engine's operation table,
 * Symbol.toPrimitive and Symbol.toStringTag, the engine's error test, the
 * name of a hidden state and the Object function, which wraps a plain value. */
static void installObjectPrototype(Value objectPrototype, Value operations,
                                   Value primitiveKey, Value tagKey, Value isError,
                                   Value stateName, Value objectFunction) {
  int realm = new_realm(&realms, objectPrototype);
  if (!realm) {
    return;
  }
  if (realm == 1) {
    engine_install(operations, primitiveKey);
    tag_key = tagKey;
    is_error = isError;
    state_name = stateName;
    object_function = objectFunction;
  }
  METHOD(objectPrototype, "hasOwnProperty", 1, has_own_property);
  METHOD(objectPrototype, "isPrototypeOf", 1, is_prototype_of);
  METHOD(objectPrototype, "propertyIsEnumerable", 1, property_is_enumerable);
  METHOD(objectPrototype, "toLocaleString", 0, to_locale_string);
  METHOD(objectPrototype, "toString", 0, object_to_string);
  METHOD(objectPrototype, "valueOf", 0, value_of);
}

static void zx_module_init(void) {
  zxv_export("installObjectPrototype", zxv_callback(installObjectPrototype));
}
