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

static Value checked(Value target, const char *message) {
  if (!object(target)) {
    type_error(message);
  }
  return target;
}

static Value target_object(Value args, const char *message) {
  return checked(argument(args, 0), message);
}

static Value result(Value outcome) {
  return zx_bool(zx_truth(outcome));
}

static Value apply(Value target, Value receiver, Value arguments) {
  if (!callable(target)) {
    type_error("Reflect.apply target is not callable");
  }
  Value list = array_like_list(arguments, 0);
  return zxv_call3(engine_call, target, receiver, list);
}

static Value reflect_apply(Value unused, Value args) {
  (void)unused;
  return apply(argument(args, 0), argument(args, 1), argument(args, 2));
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

static Value get(Value target, Value name, Value receiver) {
  checked(target, "Reflect.get called on non-object");
  return zxv_call3(engine_get, target, property_key(name), receiver);
}

static Value reflect_get(Value unused, Value args) {
  (void)unused;
  Value target = argument(args, 0);
  return get(target, argument(args, 1), present(args, 2) ? argument(args, 2) : target);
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

static Value has(Value target, Value name) {
  checked(target, "Reflect.has called on non-object");
  return result(zxv_call2(engine_has, target, property_key(name)));
}

static Value reflect_has(Value unused, Value args) {
  (void)unused;
  return has(argument(args, 0), argument(args, 1));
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

static Value set(Value target, Value name, Value value, Value receiver) {
  checked(target, "Reflect.set called on non-object");
  return result(zxv_invoke(engine_set, target, property_key(name), value, receiver));
}

static Value reflect_set(Value unused, Value args) {
  (void)unused;
  Value target = argument(args, 0);
  return set(target, argument(args, 1), argument(args, 2),
             present(args, 3) ? argument(args, 3) : target);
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

/* The compiler calls these for Reflect.name(...) without an argument list. A
 * program may still replace the method, so each call passes the method it read
 * before its arguments, and that is compared first. */
static Value original_get, original_has, original_set, original_apply;

static Value replaced(Value method, Value args) {
  if (zxv_value_type(method) != ZXV_FUNCTION) {
    type_error("value is not callable");
  }
  return zxv_call_receiver(method, reflect_namespace, args);
}

static Value direct_get(Value method, Value target, Value name) {
  return zxv_same(method, original_get) ? get(target, name, target)
                                        : replaced(method, zx_list(target, name));
}

static Value direct_has(Value method, Value target, Value name) {
  return zxv_same(method, original_has) ? has(target, name)
                                        : replaced(method, zx_list(target, name));
}

static Value direct_set(Value method, Value target, Value name, Value value) {
  /* Assignments to an ordinary object by name are the common case. */
  if (zxv_same(method, original_set) && zxv_value_type(target) == ZXV_OBJECT &&
      zxv_is_string(name)) {
    return zx_bool(zx_truth(zxv_invoke(engine_set, target, name, value, target)));
  }
  return zxv_same(method, original_set)
             ? set(target, name, value, target)
             : replaced(method, zx_list(target, name, value));
}

static Value direct_apply(Value method, Value target, Value receiver, Value arguments) {
  return zxv_same(method, original_apply)
             ? apply(target, receiver, arguments)
             : replaced(method, zx_list(target, receiver, arguments));
}

static Value getReflect(void) {
  return reflect_namespace;
}

/* Methods are writable, configurable and non-enumerable; none is a constructor. */
static void installReflect(void) {
  if (installed) {
    return;
  }
  engine_install();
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
  zxv_define_property(reflect, WELL_KNOWN("toStringTag"),
                      zx_props("value", "Reflect", "configurable", 1));
  original_get = zx_get(reflect, "get");
  original_has = zx_get(reflect, "has");
  original_set = zx_get(reflect, "set");
  original_apply = zx_get(reflect, "apply");
  installed = 1;
}

static void zx_module_init(void) {
  reflect_namespace = zx_object();
  zxv_export("getReflect", zxv_callback(getReflect));
  zxv_export("installReflect", zxv_callback(installReflect));
  zxv_export("direct_get", zxv_callback(direct_get));
  zxv_export("direct_has", zxv_callback(direct_has));
  zxv_export("direct_set", zxv_callback(direct_set));
  zxv_export("direct_apply", zxv_callback(direct_apply));
}
