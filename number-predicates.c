#include <zx.h>
#include "common.h"
#include "number.h"

/* The global predicates apply ToNumber. Number.isFinite and Number.isNaN
 * deliberately do not. A receiver binding places the first argument at 1. */
static Value global_finite(Value unused, Value args) {
  (void)unused;
  double value = to_number(zx_get(args, 1), WELL_KNOWN("toPrimitive"));
  return zxv_boolean(isfinite(value));
}

static Value global_nan(Value unused, Value args) {
  (void)unused;
  double value = to_number(zx_get(args, 1), WELL_KNOWN("toPrimitive"));
  return zxv_boolean(isnan(value));
}

static void zx_module_init(void) {
  zxv_export("isFinite",
             zxv_bind_receiver(global_finite, zx_undefined(), zx("isFinite"), zx(1)));
  zxv_export("isNaN",
             zxv_bind_receiver(global_nan, zx_undefined(), zx("isNaN"), zx(1)));
}
