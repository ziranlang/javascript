/* Filling a new Map, Set, WeakMap or WeakSet where the program changed how entries are
 * added, or where a pair is not an array. The engine does all other cases. */
#include <zx.h>
#include "common.h"
#include "iteration.h"

/* Adds ITEM, which the open RECORD gave, and all that follow. */
static Value add_all(Value record, Value table, Value adder, Value pairs, Value item) {
  while (!zxv_same(item, end)) {
    Value operands = zx_list(item);
    if (zx_truth(pairs)) {
      if (!object(item)) {
        type_error("expected a key-value pair");
      }
      Value key = zx_get(item, 0);
      operands = zx_list(key, zx_get(item, 1));
    }
    zxv_call_this(adder, table, operands);
    item = step(record, 1);
  }
  return zx_undefined();
}

/* The engine already opened RECORD and closes it after an error, or else gives only the
 * SOURCE. The adder is read before that is opened. */
static Value fill_table(Value table, Value source, Value record, Value item,
                        Value pairs) {
  Value adder = zx_get(table, zx_truth(pairs) ? "set" : "add");
  if (!callable(adder)) {
    type_error("collection adder is not callable");
  }
  if (!missing(record)) {
    return add_all(record, table, adder, pairs, item);
  }
  record = iterable(source);
  item = step(record, 1);
  Value outcome = zx_protect(zxv_callback(add_all), record, table, adder, pairs, item);
  if (!zx_truth(zx_get(outcome, 0))) {
    zx_protect(zxv_callback(close), record, zx_undefined());
    zxv_throw(zx_get(outcome, 1));
  }
  return zx_undefined();
}

static Value installTableFill(Value iteratorKey) {
  iteration_install(iteratorKey);
  return zxv_callback(fill_table);
}

static void zx_module_init(void) {
  zxv_export("installTableFill", zxv_callback(installTableFill));
}
