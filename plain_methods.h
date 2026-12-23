/* The methods of Boolean.prototype, Symbol.prototype and BigInt.prototype, over the
 * engine's plain values and the objects that wrap them. BigInt.prototype.toLocaleString
 * is in locale.c with the other locale functions. */

/* The format's numbers for the kinds of wrapped values. */
enum { WRAPS_BIGINT = 114, WRAPS_SYMBOL = 128, WRAPS_BOOLEAN = 177 };

static int userdata_is(Value value, const char *name) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), name);
}

/* thisBooleanValue, thisSymbolValue and thisBigIntValue: the plain value
 * itself, or the one an object of that class wraps. */
static Value this_value(Value receiver, int kind, const char *message) {
  if (kind == WRAPS_BOOLEAN
          ? zxv_value_type(receiver) == ZXV_BOOLEAN
          : userdata_is(receiver, kind == WRAPS_SYMBOL ? "Symbol" : "BigInt")) {
    return receiver;
  }
  if (object(receiver) && zxv_boxed_is(receiver, kind)) {
    return zxv_boxed_value(receiver);
  }
  type_error(message);
  return zx_undefined();
}

static Value boolean_value(Value unused, Value args) {
  (void)unused;
  return this_value(receiver_of(args), WRAPS_BOOLEAN,
                    "Boolean.prototype.valueOf requires a boolean");
}

static Value boolean_string(Value unused, Value args) {
  (void)unused;
  Value value = this_value(receiver_of(args), WRAPS_BOOLEAN,
                           "Boolean.prototype.toString requires a boolean");
  return zx(zx_truth(value) ? "true" : "false");
}

static Value symbol_of(Value args, const char *message) {
  return this_value(receiver_of(args), WRAPS_SYMBOL, message);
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
  return this_value(receiver_of(args), WRAPS_BIGINT, message);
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
    radix = zx_number(zxv_is_number(given) ? given : zxv_call1(ENGINE_NUMBER, given));
    radix = radix != radix ? 0 : trunc(radix);
  }
  if (!(radix >= 2 && radix <= 36)) {
    zxv_throw(zxv_range_error(zx("toString() radix must be between 2 and 36")));
  }
  return zxv_digits(value, radix);
}

static void add_truth_methods(Value it) {
  METHOD(it, "toString", 0, boolean_string);
  METHOD(it, "valueOf", 0, boolean_value);
}

static void add_symbol_methods(Value it) {
  METHOD(it, "toString", 0, symbol_string);
  METHOD(it, "valueOf", 0, symbol_value);
  Value none = zx_undefined(), key = WELL_KNOWN("toPrimitive");
  zxv_define_property(it, zx("description"),
                      zx_props("get",
                               zxv_bind_receiver(symbol_description, none,
                                                 zx("get description"), zx(0)),
                               "configurable", 1));
  fixed(it, key,
        zxv_bind_receiver(symbol_primitive, none, zx("[Symbol.toPrimitive]"), zx(1)));
  tag(it, zx("Symbol"));
}

static void add_big_methods(Value it) {
  METHOD(it, "toString", 0, bigint_string);
  METHOD(it, "valueOf", 0, bigint_value);
  tag(it, zx("BigInt"));
}

static int is_nothing_given(Value args, int index) {
  return index >= zx_length(args) || zxv_same(zx_get(args, index), zx_undefined());
}

/* Symbol and BigInt cannot be constructed, but a class can extend them. */
static void only_called(Value target, const char *message) {
  if (!zxv_same(target, zx_undefined())) {
    type_error(message);
  }
}

static Value plain_text(Value value) {
  return to_text(to_primitive(value, WELL_KNOWN("toPrimitive"), HINT_STRING));
}

static Value make_symbol(Value target, Value args) {
  only_called(target, "Symbol is not a constructor");
  return is_nothing_given(args, 0)
             ? zxv_call0(ENGINE_SYMBOL)
             : zxv_call1(ENGINE_SYMBOL, plain_text(zx_get(args, 0)));
}

static Value symbol_for(Value unused, Value args) {
  (void)unused;
  return zxv_call1(ENGINE_SYMBOL_FOR,
                   plain_text(zx_length(args) > 1 ? zx_get(args, 1) : zx_undefined()));
}

static Value symbol_key_for(Value unused, Value args) {
  (void)unused;
  Value symbol = zx_length(args) > 1 ? zx_get(args, 1) : zx_undefined();
  if (!userdata_is(symbol, "Symbol")) {
    type_error("Symbol.keyFor requires a symbol");
  }
  Value text = zxv_key_description(symbol);
  return !zxv_same(text, zx_undefined()) &&
                 zxv_same(zxv_call1(ENGINE_SYMBOL_FOR, text), symbol)
             ? text
             : zx_undefined();
}

static Value plain_number(Value value) {
  return to_primitive(value, WELL_KNOWN("toPrimitive"), HINT_NUMBER);
}

/* The engine takes whole numbers, truth values, texts and integers. */
static Value exact_integer(Value value) {
  if (zxv_same(value, zx_undefined()) || zxv_same(value, zx_null()) ||
      userdata_is(value, "Symbol")) {
    type_error("cannot convert value to BigInt");
  }
  return zxv_call1(ENGINE_BIGINT, value);
}

static Value make_integer(Value target, Value args) {
  only_called(target, "BigInt is not a constructor");
  return exact_integer(
      plain_number(zx_length(args) ? zx_get(args, 0) : zx_undefined()));
}

static Value cut_integer(Value engine, Value args) {
  double width =
      zx_length(args) > 1 ? to_number(zx_get(args, 1), WELL_KNOWN("toPrimitive")) : 0;
  width = isnan(width) ? 0 : trunc(width);
  if (width < 0 || width > 9007199254740991.0) {
    zxv_throw(zxv_range_error(zx("invalid BigInt width")));
  }
  Value value = plain_number(zx_length(args) > 2 ? zx_get(args, 2) : zx_undefined());
  if (zxv_value_type(value) == ZXV_NUMBER) {
    type_error("cannot convert a number to BigInt");
  }
  return zxv_call2(engine, zxv_number(width), exact_integer(value));
}

static Value signed_integer(Value unused, Value args) {
  (void)unused;
  return cut_integer(ENGINE_BIGINT_SIGNED, args);
}

static Value unsigned_integer(Value unused, Value args) {
  (void)unused;
  return cut_integer(ENGINE_BIGINT_UNSIGNED, args);
}

static void add_big_statics(Value it) {
  Value big = zx_get(it, "constructor");
  METHOD(big, "asUintN", 2, unsigned_integer);
  METHOD(big, "asIntN", 2, signed_integer);
}

/* BODY gets the target of `new`, undefined for a call, and a list of the arguments. */
static void plain_constructor(Value it, Value body, const char *name, int length) {
  Value maker = call(ENGINE_WRAP, body, zx(3), zx(2), zx(1));
  named(maker, zx(name), length);
  zxv_define_property(
      maker, zx("prototype"),
      zx_props("value", it, "writable", 0, "enumerable", 0, "configurable", 0));
  hidden(it, zx("constructor"), maker);
}

/* Code reaches these functions only by naming a constructor. */
static void add_big_function(Value it) {
  plain_constructor(it, zxv_callback(make_integer), "BigInt", 1);
}

static void add_symbol_function(Value it) {
  plain_constructor(it, zxv_callback(make_symbol), "Symbol", 0);
}

/* The well-known symbols, Symbol.for and Symbol.keyFor. Code that names a well-known
 * one gets it directly. */
static void add_symbol_statics(Value it) {
  Value symbol = zx_get(it, "constructor");
  static const char *const names[] = {
      "asyncDispose", "asyncIterator", "dispose",  "hasInstance", "isConcatSpreadable",
      "iterator",     "match",         "matchAll", "metadata",    "replace",
      "search",       "species",       "split",    "toPrimitive", "toStringTag",
      "unscopables"};
  for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
    Value name = zx(names[i]);
    zxv_define_property(symbol, name, zx_props("value", symbol_key(name)));
  }
  METHOD(symbol, "for", 1, symbol_for);
  METHOD(symbol, "keyFor", 1, symbol_key_for);
}
