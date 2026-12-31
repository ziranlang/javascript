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

/* Dynamically read methods use the same public view as direct calls. */
static Value container_view;

static Value enumerate(Value method, Value args) {
  return zxv_call1(method, zxv_call1(container_view, zx_get(args, 0)));
}

static void enumeration(Value method, const char *text) {
  if (zxv_value_type(container_view) != ZXV_FUNCTION) {
    add(method, text, 1);
    return;
  }
  /* A realm may already supply its intrinsic. Keep user replacements intact. */
  Value name = zx(text), own = zxv_call2(ENGINE_OWN, ENGINE_OBJECT, name);
  if (zxv_same(own, zx_undefined()) || zxv_same(zx_get(own, "value"), method)) {
    define_method(ENGINE_OBJECT, text, 1, zxv_bind_method(enumerate, method));
  }
}

static void installObjectStatics(Value view) {
  static int done;
  if (done) {
    return;
  }
  container_view = view;
  add(zxv_builtin(143), "assign", 2);
  add(zxv_builtin(147), "create", 2);
  add(zxv_builtin(148), "defineProperty", 3);
  enumeration(zxv_builtin(138), "entries");
  add(zxv_builtin(150), "freeze", 1);
  add(zxv_builtin(145), "getOwnPropertyDescriptor", 2);
  add(zxv_builtin(103), "getPrototypeOf", 1);
  add(zxv_builtin(153), "isExtensible", 1);
  enumeration(zxv_builtin(21), "keys");
  add(zxv_builtin(152), "preventExtensions", 1);
  add(zxv_builtin(156), "setPrototypeOf", 2);
  enumeration(zxv_builtin(136), "values");
  done = 1;
}

static void zx_module_init(void) {
  zxv_export("installObjectStatics", zxv_callback(installObjectStatics));
}
