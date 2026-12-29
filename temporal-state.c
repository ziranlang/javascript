/* The key of the hidden state in Temporal objects. Intl formats them without
 * loading Temporal. */
#include <zx.h>

static Value state_key;

static Value stateKey(void) {
  return state_key;
}

static void zx_module_init(void) {
  state_key = zx_object();
  zxv_export("stateKey", zxv_callback(stateKey));
}
