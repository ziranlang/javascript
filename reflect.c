/* ECMAScript Reflect over the engine's strict object operations. The adapter
 * owns the namespace, method metadata, argument validation, property-key and
 * argument-list conversion, receiver defaults and boolean results. The engine
 * operations receive only objects, property keys and dense argument arrays. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "number.h"

#include "engine.h"

static int installed;
static Value reflect_namespace;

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

static Value result(Value outcome) {
  return zx_bool(zx_truth(outcome));
}

static Value reflect_apply(Value unused, Value args) {
  (void)unused;
  Value target = argument(args, 0);
  if (!callable(target)) {
    type_error("Reflect.apply target is not callable");
  }
  Value list = array_like_list(argument(args, 2), 0);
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
  Value list = array_like_list(argument(args, 1), 0);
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
  engine_install(operations, primitiveKey);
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
