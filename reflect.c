/* ECMAScript Reflect over the engine's strict object operations. The adapter
 * owns the namespace, method metadata, argument validation, property-key and
 * argument-list conversion, receiver defaults and boolean results. The engine
 * operations receive only objects, property keys and dense argument arrays. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "number.h"

/* Order of the operations array the importing frontend supplies. */
enum {
  ENGINE_GET,
  ENGINE_SET,
  ENGINE_HAS,
  ENGINE_OWN,
  ENGINE_KEYS,
  ENGINE_DEFINE,
  ENGINE_DELETE,
  ENGINE_PROTOTYPE,
  ENGINE_SET_PROTOTYPE,
  ENGINE_EXTENSIBLE,
  ENGINE_PREVENT,
  ENGINE_CALL,
  ENGINE_CONSTRUCT,
  ENGINE_IS_CONSTRUCTOR,
  ENGINE_COUNT
};

/* CreateListFromArrayLike reads every index through [[Get]]. Bound the
 * argument list for sparse and synthetic lengths before any index read. */
#define APPLIED_LIMIT 131072.0

static int installed;
static Value reflect_namespace, primitive_key;
static Value engine_get, engine_set, engine_has, engine_own, engine_keys, engine_define,
    engine_delete, engine_prototype, engine_set_prototype, engine_extensible,
    engine_prevent, engine_call, engine_construct, engine_is_constructor;

static Value argument(Value args, int index) {
  return zx_get(args, index);
}

static int present(Value args, int index) {
  return zx_length(args) > index;
}

static Value target_object(Value args, const char *message) {
  Value target = argument(args, 0);
  if (!object(target)) {
    type_error(message);
  }
  return target;
}

/* ToPropertyKey: a symbol stays a symbol, every other primitive becomes
 * its string. Object keys convert with the string hint first. */
static Value property_key(Value input) {
  Value key = to_primitive(input, primitive_key, 1);
  if (zxv_value_type(key) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(key), "Symbol")) {
    return key;
  }
  return zx_text(key);
}

static Value result(Value outcome) {
  return zx_bool(zx_truth(outcome));
}

static int callable(Value value) {
  return zxv_value_type(value) == ZXV_FUNCTION;
}

static int constructor(Value value) {
  return zx_truth(zxv_call1(engine_is_constructor, value));
}

static double to_length(Value input) {
  double length = to_number(input, primitive_key);
  if (isnan(length) || length <= 0) {
    return 0;
  }
  length = trunc(length);
  return length > 9007199254740991.0 ? 9007199254740991.0 : length;
}

static Value argument_list(Value source) {
  if (!object(source)) {
    type_error("CreateListFromArrayLike called on non-object");
  }
  double length = to_length(zxv_call3(engine_get, source, zx("length"), source));
  if (length > APPLIED_LIMIT) {
    zxv_throw(zxv_range_error(zx("too many applied arguments")));
  }
  Value list = zx_array();
  for (double index = 0; index < length; index++) {
    zxv_append(list, zxv_call3(engine_get, source, number_text(index), source));
  }
  return list;
}

static Value reflect_apply(Value unused, Value args) {
  (void)unused;
  Value target = argument(args, 0);
  if (!callable(target)) {
    type_error("Reflect.apply target is not callable");
  }
  Value list = argument_list(argument(args, 2));
  return zxv_call3(engine_call, target, argument(args, 1), list);
}

static Value reflect_construct(Value unused, Value args) {
  (void)unused;
  Value target = argument(args, 0);
  if (!constructor(target)) {
    type_error("Reflect.construct target is not a constructor");
  }
  Value new_target = target;
  if (present(args, 2)) {
    new_target = argument(args, 2);
    if (!constructor(new_target)) {
      type_error("Reflect.construct newTarget is not a constructor");
    }
  }
  Value list = argument_list(argument(args, 1));
  return zxv_call3(engine_construct, target, list, new_target);
}

static Value reflect_define(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.defineProperty called on non-object");
  Value key = property_key(argument(args, 1));
  Value attributes = argument(args, 2);
  if (!object(attributes)) {
    type_error("Property description must be an object");
  }
  return result(zxv_call3(engine_define, target, key, attributes));
}

static Value reflect_delete(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.deleteProperty called on non-object");
  return result(zxv_call2(engine_delete, target, property_key(argument(args, 1))));
}

static Value reflect_get(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.get called on non-object");
  Value key = property_key(argument(args, 1));
  Value receiver = present(args, 2) ? argument(args, 2) : target;
  return zxv_call3(engine_get, target, key, receiver);
}

static Value reflect_descriptor(Value unused, Value args) {
  (void)unused;
  Value target =
      target_object(args, "Reflect.getOwnPropertyDescriptor called on non-object");
  return zxv_call2(engine_own, target, property_key(argument(args, 1)));
}

static Value reflect_prototype(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.getPrototypeOf called on non-object");
  return zxv_call1(engine_prototype, target);
}

static Value reflect_has(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.has called on non-object");
  return result(zxv_call2(engine_has, target, property_key(argument(args, 1))));
}

static Value reflect_extensible(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.isExtensible called on non-object");
  return result(zxv_call1(engine_extensible, target));
}

static Value reflect_keys(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.ownKeys called on non-object");
  return zxv_call1(engine_keys, target);
}

static Value reflect_prevent(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.preventExtensions called on non-object");
  return result(zxv_call1(engine_prevent, target));
}

static Value reflect_set(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.set called on non-object");
  Value key = property_key(argument(args, 1));
  Value value = argument(args, 2);
  Value receiver = present(args, 3) ? argument(args, 3) : target;
  return result(zxv_invoke(engine_set, target, key, value, receiver));
}

static Value reflect_set_prototype(Value unused, Value args) {
  (void)unused;
  Value target = target_object(args, "Reflect.setPrototypeOf called on non-object");
  Value prototype = argument(args, 1);
  if (!object(prototype) && !zxv_same(prototype, zx_null())) {
    type_error("Object prototype may only be an Object or null");
  }
  return result(zxv_call2(engine_set_prototype, target, prototype));
}

static Value getReflect(void) {
  return reflect_namespace;
}

/* The frontend supplies the engine operations in the enum order above, then
 * the realm's Symbol.toStringTag and Symbol.toPrimitive. Methods are
 * writable, configurable and non-enumerable; none is a constructor. */
static void installReflect(Value operations, Value tagKey, Value primitiveKey) {
  if (installed) {
    return;
  }
  if (zx_length(operations) != ENGINE_COUNT) {
    type_error("Reflect requires the complete engine operation table");
  }
  engine_get = zx_get(operations, ENGINE_GET);
  engine_set = zx_get(operations, ENGINE_SET);
  engine_has = zx_get(operations, ENGINE_HAS);
  engine_own = zx_get(operations, ENGINE_OWN);
  engine_keys = zx_get(operations, ENGINE_KEYS);
  engine_define = zx_get(operations, ENGINE_DEFINE);
  engine_delete = zx_get(operations, ENGINE_DELETE);
  engine_prototype = zx_get(operations, ENGINE_PROTOTYPE);
  engine_set_prototype = zx_get(operations, ENGINE_SET_PROTOTYPE);
  engine_extensible = zx_get(operations, ENGINE_EXTENSIBLE);
  engine_prevent = zx_get(operations, ENGINE_PREVENT);
  engine_call = zx_get(operations, ENGINE_CALL);
  engine_construct = zx_get(operations, ENGINE_CONSTRUCT);
  engine_is_constructor = zx_get(operations, ENGINE_IS_CONSTRUCTOR);
  primitive_key = primitiveKey;
  Value reflect = reflect_namespace;
  Value none = zx_undefined();
  define_method(reflect, "defineProperty", 3, zxv_bind_method(reflect_define, none));
  define_method(reflect, "deleteProperty", 2, zxv_bind_method(reflect_delete, none));
  define_method(reflect, "apply", 3, zxv_bind_method(reflect_apply, none));
  define_method(reflect, "construct", 2, zxv_bind_method(reflect_construct, none));
  define_method(reflect, "get", 2, zxv_bind_method(reflect_get, none));
  define_method(reflect, "getOwnPropertyDescriptor", 2,
                zxv_bind_method(reflect_descriptor, none));
  define_method(reflect, "getPrototypeOf", 1, zxv_bind_method(reflect_prototype, none));
  define_method(reflect, "has", 2, zxv_bind_method(reflect_has, none));
  define_method(reflect, "isExtensible", 1, zxv_bind_method(reflect_extensible, none));
  define_method(reflect, "ownKeys", 1, zxv_bind_method(reflect_keys, none));
  define_method(reflect, "preventExtensions", 1,
                zxv_bind_method(reflect_prevent, none));
  define_method(reflect, "set", 3, zxv_bind_method(reflect_set, none));
  define_method(reflect, "setPrototypeOf", 2,
                zxv_bind_method(reflect_set_prototype, none));
  zxv_define_property(reflect, tagKey, zx_props("value", "Reflect", "configurable", 1));
  installed = 1;
}

static void zx_module_init(void) {
  reflect_namespace = zx_object();
  zxv_export("getReflect", zxv_callback(getReflect));
  zxv_export("installReflect", zxv_callback(installReflect));
}
