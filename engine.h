/* The engine's strict object operations, and the ECMAScript conversions shared by the
 * object model adapters. Include common.h, builtins.h and number.h first. */

/* CreateListFromArrayLike reads every index through [[Get]]. Bound the
 * argument list for sparse and synthetic lengths before any index read. */
#define APPLIED_LIMIT 131072.0

static Value primitive_key;
static Value engine_get, engine_set, engine_has, engine_own, engine_keys, engine_define,
    engine_delete, engine_prototype, engine_set_prototype, engine_extensible,
    engine_prevent, engine_call, engine_construct, engine_is_constructor;

static void engine_install(void) {
  engine_get = ENGINE_GET;
  engine_set = ENGINE_SET;
  engine_has = ENGINE_HAS;
  engine_own = ENGINE_OWN;
  engine_keys = ENGINE_KEYS;
  engine_define = ENGINE_DEFINE;
  engine_delete = ENGINE_DELETE;
  engine_prototype = ENGINE_PROTOTYPE;
  engine_set_prototype = ENGINE_SET_PROTOTYPE;
  engine_extensible = ENGINE_EXTENSIBLE;
  engine_prevent = ENGINE_PREVENT;
  engine_call = ENGINE_CALL;
  engine_construct = ENGINE_CONSTRUCT;
  engine_is_constructor = ENGINE_IS_CONSTRUCTOR;
  primitive_key = WELL_KNOWN("toPrimitive");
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
