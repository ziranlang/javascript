/* Shared ECMAScript conversion, iterator closing and method descriptors. */
#include "builtins.h"

/* Built-in descriptors must not inherit user-defined fields from Object.prototype.
 * Use only after Object.prototype itself has been constructed. */
static void define_builtin_property(Value target, Value key, Value descriptor) {
  zxv_set_prototype(descriptor, zx_null());
  zxv_define_property(target, key, descriptor);
}

static int object(Value value) {
  int type = zxv_value_type(value);
  if (type == ZXV_ARRAY || type == ZXV_OBJECT || type == ZXV_FUNCTION ||
      type == ZXV_TABLE || type == ZXV_PROMISE) {
    return 1;
  }
  if (type == ZXV_USERDATA) {
    Value name = zxv_userdata_class(value);
    return !zx_equal(name, "Symbol") && !zx_equal(name, "BigInt");
  }
  return 0;
}

/* Keep the library intrinsics private even when scripts replace global bindings. */
static void register_parent(const char *name, Value parent) {
  Value parents = SHARED("LibraryParents");
  zxv_set_prototype(parents, zx_null());
  zx_set(parents, name, parent);
}

static Value target_parent(Value target, Value parent, const char *name, Value local) {
  if (object(parent)) {
    return parent;
  }
  Value parents = zxv_call2(ENGINE_SHARED, zx("LibraryParents"), target);
  return object(parents) ? zx_get(parents, name) : local;
}

static int callable(Value value) {
  return zxv_value_type(value) == ZXV_FUNCTION;
}

static void type_error(const char *message) {
  zxv_throw(zxv_type_error(zx(message)));
}

/* The engine gives a symbol a text, ECMAScript refuses to convert one. */
static Value to_text(Value value) {
  if (zxv_value_type(value) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(value), "Symbol")) {
    type_error("Cannot convert a Symbol value to a string");
  }
  return zx_text(value);
}

static Value invoke(Value method, Value receiver) {
  if (zxv_value_type(method) != ZXV_FUNCTION) {
    type_error("iterator method is not callable");
  }
  return zxv_call_receiver(method, receiver, zx_array());
}

static Value close_iterator(Value iterator, Value unused) {
  (void)unused;
  Value finish = zx_get(iterator, "return");
  if (!zxv_same(finish, zx_undefined()) && !zxv_same(finish, zx_null())) {
    Value result = invoke(finish, iterator);
    if (!object(result)) {
      type_error("iterator return must return an object");
    }
  }
  return zx_undefined();
}

static void close_and_throw(Value iterator, Value error) {
  /* IteratorClose preserves the original throw even if return fails. */
  zxv_protect(zxv_bind(close_iterator, iterator));
  zxv_throw(error);
}

enum { HINT_NUMBER, HINT_STRING, HINT_DEFAULT };

/* OrdinaryToPrimitive: valueOf and toString, in the order the hint asks for. */
static Value ordinary_primitive(Value receiver, int string_first) {
  for (int i = 0; i < 2; i++) {
    Value method = zx_get(receiver, i != string_first ? "toString" : "valueOf");
    if (zxv_value_type(method) == ZXV_FUNCTION) {
      Value result = zxv_call_receiver(method, receiver, zx_array());
      if (!object(result)) {
        return result;
      }
    }
  }
  type_error("Cannot convert object to primitive value");
  return zx_undefined();
}

static Value to_primitive(Value input, Value primitive_key, int hint) {
  if (!object(input)) {
    return input;
  }
  Value exotic = zxv_get(input, primitive_key);
  if (zxv_same(exotic, zx_null()) || zxv_same(exotic, zx_undefined())) {
    return ordinary_primitive(input, hint == HINT_STRING);
  }
  if (zxv_value_type(exotic) != ZXV_FUNCTION) {
    type_error("Symbol.toPrimitive is not callable");
  }
  Value name = zx(hint == HINT_STRING    ? "string"
                  : hint == HINT_DEFAULT ? "default"
                                         : "number");
  Value result = zxv_call_receiver(exotic, input, zx_list(name));
  if (object(result)) {
    type_error("Cannot convert object to primitive value");
  }
  return result;
}

static void define_method(Value target, const char *name, int length, Value function) {
  zxv_define_property(function, zx("name"), zx_props("value", name, "configurable", 1));
  zxv_define_property(function, zx("length"),
                      zx_props("value", length, "configurable", 1));
  zxv_define_property(target, zx(name),
                      zx_props("value", function, "writable", 1, "configurable", 1));
}

/* Every realm has its own shared objects. An installer notes in REALMS the object that
 * it fills, and gets which realm that is, from 1 up, or 0 when it has filled it before.
 */
static int new_realm(Value *realms, Value shared) {
  if (zxv_value_type(*realms) != ZXV_ARRAY) {
    *realms = zx_array();
  }
  for (int i = 0; i < zx_length(*realms); i++) {
    if (zxv_same(zx_get(*realms, i), shared)) {
      return 0;
    }
  }
  zxv_append(*realms, shared);
  return zx_length(*realms);
}
