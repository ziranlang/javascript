#include <zx.h>
#include "common.h"

/* The static methods of the Object function, in the order the compiler passes
 * their engine operations, with the length of each. */
static const struct {
  const char *name;
  int length;
} object_statics[] = {
    {"assign", 2},
    {"create", 2},
    {"defineProperties", 2},
    {"defineProperty", 3},
    {"entries", 1},
    {"freeze", 1},
    {"getOwnPropertyDescriptor", 2},
    {"getOwnPropertyDescriptors", 1},
    {"getOwnPropertyNames", 1},
    {"getOwnPropertySymbols", 1},
    {"getPrototypeOf", 1},
    {"groupBy", 2},
    {"isExtensible", 1},
    {"isFrozen", 1},
    {"isSealed", 1},
    {"keys", 1},
    {"preventExtensions", 1},
    {"seal", 1},
    {"setPrototypeOf", 2},
    {"values", 1},
};

/* Called with the Object function, the engine's own-property lookup and the
 * operations of its static methods. The compiler calls these directly where it
 * names them; this defines them, with their names and lengths, for code that
 * reads one as a value or reads the Object function as a value. */
static void installObjectStatics(Value objectFunction, Value ownProperty,
                                 Value methods) {
  static int done;
  if (done) {
    return;
  }
  int count = (int)(sizeof object_statics / sizeof *object_statics);
  if (zxv_length(methods) != count) {
    zxv_throw(zxv_error(zx("Object statics need one operation for each method")));
  }
  for (int i = 0; i < count; i++) {
    Value method = zx_get(methods, i), name = zx(object_statics[i].name);
    zxv_define_property(
        method, zx("length"),
        zx_props("value", zx_number(object_statics[i].length), "configurable", 1));
    zxv_define_property(method, zx("name"), zx_props("value", name, "configurable", 1));
    if (zxv_same(zxv_call2(ownProperty, objectFunction, name), zx_undefined())) {
      zxv_define_property(objectFunction, name,
                          zx_props("value", method, "writable", 1, "configurable", 1));
    }
  }
  done = 1;
}

static void zx_module_init(void) {
  zxv_export("installObjectStatics", zxv_callback(installObjectStatics));
}
