/* structuredClone: a deep copy of data that keeps cycles, shared references and
 * array holes. The engine supplies its object operations and the methods of its
 * buffers and tables; which values are data is decided here. */
#include <zx.h>
#include "common.h"
#include "number.h"
#include "iteration.h"

enum {
  BOXED_STRING = 2,
  BOXED_NUMBER = 32,
  BOXED_BIGINT = 114,
  BOXED_SYMBOL = 128,
  BOXED_BOOLEAN = 177
};

/* An error keeps its class when it is one of these; any other becomes an Error. */
static const char *const error_names[] = {"Error",          "EvalError",   "RangeError",
                                          "ReferenceError", "SyntaxError", "TypeError",
                                          "URIError"};

enum { ERRORS = sizeof error_names / sizeof *error_names };

static const char *const view_names[] = {
    "Int8Array",    "Uint8Array",   "Uint8ClampedArray", "Int16Array",
    "Uint16Array",  "Int32Array",   "Uint32Array",       "Float16Array",
    "Float32Array", "Float64Array", "BigInt64Array",     "BigUint64Array"};

enum { VIEWS = sizeof view_names / sizeof *view_names };

static int installed;
static Value descriptor_of, prototype_of, is_error, state_name, box, host_clone;
static Value error_constructors[ERRORS], view_prototypes[VIEWS],
    view_constructors[VIEWS];
static Value primitive_key, clone_error_prototype, object_prototype, iterator_prototype;
/* The class names of hidden states, and what copies an object with one. */
static Value state_names, state_copiers;

/* Methods taken from their prototypes before a program can replace them. */
static Value map_get, map_set, map_each, set_add, set_each;
static Value buffer_constructor, buffer_slice, buffer_detached, buffer_transfer,
    buffer_resizable, buffer_limit;
static Value view_buffer, view_offset, view_length, bytes_set;
static Value data_constructor, data_buffer, data_offset, data_length;
static Value pattern_constructor, pattern_source, pattern_flags;

/* A copy in progress: a table and a list that few copies need, then the first source
 * objects, each before its copy. The table holds the copies from FULL on; no program
 * code sees a copy early, so the list never finds one as a source. LATER lists the
 * objects nested deeper than NESTED. Those are filled afterwards, one by one, so the
 * depth of the data is not limited by the call stack. */
enum { TABLE, LATER, COPIES };

enum { FULL = COPIES + 32, NESTED = 40 };

static Value copy_value(Value value, Value job, int depth);

static int symbol(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "Symbol");
}

static Value read(Value getter, Value receiver) {
  return zxv_call_this(getter, receiver, zx_array());
}

/* Older browsers cannot tell. */
static int detached(Value buffer) {
  return !missing(buffer_detached) && zx_truth(read(buffer_detached, buffer));
}

static void refuse(Value what) {
  Value error = zxv_error(zx_join(what, " could not be cloned."));
  zxv_set_prototype(error, clone_error_prototype);
  zxv_throw(error);
}

static void refuse_value(Value value) {
  if (symbol(value)) {
    refuse(zx_join("Symbol(", zxv_key_description(value), ")"));
  }
  if (callable(value)) {
    Value name = zxv_property_get(value, zx("name"), value);
    refuse(zxv_is_string(name) && zx_length(name) ? zx_join("function ", name)
                                                  : zx("A function"));
  }
  Value name = zxv_userdata_class(value);
  if (!zxv_is_string(name)) {
    name = zxv_call1(state_name, value);
  }
  refuse(zx_join("[object ", zxv_is_string(name) ? name : zx("Object"), "]"));
}

static Value recall(Value job, Value value) {
  double at = zxv_index(job, value, COPIES);
  if (at >= 0) {
    return zx_get(job, at + 1);
  }
  Value table = zx_get(job, TABLE);
  return zxv_same(table, zx_undefined())
             ? table
             : zxv_call_this(map_get, table, zx_list(value));
}

static void remember(Value job, Value value, Value copy) {
  if (zx_length(job) < FULL) {
    zxv_append(job, value);
    zxv_append(job, copy);
    return;
  }
  Value table = zx_get(job, TABLE);
  if (zxv_same(table, zx_undefined())) {
    table = zxv_new_map(zx_undefined());
    zx_set(job, TABLE, table);
  }
  zxv_call_this(map_set, table, zx_list(value, copy));
}

/* Numbers, texts and booleans are their own copies. */
typedef char
    plain_kinds[ZXV_NUMBER == 1 && ZXV_BOOLEAN == 2 && ZXV_STRING == 3 ? 1 : -1];
#define plain(value) ((unsigned)(int)zxv_value_type(value) - ZXV_NUMBER < 3)

#define COPY(value, job, depth) (plain(value) ? (value) : copy_value(value, job, depth))

/* CreateDataProperty: a name that Object.prototype also has, such as __proto__,
 * becomes an own property too. */
static void create(Value copy, Value key, Value value) {
  if (zxv_property_has(copy, key)) {
    zxv_define_property(
        copy, key,
        zx_props("value", value, "writable", 1, "enumerable", 1, "configurable", 1));
  } else {
    zxv_set(copy, key, value);
  }
}

/* A record's own visible properties in their order. A getter runs once and may
 * remove a later property. */
static void fill_record(Value value, Value copy, Value job, int depth) {
  Value keys = zxv_own_keys(value);
  int count = (int)zx_length(keys);
  for (int i = 0; i < count; i++) {
    Value key = zx_get(keys, i), field = zx_get(value, key);
    if (!plain(field)) {
      if (zxv_same(field, zx_undefined()) &&
          !object(zxv_call2(descriptor_of, value, key))) {
        continue;
      }
      field = copy_value(field, job, depth);
    }
    if (zxv_property_has(copy, key)) {
      create(copy, key, field);
    } else {
      zxv_set(copy, key, field);
    }
  }
}

/* The own properties of an array that KEYS names, without "length". */
static void copy_fields(Value value, Value copy, Value keys, Value job, int depth) {
  double count = zx_length(keys);
  for (double i = 0; i < count; i++) {
    Value key = zx_get(keys, i);
    if (!zxv_is_string(key)) {
      continue;
    }
    Value own = zxv_call2(descriptor_of, value, key);
    if (object(own) && zx_truth(zx_get(own, "enumerable"))) {
      create(copy, key, copy_value(zxv_property_get(value, key, value), job, depth));
    }
  }
}

static void fill_array(Value value, Value copy, Value job, int depth) {
  Value keys = zxv_property_keys(value);
  double length = zx_length(value);
  /* The keys of an array without holes are its indexes, "length" and the rest. */
  double dense = zx_length(keys) > length;
  for (double i = 0; dense && i < length && i < zx_length(value); i++) {
    Value item = zxv_get(value, zx(i));
    if (plain(item)) {
      zxv_append(copy, item);
      continue;
    }
    if (zxv_same(item, zx_undefined()) &&
        !object(zxv_call2(descriptor_of, value, zx_text(i)))) {
      dense = 0;
      break;
    }
    zxv_append(copy, copy_value(item, job, depth));
  }
  if (zx_length(copy) != length) {
    zxv_property_set(copy, zx("length"), zx(length), copy);
  }
  if (!dense || zx_length(keys) != length + 1) {
    double from = dense ? length : 0;
    Value rest = from ? zxv_range(keys, from, zx_length(keys) - from) : keys;
    copy_fields(value, copy, rest, job, depth);
  }
}

static Value collect_entry(Value list, Value args) {
  zxv_append(list, zx_list(zx_get(args, 1), zx_get(args, 0)));
  return zx_undefined();
}

/* A program's getter may change the table while its entries are copied, so they
 * are listed first. */
static void fill_table(Value value, Value copy, int map, Value job, int depth) {
  Value entries = zx_array();
  zxv_call_this(map ? map_each : set_each, value,
                zx_list(zxv_bind(collect_entry, entries)));
  double count = zx_length(entries);
  for (double i = 0; i < count; i++) {
    Value entry = zx_get(entries, i), key = zx_get(entry, 0);
    key = COPY(key, job, depth);
    if (map) {
      Value item = zx_get(entry, 1);
      zxv_call_this(map_set, copy, zx_list(key, COPY(item, job, depth)));
    } else {
      zxv_call_this(set_add, copy, zx_list(key));
    }
  }
}

static Value new_error(Value value) {
  Value name = zxv_property_get(value, zx("name"), value);
  int kind = 0;
  if (!zxv_same(name, zx_undefined())) {
    name = to_text(to_primitive(name, primitive_key, HINT_STRING));
    for (int i = 1; i < ERRORS; i++) {
      kind = zx_equal(name, error_names[i]) ? i : kind;
    }
  }
  Value make = error_constructors[kind];
  return zxv_construct(make, zx_array(), make);
}

static void fill_error(Value value, Value copy, Value job, int depth) {
  static const char *const fields[] = {"message", "cause"};
  for (int i = 0; i < 2; i++) {
    Value key = zx(fields[i]), own = zxv_call2(descriptor_of, value, key);
    if (!object(own)) {
      continue;
    }
    Value field = zxv_property_get(value, key, value);
    field = i ? copy_value(field, job, depth)
              : to_text(to_primitive(field, primitive_key, HINT_STRING));
    zxv_define_property(copy, key,
                        zx_props("value", field, "writable", 1, "configurable", 1));
  }
}

static Value copy_buffer(Value value) {
  if (detached(value)) {
    refuse(zx("A detached ArrayBuffer"));
  }
  if (!zx_truth(read(buffer_resizable, value))) {
    return zxv_call_this(buffer_slice, value, zx_list(0));
  }
  Value source = zxv_new_bytes(value), length = zx(zx_length(source));
  Value copy = zxv_construct(
      buffer_constructor,
      zx_list(length, zx_props("maxByteLength", read(buffer_limit, value))),
      buffer_constructor);
  zxv_call_this(bytes_set, zxv_new_bytes(copy), zx_list(source));
  return copy;
}

/* Views of one buffer stay views of one copy, at the same place. */
static Value copy_view(Value value, Value job, int data) {
  Value make = zx_undefined();
  if (data) {
    make = data_constructor;
  } else {
    Value parent = zxv_get_prototype(value);
    while (missing(make) && object(parent)) {
      for (int i = 0; i < VIEWS; i++) {
        if (zxv_same(parent, view_prototypes[i])) {
          make = view_constructors[i];
        }
      }
      parent = zxv_get_prototype(parent);
    }
  }
  Value buffer = read(data ? data_buffer : view_buffer, value);
  if (missing(make)) {
    refuse_value(value);
  }
  Value copied = copy_value(buffer, job, 0);
  Value place = zx_list(copied, read(data ? data_offset : view_offset, value),
                        read(data ? data_length : view_length, value));
  return zxv_construct(make, place, make);
}

static Value copy_host(Value value) {
  if (missing(host_clone)) {
    refuse_value(value);
  }
  return zxv_call1(host_clone, value);
}

static int inherits(Value value, Value parent) {
  while (object(value = zxv_get_prototype(value))) {
    if (zxv_same(value, parent)) {
      return 1;
    }
  }
  return 0;
}

/* Arrays, tables, errors and records hold other values. */
enum { WHOLE, RECORD, ARRAY, MAP, SET, ERROR };

static void fill(Value value, Value copy, int kind, Value job, int depth) {
  if (kind == RECORD) {
    fill_record(value, copy, job, depth);
  } else if (kind == ARRAY) {
    fill_array(value, copy, job, depth);
  } else if (kind == ERROR) {
    fill_error(value, copy, job, depth);
  } else {
    fill_table(value, copy, kind == MAP, job, depth);
  }
}

/* The copy of a value that holds no other value, or with another *KIND the new
 * container that `fill` completes. */
static Value copy_whole(Value value, Value job, int *kind) {
  int type = (int)zxv_value_type(value);
  if (type == ZXV_ARRAY) {
    *kind = ARRAY;
    return zx_array();
  }
  if (type == ZXV_USERDATA) {
    Value name = zxv_userdata_class(value);
    if (zx_equal(name, "Map")) {
      *kind = MAP;
      return zxv_new_map(zx_undefined());
    }
    if (zx_equal(name, "Set")) {
      *kind = SET;
      return zxv_new_set(zx_undefined());
    }
    if (zx_equal(name, "ArrayBuffer")) {
      return copy_buffer(value);
    }
    /* Shared memory stays shared between the copies. */
    if (zx_equal(name, "SharedArrayBuffer")) {
      return value;
    }
    int data = zx_equal(name, "DataView");
    if (data || zx_equal(name, "TypedArray")) {
      return copy_view(value, job, data);
    }
    /* The engine's own patterns; those of regexp.c have a hidden state. */
    if (zx_equal(name, "RegExp")) {
      Value parts = zx_list(read(pattern_source, value), read(pattern_flags, value));
      return zxv_construct(pattern_constructor, parts, pattern_constructor);
    }
    return copy_host(value);
  }
  if (type != ZXV_OBJECT) {
    refuse_value(value);
  }
  Value name = zxv_call1(state_name, value);
  if (zxv_is_string(name)) {
    double at = zxv_index(state_names, name, 0);
    Value copy = at < 0 ? zx_undefined() : zxv_call1(zx_get(state_copiers, at), value);
    if (missing(copy)) {
      refuse_value(value);
    }
    return copy;
  }
  if (zx_truth(zxv_call1(is_error, value))) {
    *kind = ERROR;
    return new_error(value);
  }
  if (zxv_boxed_is(value, BOXED_STRING) || zxv_boxed_is(value, BOXED_NUMBER) ||
      zxv_boxed_is(value, BOXED_BOOLEAN) || zxv_boxed_is(value, BOXED_BIGINT)) {
    return zxv_call1(box, zxv_boxed_value(value));
  }
  if (zxv_boxed_is(value, BOXED_SYMBOL)) {
    refuse_value(zxv_boxed_value(value));
  }
  if (!zxv_same(zxv_get_prototype(value), object_prototype)) {
    if (inherits(value, iterator_prototype)) {
      refuse(zx("An iterator"));
    }
    /* A browser's own objects do not inherit from the program's. */
    if (!missing(host_clone) && !inherits(value, object_prototype)) {
      return copy_host(value);
    }
  }
  *kind = RECORD;
  return zx_object();
}

static Value copy_value(Value value, Value job, int depth) {
  if (!object(value)) {
    if (symbol(value)) {
      refuse_value(value);
    }
    return value;
  }
  Value copy = recall(job, value);
  if (!zxv_same(copy, zx_undefined())) {
    return copy;
  }
  int kind = WHOLE;
  copy = copy_whole(value, job, &kind);
  remember(job, value, copy);
  if (kind != WHOLE && depth < NESTED) {
    fill(value, copy, kind, job, depth + 1);
  } else if (kind != WHOLE) {
    Value later = zx_get(job, LATER), entry = zx_list(value, copy, kind);
    if (missing(later)) {
      zx_set(job, LATER, zx_list(entry));
    } else {
      zxv_append(later, entry);
    }
  }
  return copy;
}

static Value copy_all(Value value) {
  if (plain(value)) {
    return value;
  }
  Value job = zx_list(zx_undefined(), zx_undefined()), copy = copy_value(value, job, 0),
        later = zx_get(job, LATER);
  while (!missing(later) && zx_length(later)) {
    Value last = zx_get(zxv_splice(later, zx_length(later) - 1, 1, zx_undefined()), 0);
    fill(zx_get(last, 0), zx_get(last, 1), (int)zx_number(zx_get(last, 2)), job, 1);
  }
  return copy;
}

/* The buffers to move, checked before anything is copied. */
static Value transfer_list(Value options) {
  Value list = zx_array(), item;
  if (!object(options)) {
    type_error("The options of structuredClone must be an object");
  }
  Value wanted = zxv_property_get(options, zx("transfer"), options);
  if (zxv_same(wanted, zx_undefined())) {
    return list;
  }
  if (!object(wanted)) {
    type_error("The transfer option must be a list");
  }
  Value record = iterable(wanted);
  while (!zxv_same(item = step(record, 1), end)) {
    zxv_append(list, item);
  }
  double count = zx_length(list);
  for (double i = 0; i < count; i++) {
    item = zx_get(list, i);
    if (!zx_equal(zxv_userdata_class(item), "ArrayBuffer")) {
      refuse(zx("A value that is not transferable"));
    }
    if (zxv_index(list, item, 0) < i) {
      refuse(zx("An ArrayBuffer that is transferred twice"));
    }
    if (detached(item)) {
      refuse(zx("A detached ArrayBuffer"));
    }
  }
  return list;
}

static Value structured_clone(Value unused, Value args) {
  (void)unused;
  if (!zx_length(args)) {
    type_error("structuredClone requires a value");
  }
  Value value = zx_get(args, 0), options = zx_get(args, 1);
  if (missing(options)) {
    return copy_all(value);
  }
  Value moved = transfer_list(options), copy = copy_all(value);
  /* Everything was copied: only now do the moved buffers lose their bytes. */
  double count = zx_length(moved);
  for (double i = 0; i < count; i++) {
    read(buffer_transfer, zx_get(moved, i));
  }
  return copy;
}

/* The copy of an object whose hidden state is called NAME is COPIER(object). */
static void registerState(Value name, Value copier) {
  if (zxv_index(state_names, name, 0) < 0) {
    zxv_append(state_names, name);
    zxv_append(state_copiers, copier);
  }
}

static Value illegal_constructor(Value unused, Value args) {
  (void)unused;
  (void)args;
  type_error("Illegal constructor");
  return zx_undefined();
}

static Value prototype(const char *name) {
  return zxv_call1(prototype_of, zx(name));
}

static Value getter(Value holder, const char *name) {
  Value found = zxv_call2(descriptor_of, holder, zx(name));
  return missing(found) ? found : zx_get(found, "get");
}

static Value clone_function;

static void installClone(Value descriptorOf, Value primitiveKey, Value iteratorKey,
                         Value prototypeOf, Value isError, Value stateName,
                         Value objectFunction, Value hostClone) {
  if (installed) {
    return;
  }
  descriptor_of = descriptorOf;
  primitive_key = primitiveKey;
  iteration_install(iteratorKey);
  prototype_of = prototypeOf;
  is_error = isError;
  state_name = stateName;
  box = objectFunction;
  host_clone = hostClone;
  for (int i = 0; i < ERRORS; i++) {
    error_constructors[i] = zx_get(prototype(error_names[i]), "constructor");
  }
  for (int i = 0; i < VIEWS; i++) {
    view_prototypes[i] = prototype(view_names[i]);
    /* Older browsers have no Float16Array. */
    view_constructors[i] = missing(view_prototypes[i])
                               ? zx_undefined()
                               : zx_get(view_prototypes[i], "constructor");
  }
  object_prototype = prototype("Object");
  iterator_prototype = prototype("Iterator");

  Value map = prototype("Map"), set = prototype("Set");
  map_get = zx_get(map, "get");
  map_set = zx_get(map, "set");
  map_each = zx_get(map, "forEach");
  set_add = zx_get(set, "add");
  set_each = zx_get(set, "forEach");

  Value buffer = prototype("ArrayBuffer");
  buffer_constructor = zx_get(buffer, "constructor");
  buffer_slice = zx_get(buffer, "slice");
  buffer_transfer = zx_get(buffer, "transfer");
  buffer_detached = getter(buffer, "detached");
  buffer_resizable = getter(buffer, "resizable");
  buffer_limit = getter(buffer, "maxByteLength");

  Value bytes = zxv_new_bytes(zx(0)), views = zxv_get_prototype(view_prototypes[0]);
  bytes_set = zx_get(bytes, "set");
  view_buffer = getter(views, "buffer");
  view_offset = getter(views, "byteOffset");
  view_length = getter(views, "length");
  Value data = prototype("DataView");
  data_constructor = zx_get(data, "constructor");
  data_buffer = getter(data, "buffer");
  data_offset = getter(data, "byteOffset");
  data_length = getter(data, "byteLength");

  Value pattern = prototype("RegExp");
  pattern_constructor = zx_get(pattern, "constructor");
  pattern_source = getter(pattern, "source");
  pattern_flags = getter(pattern, "flags");

  /* DataCloneError is a DOMException, code 25. */
  clone_error_prototype = zx_object();
  zxv_set_prototype(clone_error_prototype, prototype("Error"));
  Value exception =
      zxv_bind_receiver(illegal_constructor, zx_undefined(), zx("DOMException"), zx(0));
  zxv_define_property(clone_error_prototype, zx("constructor"),
                      zx_props("value", exception, "writable", 1, "configurable", 1));
  zxv_define_property(clone_error_prototype, zx("name"),
                      zx_props("value", "DataCloneError", "configurable", 1));
  zxv_define_property(clone_error_prototype, zx("code"),
                      zx_props("value", 25, "configurable", 1));

  clone_function = zxv_bind_method(structured_clone, zx_undefined());
  zxv_define_property(clone_function, zx("name"),
                      zx_props("value", "structuredClone", "configurable", 1));
  zxv_define_property(clone_function, zx("length"),
                      zx_props("value", 1, "configurable", 1));
  installed = 1;
}

static Value getClone(void) {
  return clone_function;
}

static void zx_module_init(void) {
  state_names = zx_array();
  state_copiers = zx_array();
  zxv_export("getClone", zxv_callback(getClone));
  zxv_export("registerState", zxv_callback(registerState));
  zxv_export("installClone", zxv_callback(installClone));
}
