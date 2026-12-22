/* ECMAScript's Iterator: the constructor, its static functions and the methods
 * that every iterator inherits. The engine only opens, steps and closes. */
#include <math.h>
#include <zx.h>
#include "common.h"
#include "number.h"

/* An open iterator is [iterator, next]. The iterator is undefined once it ended,
 * was closed or threw, so nothing closes it a second time. */
enum { ITERATOR, NEXT };

enum {
  CHUNKS,
  WINDOWS,
  DROP,
  TAKE,
  SOME,
  EVERY,
  FIND,
  FOR_EACH,
  REDUCE,
  MAP,
  FLAT_MAP,
  FILTER,
  TO_ARRAY,
  INCLUDES,
  JOIN,
  CONCAT,
  ZIP
};

static const char *const method_names[] = {
    "chunks", "windows", "drop",    "take",   "some",    "every",    "find", "forEach",
    "reduce", "map",     "flatMap", "filter", "toArray", "includes", "join"};

/* What a helper is doing. A helper that has not started closes its sources without
 * running, and one that is running refuses every other call. */
enum { FRESH, WAITING, RUNNING, FINISHED };

static int installed;
static Value constructor, prototype, helper_prototype, wrapper_prototype;
static Value helpers, helpers_get, helpers_set, end;
static Value own_property, iterator_key, tag_key, primitive_key;

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static int callable(Value value) {
  return zxv_value_type(value) == ZXV_FUNCTION;
}

static int symbol(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "Symbol");
}

static void range_error(void) {
  zxv_throw(zxv_range_error(zx("invalid iterator limit")));
}

static Value result(Value value, int done) {
  return zx_props("value", value, "done", zx_bool(done));
}

/* ---- Iterators of any kind ---- */

static Value direct(Value iterator) {
  if (!object(iterator)) {
    type_error("expected an iterator object");
  }
  return zx_list(iterator, zx_get(iterator, "next"));
}

/* Opens VALUE, which may be an iterator already. */
static Value flattenable(Value value) {
  Value open = zxv_get(value, iterator_key);
  if (missing(open)) {
    return direct(value);
  }
  if (!callable(open)) {
    type_error("iterator method is not callable");
  }
  return direct(zxv_call_this(open, value, zx_array()));
}

static Value iterable(Value value) {
  Value open = zxv_get(value, iterator_key);
  if (!callable(open)) {
    type_error("expected an iterable");
  }
  return direct(zxv_call_this(open, value, zx_array()));
}

/* The next item, or `end`. While script code runs the record counts as ended, so
 * an iterator that throws is not closed. */
static Value step(Value record, int wanted) {
  Value iterator = zx_get(record, ITERATOR);
  if (missing(iterator)) {
    return end;
  }
  zx_set(record, ITERATOR, zx_undefined());
  Value next = zx_get(record, NEXT);
  if (!callable(next)) {
    type_error("iterator method is not callable");
  }
  Value item = zxv_call_this(next, iterator, zx_array());
  if (!object(item)) {
    type_error("iterator next must return an object");
  }
  if (zx_truth(zx_get(item, "done"))) {
    return end;
  }
  Value value = wanted ? zx_get(item, "value") : zx_undefined();
  zx_set(record, ITERATOR, iterator);
  return value;
}

static Value close(Value record, Value unused) {
  Value iterator = zx_get(record, ITERATOR);
  if (missing(iterator)) {
    return zx_undefined();
  }
  zx_set(record, ITERATOR, zx_undefined());
  return close_iterator(iterator, unused);
}

/* Closes the last record first. The first error is the one that counts. */
static void close_all(Value records, int failed, Value error) {
  for (int i = zx_length(records); i-- > 0;) {
    Value outcome = zx_protect(zxv_callback(close), zx_get(records, i), zx_undefined());
    if (!zx_truth(zx_get(outcome, 0)) && !failed) {
      failed = 1;
      error = zx_get(outcome, 1);
    }
  }
  if (failed) {
    zxv_throw(error);
  }
}

/* ---- Lazy helpers ---- */

static Value new_helper(int kind, Value source, Value argument, Value option) {
  Value helper = zx_object();
  zxv_set_prototype(helper, helper_prototype);
  Value state = zx_props("kind", kind, "source", source, "argument", argument, "option",
                         option, "index", 0, "inner", zx_undefined(), "buffer",
                         zx_undefined(), "status", FRESH);
  zxv_call_this(helpers_set, helpers, zx_list(helper, state));
  return helper;
}

static double count_of(Value state, const char *name) {
  return zx_number(zx_get(state, name));
}

static Value open_records(Value state) {
  int kind = (int)count_of(state, "kind");
  Value source = zx_get(state, "source"), inner = zx_get(state, "inner");
  if (kind == ZIP) {
    return source;
  }
  Value records = kind == CONCAT ? zx_array() : zx_list(source);
  if (!missing(inner)) {
    zxv_append(records, inner);
  }
  return records;
}

static Value zip_row(Value state) {
  Value records = zx_get(state, "source"), keys = zx_get(state, "argument"),
        mode = zx_get(state, "option");
  int keyed = !missing(keys), longest = zx_equal(mode, "longest"),
      strict = zx_equal(mode, "strict"), any = 0, short_input = 0;
  int count = zx_length(records);
  Value row = keyed ? zx_object() : zx_array();
  if (keyed) {
    zxv_set_prototype(row, zx_null());
  }
  for (int i = 0; i < count; i++) {
    Value item = step(zx_get(records, i), !short_input);
    if (!zxv_same(item, end)) {
      any = 1;
    } else if (longest) {
      item = zx_get(zx_get(state, "buffer"), i);
    } else if (strict) {
      short_input = 1;
      item = zx_undefined();
    } else {
      close_all(records, 0, zx_undefined());
      return end;
    }
    if (short_input && any) {
      type_error("iterators have different lengths");
    }
    if (keyed) {
      zxv_define_property(
          row, zx_get(keys, i),
          zx_props("value", item, "writable", 1, "enumerable", 1, "configurable", 1));
    } else {
      zxv_append(row, item);
    }
  }
  return any ? row : end;
}

static Value next_group(Value state, int windows) {
  Value source = zx_get(state, "source"), buffer = zx_get(state, "buffer");
  double size = count_of(state, "argument");
  int again = 0;
  if (!windows || missing(buffer)) {
    buffer = zx_array();
    zx_set(state, "buffer", buffer);
  } else if (zx_length(buffer) == size) {
    zxv_splice(buffer, 0, 1, zx_array());
    again = 1;
  }
  while (zx_length(buffer) < size) {
    Value item = step(source, 1);
    if (zxv_same(item, end)) {
      if (!zx_length(buffer) ||
          (windows && (again || !zx_equal(zx_get(state, "option"), "allow-partial")))) {
        return end;
      }
      /* A last window that is too short is given once. */
      zx_set(state, "buffer", zx_array());
      return buffer;
    }
    zxv_append(buffer, item);
  }
  return windows ? zxv_range(buffer, 0, zx_length(buffer)) : buffer;
}

/* The next item of an iterator inside the source, or `end` once it is used up. */
static Value inner_item(Value state) {
  Value inner = zx_get(state, "inner");
  if (missing(inner)) {
    return end;
  }
  Value item = step(inner, 1);
  if (zxv_same(item, end)) {
    zx_set(state, "inner", zx_undefined());
  }
  return item;
}

static Value next_concat(Value state) {
  Value pairs = zx_get(state, "source");
  for (;;) {
    Value item = inner_item(state);
    if (!zxv_same(item, end)) {
      return item;
    }
    int index = (int)count_of(state, "index");
    if (index == zx_length(pairs)) {
      return end;
    }
    zx_set(state, "index", index + 1);
    Value pair = zx_get(pairs, index);
    zx_set(state, "inner",
           direct(zxv_call_this(zx_get(pair, 1), zx_get(pair, 0), zx_array())));
  }
}

static Value advance(Value state, Value unused) {
  (void)unused;
  int kind = (int)count_of(state, "kind");
  Value source = zx_get(state, "source"), argument = zx_get(state, "argument");
  if (kind == ZIP) {
    return zip_row(state);
  }
  if (kind == CONCAT) {
    return next_concat(state);
  }
  if (kind == CHUNKS || kind == WINDOWS) {
    return next_group(state, kind == WINDOWS);
  }
  if (kind == TAKE) {
    double left = zx_number(argument);
    if (left == 0) {
      close(source, zx_undefined());
      return end;
    }
    zx_set(state, "argument", left - 1);
    return step(source, 1);
  }
  if (kind == DROP) {
    for (double left = zx_number(argument); left > 0; left--) {
      zx_set(state, "argument", left - 1);
      if (zxv_same(step(source, 0), end)) {
        return end;
      }
    }
    return step(source, 1);
  }
  for (;;) {
    Value item = inner_item(state);
    if (!zxv_same(item, end)) {
      return item;
    }
    item = step(source, 1);
    if (zxv_same(item, end)) {
      return item;
    }
    double index = count_of(state, "index");
    zx_set(state, "index", index + 1);
    Value mapped = zx_call(argument, item, zx(index));
    if (kind == MAP) {
      return mapped;
    }
    if (kind == FLAT_MAP) {
      if (!object(mapped)) {
        type_error("flatMap callback must return an object");
      }
      zx_set(state, "inner", flattenable(mapped));
    } else if (zx_truth(mapped)) {
      return item;
    }
  }
}

static Value helper_state(Value args) {
  Value helper = zx_get(args, 0);
  Value state = object(helper) ? zxv_call_this(helpers_get, helpers, zx_list(helper))
                               : zx_undefined();
  if (missing(state) || missing(zx_get(state, "status"))) {
    type_error("invalid iterator receiver");
  }
  if (count_of(state, "status") == RUNNING) {
    type_error("iterator is already executing");
  }
  return state;
}

static Value finish(Value state) {
  zx_set(state, "status", FINISHED);
  zx_set(state, "source", zx_undefined());
  zx_set(state, "argument", zx_undefined());
  zx_set(state, "inner", zx_undefined());
  zx_set(state, "buffer", zx_undefined());
  return result(zx_undefined(), 1);
}

static Value helper_next(Value unused, Value args) {
  (void)unused;
  Value state = helper_state(args);
  if (count_of(state, "status") == FINISHED) {
    return result(zx_undefined(), 1);
  }
  zx_set(state, "status", RUNNING);
  Value outcome = zx_protect(zxv_callback(advance), state, zx_undefined());
  Value item = zx_get(outcome, 1);
  if (!zx_truth(zx_get(outcome, 0))) {
    Value records = open_records(state);
    finish(state);
    close_all(records, 1, item);
  }
  if (zxv_same(item, end)) {
    return finish(state);
  }
  zx_set(state, "status", WAITING);
  return result(item, 0);
}

static Value close_records(Value records, Value unused) {
  close_all(records, 0, unused);
  return unused;
}

static Value helper_return(Value unused, Value args) {
  (void)unused;
  Value state = helper_state(args);
  double status = count_of(state, "status");
  if (status == FINISHED) {
    return result(zx_undefined(), 1);
  }
  Value records = open_records(state);
  finish(state);
  if (status == WAITING) {
    zx_set(state, "status", RUNNING);
  }
  Value outcome = zx_protect(zxv_callback(close_records), records, zx_undefined());
  zx_set(state, "status", FINISHED);
  if (!zx_truth(zx_get(outcome, 0))) {
    zxv_throw(zx_get(outcome, 1));
  }
  return result(zx_undefined(), 1);
}

/* ---- The methods of Iterator.prototype ---- */

static Value text(Value value) {
  value = to_primitive(value, primitive_key, 1);
  if (symbol(value)) {
    type_error("Cannot convert a Symbol value to a string");
  }
  return zx_text(value);
}

static int integral(Value value) {
  return zxv_is_number(value) && trunc(zx_number(value)) == zx_number(value);
}

/* Checks and converts the first argument; ARGS starts with the receiver. */
static Value check_argument(Value method, Value args) {
  int id = (int)zx_number(method);
  Value argument = zx_get(args, 1), option = zx_get(args, 2);
  if (id == CHUNKS || id == WINDOWS) {
    if (!integral(argument) || !isfinite(zx_number(argument))) {
      type_error("expected an integral iterator size");
    }
    if (zx_number(argument) < 1 || zx_number(argument) > 4294967295.0) {
      range_error();
    }
    if (id == WINDOWS && !zxv_same(option, zx_undefined()) &&
        !zx_equal(option, "only-full") && !zx_equal(option, "allow-partial")) {
      type_error("invalid undersized window mode");
    }
  } else if (id == TAKE || id == DROP) {
    double limit = trunc(to_number(argument, primitive_key));
    if (!(limit >= 0) || (isfinite(limit) && limit > 9007199254740991.0)) {
      range_error();
    }
    return zx(limit);
  } else if (id == INCLUDES) {
    if (!zxv_same(option, zx_undefined())) {
      if (!integral(option)) {
        type_error("expected an integral skip count");
      }
      double skip = zx_number(option);
      if (skip < 0 || (isfinite(skip) && skip > 9007199254740991.0)) {
        range_error();
      }
    }
  } else if (id == JOIN) {
    return zxv_same(argument, zx_undefined()) ? zx(",") : text(argument);
  } else if (id != TO_ARRAY && !callable(argument)) {
    type_error("iterator callback must be a function");
  }
  return argument;
}

/* Array.prototype.includes' equality: NaN equals itself, and so do both zeros. */
static int same_item(Value a, Value b) {
  if (zxv_is_number(a) && zxv_is_number(b)) {
    double x = zx_number(a), y = zx_number(b);
    return x == y || (x != x && y != y);
  }
  return zxv_same(a, b);
}

/* Runs a method that reads the whole iterator; RUN is [method, record, argument,
 * arguments]. */
static Value consume(Value run, Value unused) {
  (void)unused;
  int id = (int)zx_number(zx_get(run, 0));
  Value record = zx_get(run, 1), argument = zx_get(run, 2), args = zx_get(run, 3);
  Value option = zx_get(args, 2), answer = zx_undefined();
  int seeded = id == REDUCE && zx_length(args) > 2;
  double skip = id == INCLUDES && zxv_is_number(option) ? zx_number(option) : 0;
  if (id == TO_ARRAY || id == JOIN) {
    answer = zx_array();
  } else if (seeded) {
    answer = option;
  } else if (id == SOME || id == EVERY || id == INCLUDES) {
    answer = zx_bool(id == EVERY);
  }
  for (double index = 0;; index++) {
    Value item = step(record, 1);
    if (zxv_same(item, end)) {
      if (id == REDUCE && !index && !seeded) {
        type_error("reduce of empty iterator with no initial value");
      }
      return id == JOIN ? zxv_join_items(answer, argument) : answer;
    }
    if (id == TO_ARRAY) {
      zxv_append(answer, item);
    } else if (id == JOIN) {
      zxv_append(answer, missing(item) ? zx("") : text(item));
    } else if (id == INCLUDES) {
      if (index >= skip && same_item(item, argument)) {
        close(record, zx_undefined());
        return zx_bool(1);
      }
    } else if (id == REDUCE) {
      answer = !index && !seeded ? item : zx_call(argument, answer, item, zx(index));
    } else {
      int found = zx_truth(zx_call(argument, item, zx(index)));
      if (id != FOR_EACH && found == (id != EVERY)) {
        close(record, zx_undefined());
        return id == FIND ? item : zx_bool(id == SOME);
      }
    }
  }
}

static Value method(Value id, Value args) {
  Value iterator = zx_get(args, 0);
  if (!object(iterator)) {
    type_error("expected an iterator object");
  }
  Value outcome = zx_protect(zxv_callback(check_argument), id, args);
  Value argument = zx_get(outcome, 1);
  if (!zx_truth(zx_get(outcome, 0))) {
    close_and_throw(iterator, argument);
  }
  Value record = direct(iterator);
  int kind = (int)zx_number(id);
  if (kind == CHUNKS || kind == WINDOWS || kind == DROP || kind == TAKE ||
      kind == MAP || kind == FLAT_MAP || kind == FILTER) {
    return new_helper(kind, record, argument, zx_get(args, 2));
  }
  outcome = zx_protect(zxv_callback(consume), zx_list(id, record, argument, args),
                       zx_undefined());
  if (!zx_truth(zx_get(outcome, 0))) {
    close_all(zx_list(record), 1, zx_get(outcome, 1));
  }
  return zx_get(outcome, 1);
}

static Value dispose(Value unused, Value args) {
  (void)unused;
  Value iterator = zx_get(args, 0), finish = zx_get(iterator, "return");
  if (!missing(finish)) {
    if (!callable(finish)) {
      type_error("iterator method is not callable");
    }
    zxv_call_this(finish, iterator, zx_array());
  }
  return zx_undefined();
}

/* `constructor` and the tag are accessors that never change the prototype itself:
 * writing them on an iterator gives that iterator a property of its own. */
static Value fixed_get(Value slot, Value args) {
  (void)args;
  return zx_get(slot, 1);
}

static Value fixed_set(Value slot, Value args) {
  Value receiver = zx_get(args, 0), key = zx_get(slot, 0), value = zx_get(args, 1);
  if (!object(receiver) || zxv_same(receiver, prototype)) {
    type_error("invalid Iterator prototype setter receiver");
  }
  int written;
  if (missing(zx_call(own_property, receiver, key))) {
    written = zx_truth(zxv_define_property(
        receiver, key,
        zx_props("value", value, "writable", 1, "enumerable", 1, "configurable", 1)));
  } else {
    written = zxv_property_set(receiver, key, value, receiver);
  }
  if (!written) {
    type_error("cannot write the property");
  }
  return zx_undefined();
}

static void fixed_property(Value key, const char *label, Value value) {
  Value slot = zx_list(key, value);
  zxv_define_property(
      prototype, key,
      zx_props(
          "get",
          zxv_bind_receiver(fixed_get, slot, zxv_concat(zx("get "), zx(label)), zx(0)),
          "set",
          zxv_bind_receiver(fixed_set, slot, zxv_concat(zx("set "), zx(label)), zx(1)),
          "enumerable", 0, "configurable", 1));
}

/* ---- Iterator.from, concat, zip and zipKeyed ---- */

static Value construct(Value target, Value unused) {
  (void)unused;
  if (missing(target) || zxv_same(target, constructor)) {
    type_error("Iterator is an abstract constructor");
  }
  Value iterator = zx_object(), parent = zx_get(target, "prototype");
  zxv_set_prototype(iterator, object(parent) ? parent : prototype);
  return iterator;
}

static Value from(Value unused, Value args) {
  (void)unused;
  Value source = zx_get(args, 1);
  if (!object(source) && !zxv_is_string(source)) {
    type_error("expected an iterable or iterator");
  }
  Value record = flattenable(source), iterator = zx_get(record, ITERATOR);
  for (Value at = iterator; object(at);) {
    at = zxv_get_prototype(at);
    if (zxv_same(at, prototype)) {
      return iterator;
    }
  }
  Value wrapper = zx_object();
  zxv_set_prototype(wrapper, wrapper_prototype);
  zxv_call_this(helpers_set, helpers, zx_list(wrapper, record));
  return wrapper;
}

static Value wrapped(Value args) {
  Value wrapper = zx_get(args, 0);
  Value record = object(wrapper) ? zxv_call_this(helpers_get, helpers, zx_list(wrapper))
                                 : zx_undefined();
  if (!zxv_is_array(record)) {
    type_error("invalid iterator receiver");
  }
  return record;
}

static Value wrapper_next(Value unused, Value args) {
  (void)unused;
  Value record = wrapped(args), next = zx_get(record, NEXT);
  if (!callable(next)) {
    type_error("iterator method is not callable");
  }
  return zxv_call_this(next, zx_get(record, ITERATOR), zx_array());
}

static Value wrapper_return(Value unused, Value args) {
  (void)unused;
  Value iterator = zx_get(wrapped(args), ITERATOR), finish = zx_get(iterator, "return");
  if (missing(finish)) {
    return result(zx_undefined(), 1);
  }
  if (!callable(finish)) {
    type_error("iterator method is not callable");
  }
  return zxv_call_this(finish, iterator, zx_array());
}

static Value concat(Value unused, Value args) {
  (void)unused;
  Value pairs = zx_array();
  for (int i = 1; i < zx_length(args); i++) {
    Value item = zx_get(args, i);
    if (!object(item)) {
      type_error("Iterator.concat expects iterable objects");
    }
    Value open = zxv_get(item, iterator_key);
    if (!callable(open)) {
      type_error("Iterator.concat expects an iterator method");
    }
    zxv_append(pairs, zx_list(item, open));
  }
  return new_helper(CONCAT, pairs, zx_undefined(), zx_undefined());
}

/* Opens every input. OPENED starts with the iterator that is being read, so an
 * error closes that one after the inputs. */
static Value open_zip(Value opened, Value keyed_args) {
  int keyed = zx_truth(zx_get(keyed_args, 0));
  Value args = zx_get(keyed_args, 1), input = zx_get(args, 1),
        options = zx_get(args, 2);
  int has_options = !zxv_same(options, zx_undefined());
  if (!object(input) || (has_options && !object(options))) {
    type_error("expected zip inputs and options to be objects");
  }
  Value mode = has_options ? zx_get(options, "mode") : zx_undefined();
  int longest = zx_equal(mode, "longest");
  if (!zxv_same(mode, zx_undefined()) && !longest && !zx_equal(mode, "shortest") &&
      !zx_equal(mode, "strict")) {
    type_error("invalid zip mode");
  }
  Value padding = longest ? zx_get(options, "padding") : zx_undefined();
  int padded = !zxv_same(padding, zx_undefined());
  if (padded && !object(padding)) {
    type_error("zip padding must be an object");
  }
  Value names = keyed ? zxv_property_keys(input) : zx_undefined(),
        keys = keyed ? zx_array() : zx_undefined();
  if (!keyed) {
    zx_set(opened, 0, iterable(input));
  }
  for (int i = 0;; i++) {
    Value item;
    if (keyed) {
      if (i == zx_length(names)) {
        break;
      }
      Value key = zx_get(names, i), own = zx_call(own_property, input, key);
      if (missing(own) || !zx_truth(zx_get(own, "enumerable"))) {
        continue;
      }
      item = zxv_get(input, key);
      if (zxv_same(item, zx_undefined())) {
        continue;
      }
      zxv_append(keys, key);
    } else {
      item = step(zx_get(opened, 0), 1);
      if (zxv_same(item, end)) {
        break;
      }
    }
    if (!object(item)) {
      type_error("zip input must be an object");
    }
    zxv_append(opened, flattenable(item));
  }
  int count = zx_length(opened) - 1;
  Value fill = zx_array();
  if (longest) {
    if (padded && !keyed) {
      zx_set(opened, 0, iterable(padding));
    }
    for (int i = 0; i < count; i++) {
      Value item = !padded ? zx_undefined()
                   : keyed ? zxv_get(padding, zx_get(keys, i))
                           : step(zx_get(opened, 0), 1);
      zxv_append(fill, zxv_same(item, end) ? zx_undefined() : item);
    }
    if (padded && !keyed) {
      close(zx_get(opened, 0), zx_undefined());
    }
  }
  Value helper = new_helper(ZIP, zxv_range(opened, 1, count), keys, mode);
  zx_set(zxv_call_this(helpers_get, helpers, zx_list(helper)), "buffer", fill);
  return helper;
}

static Value zip(Value keyed, Value args) {
  Value opened = zx_list(zx_list(zx_undefined(), zx_undefined()));
  Value outcome = zx_protect(zxv_callback(open_zip), opened, zx_list(keyed, args));
  if (!zx_truth(zx_get(outcome, 0))) {
    close_all(opened, 1, zx_get(outcome, 1));
  }
  return zx_get(outcome, 1);
}

/* ---- Installation ---- */

static void add(Value target, const char *name, int length, Value function) {
  define_method(target, name, length, function);
}

#define BIND(function, state, name, length)                                            \
  zxv_bind_receiver(function, (state), zx(name), zx(length))

static Value inherits(Value parent, const char *tag) {
  Value child = zx_object();
  zxv_set_prototype(child, parent);
  if (tag) {
    zxv_define_property(child, tag_key, zx_props("value", tag, "configurable", 1));
  }
  return child;
}

/* The frontend gives the prototype of all iterators, the engine's function wrapper
 * and own-property lookup, an empty weak map and the well-known symbols. */
static Value installIterator(Value shared, Value wrap, Value own, Value map,
                             Value symbols) {
  if (installed) {
    return constructor;
  }
  installed = 1;
  prototype = shared;
  own_property = own;
  helpers = map;
  helpers_get = zx_get(map, "get");
  helpers_set = zx_get(map, "set");
  end = zx_object();
  iterator_key = zx_get(symbols, 0);
  tag_key = zx_get(symbols, 1);
  primitive_key = zx_get(symbols, 2);
  constructor = zx_call(wrap, zxv_callback(construct), 3, 0, 0);
  zxv_define_property(
      constructor, zx("prototype"),
      zx_props("value", prototype, "writable", 0, "enumerable", 0, "configurable", 0));
  zxv_define_property(constructor, zx("name"),
                      zx_props("value", "Iterator", "configurable", 1));
  add(constructor, "from", 1, BIND(from, zx_undefined(), "from", 1));
  add(constructor, "concat", 0, BIND(concat, zx_undefined(), "concat", 0));
  add(constructor, "zip", 1, BIND(zip, zx(0), "zip", 1));
  add(constructor, "zipKeyed", 1, BIND(zip, zx(1), "zipKeyed", 1));
  for (int id = CHUNKS; id <= JOIN; id++) {
    int length = id != TO_ARRAY && id != JOIN;
    add(prototype, method_names[id], length,
        zxv_bind_receiver(method, zx(id), zx(method_names[id]), zx(length)));
  }
  zxv_define_property(prototype, zx_get(symbols, 3),
                      zx_props("value",
                               BIND(dispose, zx_undefined(), "[Symbol.dispose]", 0),
                               "writable", 1, "configurable", 1));
  fixed_property(zx("constructor"), "constructor", constructor);
  fixed_property(tag_key, "[Symbol.toStringTag]", zx("Iterator"));
  helper_prototype = inherits(prototype, "Iterator Helper");
  add(helper_prototype, "next", 0, BIND(helper_next, zx_undefined(), "next", 0));
  add(helper_prototype, "return", 0, BIND(helper_return, zx_undefined(), "return", 0));
  wrapper_prototype = inherits(prototype, NULL);
  add(wrapper_prototype, "next", 0, BIND(wrapper_next, zx_undefined(), "next", 0));
  add(wrapper_prototype, "return", 0,
      BIND(wrapper_return, zx_undefined(), "return", 0));
  return constructor;
}

static Value getIterator(void) {
  return constructor;
}

static void zx_module_init(void) {
  installed = 0;
  constructor = zx_undefined();
  zxv_export("installIterator", zxv_callback(installIterator));
  zxv_export("getIterator", zxv_callback(getIterator));
}
