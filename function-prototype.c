#include <zx.h>
#include "common.h"

/* Initializers of a function's lazy "prototype" member. The compiler names
 * one in the record of each ordinary function or generator; the runner calls
 * it with the closure the first time the property is touched and stores the
 * result as an own property, writable and neither enumerable nor
 * configurable. Arrows, methods and async functions name none. */

/* An ordinary function gets a fresh object whose "constructor" is the
 * function: writable, configurable and not enumerable. */
static Value functionPrototype(Value fn) {
  Value prototype = zxv_object();
  zxv_define_property(prototype, zx("constructor"),
                      zx_props("value", fn, "writable", 1, "configurable", 1));
  return prototype;
}

/* A generator gets a fresh object without "constructor" whose parent is the
 * prototype of the generators of its kind. The function's own parent is that
 * kind's function prototype, and its "prototype" is the object generators
 * share. */
static Value generatorPrototype(Value fn) {
  Value prototype = zxv_object();
  Value shared = zx_get(zxv_get_prototype(fn), "prototype");
  zxv_set_prototype(prototype, shared);
  return prototype;
}

static void zx_module_init(void) {
  zxv_export("functionPrototype", zxv_callback(functionPrototype));
  zxv_export("generatorPrototype", zxv_callback(generatorPrototype));
}
