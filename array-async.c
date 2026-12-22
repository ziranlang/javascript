/* Array.fromAsync over the engine's awaitables. One run is a record, and every
 * wait goes on with the next step in a turn of its own. */
#include <math.h>
#include <zx.h>
#include "common.h"
#include "number.h"

enum { STEP_NEXT, STEP_READ, STEP_LAST, STEP_VALUE, STEP_STORE, STEP_CLOSED };

static Value adopt, iterator_key, async_iterator_key, primitive_key;
static int installed;

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static Value method_of(Value value, Value key) {
  Value method = zxv_get(value, key);
  if (missing(method)) {
    return zx_undefined();
  }
  if (zxv_value_type(method) != ZXV_FUNCTION) {
    type_error("iterator method is not callable");
  }
  return method;
}

static double step_number(Value run, const char *name) {
  return zx_number(zx_get(run, name));
}

static Value go(Value run, Value value);
static Value stopped(Value run, Value error);

/* Goes on with STEP once VALUE is there. */
static Value wait(Value run, int step, Value value) {
  zx_set(run, "step", step);
  Value later = zx_call(adopt, value);
  if (zxv_is_array(zxv_promise_info(later))) {
    zxv_awaitable_react(later, zxv_callback(go), zxv_callback(stopped), run);
  } else {
    zxv_job_enqueue(zxv_callback(go), zx_list(run, later));
  }
  return zx_undefined();
}

static Value create(Value constructor, Value arguments) {
  if (zxv_is_constructor(constructor)) {
    return zxv_construct(constructor, arguments, constructor);
  }
  if (zx_length(arguments) && zx_number(zx_get(arguments, 0)) > 4294967295.0) {
    zxv_throw(zxv_range_error(zx("invalid array length")));
  }
  return zx_array();
}

static double to_length(Value value) {
  double length = trunc(to_number(value, primitive_key));
  return length > 0 ? fmin(length, 9007199254740991.0) : 0;
}

static Value start(Value run, Value unused) {
  (void)unused;
  Value items = zx_get(run, "items"), map = zx_get(run, "map"),
        constructor = zx_get(run, "constructor");
  if (!zxv_same(map, zx_undefined()) && zxv_value_type(map) != ZXV_FUNCTION) {
    type_error("Array.fromAsync requires a function");
  }
  Value open = method_of(items, async_iterator_key);
  if (missing(open)) {
    open = method_of(items, iterator_key);
    zx_set(run, "sync", !missing(open));
  }
  if (missing(open)) {
    double length = to_length(zx_get(items, "length"));
    zx_set(run, "length", length);
    zx_set(run, "target", create(constructor, zx_list(length)));
  } else {
    zx_set(run, "target", create(constructor, zx_array()));
    Value iterator = zxv_call_receiver(open, items, zx_array());
    if (!object(iterator)) {
      type_error("expected an iterator object");
    }
    zx_set(run, "iterator", iterator);
    zx_set(run, "next", zx_get(iterator, "next"));
  }
  return zx_undefined();
}

static Value finish(Value run) {
  Value target = zx_get(run, "target");
  zx_set(target, "length", zx_get(run, "index"));
  zxv_awaitable_settle(zx_get(run, "result"), target, 0);
  return zx_undefined();
}

static Value read_step(Value run, Value step) {
  if (!object(step)) {
    type_error("iterator next must return an object");
  }
  int done = zx_truth(zx_get(step, "done"));
  if (!zx_truth(zx_get(run, "sync"))) {
    if (done) {
      return finish(run);
    }
    Value value = zx_get(step, "value");
    zx_set(run, "open", 1);
    return value;
  }
  /* A synchronous iterator can hold results that arrive later. */
  Value value = zx_get(step, "value");
  zx_set(run, "open", !done);
  return wait(run, done ? STEP_LAST : STEP_VALUE, value);
}

static void put(Value target, double index, Value value) {
  if (zxv_is_array(target)) {
    zxv_set(target, zx(index), value);
  } else if (!zx_truth(
                 zxv_define_property(target, number_text(index),
                                     zx_props("value", value, "writable", 1,
                                              "enumerable", 1, "configurable", 1)))) {
    type_error("cannot define an element");
  }
}

static Value advance(Value run, Value value) {
  int step = (int)step_number(run, "step");
  double index = step_number(run, "index");
  Value iterator = zx_get(run, "iterator"), map = zx_get(run, "map");
  if (step == STEP_NEXT) {
    zx_set(run, "open", 0);
    if (missing(iterator)) {
      if (index >= step_number(run, "length")) {
        return finish(run);
      }
      return wait(run, STEP_VALUE, zxv_get(zx_get(run, "items"), number_text(index)));
    }
    Value next = zxv_call_receiver(zx_get(run, "next"), iterator, zx_array());
    if (!zx_truth(zx_get(run, "sync"))) {
      return wait(run, STEP_READ, next);
    }
    return read_step(run, next);
  }
  if (step == STEP_LAST) {
    return finish(run);
  }
  if (step == STEP_READ) {
    value = read_step(run, value);
    if (!zx_truth(zx_get(run, "open"))) {
      return zx_undefined();
    }
    step = STEP_VALUE;
  }
  if (step == STEP_VALUE && !zxv_same(map, zx_undefined())) {
    return wait(run, STEP_STORE,
                zxv_call_receiver(map, zx_get(run, "this"), zx_list(value, index)));
  }
  put(zx_get(run, "target"), index, value);
  zx_set(run, "index", index + 1);
  zx_set(run, "step", STEP_NEXT);
  return advance(run, zx_undefined());
}

/* Nothing that closing the iterator does replaces the first error. */
static Value close(Value run, Value iterator) {
  Value finish = zx_get(iterator, "return");
  return missing(finish) ? wait(run, STEP_CLOSED, finish)
                         : wait(run, STEP_CLOSED, invoke(finish, iterator));
}

/* The first error is the answer; an open iterator is closed before. */
static Value stopped(Value run, Value error) {
  Value iterator = zx_get(run, "iterator");
  if (zx_truth(zx_get(run, "open"))) {
    zx_set(run, "open", 0);
    zx_set(run, "error", error);
    if (zx_truth(zx_get(zx_protect(zxv_callback(close), run, iterator), 0))) {
      return zx_undefined();
    }
  } else if ((int)step_number(run, "step") == STEP_CLOSED) {
    error = zx_get(run, "error");
  }
  zxv_awaitable_settle(zx_get(run, "result"), error, 1);
  return zx_undefined();
}

static Value go(Value run, Value value) {
  if ((int)step_number(run, "step") == STEP_CLOSED) {
    return stopped(run, value);
  }
  Value outcome = zx_protect(zxv_callback(advance), run, value);
  return zx_truth(zx_get(outcome, 0)) ? zx_undefined()
                                      : stopped(run, zx_get(outcome, 1));
}

static Value from_async(Value unused, Value args) {
  (void)unused;
  Value run = zx_props("constructor", zx_get(args, 0), "items", zx_get(args, 1), "map",
                       zx_get(args, 2), "this", zx_get(args, 3), "result",
                       zxv_awaitable_new(), "index", 0, "step", STEP_NEXT);
  Value outcome = zx_protect(zxv_callback(start), run, zx_undefined());
  if (zx_truth(zx_get(outcome, 0))) {
    go(run, zx_undefined());
  } else {
    stopped(run, zx_get(outcome, 1));
  }
  return zx_get(run, "result");
}

static Value function;

static Value getFromAsync(void) {
  return function;
}

/* The frontend gives the Array constructor, the promise module's adopt and the
 * well-known symbols. */
static Value installFromAsync(Value array, Value waits, Value iterator,
                              Value async_iterator, Value primitive) {
  if (installed) {
    return function;
  }
  installed = 1;
  adopt = waits;
  iterator_key = iterator;
  async_iterator_key = async_iterator;
  primitive_key = primitive;
  function = zxv_bind_receiver(from_async, zx_undefined(), zx("fromAsync"), zx(1));
  define_method(array, "fromAsync", 1, function);
  return function;
}

static void zx_module_init(void) {
  function = zx_undefined();
  zxv_export("installFromAsync", zxv_callback(installFromAsync));
  zxv_export("getFromAsync", zxv_callback(getFromAsync));
}
