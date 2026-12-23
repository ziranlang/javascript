/* The arguments object of a strict function, made from the list of its arguments. */
#include <zx.h>
#include "common.h"

static Value denied, iterator_key;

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
  zxv_define_property(
      it, zx("length"),
      zx_props("value", count, "writable", 1, "enumerable", 0, "configurable", 1));
  zxv_define_property(it, zx("callee"),
                      zx_props("get", denied, "set", denied, "enumerable", 0,
                               "configurable", 0));
  zxv_define_property(it, iterator_key,
                      zx_props("value", zx_get(list, "values"), "writable", 1,
                               "enumerable", 0, "configurable", 1));
  return it;
}

static void zx_module_init(void) {
  denied = zxv_bind_receiver(restricted, zx_undefined(), zx(""), zx(0));
  iterator_key = WELL_KNOWN("iterator");
  zxv_export("argumentsObject", zxv_callback(argumentsObject));
}
