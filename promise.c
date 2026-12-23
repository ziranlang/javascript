/* ECMAScript promises over the engine's awaitables. An awaitable settles once
 * with exactly the value it is given; everything about "then", subclasses and
 * the combinators is here. */
#include <zx.h>
#include "common.h"

/* A capability is [promise, resolve, reject]. The two functions are undefined
 * for a promise of this module, which settles directly. */
enum { PROMISE, RESOLVE, REJECT };

/* An anonymous function that calls function(state, [receiver, ...arguments]). */
#define FUNCTION(function, state, length)                                              \
  zxv_bind_receiver(function, (state), zx(""), zx(length))

enum { MODE_ALL, MODE_SETTLED, MODE_ANY, MODE_RACE };

/* A group is what the element functions of one combinator call share. The
 * count starts at one, so a "then" that answers at once cannot finish the
 * group before its input ends. */
enum { GROUP_CAPABILITY, GROUP_MODE, GROUP_VALUES, GROUP_COUNT, GROUP_ITERATOR };

static int installed;
static Value promise, prototype, own_property, aggregate_error, species_key,
    iterator_key;

static int awaitable(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "Promise");
}

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static Value call_this(Value function, Value receiver, Value arguments) {
  return zxv_call_this(function, receiver, arguments);
}

static Value call_method(Value receiver, const char *name, Value arguments) {
  Value method = zx_get(receiver, name);
  if (!callable(method)) {
    type_error("a promise method is not callable");
  }
  return zxv_call_this(method, receiver, arguments);
}

static Value read_then(Value value) {
  return zx_get(value, "then");
}

static Value call_then(Value target, Value thenable, Value then);

/* The resolve function's steps. An object's "then" is read once, here, and
 * called in a turn of its own. */
static Value resolve(Value target, Value value) {
  if (object(value)) {
    if (zxv_same(target, value)) {
      Value error = zxv_type_error(zx("a promise cannot settle to itself"));
      zxv_awaitable_settle(target, error, 1);
      return zx_undefined();
    }
    Value read = zx_protect(zxv_callback(read_then), value);
    Value then = zx_get(read, 1);
    if (!zx_truth(zx_get(read, 0))) {
      zxv_awaitable_settle(target, then, 1);
      return zx_undefined();
    }
    if (callable(then)) {
      zxv_job_enqueue(zxv_callback(call_then), zx_list(target, value, then));
      return zx_undefined();
    }
  }
  zxv_awaitable_settle(target, value, 0);
  return zx_undefined();
}

/* The two resolving functions share [target, called]: only the first counts. */
static int first_call(Value state) {
  if (zx_truth(zx_get(state, 1))) {
    return 0;
  }
  zx_set(state, 1, 1);
  return 1;
}

static Value resolve_once(Value state, Value args) {
  if (first_call(state)) {
    resolve(zx_get(state, 0), zx_get(args, 1));
  }
  return zx_undefined();
}

static Value reject_once(Value state, Value args) {
  if (first_call(state)) {
    zxv_awaitable_settle(zx_get(state, 0), zx_get(args, 1), 1);
  }
  return zx_undefined();
}

static Value resolving_functions(Value target) {
  Value state = zx_list(target, 0);
  return zx_list(FUNCTION(resolve_once, state, 1), FUNCTION(reject_once, state, 1));
}

static Value call_then(Value target, Value thenable, Value then) {
  Value pair = resolving_functions(target);
  Value outcome = zx_protect(zxv_callback(call_this), then, thenable, pair);
  if (!zx_truth(zx_get(outcome, 0))) {
    zx_call(zx_get(pair, 1), zx_get(outcome, 1));
  }
  return zx_undefined();
}

/* `new Promise(executor)`; TARGET is undefined for a plain call. */
static Value construct(Value target, Value executor) {
  if (zxv_same(target, zx_undefined())) {
    type_error("Promise requires new");
  }
  if (!callable(executor)) {
    type_error("Promise needs an executor");
  }
  Value result = zxv_awaitable_new();
  if (!zxv_same(target, promise)) {
    Value parent = zx_get(target, "prototype");
    if (object(parent)) {
      zxv_set_prototype(result, parent);
    }
  }
  Value pair = resolving_functions(result);
  Value outcome = zx_protect(executor, zx_get(pair, 0), zx_get(pair, 1));
  if (!zx_truth(zx_get(outcome, 0))) {
    zx_call(zx_get(pair, 1), zx_get(outcome, 1));
  }
  return result;
}

static Value capture(Value capability, Value args) {
  if (!zxv_same(zx_get(capability, RESOLVE), zx_undefined()) ||
      !zxv_same(zx_get(capability, REJECT), zx_undefined())) {
    type_error("promise executor called twice");
  }
  zx_set(capability, RESOLVE, zx_get(args, 1));
  zx_set(capability, REJECT, zx_get(args, 2));
  return zx_undefined();
}

/* NewPromiseCapability */
static Value new_capability(Value constructor) {
  if (zxv_same(constructor, promise)) {
    return zx_list(zxv_awaitable_new(), zx_undefined(), zx_undefined());
  }
  if (!zxv_is_constructor(constructor)) {
    type_error("a promise requires a constructor");
  }
  Value capability = zx_list(zx_undefined(), zx_undefined(), zx_undefined());
  Value executor = FUNCTION(capture, capability, 2);
  Value result = zxv_construct(constructor, zx_list(executor), constructor);
  if (!callable(zx_get(capability, RESOLVE)) || !callable(zx_get(capability, REJECT))) {
    type_error("promise constructor did not provide resolvers");
  }
  zx_set(capability, PROMISE, result);
  return capability;
}

static void settle(Value capability, Value value, int failed) {
  Value function = zx_get(capability, failed ? REJECT : RESOLVE);
  if (callable(function)) {
    zx_call(function, value);
  } else if (failed) {
    zxv_awaitable_settle(zx_get(capability, PROMISE), value, 1);
  } else {
    resolve(zx_get(capability, PROMISE), value);
  }
}

/* A reaction is [fulfilled, rejected, capability]. */
static void react(Value reaction, Value value, int failed) {
  Value handler = zx_get(reaction, failed);
  if (callable(handler)) {
    Value outcome = zx_protect(handler, value);
    value = zx_get(outcome, 1);
    failed = !zx_truth(zx_get(outcome, 0));
  }
  settle(zx_get(reaction, 2), value, failed);
}

static Value react_fulfilled(Value reaction, Value value) {
  react(reaction, value, 0);
  return zx_undefined();
}

static Value react_rejected(Value reaction, Value error) {
  react(reaction, error, 1);
  return zx_undefined();
}

static Value species_constructor(Value receiver) {
  Value constructor = zx_get(receiver, "constructor");
  if (zxv_same(constructor, zx_undefined())) {
    return promise;
  }
  if (!object(constructor)) {
    type_error("invalid promise constructor");
  }
  Value species = zxv_get(constructor, species_key);
  if (missing(species)) {
    return promise;
  }
  if (!zxv_is_constructor(species)) {
    type_error("invalid promise species");
  }
  return species;
}

static Value then_method(Value unused, Value args) {
  (void)unused;
  Value receiver = zx_get(args, 0);
  if (!awaitable(receiver)) {
    type_error("Promise.then requires a promise");
  }
  Value capability = new_capability(species_constructor(receiver));
  Value reaction = zx_list(zx_get(args, 1), zx_get(args, 2), capability);
  zxv_awaitable_react(receiver, zxv_callback(react_fulfilled),
                      zxv_callback(react_rejected), reaction);
  return zx_get(capability, PROMISE);
}

static Value catch_method(Value unused, Value args) {
  (void)unused;
  return call_method(zx_get(args, 0), "then", zx_list(zx_undefined(), zx_get(args, 1)));
}

/* PromiseResolve */
static Value resolve_as(Value constructor, Value value) {
  if (awaitable(value) && zxv_same(zx_get(value, "constructor"), constructor)) {
    return value;
  }
  Value capability = new_capability(constructor);
  settle(capability, value, 0);
  return zx_get(capability, PROMISE);
}

static Value pass_value(Value value, Value args) {
  (void)args;
  return value;
}

static Value pass_error(Value error, Value args) {
  (void)args;
  zxv_throw(error);
  return zx_undefined();
}

/* STATE is [callback, constructor, failed]. */
static Value clean_up(Value state, Value args) {
  Value result = zx_call(zx_get(state, 0));
  Value waits = resolve_as(zx_get(state, 1), result), saved = zx_get(args, 1);
  Value after = zx_truth(zx_get(state, 2)) ? FUNCTION(pass_error, saved, 0)
                                           : FUNCTION(pass_value, saved, 0);
  return call_method(waits, "then", zx_list(after));
}

static Value finally_method(Value unused, Value args) {
  (void)unused;
  Value receiver = zx_get(args, 0), callback = zx_get(args, 1);
  if (!object(receiver)) {
    type_error("Promise.finally requires an object");
  }
  Value constructor = species_constructor(receiver);
  if (!callable(callback)) {
    return call_method(receiver, "then", zx_list(callback, callback));
  }
  Value done = zx_list(callback, constructor, 0);
  Value failed = zx_list(callback, constructor, 1);
  return call_method(
      receiver, "then",
      zx_list(FUNCTION(clean_up, done, 1), FUNCTION(clean_up, failed, 1)));
}

static Value static_receiver(Value args) {
  Value constructor = zx_get(args, 0);
  if (!object(constructor)) {
    type_error("a promise method requires its constructor");
  }
  return constructor;
}

static Value resolve_method(Value unused, Value args) {
  (void)unused;
  return resolve_as(static_receiver(args), zx_get(args, 1));
}

static Value reject_method(Value unused, Value args) {
  (void)unused;
  Value capability = new_capability(static_receiver(args));
  settle(capability, zx_get(args, 1), 1);
  return zx_get(capability, PROMISE);
}

static Value try_method(Value unused, Value args) {
  (void)unused;
  Value constructor = static_receiver(args);
  Value outcome = zx_protect(zxv_callback(call_this), zx_get(args, 1), zx_undefined(),
                             zxv_range(args, 2, zx_length(args)));
  Value value = zx_get(outcome, 1);
  if (zx_truth(zx_get(outcome, 0))) {
    return resolve_as(constructor, value);
  }
  Value capability = new_capability(constructor);
  settle(capability, value, 1);
  return zx_get(capability, PROMISE);
}

static Value resolvers_method(Value unused, Value args) {
  (void)unused;
  Value capability = new_capability(static_receiver(args));
  Value result = zx_get(capability, PROMISE);
  if (!callable(zx_get(capability, RESOLVE))) {
    Value pair = resolving_functions(result);
    return zx_props("promise", result, "resolve", zx_get(pair, 0), "reject",
                    zx_get(pair, 1));
  }
  return zx_props("promise", result, "resolve", zx_get(capability, RESOLVE), "reject",
                  zx_get(capability, REJECT));
}

static void group_finish(Value group) {
  double count = zx_number(zx_get(group, GROUP_COUNT)) - 1;
  int mode = (int)zx_number(zx_get(group, GROUP_MODE));
  zx_set(group, GROUP_COUNT, count);
  if (count > 0 || mode == MODE_RACE) {
    return;
  }
  Value capability = zx_get(group, GROUP_CAPABILITY);
  Value values = zx_get(group, GROUP_VALUES);
  if (mode == MODE_ANY) {
    settle(capability, zx_call(aggregate_error, values, "All promises were rejected"),
           1);
  } else {
    settle(capability, values, 0);
  }
}

static void put(Value target, Value key, Value value) {
  if (zxv_is_array(target)) {
    zxv_set(target, key, value);
  } else {
    zxv_define_property(
        target, key,
        zx_props("value", value, "writable", 1, "enumerable", 1, "configurable", 1));
  }
}

/* The function of one element. STATE is [group, key, called]; both functions
 * of an element share it. */
static void element(Value state, Value value) {
  if (zx_truth(zx_get(state, 2))) {
    return;
  }
  zx_set(state, 2, 1);
  Value group = zx_get(state, 0);
  put(zx_get(group, GROUP_VALUES), zx_get(state, 1), value);
  group_finish(group);
}

static Value element_value(Value state, Value args) {
  element(state, zx_get(args, 1));
  return zx_undefined();
}

static Value element_fulfilled(Value state, Value args) {
  element(state, zx_props("status", "fulfilled", "value", zx_get(args, 1)));
  return zx_undefined();
}

static Value element_rejected(Value state, Value args) {
  element(state, zx_props("status", "rejected", "reason", zx_get(args, 1)));
  return zx_undefined();
}

/* Reads the next item into the group's iterator record [iterator, next, item],
 * whose iterator is null while a call to it decides whether it stays open. */
static int next_item(Value record) {
  Value iterator = zx_get(record, 0);
  zx_set(record, 0, zx_null());
  Value step = zxv_call_this(zx_get(record, 1), iterator, zx_array());
  if (!object(step)) {
    type_error("iterator next must return an object");
  }
  if (zx_truth(zx_get(step, "done"))) {
    return 0;
  }
  zx_set(record, 2, zx_get(step, "value"));
  zx_set(record, 0, iterator);
  return 1;
}

static Value open_iterator(Value input) {
  if (missing(input)) {
    type_error("expected an iterable");
  }
  Value method = zxv_get(input, iterator_key);
  if (!callable(method)) {
    type_error("expected an iterable");
  }
  Value iterator = zxv_call_this(method, input, zx_array());
  if (!object(iterator)) {
    type_error("expected an iterator object");
  }
  return zx_list(iterator, zx_get(iterator, "next"), zx_undefined());
}

/* Hands one item to the constructor's resolve and waits for the result. */
static void add_item(Value group, Value constructor, Value resolver, Value key,
                     Value item) {
  int mode = (int)zx_number(zx_get(group, GROUP_MODE));
  Value waits = zxv_call_this(resolver, constructor, zx_list(item));
  Value pair = zx_get(group, GROUP_CAPABILITY), done, failed;
  if (callable(zx_get(pair, RESOLVE))) {
    done = zx_get(pair, RESOLVE);
    failed = zx_get(pair, REJECT);
  } else {
    /* One pair serves the whole group; make it when it is first needed. */
    pair = resolving_functions(zx_get(pair, PROMISE));
    done = zx_get(pair, 0);
    failed = zx_get(pair, 1);
    zx_set(zx_get(group, GROUP_CAPABILITY), RESOLVE, done);
    zx_set(zx_get(group, GROUP_CAPABILITY), REJECT, failed);
  }
  if (mode != MODE_RACE) {
    Value state = zx_list(group, key, 0);
    if (mode == MODE_ALL) {
      done = FUNCTION(element_value, state, 1);
    } else if (mode == MODE_ANY) {
      failed = FUNCTION(element_value, state, 1);
    } else {
      done = FUNCTION(element_fulfilled, state, 1);
      failed = FUNCTION(element_rejected, state, 1);
    }
    zx_set(group, GROUP_COUNT, zx_number(zx_get(group, GROUP_COUNT)) + 1);
  }
  if (missing(waits)) {
    type_error("promise resolve returned no object");
  }
  call_method(waits, "then", zx_list(done, failed));
}

static Value fill_group(Value group, Value constructor, Value input, Value keyed) {
  Value values = zx_get(group, GROUP_VALUES);
  Value resolver = zx_get(constructor, "resolve");
  if (!callable(resolver)) {
    type_error("promise resolve is not callable");
  }
  if (zx_truth(keyed)) {
    if (!object(input)) {
      type_error("keyed promise combinator requires an object");
    }
    Value keys = zxv_property_keys(input);
    for (int i = 0; i < zx_length(keys); i++) {
      Value key = zx_get(keys, i), own = zxv_call2(own_property, input, key);
      if (!missing(own) && zx_truth(zx_get(own, "enumerable"))) {
        put(values, key, zx_undefined());
        add_item(group, constructor, resolver, key, zxv_get(input, key));
      }
    }
  } else {
    Value record = open_iterator(input);
    zx_set(group, GROUP_ITERATOR, record);
    for (int i = 0; next_item(record); i++) {
      zxv_append(values, zx_undefined());
      add_item(group, constructor, resolver, zx(i), zx_get(record, 2));
    }
  }
  group_finish(group);
  return zx_undefined();
}

static Value combine(int mode, Value args, int keyed) {
  Value constructor = static_receiver(args);
  Value capability = new_capability(constructor);
  Value result = zx_get(capability, PROMISE);
  Value values = keyed ? zx_object() : zx_array();
  if (keyed) {
    zxv_set_prototype(values, zx_null());
  }
  Value group = zx_list(capability, mode, values, 1, zx_undefined());
  Value outcome = zx_protect(zxv_callback(fill_group), group, constructor,
                             zx_get(args, 1), zx_bool(keyed));
  if (!zx_truth(zx_get(outcome, 0))) {
    Value record = zx_get(group, GROUP_ITERATOR);
    if (zxv_is_array(record) && !missing(zx_get(record, 0))) {
      zx_protect(zxv_callback(close_iterator), zx_get(record, 0), zx_undefined());
    }
    settle(capability, zx_get(outcome, 1), 1);
  }
  return result;
}

static Value group_method(Value mode, Value args) {
  return combine((int)zx_number(mode), args, 0);
}

static Value keyed_method(Value mode, Value args) {
  return combine((int)zx_number(mode), args, 1);
}

static Value species(Value unused, Value args) {
  (void)unused;
  return zx_get(args, 0);
}

/* `await` turns a value into a promise first; anything but an object can wait
 * as it is. */
static Value adopt(Value value) {
  return object(value) ? resolve_as(promise, value) : value;
}

static Value adopt_fulfilled(Value target, Value value) {
  resolve(target, value);
  return zx_undefined();
}

static Value adopt_rejected(Value target, Value error) {
  zxv_awaitable_settle(target, error, 1);
  return zx_undefined();
}

/* A promise for what the engine delivers later, such as an imported module,
 * which can export a function called "then". */
static Value promised(Value source) {
  Value result = zxv_awaitable_new();
  zxv_awaitable_react(source, zxv_callback(adopt_fulfilled),
                      zxv_callback(adopt_rejected), result);
  return result;
}

static Value create(Value executor) {
  return construct(promise, executor);
}

static Value getPromise(void) {
  return promise;
}

static void add(Value target, const char *name, Value function) {
  zxv_define_property(target, zx(name),
                      zx_props("value", function, "writable", 1, "configurable", 1));
}

#define METHOD(target, name, length, function, context)                                \
  add((target), (name), zxv_bind_receiver(function, (context), zx(name), zx(length)))

/* The frontend supplies the engine's function wrapper and property reader, the
 * AggregateError constructor and three well-known symbols. Every module that looks at
 * promises gives the returned prototype to the engine as its own. */
static Value installPromise(Value wrap, Value ownProperty, Value aggregateError,
                            Value species_symbol, Value iterator_symbol,
                            Value tag_symbol) {
  if (installed) {
    return prototype;
  }
  own_property = ownProperty;
  aggregate_error = aggregateError;
  species_key = species_symbol;
  iterator_key = iterator_symbol;
  Value none = zx_undefined();
  promise = zx_call(wrap, zxv_callback(construct), 3, 0, 1);
  prototype = zx_get(promise, "prototype");
  zxv_define_property(promise, zx("prototype"),
                      zx_props("value", prototype, "writable", 0));
  zxv_define_property(promise, zx("name"),
                      zx_props("value", "Promise", "configurable", 1));
  zxv_define_property(
      promise, species_key,
      zx_props("get",
               zxv_bind_receiver(species, none, zx("get [Symbol.species]"), zx(0)),
               "configurable", 1));
  METHOD(promise, "allKeyed", 1, keyed_method, zx(MODE_ALL));
  METHOD(promise, "allSettledKeyed", 1, keyed_method, zx(MODE_SETTLED));
  METHOD(promise, "all", 1, group_method, zx(MODE_ALL));
  METHOD(promise, "allSettled", 1, group_method, zx(MODE_SETTLED));
  METHOD(promise, "any", 1, group_method, zx(MODE_ANY));
  METHOD(promise, "race", 1, group_method, zx(MODE_RACE));
  METHOD(promise, "resolve", 1, resolve_method, none);
  METHOD(promise, "reject", 1, reject_method, none);
  METHOD(promise, "try", 1, try_method, none);
  METHOD(promise, "withResolvers", 0, resolvers_method, none);
  METHOD(prototype, "then", 2, then_method, none);
  METHOD(prototype, "catch", 1, catch_method, none);
  METHOD(prototype, "finally", 1, finally_method, none);
  zxv_define_property(prototype, tag_symbol,
                      zx_props("value", "Promise", "configurable", 1));
  zxv_awaitable_parent(prototype);
  installed = 1;
  return prototype;
}

/* The parent of awaitables for the code that sets none itself. */
static Value promiseParent(Value kind) {
  (void)kind;
  Value symbols = zxv_builtin(131);
  return installPromise(zxv_builtin(185), zxv_builtin(145), zxv_builtin(125),
                        zxv_call1(symbols, zx("species")),
                        zxv_call1(symbols, zx("iterator")),
                        zxv_call1(symbols, zx("toStringTag")));
}

static void zx_module_init(void) {
  zxv_export("installPromise", zxv_callback(installPromise));
  zxv_export("getPromise", zxv_callback(getPromise));
  zxv_export("promiseParent", zxv_callback(promiseParent));
  zxv_export("resolve", zxv_callback(resolve));
  zxv_export("adopt", zxv_callback(adopt));
  zxv_export("promised", zxv_callback(promised));
  zxv_export("create", zxv_callback(create));
}
