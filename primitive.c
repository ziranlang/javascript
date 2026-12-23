/* The methods of Boolean.prototype, Symbol.prototype and BigInt.prototype,
 * over the engine's plain values and the objects that wrap them. The engine
 * keeps no rule of these classes; BigInt.prototype.toLocaleString formats
 * with the engine's locale data and stays there with the other locale
 * functions. */
#include <math.h>
#include <zx.h>
#include "common.h"

/* The format's numbers for the kinds of wrapped values. */
enum { KIND_BIGINT = 114, KIND_SYMBOL = 128, KIND_BOOLEAN = 177 };

static Value realms, symbols, own_property, number_function;

static int userdata_is(Value value, const char *name) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), name);
}

/* thisBooleanValue, thisSymbolValue and thisBigIntValue: the plain value
 * itself, or the one an object of that class wraps. */
static Value this_value(Value receiver, int kind, const char *message) {
  if (kind == KIND_BOOLEAN
          ? zxv_value_type(receiver) == ZXV_BOOLEAN
          : userdata_is(receiver, kind == KIND_SYMBOL ? "Symbol" : "BigInt")) {
    return receiver;
  }
  if (object(receiver) && zxv_boxed_is(receiver, kind)) {
    return zxv_boxed_value(receiver);
  }
  type_error(message);
  return zx_undefined();
}

static Value receiver_of(Value args) {
  return zx_get(args, 0);
}

static Value boolean_value(Value unused, Value args) {
  (void)unused;
  return this_value(receiver_of(args), KIND_BOOLEAN,
                    "Boolean.prototype.valueOf requires a boolean");
}

static Value boolean_string(Value unused, Value args) {
  (void)unused;
  Value value = this_value(receiver_of(args), KIND_BOOLEAN,
                           "Boolean.prototype.toString requires a boolean");
  return zx(zx_truth(value) ? "true" : "false");
}

static Value symbol_of(Value args, const char *message) {
  return this_value(receiver_of(args), KIND_SYMBOL, message);
}

static Value symbol_value(Value unused, Value args) {
  (void)unused;
  return symbol_of(args, "Symbol.prototype.valueOf requires a symbol");
}

/* SymbolDescriptiveString. */
static Value symbol_string(Value unused, Value args) {
  (void)unused;
  Value description = zxv_key_description(
      symbol_of(args, "Symbol.prototype.toString requires a symbol"));
  Value text = zx("Symbol(");
  if (!zxv_same(description, zx_undefined())) {
    text = zxv_concat(text, description);
  }
  return zxv_concat(text, zx(")"));
}

static Value symbol_description(Value unused, Value args) {
  (void)unused;
  return zxv_key_description(
      symbol_of(args, "Symbol.prototype.description requires a symbol"));
}

static Value symbol_primitive(Value unused, Value args) {
  (void)unused;
  return symbol_of(args, "Symbol.prototype[Symbol.toPrimitive] requires a symbol");
}

static Value bigint_of(Value args, const char *message) {
  return this_value(receiver_of(args), KIND_BIGINT, message);
}

static Value bigint_value(Value unused, Value args) {
  (void)unused;
  return bigint_of(args, "BigInt.prototype.valueOf requires a BigInt");
}

static Value bigint_string(Value unused, Value args) {
  (void)unused;
  Value value = bigint_of(args, "BigInt.prototype.toString requires a BigInt");
  double radix = 10;
  Value given = zx_length(args) > 1 ? zx_get(args, 1) : zx_undefined();
  if (!zxv_same(given, zx_undefined())) {
    /* ToNumber; Number() alone would accept a BigInt. */
    if (userdata_is(given, "BigInt")) {
      type_error("Cannot convert a BigInt to a number");
    }
    radix = zx_number(zxv_is_number(given) ? given : zxv_call1(number_function, given));
    radix = radix != radix ? 0 : trunc(radix);
  }
  if (!(radix >= 2 && radix <= 36)) {
    zxv_throw(zxv_range_error(zx("toString() radix must be between 2 and 36")));
  }
  return zxv_digits(value, radix);
}

/* A host whose own values already carry a method keeps its own. */
static int missing(Value target, Value key) {
  return zxv_same(zxv_call2(own_property, target, key), zx_undefined());
}

static void define(Value target, Value key, Value body) {
  if (missing(target, key)) {
    zxv_define_property(target, key,
                        zx_props("value", body, "writable", 1, "configurable", 1));
  }
}

/* The engine needs the C function's own name at each binding. */
#define METHOD(target, name, length, function)                                         \
  define((target), zx(name),                                                           \
         zxv_bind_receiver(function, zx_undefined(), zx(name), zx(length)))

static void tag(Value target, Value tag_key, const char *name) {
  if (missing(target, tag_key)) {
    zxv_define_property(target, tag_key, zx_props("value", name, "configurable", 1));
  }
}

/* Runs once per realm. */
static void installPrimitive(void) {
  Value booleanPrototype = SHARED("Boolean"), symbolPrototype = SHARED("Symbol"),
        bigintPrototype = SHARED("BigInt"), primitiveKey = WELL_KNOWN("toPrimitive"),
        tagKey = WELL_KNOWN("toStringTag");
  int realm = new_realm(&realms, booleanPrototype);
  if (!realm) {
    return;
  }
  if (realm == 1) {
    own_property = ENGINE_OWN;
    number_function = ENGINE_NUMBER;
  }
  METHOD(booleanPrototype, "toString", 0, boolean_string);
  METHOD(booleanPrototype, "valueOf", 0, boolean_value);
  METHOD(symbolPrototype, "toString", 0, symbol_string);
  METHOD(symbolPrototype, "valueOf", 0, symbol_value);
  Value none = zx_undefined();
  Value key = zx("description");
  if (missing(symbolPrototype, key)) {
    Value getter =
        zxv_bind_receiver(symbol_description, none, zx("get description"), zx(0));
    zxv_define_property(symbolPrototype, key,
                        zx_props("get", getter, "configurable", 1));
  }
  if (missing(symbolPrototype, primitiveKey)) {
    Value body =
        zxv_bind_receiver(symbol_primitive, none, zx("[Symbol.toPrimitive]"), zx(1));
    zxv_define_property(symbolPrototype, primitiveKey,
                        zx_props("value", body, "configurable", 1));
  }
  tag(symbolPrototype, tagKey, "Symbol");
  METHOD(bigintPrototype, "toString", 0, bigint_string);
  METHOD(bigintPrototype, "valueOf", 0, bigint_value);
  tag(bigintPrototype, tagKey, "BigInt");
}

/* The well-known symbols, Symbol.for and Symbol.keyFor, for code that reads the Symbol
 * function as a value. Code that names one gets it directly. Runs once per realm. */
static void installSymbolStatics(void) {
  static const char *const names[] = {
      "asyncDispose", "asyncIterator", "dispose",  "hasInstance", "isConcatSpreadable",
      "iterator",     "match",         "matchAll", "metadata",    "replace",
      "search",       "species",       "split",    "toPrimitive", "toStringTag",
      "unscopables"};
  Value symbol = ENGINE_SYMBOL;
  if (!new_realm(&symbols, symbol)) {
    return;
  }
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    Value name = zx(names[i]);
    if (missing(symbol, name)) {
      zxv_define_property(symbol, name,
                          zx_props("value", zxv_call1(ENGINE_WELL_KNOWN_SYMBOL, name)));
    }
  }
  define(symbol, zx("for"), ENGINE_SYMBOL_FOR);
  define(symbol, zx("keyFor"), ENGINE_SYMBOL_KEY_FOR);
}

static void zx_module_init(void) {
  zxv_export("installPrimitive", zxv_callback(installPrimitive));
  zxv_export("installSymbolStatics", zxv_callback(installSymbolStatics));
}
