/* The arguments object of a strict function, made from the list of its arguments. */
#include <zx.h>
#include "common.h"
#include "builtins.h"

static Value denied, iterator_key, key;

static Value restricted(Value unused, Value args) {
  (void)unused;
  (void)args;
  type_error("'caller', 'callee', and 'arguments' properties may not be accessed on "
             "strict mode functions or the arguments objects for calls to them");
  return zx_undefined();
}

static Value argumentsObject(Value list) {
  Value it = zxv_object();
  int count = zx_length(list);
  for (int i = 0; i < count; i++) {
    zx_set(it, zx_text(zx(i)), zx_get(list, i));
  }
  define_builtin_property(
      it, zx("length"),
      zx_props("value", count, "writable", 1, "enumerable", 0, "configurable", 1));
  define_builtin_property(
      it, zx("callee"),
      zx_props("get", denied, "set", denied, "enumerable", 0, "configurable", 0));
  define_builtin_property(it, iterator_key,
                          zx_props("value", zx_get(list, "values"), "writable", 1,
                                   "enumerable", 0, "configurable", 1));
  /* Object.prototype.toString answers with this name. */
  zxv_call(ENGINE_STATE_SET, zx_list(it, key, "Arguments", zx_undefined()));
  return it;
}

static void zx_module_init(void) {
  key = zxv_object();
  denied = zxv_bind_receiver(restricted, zx_undefined(), zx(""), zx(0));
  iterator_key = WELL_KNOWN("iterator");
  zxv_export("argumentsObject", zxv_callback(argumentsObject));
}
