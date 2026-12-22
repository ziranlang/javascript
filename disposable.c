/* DisposableStack, which `using` declarations fill too. */
#include <zx.h>
#include "common.h"
#include "disposable.h"

static Value constructor, dispose_key;

static Value use_method(Value unused, Value args) {
  (void)unused;
  Value entries = open_entries(args), value = zx_get(args, 1);
  if (missing(value)) {
    return value;
  }
  if (!object(value)) {
    type_error("expected a disposable object");
  }
  Value method = disposal_method(value, dispose_key);
  if (missing(method)) {
    type_error("expected a disposal callback");
  }
  zxv_append(entries, zx_list(method, value, 0));
  return value;
}

static Value dispose_method(Value unused, Value args) {
  (void)unused;
  Value entries = stack_entries(args), error = zx_undefined();
  if (zxv_same(entries, zx_null())) {
    return zx_undefined();
  }
  mark_disposed(zx_get(args, 0));
  int failed = 0;
  for (int i = zx_length(entries); i-- > 0;) {
    Value outcome =
        zx_protect(zxv_callback(run_entry), zx_get(entries, i), zx_undefined());
    if (!zx_truth(zx_get(outcome, 0))) {
      error = add_error(zx_get(outcome, 1), failed, error);
      failed = 1;
    }
  }
  if (failed) {
    zxv_throw(error);
  }
  return zx_undefined();
}

static Value installDisposable(Value wrap, Value map, Value reference, Value suppressed,
                               Value tag, Value dispose) {
  if (!missing(constructor)) {
    return constructor;
  }
  dispose_key = dispose;
  constructor = make_stack("DisposableStack", wrap, map, reference, suppressed, tag);
  METHOD("use", 1, use_method);
  METHOD("dispose", 0, dispose_method);
  zxv_define_property(stack_prototype, dispose_key,
                      zx_props("value", zx_get(stack_prototype, "dispose"), "writable",
                               1, "configurable", 1));
  return constructor;
}

static Value getDisposable(void) {
  return constructor;
}

static void zx_module_init(void) {
  constructor = zx_undefined();
  zxv_export("installDisposable", zxv_callback(installDisposable));
  zxv_export("getDisposable", zxv_callback(getDisposable));
}
