/* The methods of Function.prototype: call, apply, bind and toString, over the
 * engine's calls with a receiver and its bound functions. The engine keeps
 * the bound function itself, which also constructs and answers instanceof
 * for its target; this module gives it ECMAScript's length and name. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "number.h"

#include "engine.h"

static Value realms;
static Value bind_function;

static Value receiver_of(Value args) {
  return zx_get(args, 0);
}

static Value callable_receiver(Value args, const char *message) {
  Value target = receiver_of(args);
  if (!callable(target)) {
    type_error(message);
  }
  return target;
}

/* The arguments after the receiver and the first FROM of the call's own. */
static Value rest(Value args, int from) {
  Value list = zx_array();
  for (int i = 1 + from; i < zx_length(args); i++) {
    zxv_append(list, zx_get(args, i));
  }
  return list;
}

static Value argument(Value args, int index) {
  return zx_length(args) > index + 1 ? zx_get(args, index + 1) : zx_undefined();
}

static Value function_call(Value unused, Value args) {
  (void)unused;
  Value target =
      callable_receiver(args, "Function.prototype.call called on non-function");
  return zxv_call3(engine_call, target, argument(args, 0), rest(args, 1));
}

static Value function_apply(Value unused, Value args) {
  (void)unused;
  Value target =
      callable_receiver(args, "Function.prototype.apply called on non-function");
  Value list = argument(args, 1);
  if (zxv_same(list, zx_undefined()) || zxv_same(list, zx_null())) {
    list = zx_array();
  } else {
    list = array_like_list(list, 0);
  }
  return zxv_call3(engine_call, target, argument(args, 0), list);
}

/* BoundFunctionCreate, then SetFunctionLength and SetFunctionName with the
 * "bound" prefix. Reading the target's length and name may run its getters. */
static Value function_bind(Value unused, Value args) {
  (void)unused;
  Value target = callable_receiver(args, "Bind must be called on a function");
  Value bound_arguments = rest(args, 1);
  Value bound = zxv_call3(bind_function, target, argument(args, 0), bound_arguments);
  double length = 0;
  if (!zxv_same(zxv_call2(engine_own, target, zx("length")), zx_undefined())) {
    Value value = zxv_call3(engine_get, target, zx("length"), target);
    if (zxv_is_number(value)) {
      double number = zx_number(value);
      if (number == INFINITY) {
        length = INFINITY;
      } else if (number == number && number != -INFINITY) {
        length = fmax(0, trunc(number) - zx_length(bound_arguments));
      }
    }
  }
  Value name = zxv_call3(engine_get, target, zx("name"), target);
  if (!zxv_is_string(name)) {
    name = zx("");
  }
  zxv_call3(engine_define, bound, zx("length"),
            zx_props("value", zx(length), "configurable", 1));
  zxv_call3(engine_define, bound, zx("name"),
            zx_props("value", zxv_concat(zx("bound "), name), "configurable", 1));
  return bound;
}

/* NativeFunction syntax: the engine keeps no source text of functions. A
 * name that is no property name, such as a bound function's, is left out. */
static Value function_string(Value unused, Value args) {
  (void)unused;
  Value target =
      callable_receiver(args, "Function.prototype.toString requires that 'this' be a "
                              "Function");
  Value name = zxv_call3(engine_get, target, zx("name"), target);
  Value text = zx("function ");
  if (zxv_is_string(name) && zxv_find(name, zx(" "), 0) < 0) {
    text = zxv_concat(text, name);
  }
  return zxv_concat(text, zx("() { [native code] }"));
}

/* A host whose functions already carry a method keeps its own. */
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

/* The frontend supplies Function.prototype, the engine operation table,
 * Symbol.toPrimitive and the engine's bound function maker. */
static void installFunction(Value functionPrototype, Value operations,
                            Value primitiveKey, Value bindFunction) {
  int realm = new_realm(&realms, functionPrototype);
  if (!realm) {
    return;
  }
  if (realm == 1) {
    engine_install(operations, primitiveKey);
    bind_function = bindFunction;
  }
  METHOD(functionPrototype, "call", 1, function_call);
  METHOD(functionPrototype, "apply", 2, function_apply);
  METHOD(functionPrototype, "bind", 1, function_bind);
  METHOD(functionPrototype, "toString", 0, function_string);
}

static void zx_module_init(void) {
  zxv_export("installFunction", zxv_callback(installFunction));
}
