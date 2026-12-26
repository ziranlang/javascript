#define DAYJS 1
#include "library_chain.h"

static Value dayjs(Value unused, Value args) {
  (void)unused;
  Value input = zx_get(args, 0);
  if (zxv_value_type(input) == ZXV_UNDEFINED) {
    input = zx(zxv_now());
  }
  if (zxv_value_type(input) == ZXV_NULL) {
    input = zx(NAN);
  }
  return wrap(iso_date(input, 0), 0);
}

static void zx_module_init(void) {
  init_dates();
  Value factory = zxv_bind_method(dayjs, zx_undefined());
  zxv_export("default", factory);
  zxv_export("dayjs", factory);
}
