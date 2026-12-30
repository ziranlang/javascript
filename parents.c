/* The objects that ECMAScript's plain values share: Object.prototype, Array.prototype
 * and the others. The compiler names one maker for each kind of value that a program
 * can ask about, and the engine calls it when a realm first needs the object. A maker
 * gives the constructor and the methods that the program uses; iterator.c and
 * collections.c install theirs. */
#include <math.h>
#include <stddef.h>
#include <zx.h>

#include "common.h"
#include "restricted.h"
#include "number.h"

#include "engine.h"

/* The format's numbers for kinds of values, for its functions and for its methods. */
enum {
  KIND_LIST = 2,
  KIND_FUNCTION = 3,
  KIND_ASYNC_FUNCTION = 4,
  KIND_ITERATOR = 13,
  KIND_GENERATOR = 15,
  KIND_ASYNC_GENERATOR = 16,
  KIND_VIEW = 17,
  KIND_TEXT_ITERATOR = 21,
  KIND_BUFFER = 49,
  KIND_ERROR = 64,
  METHOD_VALUES = 130,
  METHOD_SIZE = 262,
  METHOD_TABLE_VALUES = 265,
  METHOD_TABLE_ENTRIES = 266
};

static Value symbol_key(Value name) {
  return zxv_call1(ENGINE_WELL_KNOWN_SYMBOL, name);
}

/* Changing a descriptor's prototype itself asks for Object.prototype. During
 * its construction there is no parent to inherit fields from yet. */
static void bootstrap_hidden(Value target, Value key, Value value) {
  zxv_define_property(target, key,
                      zx_props("value", value, "writable", 1, "configurable", 1));
}

static void hidden(Value it, Value key, Value value) {
  define_builtin_property(it, key,
                          zx_props("value", value, "writable", 1, "configurable", 1));
}

static void fixed(Value target, Value key, Value value) {
  define_builtin_property(target, key, zx_props("value", value, "configurable", 1));
}

static void tag(Value target, Value name) {
  fixed(target, symbol_key(zx("toStringTag")), name);
}

static Value joined(Value a, Value b) {
  return zxv_concat(a, b);
}

static Value call(Value function, Value a, Value b, Value c, Value d) {
  return zxv_call(function, zx_list(a, b, c, d));
}

/* One of the functions that the engine has for KIND. */
static Value engine_function(int kind, Value name) {
  Value methods = zxv_kind_methods(zx(kind));
  for (int i = 0; i < zx_length(methods); i += 3) {
    if (zx_equal(zx_get(methods, i), name)) {
      return zx_get(methods, i + 2);
    }
  }
  return zx_undefined();
}

static Value method_descriptor(void) {
  /* Property definition consumes the fields synchronously. Reuse a private
   * descriptor with no inherited keys throughout this installation. */
  Value descriptor =
      zx_props("value", zx_undefined(), "writable", 1, "configurable", 1);
  zxv_set_prototype(descriptor, zx_null());
  return descriptor;
}

static void add_methods(Value target, Value kind) {
  Value descriptor = method_descriptor();
  Value methods = zxv_kind_methods(kind);
  for (int i = 0; i < zx_length(methods); i += 3) {
    Value name = zx_get(methods, i), function = zx_get(methods, i + 2);
    if (zx_number(zx_get(methods, i + 1)) == METHOD_SIZE) {
      fixed(function, zx("name"), joined(zx("get "), name));
      define_builtin_property(target, name,
                              zx_props("get", function, "configurable", 1));
    } else {
      zx_set(descriptor, "value", function);
      zxv_define_property(target, name, descriptor);
    }
  }
}

static void named(Value function, Value name, int length) {
  fixed(function, zx("length"), zx(length));
  fixed(function, zx("name"), name);
}

/* The engine needs the C function's own name at each binding. */
#define BIND_METHOD(install, target, name, length, function)                           \
  install((target), zx(name),                                                          \
          zxv_bind_receiver(function, zx_undefined(), zx(name), zx(length)))

#define METHOD(target, name, length, function)                                         \
  BIND_METHOD(hidden, target, name, length, function)

static Value receiver_of(Value args) {
  return zx_get(args, 0);
}

#include "plain_methods.h"
#include "record_methods.h"
#include "function_methods.h"

/* Records. */
static Value parent_getter(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 0);
  if (zxv_same(target, zx_undefined()) || zxv_same(target, zx_null())) {
    type_error("Object.prototype.__proto__ called on null or undefined");
  }
  return zxv_get_prototype(target);
}

static Value parent_setter(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 0);
  Value parent = zx_length(args) > 1 ? zx_get(args, 1) : zx_undefined();
  if (zxv_same(target, zx_undefined()) || zxv_same(target, zx_null())) {
    type_error("Object.prototype.__proto__ called on null or undefined");
  }
  if (object(target) && (object(parent) || zxv_same(parent, zx_null())) &&
      !zx_truth(zxv_set_prototype(target, parent))) {
    type_error("Object prototype may not be changed");
  }
  return zx_undefined();
}

/* The compiler drops the call of an add_ function when no code can ask for what it
 * adds. */
static void add_parent_access(Value it) {
  Value none = zx_undefined();
  zxv_define_property(
      it, zx("__proto__"),
      zx_props(
          "get", zxv_bind_receiver(parent_getter, none, zx("get __proto__"), zx(0)),
          "set", zxv_bind_receiver(parent_setter, none, zx("set __proto__"), zx(1)),
          "configurable", 1));
}

static Value recordParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  zxv_define_property(ENGINE_OBJECT, zx("prototype"), zx_props("value", it));
  bootstrap_hidden(it, zx("constructor"), ENGINE_OBJECT);
  add_parent_access(it);
  add_record_methods(it);
  return it;
}

static void link_builtin(Value it, Value constructor) {
  define_builtin_property(constructor, zx("prototype"), zx_props("value", it));
  hidden(it, zx("constructor"), constructor);
}

/* Lists and texts. */
static Value listParent(Value kind) {
  Value it = zx_array();
  link_builtin(it, zxv_builtin(112));
  call(ENGINE_METHOD_DEFINE, zx(METHOD_VALUES), zx("values"), zx(0), zx_undefined());
  add_methods(it, kind);
  hidden(it, symbol_key(zx("iterator")), zx_get(it, "values"));
  static const char *const later[] = {
      "at",         "copyWithin",    "entries",   "fill",    "find",     "findIndex",
      "findLast",   "findLastIndex", "flat",      "flatMap", "includes", "keys",
      "toReversed", "toSorted",      "toSpliced", "values"};
  Value names = zxv_object();
  zxv_set_prototype(names, zx_null());
  for (unsigned i = 0; i < sizeof later / sizeof *later; i++) {
    zx_set(names, later[i], zx_bool(1));
  }
  fixed(it, symbol_key(zx("unscopables")), names);
  return it;
}

static Value text_iterator(Value open, Value args) {
  Value text = zx_get(args, 0);
  if (zxv_same(text, zx_undefined()) || zxv_same(text, zx_null())) {
    type_error("String.prototype[Symbol.iterator] called on null or undefined");
  }
  return zxv_call_receiver(open, to_text(text), zx_array());
}

/* An old NAME of a method is the method with its present name. */
static void same_method(Value it, Value name, Value present) {
  Value old = zxv_call2(ENGINE_OWN, it, name);
  if (!object(old)) {
    return;
  }
  Value own = zxv_call2(ENGINE_OWN, it, present);
  if (object(own)) {
    hidden(it, name, zx_get(own, "value"));
  } else {
    fixed(zx_get(old, "value"), zx("name"), present);
  }
}

static Value textParent(Value kind) {
  Value it = zxv_call1(ENGINE_OBJECT, zx("")),
        open = engine_function(KIND_TEXT_ITERATOR, zx("open"));
  link_builtin(it, zxv_builtin(2));
  add_methods(it, kind);
  same_method(it, zx("trimLeft"), zx("trimStart"));
  same_method(it, zx("trimRight"), zx("trimEnd"));
  hidden(it, symbol_key(zx("iterator")),
         zxv_bind_receiver(text_iterator, open, zx("[Symbol.iterator]"), zx(0)));
  return it;
}

/* Booleans, numbers, big integers and symbols. */
static Value truthParent(Value kind) {
  (void)kind;
  Value it = zxv_call1(ENGINE_OBJECT, zx_bool(0));
  link_builtin(it, zxv_builtin(177));
  add_truth_methods(it);
  return it;
}

static Value numberParent(Value kind) {
  Value it = zxv_call1(ENGINE_OBJECT, zx(0));
  link_builtin(it, zxv_builtin(32));
  add_methods(it, kind);
  return it;
}

static Value bigParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  add_big_function(it);
  add_big_statics(it);
  add_big_methods(it);
  return it;
}

static Value symbolParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  add_symbol_function(it);
  add_symbol_statics(it);
  add_symbol_methods(it);
  return it;
}

/* Iterators. */
static Value same_iterator(Value unused, Value args) {
  (void)unused;
  return zx_get(args, 0);
}

static Value iterator_tag(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx("Iterator");
}

/* Writing the tag of an iterator gives that iterator one of its own. */
static Value set_iterator_tag(Value key, Value args) {
  Value it = zx_get(args, 0);
  if (!object(it) || zxv_same(it, zxv_kind_parent(zx(KIND_ITERATOR)))) {
    type_error("invalid Iterator prototype setter receiver");
  }
  define_builtin_property(it, key,
                          zx_props("value", zx_get(args, 1), "writable", 1,
                                   "enumerable", 1, "configurable", 1));
  return zx_undefined();
}

static void add_iterator_tag(Value it) {
  Value key = symbol_key(zx("toStringTag"));
  define_builtin_property(
      it, key,
      zx_props("get",
               zxv_bind_receiver(iterator_tag, zx_undefined(),
                                 zx("get [Symbol.toStringTag]"), zx(0)),
               "set",
               zxv_bind_receiver(set_iterator_tag, key, zx("set [Symbol.toStringTag]"),
                                 zx(1)),
               "configurable", 1));
}

static Value iteratorParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  add_iterator_tag(it);
  hidden(
      it, symbol_key(zx("iterator")),
      zxv_bind_receiver(same_iterator, zx_undefined(), zx("[Symbol.iterator]"), zx(0)));
  return it;
}

static Value asyncIteratorParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  hidden(it, symbol_key(zx("asyncIterator")),
         zxv_bind_receiver(same_iterator, zx_undefined(), zx("[Symbol.asyncIterator]"),
                           zx(0)));
  return it;
}

/* The iterators over a list, a text, a map and a set. */
static void add_items_tag(Value it, int kind) {
  Value names =
      zx_list("Array Iterator", "String Iterator", "Map Iterator", "Set Iterator");
  tag(it, zx_get(names, kind - KIND_TEXT_ITERATOR + 1));
}

static Value itemsParent(Value kind) {
  int which = (int)zx_number(kind);
  Value it = zxv_object();
  hidden(it, zx("next"), engine_function(which, zx("next")));
  add_items_tag(it, which);
  return it;
}

/* Functions. Source text can only be compiled by a host that brings a compiler. The
 * compiler marks sloppy functions, which do not know their caller. */
static Value restricted(Value unused, Value args) {
  (void)unused;
  Value function = receiver_of(args);
  if (callable(function) &&
      zx_truth(zxv_call2(ENGINE_STATE_GET, function, SHARED("SloppyFunctions")))) {
    return zx_null();
  }
  type_error("'caller', 'callee', and 'arguments' properties may not be accessed on "
             "strict mode functions or the arguments objects for calls to them");
  return zx_undefined();
}

static Value nothing(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx_undefined();
}

static Value nothing_later(Value unused, Value args) {
  (void)unused;
  (void)args;
  Value result = zxv_awaitable_new();
  zxv_awaitable_settle(result, zx_undefined(), 0);
  return result;
}

/* An empty body is the only one that needs no compiler. */
static void empty_source(Value source, const char *message) {
  int count = zx_length(source);
  if (count > 1 || (count && !zx_equal(to_text(zx_get(source, 0)), ""))) {
    type_error(message);
  }
}

static Value construct_async(Value source) {
  empty_source(source, "AsyncFunction source must be known at compile time");
  Value function =
      zxv_bind_receiver(nothing_later, zx_undefined(), zx("anonymous"), zx(0));
  zxv_set_prototype(function, zxv_kind_parent(zx(KIND_ASYNC_FUNCTION)));
  return function;
}

static Value construct_generator(Value source) {
  (void)source;
  type_error("Generator source must be known at compile time");
  return zx_undefined();
}

/* The function that makes functions of this kind, called with all its arguments. */
static Value function_maker(Value parent, Value body, Value name) {
  Value maker =
      zxv_is_closure(body) ? call(ENGINE_WRAP, body, zx(0), zx(2), zx(1)) : body;
  named(maker, name, 1);
  define_builtin_property(
      maker, zx("prototype"),
      zx_props("value", parent, "writable", 0, "enumerable", 0, "configurable", 0));
  return maker;
}

static Value functionParent(Value kind) {
  Value none = zx_undefined();
  Value it = zxv_bind_receiver(nothing, none, zx(""), zx(0));
  Value compile = engine_function((int)zx_number(kind), zx("compile"));
  hidden(it, zx("constructor"), function_maker(it, compile, zx("Function")));
  Value deny = frozen_function(zxv_bind_receiver(restricted, none, zx(""), zx(0)));
  define_builtin_property(it, zx("caller"),
                          zx_props("get", deny, "set", deny, "configurable", 1));
  define_builtin_property(it, zx("arguments"),
                          zx_props("get", deny, "set", deny, "configurable", 1));
  Value inherits = engine_function((int)zx_number(kind), zx("inherits"));
  named(inherits, zx("[Symbol.hasInstance]"), 1);
  define_builtin_property(it, symbol_key(zx("hasInstance")),
                          zx_props("value", inherits));
  add_function_methods(it);
  return it;
}

static Value special_function(Value body, Value name) {
  Value it = zxv_object(), maker = function_maker(it, body, name);
  zxv_set_prototype(maker, zx_get(zxv_kind_parent(zx(KIND_FUNCTION)), "constructor"));
  fixed(it, zx("constructor"), maker);
  tag(it, name);
  return it;
}

static Value asyncParent(Value kind) {
  (void)kind;
  return special_function(zxv_callback(construct_async), zx("AsyncFunction"));
}

/* What generators share and the parent of generator functions name each other. */
static Value generator_functions(int generators, Value name) {
  Value it = special_function(zxv_callback(construct_generator), name);
  Value shared = zxv_kind_parent(zx(generators));
  fixed(it, zx("prototype"), shared);
  fixed(shared, zx("constructor"), it);
  return it;
}

static Value generatorFunctionParent(Value kind) {
  (void)kind;
  return generator_functions(KIND_GENERATOR, zx("GeneratorFunction"));
}

static Value asyncGeneratorFunctionParent(Value kind) {
  (void)kind;
  return generator_functions(KIND_ASYNC_GENERATOR, zx("AsyncGeneratorFunction"));
}

/* What every generator does. A generator has functions of its own that do the work, so
 * these look for them. An asynchronous one gives its errors to who waits for it. */
static Value resume(Value way, Value args) {
  Value it = zx_get(args, 0), name = zx_get(way, 0), parent = zx_get(way, 1);
  Value next = object(it) ? zxv_get_prototype(it) : zx_null();
  while (object(next) && !zxv_same(next, parent)) {
    next = zxv_get_prototype(next);
  }
  Value own = object(next) ? zxv_call2(ENGINE_OWN, it, name) : zx_undefined();
  Value function = object(own) ? zx_get(own, "value") : own;
  if (callable(function)) {
    return zxv_call1(function, zx_get(args, 1));
  }
  if (!zx_truth(zx_get(way, 2))) {
    type_error("the receiver is not a generator");
  }
  Value result = zxv_awaitable_new();
  zxv_awaitable_settle(result, zxv_type_error(zx("the receiver is not a generator")),
                       1);
  return result;
}

static void add_resume(Value it, int later) {
  Value names = zx_list("next", "return", "throw");
  for (int i = 0; i < 3; i++) {
    Value name = zx_get(names, i), way = zx_list(name, it, zx(later));
    hidden(it, name, zxv_bind_receiver(resume, way, name, zx(1)));
  }
}

static Value generatorParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  add_resume(it, 0);
  tag(it, zx("Generator"));
  return it;
}

static Value asyncGeneratorParent(Value kind) {
  (void)kind;
  Value it = zxv_object();
  add_resume(it, 1);
  tag(it, zx("AsyncGenerator"));
  return it;
}

/* Keyed tables. */
static Value table_parent(Value kind, Value constructor, Value name, int core,
                          Value walk) {
  Value it = zxv_object();
  link_builtin(it, constructor);
  if (core) {
    call(ENGINE_METHOD_DEFINE, zx(core), walk, zx(0), zx_undefined());
  }
  add_methods(it, kind);
  if (core) {
    Value function = zx_get(it, walk);
    hidden(it, symbol_key(zx("iterator")), function);
    if (core == METHOD_TABLE_VALUES && !zxv_same(zx_get(it, "keys"), zx_undefined())) {
      hidden(it, zx("keys"), function);
    }
  }
  tag(it, name);
  return it;
}

static Value mapParent(Value kind) {
  return table_parent(kind, zxv_builtin(105), zx("Map"), METHOD_TABLE_ENTRIES,
                      zx("entries"));
}

static Value setParent(Value kind) {
  return table_parent(kind, zxv_builtin(106), zx("Set"), METHOD_TABLE_VALUES,
                      zx("values"));
}

static Value weakMapParent(Value kind) {
  return table_parent(kind, zxv_builtin(107), zx("WeakMap"), 0, zx(""));
}

static Value weakSetParent(Value kind) {
  return table_parent(kind, zxv_builtin(108), zx("WeakSet"), 0, zx(""));
}

static Value weakRefParent(Value kind) {
  return table_parent(kind, zxv_builtin(109), zx("WeakRef"), 0, zx(""));
}

static Value registryParent(Value kind) {
  return table_parent(kind, zxv_builtin(110), zx("FinalizationRegistry"), 0, zx(""));
}

/* Buffers and numeric arrays. The engine has a function for each accessor and operation
 * on their bytes, and one that constructs. */
static Value species(Value unused, Value args) {
  (void)unused;
  return zx_get(args, 0);
}

static void add_species(Value constructor) {
  Value getter =
      zxv_bind_receiver(species, zx_undefined(), zx("get [Symbol.species]"), zx(0));
  define_builtin_property(constructor, symbol_key(zx("species")),
                          zx_props("get", getter, "configurable", 1));
}

/* Gives the constructor its own functions and IT all others. */
static void add_view_members(Value it, Value constructor, Value kind) {
  Value descriptor = method_descriptor();
  Value methods = zxv_kind_methods(kind);
  for (int i = 0; i < zx_length(methods); i += 3) {
    Value name = zx_get(methods, i), function = zx_get(methods, i + 2);
    if (zx_equal(name, "buffer") || zx_equal(name, "byteLength") ||
        zx_equal(name, "byteOffset") || zx_equal(name, "length") ||
        zx_equal(name, "detached") || zx_equal(name, "immutable") ||
        zx_equal(name, "growable") || zx_equal(name, "resizable") ||
        zx_equal(name, "maxByteLength")) {
      define_builtin_property(it, name, zx_props("get", function, "configurable", 1));
    } else if (!zx_equal(name, "construct") && !zx_equal(name, "kind")) {
      int own = zx_equal(name, "from") || zx_equal(name, "of") ||
                zx_equal(name, "fromBase64") || zx_equal(name, "fromHex");
      zx_set(descriptor, "value", function);
      zxv_define_property(own ? constructor : it, name, descriptor);
    }
  }
}

static void link_constructor(Value it, Value constructor, Value name, int length) {
  fixed(constructor, zx("length"), zx(length));
  fixed(constructor, zx("name"), name);
  define_builtin_property(
      constructor, zx("prototype"),
      zx_props("value", it, "writable", 0, "enumerable", 0, "configurable", 0));
  hidden(it, zx("constructor"), constructor);
}

/* Lists and not tables in memory, which the engine may not have filled yet. */
static Value view_name(int which) {
  return zx_get(zx_list("ArrayBuffer", "Int8Array", "Uint8Array", "Uint8ClampedArray",
                        "Int16Array", "Uint16Array", "Int32Array", "Uint32Array",
                        "Float32Array", "Float64Array", "Float16Array", "DataView",
                        "BigInt64Array", "BigUint64Array", "SharedArrayBuffer"),
                which);
}

/* The bytes of an element; 0 for buffers and DataView. */
static int view_width(int which) {
  return (int)zx_number(
      zx_get(zx_list(0, 1, 1, 1, 2, 2, 4, 4, 4, 8, 2, 0, 8, 8, 0), which));
}

static Value view_tag(Value kind_of, Value args) {
  Value kind = zxv_call1(kind_of, zx_get(args, 0));
  return zxv_is_number(kind) ? view_name((int)zx_number(kind) - 1) : kind;
}

static Value abstract_view(Value args) {
  (void)args;
  type_error("TypedArray is an abstract constructor");
  return zx_undefined();
}

static Value is_view(Value unused, Value args) {
  (void)unused;
  Value class = zxv_userdata_class(zx_get(args, 1));
  return zx_bool(zx_equal(class, "TypedArray") || zx_equal(class, "DataView"));
}

static Value viewParent(Value kind) {
  Value it = zxv_object();
  Value constructor =
      call(ENGINE_WRAP, zxv_callback(abstract_view), zx(0), zx(2), zx(0));
  link_constructor(it, constructor, zx("TypedArray"), 0);
  add_species(constructor);
  Value getter = zxv_bind_receiver(view_tag, engine_function(KIND_VIEW, zx("kind")),
                                   zx("get [Symbol.toStringTag]"), zx(0));
  define_builtin_property(it, symbol_key(zx("toStringTag")),
                          zx_props("get", getter, "configurable", 1));
  call(ENGINE_METHOD_DEFINE, zx(METHOD_VALUES + 64), zx("values"), zx(0),
       zx_undefined());
  add_view_members(it, constructor, kind);
  hidden(it, symbol_key(zx("iterator")), zx_get(it, "values"));
  Value list = zxv_kind_parent(zx(KIND_LIST));
  if (object(list) && object(zxv_call2(ENGINE_OWN, it, zx("toString")))) {
    hidden(it, zx("toString"), zx_get(list, "toString"));
  }
  return it;
}

static Value numericParent(Value kind) {
  int which = (int)zx_number(kind) - KIND_BUFFER, width = view_width(which);
  Value it = zxv_object(),
        constructor = engine_function(KIND_BUFFER + which, zx("construct"));
  link_constructor(it, constructor, view_name(which), width ? 3 : 1);
  if (width) {
    zxv_set_prototype(constructor,
                      zx_get(zxv_kind_parent(zx(KIND_VIEW)), "constructor"));
    define_builtin_property(constructor, zx("BYTES_PER_ELEMENT"),
                            zx_props("value", width));
    define_builtin_property(it, zx("BYTES_PER_ELEMENT"), zx_props("value", width));
  } else {
    tag(it, view_name(which));
    if (!zx_equal(view_name(which), "DataView")) {
      add_species(constructor);
    }
    if (which == 0) {
      hidden(constructor, zx("isView"),
             zxv_bind_receiver(is_view, zx_undefined(), zx("isView"), zx(1)));
    }
  }
  add_view_members(it, constructor, kind);
  return it;
}

/* Errors that the engine throws itself. */
static Value error_string(Value unused, Value args) {
  (void)unused;
  Value error = zx_get(args, 0);
  if (!object(error)) {
    type_error("Error.prototype.toString requires that 'this' be an Object");
  }
  Value name = zx_get(error, "name");
  name = zxv_same(name, zx_undefined()) ? zx("Error") : to_text(name);
  Value message = zx_get(error, "message");
  message = zxv_same(message, zx_undefined()) ? zx("") : to_text(message);
  if (!zx_length(name)) {
    return message;
  }
  return zx_length(message) ? joined(joined(name, zx(": ")), message) : name;
}

static Value stack_getter(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 0);
  if (!object(target)) {
    type_error("Error.prototype.stack requires that 'this' be an Object");
  }
  Value stack = zx_truth(zxv_call1(ENGINE_IS_ERROR, target))
                    ? zxv_call2(ENGINE_OWN, target, zx("stack"))
                    : zx_undefined();
  if (zxv_same(stack, zx_undefined())) {
    return stack;
  }
  /* Some hosts keep traces behind an intrinsic accessor. Never invoke a
   * user replacement when the prototype getter is called directly. */
  Value getter = zx_get(stack, "get");
  if (callable(getter)) {
    Value fresh = zxv_call2(ENGINE_OWN, zxv_error(zx("")), zx("stack"));
    if (object(fresh) && zxv_same(getter, zx_get(fresh, "get"))) {
      return zxv_call3(ENGINE_CALL, getter, target, zx_array());
    }
    return zx_undefined();
  }
  return zx_get(stack, "value");
}

/* An object that extends an error gets a stack of its own. */
static Value stack_setter(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 0);
  Value stack = zx_length(args) > 1 ? zx_get(args, 1) : zx_undefined();
  if (!object(target) || !zxv_is_string(stack) ||
      zxv_same(target, zxv_kind_parent(zx(KIND_ERROR)))) {
    type_error("Error.prototype.stack takes an object and a text");
  }
  if (zxv_same(zxv_call2(ENGINE_OWN, target, zx("stack")), zx_undefined())) {
    Value own =
        zx_props("value", stack, "writable", 1, "enumerable", 1, "configurable", 1);
    zxv_set_prototype(own, zx_null());
    if (!zx_truth(zxv_call3(ENGINE_DEFINE, target, zx("stack"), own))) {
      type_error("Cannot define the stack of this object");
    }
  } else if (!zx_truth(zxv_invoke(ENGINE_SET, target, zx("stack"), stack, target))) {
    type_error("Cannot set the stack of this object");
  }
  return zx_undefined();
}

static Value error_parent(Value constructor, Value name) {
  Value it = zxv_object();
  link_builtin(it, constructor);
  hidden(it, zx("name"), name);
  hidden(it, zx("message"), zx(""));
  return it;
}

/* The other classes of errors extend Error, also as constructors. */
static Value derived_error(Value constructor, Value name) {
  Value it = error_parent(constructor, name);
  zxv_set_prototype(constructor,
                    zx_get(zxv_kind_parent(zx(KIND_ERROR)), "constructor"));
  return it;
}

static void add_error_text(Value it) {
  hidden(it, zx("toString"),
         zxv_bind_receiver(error_string, zx_undefined(), zx("toString"), zx(0)));
}

static void add_error_stack(Value it) {
  Value none = zx_undefined();
  define_builtin_property(
      it, zx("stack"),
      zx_props("get", zxv_bind_receiver(stack_getter, none, zx("get stack"), zx(0)),
               "set", zxv_bind_receiver(stack_setter, none, zx("set stack"), zx(1)),
               "configurable", 1));
}

/* The lines of TRACE after those of this module, and after the call of UNTIL. */
static Value trace_after(Value trace, Value until) {
  Value name = callable(until) ? zx_get(until, "name") : zx("");
  Value lines = zxv_split(trace, zx("\n    at ")), kept = zx_array();
  int named = zxv_is_string(name) && zx_length(name) > 0, first = 1;
  Value call = named ? zx_join(name, " (") : zx("");
  int length = zx_length(lines);
  for (int i = 1; i < length; i++) {
    Value line = zx_get(lines, i);
    if (zxv_find(line, zx("javascript/parents.c"), 0) >= 0) {
      first = i + 1;
    } else if (named && zxv_starts_with(line, call)) {
      first = i + 1;
      break;
    }
  }
  for (int i = first; i < length; i++) {
    zxv_append(kept, zx_get(lines, i));
  }
  return zx_length(kept)
             ? zxv_concat(zx("\n    at "), zxv_join_items(kept, zx("\n    at ")))
             : zx("");
}

static Value capture_stack(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 1), until = zx_get(args, 2);
  if (!object(target)) {
    type_error("Invalid object passed to captureStackTrace");
  }
  Value title = error_string(zx_undefined(), zx_list(target));
  Value trace = trace_after(zx_get(zxv_error(zx("")), "stack"), until);
  hidden(target, zx("stack"), zxv_concat(title, trace));
  return zx_undefined();
}

static void add_error_capture(Value it) {
  hidden(
      zx_get(it, "constructor"), zx("captureStackTrace"),
      zxv_bind_receiver(capture_stack, zx_undefined(), zx("captureStackTrace"), zx(2)));
}

static void add_error_test(Value it) {
  hidden(zx_get(it, "constructor"), zx("isError"), ENGINE_IS_ERROR);
}

static Value errorParent(Value kind) {
  (void)kind;
  Value it = error_parent(zxv_builtin(118), zx("Error"));
  add_error_text(it);
  add_error_stack(it);
  add_error_capture(it);
  add_error_test(it);
  return it;
}

#define ERROR_PARENT(maker, id, name)                                                  \
  static Value maker(Value kind) {                                                     \
    (void)kind;                                                                        \
    return derived_error(zxv_builtin(id), name);                                       \
  }
ERROR_PARENT(evalErrorParent, 119, zx("EvalError"))
ERROR_PARENT(rangeErrorParent, 120, zx("RangeError"))
ERROR_PARENT(referenceErrorParent, 121, zx("ReferenceError"))
ERROR_PARENT(syntaxErrorParent, 122, zx("SyntaxError"))
ERROR_PARENT(typeErrorParent, 123, zx("TypeError"))
ERROR_PARENT(uriErrorParent, 124, zx("URIError"))
ERROR_PARENT(aggregateErrorParent, 125, zx("AggregateError"))
ERROR_PARENT(suppressedErrorParent, 126, zx("SuppressedError"))

#define EXPORT(maker) zxv_export(#maker, zxv_callback(maker))

static void zx_module_init(void) {
  EXPORT(recordParent);
  EXPORT(listParent);
  EXPORT(textParent);
  EXPORT(truthParent);
  EXPORT(numberParent);
  EXPORT(bigParent);
  EXPORT(symbolParent);
  EXPORT(functionParent);
  EXPORT(asyncParent);
  EXPORT(generatorFunctionParent);
  EXPORT(asyncGeneratorFunctionParent);
  EXPORT(generatorParent);
  EXPORT(asyncGeneratorParent);
  EXPORT(iteratorParent);
  EXPORT(asyncIteratorParent);
  EXPORT(itemsParent);
  EXPORT(mapParent);
  EXPORT(setParent);
  EXPORT(weakMapParent);
  EXPORT(weakSetParent);
  EXPORT(weakRefParent);
  EXPORT(registryParent);
  EXPORT(viewParent);
  EXPORT(numericParent);
  EXPORT(errorParent);
  EXPORT(evalErrorParent);
  EXPORT(rangeErrorParent);
  EXPORT(referenceErrorParent);
  EXPORT(syntaxErrorParent);
  EXPORT(typeErrorParent);
  EXPORT(uriErrorParent);
  EXPORT(aggregateErrorParent);
  EXPORT(suppressedErrorParent);
}
