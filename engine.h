/* The engine's strict object operations, in the table order an importing
 * frontend supplies, and the ECMAScript conversions shared by the object
 * model adapters. Include common.h and number.h first. */
enum {
  ENGINE_GET,
  ENGINE_SET,
  ENGINE_HAS,
  ENGINE_OWN,
  ENGINE_KEYS,
  ENGINE_DEFINE,
  ENGINE_DELETE,
  ENGINE_PROTOTYPE,
  ENGINE_SET_PROTOTYPE,
  ENGINE_EXTENSIBLE,
  ENGINE_PREVENT,
  ENGINE_CALL,
  ENGINE_CONSTRUCT,
  ENGINE_IS_CONSTRUCTOR,
  ENGINE_COUNT
};

/* CreateListFromArrayLike reads every index through [[Get]]. Bound the
 * argument list for sparse and synthetic lengths before any index read. */
#define APPLIED_LIMIT 131072.0

static Value primitive_key;
static Value engine_get, engine_set, engine_has, engine_own, engine_keys, engine_define,
    engine_delete, engine_prototype, engine_set_prototype, engine_extensible,
    engine_prevent, engine_call, engine_construct, engine_is_constructor;

static void engine_install(Value operations, Value primitiveKey) {
  if (zx_length(operations) != ENGINE_COUNT) {
    type_error("the engine operation table is incomplete");
  }
  engine_get = zx_get(operations, ENGINE_GET);
  engine_set = zx_get(operations, ENGINE_SET);
  engine_has = zx_get(operations, ENGINE_HAS);
  engine_own = zx_get(operations, ENGINE_OWN);
  engine_keys = zx_get(operations, ENGINE_KEYS);
  engine_define = zx_get(operations, ENGINE_DEFINE);
  engine_delete = zx_get(operations, ENGINE_DELETE);
  engine_prototype = zx_get(operations, ENGINE_PROTOTYPE);
  engine_set_prototype = zx_get(operations, ENGINE_SET_PROTOTYPE);
  engine_extensible = zx_get(operations, ENGINE_EXTENSIBLE);
  engine_prevent = zx_get(operations, ENGINE_PREVENT);
  engine_call = zx_get(operations, ENGINE_CALL);
  engine_construct = zx_get(operations, ENGINE_CONSTRUCT);
  engine_is_constructor = zx_get(operations, ENGINE_IS_CONSTRUCTOR);
  primitive_key = primitiveKey;
}

static int callable(Value value) {
  return zxv_value_type(value) == ZXV_FUNCTION;
}

static int constructor(Value value) {
  return zx_truth(zxv_call1(engine_is_constructor, value));
}

static int symbol(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "Symbol");
}

/* ToPropertyKey: a symbol stays a symbol, every other primitive becomes
 * its string. Object keys convert with the string hint first. */
static Value property_key(Value input) {
  if (zxv_is_string(input)) {
    return input;
  }
  Value key = to_primitive(input, primitive_key, 1);
  return symbol(key) ? key : zx_text(key);
}

/* SameValue: NaN equals itself and the zeros differ. */
static int same_value(Value a, Value b) {
  if (zxv_is_number(a) && zxv_is_number(b)) {
    double x = zx_number(a), y = zx_number(b);
    if (x == 0 && y == 0) {
      return signbit(x) == signbit(y);
    }
    return x == y || (x != x && y != y);
  }
  return zxv_same(a, b);
}

static double to_length(Value input) {
  double length =
      zxv_is_number(input) ? zx_number(input) : to_number(input, primitive_key);
  if (!(length > 0)) {
    return 0;
  }
  length = trunc(length);
  return length > 9007199254740991.0 ? 9007199254740991.0 : length;
}

/* CreateListFromArrayLike; with keys_only, every element must be a string
 * or a symbol. */
static Value array_like_list(Value source, int keys_only) {
  if (!object(source)) {
    type_error("CreateListFromArrayLike called on non-object");
  }
  double length = to_length(zxv_call3(engine_get, source, zx("length"), source));
  if (length > APPLIED_LIMIT) {
    zxv_throw(zxv_range_error(zx("too many applied arguments")));
  }
  Value list = zx_array();
  for (double index = 0; index < length; index++) {
    Value item = zxv_call3(engine_get, source, zx_text(zx(index)), source);
    if (keys_only && !zxv_is_string(item) && !symbol(item)) {
      type_error("proxy ownKeys must list only strings and symbols");
    }
    zxv_append(list, item);
  }
  return list;
}
