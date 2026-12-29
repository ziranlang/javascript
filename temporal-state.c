/* The keys of the hidden state in Temporal objects and Intl.Locale objects. Other
 * modules read it without loading Temporal or Intl. */
#include <zx.h>

static Value state_key, locale_key;

static Value stateKey(void) {
  return state_key;
}

static Value localeKey(void) {
  return locale_key;
}

static void zx_module_init(void) {
  state_key = zx_object();
  locale_key = zx_object();
  zxv_export("stateKey", zxv_callback(stateKey));
  zxv_export("localeKey", zxv_callback(localeKey));
}
