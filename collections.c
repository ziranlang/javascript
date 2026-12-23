/* ECMAScript's set operations, getOrInsert, getOrInsertComputed and Map.groupBy.
 * The engine's tables only store, look up, remove and iterate in insertion order. */
#include <math.h>
#include <zx.h>
#include "common.h"
#include "number.h"
#include "iteration.h"

enum { UNION, INTERSECTION, DIFFERENCE, SYMMETRIC, SUBSET, SUPERSET, DISJOINT };

static const char *const set_names[] = {
    "union",      "intersection", "difference",    "symmetricDifference",
    "isSubsetOf", "isSupersetOf", "isDisjointFrom"};

static Value realms;
static Value set_size, set_has, set_add, set_delete, set_values, set_next;
static Value primitive_key;

static double size_of(Value set) {
  return zx_number(zxv_call_this(set_size, set, zx_array()));
}

static int contains(Value set, Value key) {
  return zx_truth(zxv_call_this(set_has, set, zx_list(key)));
}

/* The items of SET. Those added while the record is open appear too. */
static Value items(Value set) {
  return zx_list(zxv_call_this(set_values, set, zx_array()), set_next);
}

static Value copy(Value set) {
  Value result = zxv_new_set(zx_undefined()), record = items(set), item;
  while (!zxv_same(item = step(record, 1), end)) {
    zxv_call_this(set_add, result, zx_list(item));
  }
  return result;
}

/* GetSetRecord: anything with a size, `has` and `keys` can be the other set. */
enum { OTHER, HAS, KEYS, SIZE };

static Value set_record(Value other) {
  if (!object(other)) {
    type_error("expected a set-like object");
  }
  double size = to_number(zx_get(other, "size"), primitive_key);
  if (isnan(size)) {
    type_error("set-like size is not a number");
  }
  size = trunc(size);
  if (size < 0) {
    zxv_throw(zxv_range_error(zx("set-like size is negative")));
  }
  Value has = zx_get(other, "has");
  if (!callable(has)) {
    type_error("set-like has is not callable");
  }
  Value keys = zx_get(other, "keys");
  if (!callable(keys)) {
    type_error("set-like keys is not callable");
  }
  return zx_list(other, has, keys, size);
}

static int other_has(Value other, Value key) {
  return zx_truth(
      zxv_call_this(zx_get(other, HAS), zx_get(other, OTHER), zx_list(key)));
}

static Value other_keys(Value other) {
  return direct(zxv_call_this(zx_get(other, KEYS), zx_get(other, OTHER), zx_array()));
}

/* Tests each item of SET against OTHER, or each key of OTHER against SET. The test
 * fails at the first one whose presence differs from WANTED. */
static Value all_items(Value set, Value other, int wanted) {
  Value record = items(set), item;
  while (!zxv_same(item = step(record, 1), end)) {
    if (other_has(other, item) != wanted) {
      return zx_bool(0);
    }
  }
  return zx_bool(1);
}

static Value all_keys(Value set, Value other, int wanted) {
  Value record = other_keys(other), item;
  while (!zxv_same(item = step(record, 1), end)) {
    if (contains(set, item) != wanted) {
      close(record, zx_undefined());
      return zx_bool(0);
    }
  }
  return zx_bool(1);
}

static Value set_method(Value id, Value args) {
  int kind = (int)zx_number(id);
  Value set = zx_get(args, 0);
  size_of(set);
  Value other = set_record(zx_get(args, 1));
  double size = size_of(set), other_size = zx_number(zx_get(other, SIZE));
  int small = size <= other_size;
  if (kind == SUBSET) {
    return small ? all_items(set, other, 1) : zx_bool(0);
  }
  if (kind == SUPERSET) {
    return size < other_size ? zx_bool(0) : all_keys(set, other, 1);
  }
  if (kind == DISJOINT) {
    return small ? all_items(set, other, 0) : all_keys(set, other, 0);
  }
  int by_item = small && (kind == INTERSECTION || kind == DIFFERENCE);
  Value record = by_item ? items(set) : other_keys(other), item;
  Value result = kind == INTERSECTION ? zxv_new_set(zx_undefined()) : copy(set);
  while (!zxv_same(item = step(record, 1), end)) {
    int both = by_item ? other_has(other, item) : contains(set, item);
    int add =
        kind == UNION || (kind == INTERSECTION ? both : kind == SYMMETRIC && !both);
    if (add) {
      zxv_call_this(set_add, result, zx_list(item));
    } else if (both && kind != INTERSECTION) {
      zxv_call_this(set_delete, result, zx_list(item));
    }
  }
  return result;
}

/* STATE is [has, get, set, probe]. The probe is a weak map of our own that refuses
 * the keys a weak map may not hold, before a callback runs. */
enum { TABLE_HAS, TABLE_GET, TABLE_SET, PROBE };

static Value insert_missing(Value state, Value args, int computed) {
  Value table = zx_get(args, 0), key = zx_get(args, 1), value = zx_get(args, 2);
  Value probe = zx_get(state, PROBE);
  int present = zx_truth(zxv_call_this(zx_get(state, TABLE_HAS), table, zx_list(key)));
  if (computed && !callable(value)) {
    type_error("expected a callable initializer");
  }
  if (present) {
    return zxv_call_this(zx_get(state, TABLE_GET), table, zx_list(key));
  }
  if (!missing(probe)) {
    zxv_call_this(zx_get(state, TABLE_SET), probe, zx_list(key, zx_undefined()));
  } else if (zx_equal(key, 0)) {
    key = zx(0);
  }
  if (computed) {
    value = zxv_call_this(value, zx_undefined(), zx_list(key));
  }
  zxv_call_this(zx_get(state, TABLE_SET), table, zx_list(key, value));
  return value;
}

static Value get_or_insert(Value state, Value args) {
  return insert_missing(state, args, 0);
}

static Value get_or_insert_computed(Value state, Value args) {
  return insert_missing(state, args, 1);
}

static Value fill_groups(Value record, Value state) {
  Value callback = zx_get(state, 0), groups = zx_get(state, 1);
  Value has = zx_get(state, 2), get = zx_get(state, 3), set = zx_get(state, 4), item;
  for (double index = 0; !zxv_same(item = step(record, 1), end); index++) {
    Value key = zxv_call_this(callback, zx_undefined(), zx_list(item, index));
    if (zx_truth(zxv_call_this(has, groups, zx_list(key)))) {
      zxv_append(zxv_call_this(get, groups, zx_list(key)), item);
    } else {
      zxv_call_this(set, groups, zx_list(key, zx_list(item)));
    }
  }
  return groups;
}

static Value group_by(Value state, Value args) {
  Value source = zx_get(args, 1), callback = zx_get(args, 2);
  if (missing(source) || !callable(callback)) {
    type_error("Map.groupBy requires items and a callback");
  }
  Value record = iterable(source), groups = zxv_new_map(zx_undefined());
  Value all = zx_list(callback, groups, zx_get(state, TABLE_HAS),
                      zx_get(state, TABLE_GET), zx_get(state, TABLE_SET));
  Value outcome = zx_protect(zxv_callback(fill_groups), record, all);
  Value result = zx_get(outcome, 1);
  if (!zx_truth(zx_get(outcome, 0))) {
    zx_protect(zxv_callback(close), record, zx_undefined());
    zxv_throw(result);
  }
  return result;
}

/* An engine that has a method already, such as a browser, keeps its own. */
#define ADD(target, name, length, function, state)                                     \
  do {                                                                                 \
    if (!zxv_property_has((target), zx(name))) {                                       \
      define_method((target), (name), (length),                                        \
                    zxv_bind_receiver((function), (state), zx(name), zx(length)));     \
    }                                                                                  \
  } while (0)

static Value add_table(Value prototype, Value probe) {
  Value state = zx_list(zx_get(prototype, "has"), zx_get(prototype, "get"),
                        zx_get(prototype, "set"), probe);
  ADD(prototype, "getOrInsert", 2, get_or_insert, state);
  ADD(prototype, "getOrInsertComputed", 2, get_or_insert_computed, state);
  return state;
}

/* The frontend gives the prototypes of Map, Set and WeakMap, the engine's own-property
 * lookup, an empty weak map and two well-known symbols. */
static Value installCollections(Value prototypes, Value own, Value probe,
                                Value iteratorKey, Value primitiveKey) {
  Value map = zx_get(prototypes, 0), set = zx_get(prototypes, 1);
  int realm = new_realm(&realms, map);
  if (!realm) {
    return zx_undefined();
  }
  if (realm == 1) {
    iteration_install(iteratorKey);
    primitive_key = primitiveKey;
  }
  Value state = add_table(map, zx_undefined()),
        constructor = zx_get(map, "constructor");
  add_table(zx_get(prototypes, 2), probe);
  ADD(constructor, "groupBy", 2, group_by, state);
  if (realm == 1) {
    set_size = zx_get(zx_call(own, set, "size"), "get");
    set_has = zx_get(set, "has");
    set_add = zx_get(set, "add");
    set_delete = zx_get(set, "delete");
    set_values = zx_get(set, "values");
    set_next = zx_get(
        zxv_call_this(set_values, zxv_new_set(zx_undefined()), zx_array()), "next");
  }
  for (int id = UNION; id <= DISJOINT; id++) {
    ADD(set, set_names[id], 1, set_method, zx(id));
  }
  return zx_undefined();
}

static void zx_module_init(void) {
  realms = zx_undefined();
  zxv_export("installCollections", zxv_callback(installCollections));
}
