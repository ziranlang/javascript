#define DAYJS 0
#include "library_chain.h"

static Value create(Value iso, Value args) {
  Value opts = zx_get(args, 1);
  int utc = 0;
  if (zxv_value_type(opts) == ZXV_OBJECT) {
    Value zone = zx_get(opts, "zone");
    utc = zx_equal(zone, "utc") || zx_equal(zone, "UTC");
  }
  Value input = zx_get(args, 0);
  return wrap(zx_truth(iso) ? iso_date(input, utc) : date_of(input), utc);
}

static void zx_module_init(void) {
  init_dates();
  Value from = zxv_bind_method(create, zx(0));
  Value iso = zxv_bind_method(create, zx(1));
  zxv_export("DateTime",
             zx_props("fromISO", iso, "fromMillis", from, "fromJSDate", from));
}
