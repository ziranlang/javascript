/* The methods of Number, BigInt and String that depend on a locale:
 * toLocaleString, localeCompare and normalize. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zx.h>
#include "common.h"
#include "number.h"
#include "engine.h"
#include "locale_options.h"
#include "locale_number.h"
#include "locale_text.h"

enum { KIND_TEXT = 2, KIND_NUMBER = 32, KIND_BIGINT = 114 };

static int installed, known;
static Value last_locale, last_collator;

static Value argument(Value call, int i) {
  return i < zx_length(call) ? zx_get(call, i) : zx_undefined();
}

/* The number of a receiver or of the object that wraps it. */
static Value this_number(Value self, int kind, const char *message) {
  if (object(self) && zxv_boxed_is(self, kind)) {
    self = zxv_boxed_value(self);
  }
  if (kind == KIND_BIGINT ? !is_bigint(self) : !zxv_is_number(self)) {
    type_error(message);
  }
  return self;
}

static Value this_text(Value self, const char *message) {
  if (zxv_same(self, zx_undefined()) || zxv_same(self, zx_null())) {
    type_error(message);
  }
  return string_of(self);
}

/* Each body receives [receiver, ...arguments]. */
static Value numberToLocaleString(Value unused, Value call) {
  (void)unused;
  Value self = this_number(argument(call, 0), KIND_NUMBER,
                           "Number.prototype.toLocaleString requires a number");
  return number_text_for(self, argument(call, 1), argument(call, 2));
}

static Value bigintToLocaleString(Value unused, Value call) {
  (void)unused;
  Value self = this_number(argument(call, 0), KIND_BIGINT,
                           "BigInt.prototype.toLocaleString requires a BigInt");
  return number_text_for(self, argument(call, 1), argument(call, 2));
}

static Value stringLocaleCompare(Value unused, Value call) {
  (void)unused;
  Value self = this_text(argument(call, 0),
                         "String.prototype.localeCompare called on null or undefined");
  Value other = string_of(argument(call, 1));
  Value locales = argument(call, 2), options = argument(call, 3);
  if (!absent(options) || (!absent(locales) && !zxv_is_string(locales))) {
    return compare_text(collator(locales, options), self, other);
  }
  /* Sorting compares for one locale many times, so keep the last collator. */
  if (!known || !zxv_same(last_locale, locales)) {
    last_collator = collator(locales, options);
    last_locale = locales;
    known = 1;
  }
  return compare_text(last_collator, self, other);
}

static Value stringNormalize(Value unused, Value call) {
  (void)unused;
  Value self = this_text(argument(call, 0),
                         "String.prototype.normalize called on null or undefined");
  Value form = argument(call, 1);
  int index = absent(form) ? 0 : word_index(string_of(form), "NFC NFD NFKC NFKD");
  if (index < 0) {
    range_error(zx("The normalization form should be one of NFC, NFD, NFKC, NFKD."));
  }
  return zxv_locale(DATA_NORMALIZE, zx_list(index, self));
}

static void define(Value prototype, const char *name, Value body) {
  zxv_define_property(prototype, zx(name),
                      zx_props("value", body, "writable", 1, "configurable", 1));
}

#define METHOD(prototype, name, length, body)                                          \
  define((prototype), name,                                                            \
         zxv_bind_receiver(body, zx_undefined(), zx(name), zx(length)))

static void installLocale(Value operations, Value primitiveKey, Value numberPrototype,
                          Value bigintPrototype, Value stringPrototype) {
  /* A host that formats itself has values with these methods already. */
  if (installed || !absent(zxv_locale(DATA_HOST, zx_array()))) {
    return;
  }
  installed = 1;
  engine_install(operations, primitiveKey);
  METHOD(numberPrototype, "toLocaleString", 0, numberToLocaleString);
  METHOD(bigintPrototype, "toLocaleString", 0, bigintToLocaleString);
  METHOD(stringPrototype, "localeCompare", 1, stringLocaleCompare);
  METHOD(stringPrototype, "normalize", 0, stringNormalize);
}

static void zx_module_init(void) {
  zxv_export("installLocale", zxv_callback(installLocale));
}
