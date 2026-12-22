#include <math.h>
#include <zx.h>
#include "../json/reader.h"
#include "common.h"
#include "number.h"

static Value namespace_value, primitive_key, raw_values, raw_get, raw_set;
static Value syntax_error, freeze_object, number_value, string_value;
static Value boolean_value, bigint_value;
static int installed;

static void data(Value target, Value key, Value value) {
  zxv_define_property(
      target, key,
      zx_props("value", value, "writable", 1, "enumerable", 1, "configurable", 1));
}

static int bigint(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "BigInt");
}

static int same_value(Value a, Value b) {
  if (zxv_is_number(a) && zxv_is_number(b) && zx_number(a) == 0 && zx_number(b) == 0) {
    return signbit(zx_number(a)) == signbit(zx_number(b));
  }
  return zxv_same(a, b);
}

static Value text_value(Value input) {
  Value value = to_primitive(input, primitive_key, 1);
  if (zxv_value_type(value) == ZXV_USERDATA &&
      zx_equal(zxv_userdata_class(value), "Symbol")) {
    type_error("Cannot convert Symbol to string");
  }
  if (zxv_is_number(value)) {
    return number_text(zx_number(value));
  }
  if (zxv_is_string(value)) {
    return value;
  }
  if (zxv_same(value, zx_undefined())) {
    return zx("undefined");
  }
  if (zxv_same(value, zx_null())) {
    return zx("null");
  }
  if (zxv_value_type(value) == ZXV_BOOLEAN) {
    return zx(zx_truth(value) ? "true" : "false");
  }
  /* BigInt conversion remains with that family's pending extraction. */
  return zx_text(value);
}

static Value probe(Value state, Value unused) {
  (void)unused;
  return zxv_call_receiver(zx_get(state, 0), zx_get(state, 1), zx_array());
}

/* Intrinsic valueOf performs an internal-slot test without observing a user
 * property. Subsequent Number/String conversion must observe user hooks. */
static Value unbox(Value value, int gap) {
  if (!object(value)) {
    return value;
  }
  Value methods = zx_list(number_value, string_value, boolean_value, bigint_value);
  for (int i = 0; i < (gap ? 2 : 4); i++) {
    Value outcome = zxv_protect(zxv_bind(probe, zx_list(zx_get(methods, i), value)));
    if (zx_truth(zx_get(outcome, 0))) {
      if (i == 0) {
        return zxv_number(to_number(value, primitive_key));
      }
      return i == 1 ? text_value(value) : zx_get(outcome, 1);
    }
  }
  return value;
}

static Value revive(Value holder, Value key, Value record, Value callback, int depth) {
  if (depth > 513) {
    zxv_throw(zxv_range_error(zx("JSON reviver nesting exceeds 512")));
  }
  Value value = zxv_get(holder, key);
  Value info = zxv_is_array(record) && same_value(zx_get(record, 0), value)
                   ? zx_get(record, 1)
                   : zx_undefined();
  if (object(value)) {
    int array = zxv_is_array(value);
    Value keys = array ? zx_undefined() : zxv_keys(value);
    double length = array ? zx_number(zx_get(value, "length")) : zxv_length(keys);
    for (double i = 0; i < length; i++) {
      Value child = array ? number_text(i) : zx_get(keys, i);
      Value next =
          revive(value, child, object(info) ? zxv_get(info, child) : zx_undefined(),
                 callback, depth + 1);
      if (zxv_same(next, zx_undefined())) {
        zxv_delete_property(value, child);
      } else {
        data(value, child, next);
      }
    }
  }
  Value context = zx_object();
  if (zxv_is_string(info)) {
    data(context, zx("source"), info);
  }
  return zxv_call_receiver(callback, holder, zx_list(key, value, context));
}

static Value parse(Value unused, Value args) {
  (void)unused;
  Value text = text_value(zx_get(args, 0));
  Value callback = zx_get(args, 1);
  ZxJsonReadOptions options = zx_json_read_defaults();
  options.retain_source = zxv_value_type(callback) == ZXV_FUNCTION;
  ZxJsonRead result = zx_json_read(text, &options);
  if (result.diagnostic.code != ZX_JSON_OK) {
    zxv_throw(zxv_call1(syntax_error, zx("invalid JSON")));
  }
  if (!options.retain_source) {
    return result.value;
  }
  Value holder = zx_object();
  data(holder, zx(""), result.value);
  return revive(holder, zx(""), result.record, callback, 0);
}

static Value raw_json(Value unused, Value args) {
  (void)unused;
  Value text = text_value(zx_get(args, 0));
  double length = zxv_length(text);
  double first = zxv_char_code(text, 0), last = zxv_char_code(text, length - 1);
  if (!length || zx_json_scan_space(first) || zx_json_scan_space(last) ||
      first == '{' || first == '[' || zx_json_scan(text).code != ZX_JSON_OK) {
    zxv_throw(zxv_call1(syntax_error, zx("expected a raw JSON primitive")));
  }
  Value result = zx_object();
  zxv_set_prototype(result, zx_null());
  data(result, zx("rawJSON"), text);
  zxv_call1(freeze_object, result);
  zxv_call_receiver(raw_set, raw_values, zx_list(result, text));
  return result;
}

static Value is_raw_json(Value unused, Value args) {
  (void)unused;
  return zx_bool(
      zxv_is_string(zxv_call_receiver(raw_get, raw_values, zx_list(zx_get(args, 0)))));
}

static void quote(ZxRope *out, Value text) {
  zx_rope_append(out, zx("\""));
  double length = zxv_length(text);
  int bytes = zxv_is_bytes(text);
  for (double i = 0; i < length; i++) {
    unsigned c = (unsigned)zxv_char_code(text, i);
    if (bytes && c > 127) {
      /* A byte string that were text would have arrived as text. */
      zxv_throw(zxv_type_error(
          zx("JSON holds text; pass bytes that are not UTF-8 as an array of numbers")));
    }
    const char *escape = c == 8    ? "\\b"
                         : c == 9  ? "\\t"
                         : c == 10 ? "\\n"
                         : c == 12 ? "\\f"
                         : c == 13 ? "\\r"
                         : c == 34 ? "\\\""
                         : c == 92 ? "\\\\"
                                   : (const char *)0;
    if (escape) {
      zx_rope_append(out, zx(escape));
    } else if (c < 32 || (c >= 0xd800 && c <= 0xdfff &&
                          !(c < 0xdc00 && i + 1 < length &&
                            zxv_char_code(text, i + 1) >= 0xdc00 &&
                            zxv_char_code(text, i + 1) <= 0xdfff))) {
      const char *hex = "0123456789abcdef";
      zx_rope_append(out, zx("\\u"));
      for (int shift = 12; shift >= 0; shift -= 4) {
        zx_rope_append(out, zxv_char(hex[(c >> shift) & 15]));
      }
    } else {
      zx_rope_append(out, zxv_char(c));
      if (c >= 0xd800 && c < 0xdc00) {
        zx_rope_append(out, zxv_char((unsigned)zxv_char_code(text, ++i)));
      }
    }
  }
  zx_rope_append(out, zx("\""));
}

typedef struct {
  ZxRope out;
  Value replacer, keys, gap, stack;
} Writer;

static Value property(Writer *w, Value holder, Value key) {
  Value value = zxv_get(holder, key);
  if (object(value) || bigint(value)) {
    Value method = zx_get(value, "toJSON");
    if (zxv_value_type(method) == ZXV_FUNCTION) {
      value = zxv_call_receiver(method, value, zx_list(key));
    }
  }
  if (zxv_value_type(w->replacer) == ZXV_FUNCTION) {
    value = zxv_call_receiver(w->replacer, holder, zx_list(key, value));
  }
  value = unbox(value, 0);
  if (bigint(value)) {
    type_error("cannot serialize a BigInt as JSON");
  }
  if (zxv_value_type(value) == ZXV_FUNCTION ||
      (zxv_value_type(value) == ZXV_USERDATA &&
       zx_equal(zxv_userdata_class(value), "Symbol"))) {
    return zx_undefined();
  }
  return value;
}

static void indent(Writer *w, int depth) {
  if (zxv_length(w->gap)) {
    zx_rope_append(&w->out, zx("\n"));
    for (int i = 0; i < depth; i++) {
      zx_rope_append(&w->out, w->gap);
    }
  }
}

static void write_value(Writer *w, Value value, int depth) {
  Value raw = zxv_call_receiver(raw_get, raw_values, zx_list(value));
  if (zxv_is_string(raw)) {
    zx_rope_append(&w->out, raw);
  } else if (zxv_is_string(value)) {
    quote(&w->out, value);
  } else if (!object(value)) {
    zx_rope_append(&w->out, zxv_is_number(value) && !isfinite(zx_number(value))
                                ? zx("null")
                                : text_value(value));
  } else {
    if (depth >= 512) {
      zxv_throw(zxv_range_error(zx("JSON nesting exceeds 512")));
    }
    for (int i = 0; i < depth; i++) {
      if (zxv_same(zx_get(w->stack, i), value)) {
        type_error("cyclic JSON value");
      }
    }
    zx_set(w->stack, depth, value);
    int array = zxv_is_array(value), count = 0;
    Value keys = array                   ? zx_undefined()
                 : zxv_is_array(w->keys) ? w->keys
                                         : zxv_keys(value);
    double length = array ? zx_number(zx_get(value, "length")) : zxv_length(keys);
    zx_rope_append(&w->out, zx(array ? "[" : "{"));
    for (double i = 0; i < length; i++) {
      Value key = array ? number_text(i) : zx_get(keys, i);
      Value child = property(w, value, key);
      if (zxv_same(child, zx_undefined())) {
        if (!array) {
          continue;
        }
        child = zx_null();
      }
      if (count++) {
        zx_rope_append(&w->out, zx(","));
      }
      indent(w, depth + 1);
      if (!array) {
        quote(&w->out, key);
        zx_rope_append(&w->out, zx(zxv_length(w->gap) ? ": " : ":"));
      }
      write_value(w, child, depth + 1);
    }
    if (count) {
      indent(w, depth);
    }
    zx_rope_append(&w->out, zx(array ? "]" : "}"));
    zx_set(w->stack, depth, zx_undefined());
  }
}

static Value stringify(Value unused, Value args) {
  (void)unused;
  Writer w;
  zx_rope_init(&w.out);
  w.replacer = zx_get(args, 1);
  w.keys = zx_undefined();
  w.stack = zx_array();
  if (zxv_is_array(w.replacer)) {
    w.keys = zx_array();
    double length = zx_number(zx_get(w.replacer, "length"));
    for (double i = 0; i < length; i++) {
      Value item = zx_get(w.replacer, i);
      if (!zxv_is_string(item) && !zxv_is_number(item)) {
        if (!object(item)) {
          continue;
        }
        Value a = zxv_protect(zxv_bind(probe, zx_list(number_value, item)));
        Value b = zxv_protect(zxv_bind(probe, zx_list(string_value, item)));
        if (!zx_truth(zx_get(a, 0)) && !zx_truth(zx_get(b, 0))) {
          continue;
        }
      }
      Value key = text_value(item);
      int seen = 0;
      for (double j = 0; j < zxv_length(w.keys); j++) {
        seen |= zxv_same(zx_get(w.keys, j), key);
      }
      if (!seen) {
        zx_set(w.keys, zxv_length(w.keys), key);
      }
    }
    w.replacer = zx_undefined();
  }
  Value space = unbox(zx_get(args, 2), 1);
  w.gap = zx("");
  if (zxv_is_string(space)) {
    w.gap = zx_json_span(space, 0, fmin(10, zxv_length(space)));
  } else if (zxv_is_number(space)) {
    double width = floor(fmin(10, zx_number(space)));
    for (int i = 0; i < width; i++) {
      w.gap = zxv_concat(w.gap, zx(" "));
    }
  }
  Value holder = zx_object();
  data(holder, zx(""), zx_get(args, 0));
  Value value = property(&w, holder, zx(""));
  if (zxv_same(value, zx_undefined())) {
    return value;
  }
  write_value(&w, value, 0);
  return zx_rope_build(&w.out);
}

static void installJSON(Value primitiveKey, Value tag, Value syntaxError, Value freeze,
                        Value numberValue, Value stringValue, Value booleanValue,
                        Value bigintValue, Value rawRegistry) {
  if (installed) {
    return;
  }
  primitive_key = primitiveKey;
  syntax_error = syntaxError;
  freeze_object = freeze;
  number_value = numberValue;
  string_value = stringValue;
  boolean_value = booleanValue;
  bigint_value = bigintValue;
  raw_values = rawRegistry;
  raw_get = zx_get(raw_values, "get");
  raw_set = zx_get(raw_values, "set");
  zxv_define_property(namespace_value, tag,
                      zx_props("value", "JSON", "configurable", 1));
  define_method(namespace_value, "parse", 2, zxv_bind_method(parse, zx_undefined()));
  define_method(namespace_value, "stringify", 3,
                zxv_bind_method(stringify, zx_undefined()));
  define_method(namespace_value, "rawJSON", 1,
                zxv_bind_method(raw_json, zx_undefined()));
  define_method(namespace_value, "isRawJSON", 1,
                zxv_bind_method(is_raw_json, zx_undefined()));
  installed = 1;
}

static Value getJSON(void) {
  return namespace_value;
}

/* Frontends can select these exports for C's explicit JSON value operations.
 * The bodies never call a runner JSON builtin or mutable JSON methods. */
static Value stringifyValue(Value value) {
  return stringify(zx_undefined(), zx_list(value));
}

static Value parseSafe(Value text) {
  if (zxv_value_type(text) != ZXV_STRING) {
    type_error("JSON parsing requires a string");
  }
  ZxJsonReadOptions options = zx_json_read_defaults();
  ZxJsonRead result = zx_json_read(text, &options);
  int ok = result.diagnostic.code == ZX_JSON_OK;
  Value error = zx("");
  if (!ok) {
    error = zxv_concat(zx(zx_json_scan_code(result.diagnostic.code)), zx(" at "));
    error = zxv_concat(error, number_text(result.diagnostic.offset));
  }
  return zx_props("ok", zx_bool(ok), "value", result.value, "error", error);
}

static void zx_module_init(void) {
  namespace_value = zx_object();
  zxv_export("installJSON", zxv_callback(installJSON));
  zxv_export("getJSON", zxv_callback(getJSON));
  zxv_export("stringifyValue", zxv_callback(stringifyValue));
  zxv_export("parseSafe", zxv_callback(parseSafe));
}
