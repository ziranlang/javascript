/* The DOM and WebAssembly both need the primitive before deciding whether a
 * BigInt is allowed. Compile this private adapter as a lazy page library. */
#include <zx.h>
#include "common.h"

static Value number_primitive(Value input) {
  return to_primitive(input, WELL_KNOWN("toPrimitive"), HINT_NUMBER);
}

Value main(void) {
  return zx_props("_webidl", zxv_callback(number_primitive));
}
