/* AsyncDisposableStack, which `await using` declarations fill too. One disposal
 * is a record, and every wait goes on with the next entry in a turn of its own. */
#include <zx.h>
#include "common.h"
#include "disposable.h"

enum { RUN_ENTRIES, RUN_INDEX, RUN_RESULT, RUN_FAILED, RUN_ERROR };

static Value constructor, adopt, dispose_key, async_dispose_key;

/* A synchronous disposer's result is ignored, not waited for. */
static Value call_ignoring(Value method, Value args) {
  zxv_call_this(method, zx_get(args, 0), zx_array());
  return zx_undefined();
}

static Value use_method(Value unused, Value args) {
  (void)unused;
  Value entries = open_entries(args), value = zx_get(args, 1), method = zx_undefined();
  if (!missing(value)) {
    if (!object(value)) {
      type_error("expected a disposable object");
    }
    method = disposal_method(value, async_dispose_key);
    if (missing(method)) {
      method = disposal_method(value, dispose_key);
      if (missing(method)) {
        type_error("expected a disposal callback");
      }
      method = zxv_bind_receiver(call_ignoring, method, zx(""), zx(0));
    }
  }
  zxv_append(entries, zx_list(method, value, 0));
  return value;
}

static Value disposed(Value run, Value unused);
static Value failed(Value run, Value error);

static Value run_and_wait(Value run, Value entry) {
  Value later = zx_call(adopt, run_entry(entry, zx_undefined()));
  if (zxv_is_array(zxv_promise_info(later))) {
    zxv_awaitable_react(later, zxv_callback(disposed), zxv_callback(failed), run);
  } else {
    zxv_job_enqueue(zxv_callback(disposed), zx_list(run, later));
  }
  return zx_undefined();
}

static void note_error(Value run, Value error) {
  zx_set(run, RUN_ERROR,
         add_error(error, zx_truth(zx_get(run, RUN_FAILED)), zx_get(run, RUN_ERROR)));
  zx_set(run, RUN_FAILED, 1);
}

/* Runs entries, the last one first, until one has to be waited for. */
static Value disposed(Value run, Value unused) {
  (void)unused;
  Value entries = zx_get(run, RUN_ENTRIES);
  int index = (int)zx_number(zx_get(run, RUN_INDEX));
  while (index-- > 0) {
    zx_set(run, RUN_INDEX, index);
    Value outcome = zx_protect(zxv_callback(run_and_wait), run, zx_get(entries, index));
    if (zx_truth(zx_get(outcome, 0))) {
      return zx_undefined();
    }
    note_error(run, zx_get(outcome, 1));
  }
  zxv_awaitable_settle(zx_get(run, RUN_RESULT), zx_get(run, RUN_ERROR),
                       zx_truth(zx_get(run, RUN_FAILED)));
  return zx_undefined();
}

static Value failed(Value run, Value error) {
  note_error(run, error);
  return disposed(run, zx_undefined());
}

static Value checked_entries(Value args, Value unused) {
  (void)unused;
  return stack_entries(args);
}

static Value dispose_method(Value unused, Value args) {
  (void)unused;
  Value result = zxv_awaitable_new();
  Value outcome = zx_protect(zxv_callback(checked_entries), args, zx_undefined());
  Value entries = zx_get(outcome, 1);
  if (!zx_truth(zx_get(outcome, 0))) {
    zxv_awaitable_settle(result, entries, 1);
  } else if (zxv_same(entries, zx_null())) {
    zxv_awaitable_settle(result, zx_undefined(), 0);
  } else {
    mark_disposed(zx_get(args, 0));
    disposed(zx_list(entries, zx_length(entries), result, 0, zx_undefined()),
             zx_undefined());
  }
  return result;
}

/* ADOPT is the promise module's rule for what `await` gets. */
static Value installAsyncDisposable(Value wrap, Value map, Value reference,
                                    Value suppressed, Value tag, Value dispose,
                                    Value async_dispose, Value waits) {
  if (!missing(constructor)) {
    return constructor;
  }
  adopt = waits;
  dispose_key = dispose;
  async_dispose_key = async_dispose;
  constructor =
      make_stack("AsyncDisposableStack", wrap, map, reference, suppressed, tag);
  METHOD("use", 1, use_method);
  METHOD("disposeAsync", 0, dispose_method);
  zxv_define_property(stack_prototype, async_dispose_key,
                      zx_props("value", zx_get(stack_prototype, "disposeAsync"),
                               "writable", 1, "configurable", 1));
  return constructor;
}

static Value getAsyncDisposable(void) {
  return constructor;
}

static void zx_module_init(void) {
  constructor = zx_undefined();
  zxv_export("installAsyncDisposable", zxv_callback(installAsyncDisposable));
  zxv_export("getAsyncDisposable", zxv_callback(getAsyncDisposable));
}
