/* ECMAScript Proxy objects over the engine's delegating objects. The adapter
 * owns trap lookup, the invariant checks, revocation and the constructor;
 * the engine only calls the method for each object operation. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "number.h"

#include "engine.h"
#include "descriptor.h"

/* Delegating-object method table order (the ZX object operations). */
enum {
  OPERATION_GET,
  OPERATION_SET,
  OPERATION_HAS,
  OPERATION_OWN_PROPERTY,
  OPERATION_OWN_KEYS,
  OPERATION_DEFINE,
  OPERATION_DELETE,
  OPERATION_PARENT,
  OPERATION_SET_PARENT,
  OPERATION_EXTENSIBLE,
  OPERATION_PREVENT_EXTENSIONS,
  OPERATION_CALL,
  OPERATION_CONSTRUCT,
  OPERATION_VALUE_TYPE,
  OPERATION_COUNT
};

enum { KIND_CALLABLE = 1, KIND_CONSTRUCTIBLE = 2 };

static int installed;
static Value exotic_new, exotic_state, proxy_tag;
static Value proxy_methods, proxy_constructor;

/* A proxy's state is [target, handler, tag]; revocation clears both. */
static Value proxy_target(Value state, Value *handler) {
  *handler = zx_get(state, 1);
  if (zxv_same(*handler, zx_null())) {
    type_error("Cannot perform an operation on a revoked proxy");
  }
  return zx_get(state, 0);
}

/* GetMethod(handler, name): undefined or null mean no trap. */
static Value trap_method(Value handler, const char *name) {
  Value method = zxv_call3(engine_get, handler, zx(name), handler);
  if (zxv_same(method, zx_undefined()) || zxv_same(method, zx_null())) {
    return zx_undefined();
  }
  if (!callable(method)) {
    type_error("proxy trap is not a function");
  }
  return method;
}

static int absent(Value value) {
  return zxv_same(value, zx_undefined());
}

static int extensible(Value target) {
  return zx_truth(zxv_call1(engine_extensible, target));
}

static Value call_trap(Value trap, Value handler, Value arguments) {
  return zxv_call3(engine_call, trap, handler, arguments);
}

static Value proxy_parent(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value trap = trap_method(handler, "getPrototypeOf");
  if (absent(trap)) {
    return zxv_call1(engine_prototype, target);
  }
  Value parent = call_trap(trap, handler, zx_list(target));
  if (!object(parent) && !zxv_same(parent, zx_null())) {
    type_error("getPrototypeOf trap returned neither an object nor null");
  }
  if (!extensible(target) && !same_value(parent, zxv_call1(engine_prototype, target))) {
    type_error("getPrototypeOf trap disagrees with a non-extensible target");
  }
  return parent;
}

static Value proxy_set_parent(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value parent = zx_get(args, 1);
  Value trap = trap_method(handler, "setPrototypeOf");
  if (absent(trap)) {
    return zxv_call2(engine_set_prototype, target, parent);
  }
  if (!zx_truth(call_trap(trap, handler, zx_list(target, parent)))) {
    return zx(0);
  }
  if (!extensible(target) && !same_value(parent, zxv_call1(engine_prototype, target))) {
    type_error("setPrototypeOf trap disagrees with a non-extensible target");
  }
  return zx(1);
}

static Value proxy_extensible(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value trap = trap_method(handler, "isExtensible");
  if (absent(trap)) {
    return zx(extensible(target));
  }
  int result = zx_truth(call_trap(trap, handler, zx_list(target)));
  if (result != extensible(target)) {
    type_error("isExtensible trap disagrees with its target");
  }
  return zx(result);
}

static Value proxy_prevent(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value trap = trap_method(handler, "preventExtensions");
  if (absent(trap)) {
    return zxv_call1(engine_prevent, target);
  }
  int result = zx_truth(call_trap(trap, handler, zx_list(target)));
  if (result && extensible(target)) {
    type_error("preventExtensions trap left its target extensible");
  }
  return zx(result);
}

static Value proxy_own_property(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value key = zx_get(args, 1);
  Value trap = trap_method(handler, "getOwnPropertyDescriptor");
  if (absent(trap)) {
    return zxv_call2(engine_own, target, key);
  }
  Value reported = call_trap(trap, handler, zx_list(target, key));
  if (!object(reported) && !absent(reported)) {
    type_error(
        "getOwnPropertyDescriptor trap returned neither an object nor undefined");
  }
  Value current = own_record(target, key);
  if (absent(reported)) {
    if (absent(current)) {
      return reported;
    }
    if (!(record_flags(current) & IS_CONFIGURABLE) || !extensible(target)) {
      type_error("getOwnPropertyDescriptor trap hid a property its target keeps");
    }
    return reported;
  }
  int open = extensible(target);
  Value desc = complete_descriptor(to_descriptor(reported));
  if (!compatible_descriptor(open, desc, current)) {
    type_error("getOwnPropertyDescriptor trap reported an incompatible property");
  }
  int flags = record_flags(desc);
  if (!(flags & IS_CONFIGURABLE)) {
    if (absent(current) || (record_flags(current) & IS_CONFIGURABLE)) {
      type_error("getOwnPropertyDescriptor trap reported a non-configurable property");
    }
    if ((flags & HAS_WRITABLE) && !(flags & IS_WRITABLE) &&
        (record_flags(current) & IS_WRITABLE)) {
      type_error(
          "getOwnPropertyDescriptor trap reported a writable property as read-only");
    }
  }
  return from_descriptor(desc);
}

static Value proxy_define(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value key = zx_get(args, 1), attributes = zx_get(args, 2);
  Value trap = trap_method(handler, "defineProperty");
  if (absent(trap)) {
    return zxv_call3(engine_define, target, key, attributes);
  }
  /* The engine passes a record of the present fields only. */
  Value desc = to_descriptor(attributes);
  Value copy = from_descriptor(desc);
  if (!zx_truth(call_trap(trap, handler, zx_list(target, key, copy)))) {
    return zx(0);
  }
  Value current = own_record(target, key);
  int open = extensible(target), flags = record_flags(desc);
  int closing = (flags & HAS_CONFIGURABLE) && !(flags & IS_CONFIGURABLE);
  if (absent(current)) {
    if (!open || closing) {
      type_error("defineProperty trap added a property its target refuses");
    }
    return zx(1);
  }
  int now = record_flags(current);
  if (!compatible_descriptor(open, desc, current) ||
      (closing && (now & IS_CONFIGURABLE))) {
    type_error("defineProperty trap reported an incompatible property");
  }
  if (record_data(now) && !(now & IS_CONFIGURABLE) && (now & IS_WRITABLE) &&
      (flags & HAS_WRITABLE) && !(flags & IS_WRITABLE)) {
    type_error("defineProperty trap made a writable property read-only");
  }
  return zx(1);
}

static Value proxy_has(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value key = zx_get(args, 1);
  Value trap = trap_method(handler, "has");
  if (absent(trap)) {
    return zxv_call2(engine_has, target, key);
  }
  int result = zx_truth(call_trap(trap, handler, zx_list(target, key)));
  if (!result) {
    Value current = own_record(target, key);
    if (!absent(current) &&
        (!(record_flags(current) & IS_CONFIGURABLE) || !extensible(target))) {
      type_error("has trap hid a property its target keeps");
    }
  }
  return zx(result);
}

static Value proxy_get(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value key = zx_get(args, 1), receiver = zx_get(args, 2);
  Value trap = trap_method(handler, "get");
  if (absent(trap)) {
    return zxv_call3(engine_get, target, key, receiver);
  }
  Value value = call_trap(trap, handler, zx_list(target, key, receiver));
  Value current = own_record(target, key);
  if (!absent(current) && !(record_flags(current) & IS_CONFIGURABLE)) {
    int now = record_flags(current);
    if (record_data(now) && !(now & IS_WRITABLE) &&
        !same_value(value, zx_get(current, 1))) {
      type_error("get trap reported a different value for a fixed property");
    }
    if (record_accessor(now) && absent(zx_get(current, 2)) && !absent(value)) {
      type_error("get trap reported a value for a property without a getter");
    }
  }
  return value;
}

static Value proxy_set(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value key = zx_get(args, 1), value = zx_get(args, 2), receiver = zx_get(args, 3);
  Value trap = trap_method(handler, "set");
  if (absent(trap)) {
    return zxv_invoke(engine_set, target, key, value, receiver);
  }
  if (!zx_truth(call_trap(trap, handler, zx_list(target, key, value, receiver)))) {
    return zx(0);
  }
  Value current = own_record(target, key);
  if (!absent(current) && !(record_flags(current) & IS_CONFIGURABLE)) {
    int now = record_flags(current);
    if (record_data(now) && !(now & IS_WRITABLE) &&
        !same_value(value, zx_get(current, 1))) {
      type_error("set trap changed a fixed property");
    }
    if (record_accessor(now) && absent(zx_get(current, 3))) {
      type_error("set trap wrote a property without a setter");
    }
  }
  return zx(1);
}

static Value proxy_delete(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value key = zx_get(args, 1);
  Value trap = trap_method(handler, "deleteProperty");
  if (absent(trap)) {
    return zxv_call2(engine_delete, target, key);
  }
  if (!zx_truth(call_trap(trap, handler, zx_list(target, key)))) {
    return zx(0);
  }
  Value current = own_record(target, key);
  if (!absent(current) &&
      (!(record_flags(current) & IS_CONFIGURABLE) || !extensible(target))) {
    type_error("deleteProperty trap removed a property its target keeps");
  }
  return zx(1);
}

static Value proxy_own_keys(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value trap = trap_method(handler, "ownKeys");
  if (absent(trap)) {
    return zxv_call1(engine_keys, target);
  }
  Value keys = array_like_list(call_trap(trap, handler, zx_list(target)), 1);
  double count = zx_length(keys);
  for (double i = 1; i < count; i++) {
    Value key = zx_get(keys, i);
    for (double j = 0; j < i; j++) {
      if (zxv_same(zx_get(keys, j), key)) {
        type_error("ownKeys trap listed a key twice");
      }
    }
  }
  int open = extensible(target);
  Value target_keys = zxv_call1(engine_keys, target);
  Value fixed = zx_array(), loose = zx_array();
  double total = zx_length(target_keys);
  for (double i = 0; i < total; i++) {
    Value key = zx_get(target_keys, i);
    Value current = own_record(target, key);
    if (!absent(current) && !(record_flags(current) & IS_CONFIGURABLE)) {
      zxv_append(fixed, key);
    } else {
      zxv_append(loose, key);
    }
  }
  if (open && !zx_length(fixed)) {
    return keys;
  }
  Value unchecked = zxv_range(keys, 0, count);
  double fixed_count = zx_length(fixed);
  for (double i = 0; i < fixed_count; i++) {
    double at = zxv_index(unchecked, zx_get(fixed, i), 0);
    if (at < 0) {
      type_error("ownKeys trap omitted a non-configurable key");
    }
    zxv_splice(unchecked, at, 1, zx_undefined());
  }
  if (open) {
    return keys;
  }
  double loose_count = zx_length(loose);
  for (double i = 0; i < loose_count; i++) {
    double at = zxv_index(unchecked, zx_get(loose, i), 0);
    if (at < 0) {
      type_error("ownKeys trap omitted a key of a non-extensible target");
    }
    zxv_splice(unchecked, at, 1, zx_undefined());
  }
  if (zx_length(unchecked)) {
    type_error("ownKeys trap added a key to a non-extensible target");
  }
  return keys;
}

static Value proxy_call(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value receiver = zx_get(args, 1), arguments = zx_get(args, 2);
  Value trap = trap_method(handler, "apply");
  if (absent(trap)) {
    return zxv_call3(engine_call, target, receiver, arguments);
  }
  Value list = zxv_range(arguments, 0, zx_length(arguments));
  return call_trap(trap, handler, zx_list(target, receiver, list));
}

static Value proxy_construct(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  Value arguments = zx_get(args, 1), new_target = zx_get(args, 2);
  Value trap = trap_method(handler, "construct");
  if (absent(trap)) {
    return zxv_call3(engine_construct, target, arguments, new_target);
  }
  Value list = zxv_range(arguments, 0, zx_length(arguments));
  Value result = call_trap(trap, handler, zx_list(target, list, new_target));
  if (!object(result)) {
    type_error("construct trap returned a non-object");
  }
  return result;
}

/* IsArray looks through proxies, including nested ones. */
static Value proxy_value_type(Value unused, Value args) {
  (void)unused;
  Value handler, target = proxy_target(zx_get(args, 0), &handler);
  for (;;) {
    Value inner = zxv_call1(exotic_state, target);
    if (!object(inner) || !zxv_same(zx_get(inner, 2), proxy_tag)) {
      return zx(zxv_value_type(target));
    }
    target = proxy_target(inner, &handler);
  }
}

/* ProxyCreate: the target decides [[Call]] and [[Construct]]. */
static Value proxy_create(Value target, Value handler) {
  if (!object(target) || !object(handler)) {
    type_error("Cannot create proxy with a non-object as target or handler");
  }
  int kind = (callable(target) ? KIND_CALLABLE : 0) |
             (constructor(target) ? KIND_CONSTRUCTIBLE : 0);
  Value state = zx_list(target, handler, proxy_tag);
  return zxv_invoke(exotic_new, proxy_methods, state, zx(kind), target);
}

/* The revoker holds [state, proxy]; revoking clears the state, ends the
 * delegating object's operations and forgets the proxy, so a second call
 * does nothing. */
static Value revoke(Value revocation, Value unused) {
  (void)unused;
  Value proxy = zx_get(revocation, 1);
  if (zxv_same(proxy, zx_null())) {
    return zx_undefined();
  }
  zx_set(revocation, 1, zx_null());
  Value state = zx_get(revocation, 0);
  zx_set(state, 0, zx_null());
  zx_set(state, 1, zx_null());
  zxv_exotic_revoke(proxy);
  return zx_undefined();
}

static Value revocable(Value unused, Value args) {
  (void)unused;
  Value proxy = proxy_create(zx_get(args, 0), zx_get(args, 1));
  Value state = zxv_call1(exotic_state, proxy);
  Value revoker = zxv_bind_method(revoke, zx_list(state, proxy));
  zxv_define_property(revoker, zx("name"), zx_props("value", "", "configurable", 1));
  zxv_define_property(revoker, zx("length"), zx_props("value", 0, "configurable", 1));
  return zx_props("proxy", proxy, "revoke", revoker);
}

/* The Proxy constructor delegates its ordinary properties to a plain
 * record; only [[Call]] and [[Construct]] are its own. */
static Value forward_get(Value unused, Value args) {
  (void)unused;
  return zxv_call3(engine_get, zx_get(args, 0), zx_get(args, 1), zx_get(args, 2));
}

static Value forward_set(Value unused, Value args) {
  (void)unused;
  return zxv_invoke(engine_set, zx_get(args, 0), zx_get(args, 1), zx_get(args, 2),
                    zx_get(args, 3));
}

static Value forward_key(Value operation, Value args) {
  return zxv_call2(operation, zx_get(args, 0), zx_get(args, 1));
}

static Value forward_object(Value operation, Value args) {
  return zxv_call1(operation, zx_get(args, 0));
}

static Value forward_define(Value unused, Value args) {
  (void)unused;
  return zxv_call3(engine_define, zx_get(args, 0), zx_get(args, 1), zx_get(args, 2));
}

static Value constructor_call(Value unused, Value args) {
  (void)unused;
  (void)args;
  type_error("Constructor Proxy requires 'new'");
  return zx_undefined();
}

static Value constructor_construct(Value unused, Value args) {
  (void)unused;
  Value arguments = zx_get(args, 1);
  return proxy_create(zx_get(arguments, 0), zx_get(arguments, 1));
}

static Value constructor_value_type(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx(ZXV_FUNCTION);
}

static Value getProxy(void) {
  return proxy_constructor;
}

/* The frontend supplies the engine operations in the order of engine.h,
 * the delegating-object constructor and state reader, and the realm's
 * Symbol.toPrimitive. */
static void installProxy(Value operations, Value exoticNew, Value exoticState,
                         Value primitiveKey) {
  if (installed) {
    return;
  }
  engine_install(operations, primitiveKey);
  exotic_new = exoticNew;
  exotic_state = exoticState;
  proxy_tag = zx_object();
  Value none = zx_undefined();
  proxy_methods = zx_list(
      zxv_bind_method(proxy_get, none), zxv_bind_method(proxy_set, none),
      zxv_bind_method(proxy_has, none), zxv_bind_method(proxy_own_property, none),
      zxv_bind_method(proxy_own_keys, none), zxv_bind_method(proxy_define, none),
      zxv_bind_method(proxy_delete, none), zxv_bind_method(proxy_parent, none),
      zxv_bind_method(proxy_set_parent, none), zxv_bind_method(proxy_extensible, none),
      zxv_bind_method(proxy_prevent, none), zxv_bind_method(proxy_call, none),
      zxv_bind_method(proxy_construct, none), zxv_bind_method(proxy_value_type, none));
  Value forward =
      zx_list(zxv_bind_method(forward_get, none), zxv_bind_method(forward_set, none),
              zxv_bind_method(forward_key, engine_has),
              zxv_bind_method(forward_key, engine_own),
              zxv_bind_method(forward_object, engine_keys),
              zxv_bind_method(forward_define, none),
              zxv_bind_method(forward_key, engine_delete),
              zxv_bind_method(forward_object, engine_prototype),
              zxv_bind_method(forward_key, engine_set_prototype),
              zxv_bind_method(forward_object, engine_extensible),
              zxv_bind_method(forward_object, engine_prevent),
              zxv_bind_method(constructor_call, none),
              zxv_bind_method(constructor_construct, none),
              zxv_bind_method(constructor_value_type, none));
  /* The record takes Function.prototype as its parent and no prototype
   * property, as ProxyConstructor has none. */
  Value record = zx_object();
  Value method = zxv_bind_method(revocable, none);
  zxv_call2(engine_set_prototype, record, zxv_call1(engine_prototype, method));
  zxv_define_property(record, zx("length"), zx_props("value", 2, "configurable", 1));
  zxv_define_property(record, zx("name"),
                      zx_props("value", "Proxy", "configurable", 1));
  define_method(record, "revocable", 2, method);
  proxy_constructor =
      zxv_invoke(exotic_new, forward, record, zx(KIND_CALLABLE | KIND_CONSTRUCTIBLE),
                 zx_undefined());
  installed = 1;
}

static void zx_module_init(void) {
  zxv_export("getProxy", zxv_callback(getProxy));
  zxv_export("installProxy", zxv_callback(installProxy));
}
