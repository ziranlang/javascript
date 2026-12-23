#include <zx.h>
#include "common.h"

/* METHOD has the engine's operation of that name. Code that names one calls it
 * directly; this gives it its name and length and makes it a property, for code that
 * reads one as a value or reads the Object function as a value. */
static void add(Value method, const char *text, double length) {
  Value name = zx(text), object = ENGINE_OBJECT;
  zxv_define_property(method, zx("length"),
                      zx_props("value", length, "configurable", 1));
  zxv_define_property(method, zx("name"), zx_props("value", name, "configurable", 1));
  if (zxv_same(zxv_call2(ENGINE_OWN, object, name), zx_undefined())) {
    zxv_define_property(object, name,
                        zx_props("value", method, "writable", 1, "configurable", 1));
  }
}

static void installObjectStatics(void) {
  static int done;
  if (done) {
    return;
  }
  add(zxv_builtin(143), "assign", 2);
  add(zxv_builtin(147), "create", 2);
  add(zxv_builtin(149), "defineProperties", 2);
  add(zxv_builtin(148), "defineProperty", 3);
  add(zxv_builtin(138), "entries", 1);
  add(zxv_builtin(150), "freeze", 1);
  add(zxv_builtin(145), "getOwnPropertyDescriptor", 2);
  add(zxv_builtin(146), "getOwnPropertyDescriptors", 1);
  add(zxv_builtin(137), "getOwnPropertyNames", 1);
  add(zxv_builtin(132), "getOwnPropertySymbols", 1);
  add(zxv_builtin(103), "getPrototypeOf", 1);
  add(zxv_builtin(142), "groupBy", 2);
  add(zxv_builtin(153), "isExtensible", 1);
  add(zxv_builtin(154), "isFrozen", 1);
  add(zxv_builtin(155), "isSealed", 1);
  add(zxv_builtin(21), "keys", 1);
  add(zxv_builtin(152), "preventExtensions", 1);
  add(zxv_builtin(151), "seal", 1);
  add(zxv_builtin(156), "setPrototypeOf", 2);
  add(zxv_builtin(136), "values", 1);
  done = 1;
}

static void zx_module_init(void) {
  zxv_export("installObjectStatics", zxv_callback(installObjectStatics));
}
