#include <zx.h>
#include "common.h"
#define ZX_STRING_NUMBER_MODULE
#include "number.h"

/* The one copy of the StringNumericLiteral reader. number.h reads short plain
 * decimals itself and calls this for every other string, so the modules that
 * convert values to numbers share it. */
static Value stringNumber(Value input) {
  return zxv_number(string_number(input));
}

static void zx_module_init(void) {
  zxv_export("stringNumber", zxv_callback(stringNumber));
}
