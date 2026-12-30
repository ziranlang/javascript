/* Node.js v22.23.5 lib/internal/util/inspect.js, ported to portable ZX values.
 * Copyright Node.js contributors. MIT license in LICENSE.node. */
#include <zx.h>
#include <stdio.h>
#include "common.h"
#include "number.h"

static Value console_object, descriptor, parse_integer, parse_float, primitive;

static int branded(Value value, const char *name) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), name);
}

static Value numeric(double value) {
  return value == 0 && signbit(value) ? zx("-0") : number_text(value);
}

static Value quoted(Value text) {
  int quote = '\'';
  if (zxv_find(text, zx("'"), 0) >= 0) {
    if (zxv_find(text, zx("\""), 0) < 0) {
      quote = '"';
    } else if (zxv_find(text, zx("`"), 0) < 0 && zxv_find(text, zx("${"), 0) < 0) {
      quote = '`';
    }
  }
  Value parts = zx_list(zxv_char(quote));
  int start = 0, length = zx_length(text);
  int end = length > 10000 ? 10000 : length;
  for (int i = 0; i < end; i++) {
    int c = zx_char_code(text, i);
    Value escape;
    if (c == quote || c == '\\') {
      escape = zx_join("\\", zxv_char(c));
    } else if (c >= 8 && c <= 13) {
      escape = zx_join("\\", zxv_char("btnvfr"[c - 8]));
    } else if (c < 32 || (c >= 127 && c <= 159)) {
      const char *hex = "0123456789ABCDEF";
      escape = zx_join("\\x", zxv_char(hex[c / 16]), zxv_char(hex[c % 16]));
    } else {
      continue;
    }
    zxv_append(parts, zxv_units(text, start, i - start));
    zxv_append(parts, escape);
    start = i + 1;
  }
  zxv_append(parts, zxv_units(text, start, end - start));
  zxv_append(parts, zxv_char(quote));
  if (length > end) {
    zxv_append(parts,
               zx_join("... ", number_text(length - end),
                       length - end == 1 ? " more character" : " more characters"));
  }
  return zxv_join_items(parts, zx(""));
}

static Value key_text(Value key) {
  if (!zxv_is_string(key)) {
    return zx_join("[", zx_text(key), "]");
  }
  if (zx_equal(key, "__proto__")) {
    return zx("['__proto__']");
  }
  if (!zx_length(key)) {
    return quoted(key);
  }
  for (int i = 0; i < zx_length(key); i++) {
    int c = zx_char_code(key, i);
    if (!(c == '_' || c == '$' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (i && c >= '0' && c <= '9'))) {
      return quoted(key);
    }
  }
  return key;
}

static Value spaces(int n) {
  return zxv_repeat(zx(" "), n);
}

/* Node groups arrays with more than six entries by estimated aspect ratio. */
static Value group(Value items, int indent, int numeric_only, int count) {
  int width = 0, total = 0;
  for (int i = 0; i < count; i++) {
    int n = zx_length(zx_get(items, i)) + 2;
    total += n;
    if (n > width) {
      width = n;
    }
  }
  if (width * 3 + indent >= 80 || (total <= 5 * width && width > 8)) {
    return items;
  }
  double bias = width - 3 - sqrt(width - total / zx_length(items));
  if (bias < 1) {
    bias = 1;
  }
  int cols = (int)(sqrt(2.5 * count / bias) + 0.5);
  if (cols > 12) {
    cols = 12;
  }
  if (cols * width > 80 - indent) {
    cols = (80 - indent) / width;
  }
  if (cols < 2) {
    return items;
  }
  int sizes[12] = {0};
  for (int i = 0; i < count; i++) {
    int n = zx_length(zx_get(items, i));
    if (n > sizes[i % cols]) {
      sizes[i % cols] = n;
    }
  }
  Value rows = zx_array();
  for (int i = 0; i < count; i += cols) {
    Value row = zx("");
    for (int j = 0; j < cols && i + j < count; j++) {
      Value item = zx_get(items, i + j);
      Value padding = spaces(sizes[j] - zx_length(item));
      int more = j + 1 < cols && i + j + 1 < count;
      if (numeric_only) {
        row = zx_join(row, padding, item, more ? ", " : "");
      } else {
        row = more ? zx_join(row, item, ", ", padding) : zx_join(row, item);
      }
    }
    zxv_append(rows, row);
  }
  if (count < zx_length(items)) {
    zxv_append(rows, zx_get(items, count));
  }
  return rows;
}

/* How the parts of an object come together: BASE stands before the braces, or alone
 * when there is nothing to list. */
typedef struct {
  Value constructor, tag, base, open, close, items;
  int listed, numbers;
} Shape;

typedef struct {
  Value path, refs;
  int limit, hidden, cell; /* a cell of a table lists three items */
} Inspection;

static Value inspect(const Inspection *how, Value value, int depth);

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static Value own_property(Value value, Value key) {
  return zxv_call2(descriptor, value, key);
}

static Value parent_of(Value value) {
  return zxv_call1(ENGINE_PROTOTYPE, value);
}

static int inherits(Value value, Value parent) {
  for (value = parent_of(value); object(value); value = parent_of(value)) {
    if (zxv_same(value, parent)) {
      return 1;
    }
  }
  return 0;
}

/* The name of the class that made VALUE, or null for an object without parents. */
static Value constructor_name(Value value) {
  for (Value at = value; object(at); at = parent_of(at)) {
    Value property = own_property(at, zx("constructor"));
    if (!zx_truth(property)) {
      continue;
    }
    Value made = zx_get(property, "value");
    if (callable(made) && zxv_is_string(zx_get(made, "name")) &&
        zx_length(zx_get(made, "name")) && inherits(value, zx_get(made, "prototype"))) {
      return zx_get(made, "name");
    }
  }
  return object(parent_of(value)) ? zx("Object <[Object: null prototype] {}>")
                                  : zx_null();
}

static Value shape_prefix(const Shape *shape, const char *fallback, Value size) {
  int tagged = zx_length(shape->tag) > 0;
  if (zxv_same(shape->constructor, zx_null())) {
    Value text = zx_join("[", fallback, size, ": null prototype] ");
    return tagged && !zx_equal(shape->tag, fallback)
               ? zx_join(text, "[", shape->tag, "] ")
               : text;
  }
  return tagged && !zxv_equal(shape->tag, shape->constructor)
             ? zx_join(shape->constructor, size, " [", shape->tag, "] ")
             : zx_join(shape->constructor, size, " ");
}

static Value sized_prefix(const Shape *shape, const char *fallback, int size) {
  return shape_prefix(shape, fallback, zx_join("(", number_text(size), ")"));
}

/* Whether a function that can only construct is one of the language itself, which Node
 * shows as a function and not as a class. */
static int language_name(Value name) {
  static const char *const names[] = {
      "Object",
      "Function",
      "Array",
      "Map",
      "Set",
      "WeakMap",
      "WeakSet",
      "WeakRef",
      "Promise",
      "Date",
      "RegExp",
      "String",
      "Number",
      "Boolean",
      "Symbol",
      "BigInt",
      "Proxy",
      "Iterator",
      "Error",
      "EvalError",
      "RangeError",
      "ReferenceError",
      "SyntaxError",
      "TypeError",
      "URIError",
      "AggregateError",
      "SuppressedError",
      "ArrayBuffer",
      "SharedArrayBuffer",
      "DataView",
      "Int8Array",
      "Uint8Array",
      "Uint8ClampedArray",
      "Int16Array",
      "Uint16Array",
      "Int32Array",
      "Uint32Array",
      "Float16Array",
      "Float32Array",
      "Float64Array",
      "BigInt64Array",
      "BigUint64Array",
      "FinalizationRegistry",
      "DisposableStack",
      "AsyncDisposableStack",
  };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (zx_equal(name, names[i])) {
      return 1;
    }
  }
  return 0;
}

static Value function_text(Value value, const Shape *shape) {
  Value name = zx_get(value, "name"), maker = shape->constructor;
  int nobody = zxv_same(maker, zx_null());
  if (!zxv_is_string(name)) {
    name = zx("");
  }
  Value prototype = own_property(value, zx("prototype"));
  Value text;
  if (zx_truth(prototype) && !zx_truth(zx_get(prototype, "writable")) &&
      !language_name(name)) {
    text = zx_join("[class ", zx_length(name) ? name : zx("(anonymous)"));
    if (!nobody && !zx_equal(maker, "Function")) {
      text = zx_join(text, " [", maker, "]");
    }
    if (nobody) {
      return zx_join(text, " extends [null prototype]]");
    }
    Value parent = zx_get(parent_of(value), "name");
    return zx_truth(parent) ? zx_join(text, " extends ", parent, "]")
                            : zx_join(text, "]");
  }
  int special = !nobody && zxv_index(zx_list("GeneratorFunction", "AsyncFunction",
                                             "AsyncGeneratorFunction"),
                                     maker, 0) >= 0;
  Value type = special ? maker : zx("Function");
  text = zx_join("[", type, nobody ? " (null prototype)" : "");
  text =
      zx_length(name) ? zx_join(text, ": ", name, "]") : zx_join(text, " (anonymous)]");
  if (!nobody && !zxv_equal(maker, type)) {
    text = zx_join(text, " ", maker);
  }
  return zx_length(shape->tag) && !zxv_equal(shape->tag, maker)
             ? zx_join(text, " [", shape->tag, "]")
             : text;
}

/* The stack begins with the name of the error, which a class of its own seldom sets. */
static Value error_text(Value value, const Shape *shape, int depth) {
  Value stack = zx_get(value, "stack"), name = zx_get(value, "name");
  Value message = zx_get(value, "message");
  name = missing(name) ? zx("Error") : zx_text(name);
  if (!zx_truth(stack)) {
    stack = zx_truth(message) ? zx_join(name, ": ", zx_text(message)) : name;
  }
  stack = zx_text(stack);
  int length = zx_length(name);
  int next = zx_length(stack) > length ? zx_char_code(stack, length) : ':';
  if (zxv_ends_with(name, zx("Error")) && zxv_starts_with(stack, name) &&
      (next == ':' || next == '\n')) {
    Value prefix = shape_prefix(shape, "Error", zx(""));
    prefix = zxv_units(prefix, 0, zx_length(prefix) - 1);
    if (!zxv_equal(name, prefix)) {
      Value rest = zxv_units_after(stack, length);
      stack = zxv_find(prefix, name, 0) >= 0 ? zx_join(prefix, rest)
                                             : zx_join(prefix, " [", name, "]", rest);
    }
  }
  int after = zx_truth(message) ? (int)zxv_find(stack, zx_text(message), 0) : -1;
  if (after >= 0) {
    after += zx_length(zx_text(message));
  }
  if (zxv_find(stack, zx("\n    at"), after < 0 ? 0 : after) < 0) {
    stack = zx_join("[", stack, "]");
  }
  return depth ? zxv_replace_all(stack, zx("\n"), zx_join("\n", spaces(depth * 2)))
               : stack;
}

/* The primitive in a wrapper such as Object(1), or undefined for any other object. */
static Value boxed_text(Value value, const Shape *shape) {
  static const char *const names[] = {"String", "Number", "Boolean", "BigInt",
                                      "Symbol"};
  static const int kinds[] = {2, 32, 177, 114, 128};
  for (int i = 0; i < 5; i++) {
    if (!zxv_boxed_is(value, kinds[i])) {
      continue;
    }
    Value inner = zxv_boxed_value(value), text = zx_join("[", names[i]);
    if (!zx_equal(shape->constructor, names[i])) {
      text = zxv_same(shape->constructor, zx_null())
                 ? zx_join(text, " (null prototype)")
                 : zx_join(text, " (", shape->constructor, ")");
    }
    Inspection plain = {zx_array(), zx_array(), 0, 0};
    text = zx_join(text, ": ", inspect(&plain, inner, 0), "]");
    return zx_length(shape->tag) && !zxv_equal(shape->tag, shape->constructor)
               ? zx_join(text, " [", shape->tag, "]")
               : text;
  }
  return zx_undefined();
}

static Value buffer_contents(Value buffer) {
  Value bytes = zxv_new_bytes(buffer), parts = zx_array();
  int length = zx_length(bytes);
  for (int i = 0; i < length && i < 50; i++) {
    static const char digits[] = "0123456789abcdef";
    int byte = (int)zx_number(zx_get(bytes, i));
    zxv_append(parts,
               zxv_concat(zxv_char(digits[byte >> 4]), zxv_char(digits[byte & 15])));
  }
  Value text = zxv_join_items(parts, zx(" "));
  if (length > 50) {
    text = zx_join(text, " ... ", number_text(length - 50),
                   length == 51 ? " more byte" : " more bytes");
  }
  return zx_join("[Uint8Contents]: <", text, ">");
}

static void add_named(const Inspection *how, Shape *shape, Value value,
                      const char *name, int depth) {
  zxv_append(shape->items,
             zx_join("[", name, "]: ", inspect(how, zx_get(value, name), depth + 1)));
}

/* A run of missing elements counts as one item. */
static void add_elements(const Inspection *how, Shape *shape, Value value, int length,
                         int depth) {
  int shown = 0, i = 0, most = how->cell ? 3 : 100;
  for (; i < length && shown < most; shown++) {
    Value property = own_property(value, number_text(i));
    if (!zx_truth(property)) {
      int start = i++;
      while (i < length && !zx_truth(own_property(value, number_text(i)))) {
        i++;
      }
      zxv_append(shape->items,
                 zx_join("<", number_text(i - start),
                         i - start == 1 ? " empty item>" : " empty items>"));
      shape->numbers = 0;
      continue;
    }
    int getter = zx_truth(zx_get(property, "get"));
    int setter = zx_truth(zx_get(property, "set"));
    Value item = zx_get(property, "value");
    shape->numbers &= zxv_is_number(item) || branded(item, "BigInt");
    zxv_append(shape->items, getter   ? zx(setter ? "[Getter/Setter]" : "[Getter]")
                             : setter ? zx("[Setter]")
                                      : inspect(how, item, depth + 1));
    i++;
  }
  shape->listed = zx_length(shape->items);
  if (i < length) {
    zxv_append(shape->items, zx_join("... ", number_text(length - i),
                                     length - i == 1 ? " more item" : " more items"));
  }
}

static void add_entries(const Inspection *how, Shape *shape, Value value, int map,
                        int size, int depth) {
  Value iterator = zx_method(value, "entries");
  for (int i = 0; i < size && i < 100; i++) {
    Value pair = zx_get(zx_method(iterator, "next"), "value");
    Value item = inspect(how, zx_get(pair, 1), depth + 1);
    if (map) {
      item = zx_join(inspect(how, zx_get(pair, 0), depth + 1), " => ", item);
    }
    zxv_append(shape->items, item);
  }
  if (size > 100) {
    zxv_append(shape->items, zx_join("... ", number_text(size - 100),
                                     size == 101 ? " more item" : " more items"));
  }
}

static void add_property(const Inspection *how, Shape *shape, Value value, Value key,
                         int depth) {
  Value property = own_property(value, key);
  if (!zx_truth(property)) {
    return;
  }
  Value prefix = zx_truth(zx_get(property, "enumerable"))
                     ? zx_join(key_text(key), ": ")
                     : zx_join("[", zx_text(key), "]: ");
  int getter = zx_truth(zx_get(property, "get"));
  int setter = zx_truth(zx_get(property, "set"));
  Value text = getter   ? zx(setter ? "[Getter/Setter]" : "[Getter]")
               : setter ? zx("[Setter]")
                        : inspect(how, zx_get(property, "value"), depth + 1);
  zxv_append(shape->items, zx_join(prefix, text));
}

static int index_key(Value key) {
  int first = zxv_is_string(key) && zx_length(key) ? zx_char_code(key, 0) : 0;
  return first >= '0' && first <= '9';
}

/* The properties that are listed by name. An error's text already has some of them. */
static Value listed_keys(const Inspection *how, const Shape *shape, Value value,
                         int indexed, int error) {
  Value keys = zxv_property_keys(value), listed = zx_array();
  int start = 0;
  if (indexed) {
    /* Keys that are indexes come first. */
    start = zx_length(keys);
    while (start && !index_key(zx_get(keys, start - 1))) {
      start--;
    }
  }
  for (int i = start; i < zx_length(keys); i++) {
    Value key = zx_get(keys, i), property = own_property(value, key);
    int shown = zx_truth(property) && zx_truth(zx_get(property, "enumerable"));
    if (error && zxv_is_string(key)) {
      if (zx_equal(key, "name") || zx_equal(key, "message") || zx_equal(key, "stack")) {
        shown = shown && zxv_find(shape->base, zx_text(zx_get(value, key)), 0) < 0;
      } else {
        shown |= zx_equal(key, "cause") || zx_equal(key, "errors");
      }
    } else if (how->hidden && !indexed && zx_truth(property)) {
      shown = 1;
    }
    if (shown) {
      zxv_append(listed, key);
    }
  }
  return listed;
}

/* The arguments of a function: `callee` can't be read. */
static int arguments_list(Value value) {
  Value callee = own_property(value, zx("callee"));
  return zx_truth(callee) && zx_truth(zx_get(callee, "get")) &&
         zx_truth(own_property(value, WELL_KNOWN("iterator")));
}

static Value circular_mark(const Inspection *how, Value value, Value frame) {
  Value id = zx_get(frame, 1);
  if (!zx_truth(id)) {
    int at = (int)zxv_index(how->refs, value, 0);
    if (at < 0) {
      at = zx_length(how->refs);
      zxv_append(how->refs, value);
    }
    id = number_text(at + 1);
    zx_set(frame, 1, id);
  }
  return zx_join("[Circular *", id, "]");
}

static Value inspect_value(Value value) {
  Inspection how = {zx_array(), zx_array(), 2, 0, 0};
  return inspect(&how, value, 0);
}

/* What the object says about itself, as decimal and date libraries do. */
static Value custom_text(const Inspection *how, Value value, int depth) {
  Value method =
      zx_get(value, zxv_call1(ENGINE_SYMBOL_FOR, zx("nodejs.util.inspect.custom")));
  if (!callable(method)) {
    return zx_undefined();
  }
  Value result = zxv_call_receiver(
      method, value,
      zx_list(how->limit - depth, zx_object(), zxv_callback(inspect_value)));
  if (zxv_same(result, value)) {
    return zx_undefined();
  }
  if (!object(result)) {
    return zx_text(result);
  }
  return inspect(how, result, depth);
}

static Value shape_text(const Inspection *how, const Shape *shape, int array,
                        int depth) {
  Value frame = zx_get(how->path, depth), open = shape->open, items = shape->items;
  Value base = shape->base;
  if (zx_truth(zx_get(frame, 1))) {
    Value mark = zx_join("<ref *", zx_get(frame, 1), "> ");
    if (zx_length(base)) {
      base = zx_join(mark, base);
    } else {
      open = zx_join(mark, open);
    }
  }
  int indent = depth * 2, spare = zx_length(base) ? 1 : 0;
  if (spare) {
    open = zx_join(base, " ", open);
  }
  Value rows = array && zx_length(items) > 6
                   ? group(items, indent, shape->numbers, shape->listed)
                   : items;
  Value line = zx_join(open, " ", zxv_join_items(rows, zx(", ")), " ", shape->close);
  if (zxv_same(rows, items) && zx_length(line) - spare + indent + 9 <= 80 &&
      zxv_find(line, zx("\n"), 0) < 0 && zx_length(how->path) - depth <= 3) {
    return line;
  }
  Value pad = spaces(indent);
  return zx_join(open, "\n", pad, "  ", zxv_join_items(rows, zx_join(",\n", pad, "  ")),
                 "\n", pad, shape->close);
}

/* Each active frame of the path holds a value and its optional circular reference
 * number. Completed siblings leave the path, so shared children print normally. */
static Value inspect(const Inspection *how, Value value, int depth) {
  int kind = zxv_value_type(value);
  if (kind == ZXV_STRING) {
    return quoted(value);
  }
  if (kind == ZXV_NUMBER) {
    return numeric(zx_number(value));
  }
  if (branded(value, "BigInt")) {
    return zx_join(zx_text(value), "n");
  }
  if (!object(value)) {
    return zx_text(value);
  }
  for (int i = 0; i < depth; i++) {
    Value frame = zx_get(how->path, i);
    if (zxv_same(value, zx_get(frame, 0))) {
      return circular_mark(how, value, frame);
    }
  }
  Value custom = custom_text(how, value, depth);
  if (!missing(custom)) {
    return custom;
  }
  Shape shape = {
      constructor_name(value), zx(""), zx(""), zx("{"), zx("}"), zx_array(), 0, 1};
  Value tag_key = WELL_KNOWN("toStringTag"), tag = zx_get(value, tag_key);
  Value own_tag = own_property(value, tag_key);
  if (zxv_is_string(tag) &&
      !(zx_truth(own_tag) &&
        (how->hidden || zx_truth(zx_get(own_tag, "enumerable"))))) {
    shape.tag = tag;
  }
  Value state = kind == ZXV_OBJECT ? zxv_call1(ENGINE_STATE_NAME, value) : zx("");
  int array = kind == ZXV_ARRAY, bytes = branded(value, "TypedArray");
  int map = branded(value, "Map"), set = branded(value, "Set");
  int buffer = branded(value, "ArrayBuffer"), view = branded(value, "DataView");
  int weak = branded(value, "WeakMap") || branded(value, "WeakSet");
  int error = 0, indexed = array || bytes;
  int size = indexed      ? zx_length(value)
             : map || set ? (int)zx_number(zx_get(value, "size"))
                          : 0;
  int special =
      buffer || view || weak || kind == ZXV_PROMISE || branded(value, "Promise");
  if (indexed) {
    int plain = array && zx_equal(shape.constructor, "Array") && !zx_length(shape.tag);
    Value name = bytes ? tag : zx("Array");
    char *fallback = zxv_utf8(name);
    shape.open = plain ? zx("[") : zx_join(sized_prefix(&shape, fallback, size), "[");
    free(fallback);
    shape.close = zx("]");
  } else if (map || set) {
    shape.open = zx_join(sized_prefix(&shape, map ? "Map" : "Set", size), "{");
  } else if (kind == ZXV_FUNCTION) {
    shape.base = function_text(value, &shape);
  } else if (zx_equal(state, "RegExp") || zx_equal(state, "Date")) {
    int date = zx_equal(state, "Date");
    double time = date ? zx_number(zx_method(value, "getTime")) : NAN;
    shape.base =
        time == time ? zx_method(value, "toISOString") : zx_method(value, "toString");
    /* A program that never asks for a pattern's class has a parent without it. */
    int unnamed = !date && zx_equal(shape.constructor, "Object") &&
                  !zx_truth(own_property(parent_of(value), zx("constructor")));
    if (!unnamed && !zxv_equal(shape.constructor, state)) {
      shape.base =
          zx_join(shape_prefix(&shape, date ? "Date" : "RegExp", zx("")), shape.base);
    }
  } else if (zx_truth(zxv_call1(ENGINE_IS_ERROR, value))) {
    error = 1;
    shape.base = error_text(value, &shape, depth);
  } else if (special) {
    shape.open = zx_join(shape_prefix(&shape, "Object", zx("")), "{");
  } else {
    Value boxed = boxed_text(value, &shape);
    if (!missing(boxed)) {
      shape.base = boxed;
      indexed = zxv_boxed_is(value, 2);
    } else if (arguments_list(value)) {
      shape.open = zx("[Arguments] {");
    } else if (!zx_equal(shape.constructor, "Object") || zx_length(shape.tag)) {
      shape.open = zx_join(shape_prefix(&shape, "Object", zx("")), "{");
    }
  }
  Value keys = listed_keys(how, &shape, value, indexed, error);
  int more = array && how->hidden;
  if (!size && !special && !more && !zx_length(keys)) {
    return zx_length(shape.base) ? shape.base : zx_join(shape.open, shape.close);
  }
  if (depth > how->limit) {
    Value name = shape_prefix(&shape, array ? "Array" : "Object", zx(""));
    return zx_join("[", zxv_units(name, 0, zx_length(name) - 1), "]");
  }
  zx_set(how->path, depth, zx_list(value, zx_undefined()));
  zx_set(how->path, "length", depth + 1);
  if (array || bytes) {
    add_elements(how, &shape, value, size, depth);
  } else if (map || set) {
    add_entries(how, &shape, value, map, size, depth);
  } else if (buffer) {
    zxv_append(shape.items, buffer_contents(value));
    add_named(how, &shape, value, "byteLength", depth);
  } else if (view) {
    add_named(how, &shape, value, "byteLength", depth);
    add_named(how, &shape, value, "byteOffset", depth);
    add_named(how, &shape, value, "buffer", depth);
  } else if (weak) {
    zxv_append(shape.items, zx("<items unknown>"));
  } else if (special) {
    Value info = zxv_promise_info(value), status = zx_get(info, 0);
    if (zx_equal(status, "pending")) {
      zxv_append(shape.items, zx("<pending>"));
    } else {
      Value result = inspect(how, zx_get(info, 1), depth + 1);
      zxv_append(shape.items, zx_equal(status, "rejected")
                                  ? zx_join("<rejected> ", result)
                                  : result);
    }
  }
  if (more) {
    zxv_append(shape.items, zx_join("[length]: ", number_text(size)));
  }
  for (int i = 0; i < zx_length(keys); i++) {
    add_property(how, &shape, value, zx_get(keys, i), depth);
    shape.numbers = 0;
    shape.listed = zx_length(shape.items);
  }
  return shape_text(how, &shape, array || bytes, depth);
}

static Value json_text(Value value, Value unused) {
  (void)unused;
  return zxv_json_stringify(value);
}

static Value render(Value value, int code) {
  if (code == 'c') {
    return zx("");
  }
  if (code == 'j') {
    Value result = zxv_protect(zxv_bind(json_text, value));
    Value output = zx_get(result, 1);
    if (zx_truth(zx_get(result, 0))) {
      return zx_text(output);
    }
    if (object(output) && zx_equal(zx_get(output, "message"), "cyclic JSON value")) {
      return zx("[Circular]");
    }
    zxv_throw(output);
  }
  if (code == 'd' || code == 'i' || code == 'f') {
    if (branded(value, "Symbol")) {
      return zx("NaN");
    }
    if (branded(value, "BigInt") && code != 'f') {
      return zx_join(zx_text(value), "n");
    }
    if (code == 'd') {
      return numeric(to_number(value, primitive));
    }
    return numeric(zx_number(
        zxv_call1(code == 'i' ? parse_integer : parse_float, zx_text(value))));
  }
  if (code == 's' && object(value)) {
    Value own = zxv_call2(descriptor, value, zx("toString"));
    if (zx_truth(own) && zxv_value_type(zx_get(own, "value")) == ZXV_FUNCTION) {
      return zx_text(to_primitive(value, primitive, 1));
    }
  }
  if ((!code || code == 's') && zxv_is_string(value)) {
    return value;
  }
  Inspection how = {zx_array(), zx_array(),
                    code == 's'   ? 0
                    : code == 'o' ? 4
                                  : 2,
                    code == 'o', 0};
  return inspect(&how, value, 0);
}

static Value formatConsole(Value args) {
  int n = zx_length(args);
  if (!n) {
    return zx("");
  }
  Value format = zx_get(args, 0), parts = zx_array();
  int next = 0;
  if (n > 1 && zxv_is_string(format)) {
    next = 1;
    int start = 0;
    for (int i = 0; i + 1 < zx_length(format); i++) {
      if (zx_char_code(format, i) != '%') {
        continue;
      }
      int code = zx_char_code(format, i + 1);
      if ((next == n && code != '%') ||
          zxv_find(zx("sdifjoOc%"), zxv_char(code), 0) < 0) {
        continue;
      }
      zxv_append(parts, zxv_units(format, start, i - start));
      zxv_append(parts, code == '%' ? zx("%") : render(zx_get(args, next++), code));
      start = i + 2;
      i++;
    }
    zxv_append(parts, zxv_units_after(format, start));
  }
  for (; next < n; next++) {
    if (next) {
      zxv_append(parts, zx(" "));
    }
    zxv_append(parts, render(zx_get(args, next), 0));
  }
  return zxv_join_items(parts, zx(""));
}

/* Warnings are the third output of a program. It goes to the standard errors, but a
 * device's log can tell them apart. */
static FILE warnings = {.channel = 4, .permanent = 1};

/* What stands before the lines of the open groups. */
static Value indentation;

static Value indent(void) {
  return zxv_is_string(indentation) ? indentation : zx("");
}

/* TEXT with BETWEEN at the end of each line. */
static Value with_breaks(Value text, Value between) {
  Value parts = zx_array();
  for (;;) {
    int end = (int)zxv_find(text, zx("\n"), 0);
    if (end < 0) {
      break;
    }
    zxv_append(parts, zxv_units(text, 0, end));
    text = zxv_units_after(text, end + 1);
  }
  zxv_append(parts, text);
  return zxv_join_items(parts, between);
}

static Value write_text(Value line, int to) {
  if (zx_length(indent())) {
    line = zxv_concat(indent(), with_breaks(line, zx_join("\n", indent())));
  }
  FILE *stream = to == 2 ? &warnings : to ? stderr : stdout;
  /* The C UTF-8 view ends at NUL. Preserve embedded NULs on both streams. */
  int start = 0;
  for (;;) {
    int end = zxv_find(line, zxv_char(0), start);
    Value piece =
        end < 0 ? zxv_units_after(line, start) : zxv_units(line, start, end - start);
    char *bytes = zxv_utf8(piece);
    if (!bytes) {
      zxv_throw(zxv_error(zx("out of memory")));
    }
    fputs(bytes, stream);
    free(bytes);
    if (end < 0) {
      break;
    }
    fputc(0, stream);
    start = end + 1;
  }
  fputc('\n', stream);
  fflush(stream);
  return zx_undefined();
}

static Value write_line(Value level, Value args) {
  return write_text(formatConsole(args), (int)zx_number(level));
}

static Value console_label(Value args) {
  Value label = zx_get(args, 0);
  return zxv_same(label, zx_undefined()) ? zx("default")
                                         : zx_text(to_primitive(label, primitive, 1));
}

/* Counters and starting times, by label. */
static Value counters, starts;

static Value table_of(Value *table) {
  if (zxv_value_type(*table) != ZXV_OBJECT) {
    *table = zx_object();
  }
  return *table;
}

static Value count_calls(Value reset, Value args) {
  Value label = console_label(args), key = zxv_concat(zx(":"), label);
  Value table = table_of(&counters);
  int count = zx_truth(zx_get(table, key)) ? (int)zx_number(zx_get(table, key)) : 0;
  if (zx_truth(reset)) {
    if (!count) {
      return write_text(zx_join("Count for '", label, "' does not exist"), 2);
    }
    zx_set(table, key, 0);
    return zx_undefined();
  }
  zx_set(table, key, count + 1);
  return write_text(zx_join(label, ": ", number_text(count + 1)), 0);
}

static Value two_digits(int n, int width) {
  Value text = number_text(n);
  while (zx_length(text) < width) {
    text = zxv_concat(zx("0"), text);
  }
  return text;
}

/* 1.234ms, 1.234s, 1:02.345 (m:ss.mmm) or 1:02:03 (h:mm:ss) */
static Value elapsed_text(double ms) {
  if (ms < 1000) {
    return zx_join(number_text(floor(ms * 1000 + 0.5) / 1000), "ms");
  }
  double seconds = ms / 1000;
  int thousandths = (int)floor(ms + 0.5) % 1000;
  if (seconds < 60) {
    return zx_join(number_text((int)floor(ms + 0.5) / 1000), ".",
                   two_digits(thousandths, 3), "s");
  }
  int whole = (int)seconds, hours = whole / 3600, minutes = whole / 60 % 60;
  Value left = two_digits(whole % 60, 2);
  if (hours) {
    return zx_join(number_text(hours), ":", two_digits(minutes, 2), ":", left,
                   " (h:mm:ss)");
  }
  return zx_join(number_text(minutes), ":", left, ".", two_digits(thousandths, 3),
                 " (m:ss.mmm)");
}

enum { TIME_START, TIME_END, TIME_LOG };

static Value time_label(Value step, Value args) {
  int op = (int)zx_number(step);
  double now = zxv_now();
  Value label = console_label(args), key = zxv_concat(zx(":"), label);
  Value table = table_of(&starts), start = zx_get(table, key);
  int known = zxv_value_type(start) == ZXV_NUMBER;
  if (op == TIME_START) {
    if (known) {
      return write_text(
          zx_join("Label '", label, "' already exists for console.time()"), 2);
    }
    zx_set(table, key, now);
    return zx_undefined();
  }
  if (!known) {
    return write_text(zx_join("No such label '", label, "' for console.",
                              op == TIME_END ? "timeEnd()" : "timeLog()"),
                      2);
  }
  Value line = zx_join(label, ": ", elapsed_text(fmax(0, now - zx_number(start))));
  if (op == TIME_END) {
    zx_set(table, key, zx_undefined());
  } else {
    for (int i = 1; i < zx_length(args); i++) {
      line = zx_join(line, " ", render(zx_get(args, i), 0));
    }
  }
  return write_text(line, 0);
}

/* A browser puts a mark on its recording here. Nothing records this program. */
static Value time_stamp(Value unused, Value args) {
  (void)unused;
  console_label(args);
  return zx_undefined();
}

static Value assert_that(Value unused, Value args) {
  (void)unused;
  if (zx_truth(zx_get(args, 0))) {
    return zx_undefined();
  }
  Value rest = zx_array();
  for (int i = 1; i < zx_length(args); i++) {
    zxv_append(rest, zx_get(args, i));
  }
  if (zxv_is_string(zx_get(rest, 0))) {
    zx_set(rest, 0, zx_join("Assertion failed: ", zx_get(rest, 0)));
    return write_text(formatConsole(rest), 2);
  }
  Value line = formatConsole(rest);
  return write_text(
      zx_length(rest) ? zx_join("Assertion failed ", line) : zx("Assertion failed"), 2);
}

static Value open_group(Value unused, Value args) {
  (void)unused;
  if (zx_length(args)) {
    write_text(formatConsole(args), 0);
  }
  indentation = zx_join(indent(), "  ");
  return zx_undefined();
}

static Value close_group(Value unused, Value args) {
  (void)unused;
  (void)args;
  int length = zx_length(indent());
  indentation = zxv_units(indent(), 0, length > 2 ? length - 2 : 0);
  return zx_undefined();
}

/* Only a terminal can be cleared, and this program may write anywhere else. */
static Value clear_console(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx_undefined();
}

static Value write_object(Value unused, Value args) {
  (void)unused;
  Value options = zx_get(args, 1), depth = zx_undefined();
  Inspection how = {zx_array(), zx_array(), 2, 0, 0};
  if (object(options)) {
    depth = zx_get(options, "depth");
    how.hidden = zx_truth(zx_get(options, "showHidden"));
    if (zxv_same(depth, zx_null())) {
      how.limit = 1 << 20;
    } else if (zxv_value_type(depth) == ZXV_NUMBER) {
      how.limit = (int)fmin(zx_number(depth), 1 << 20);
    }
  }
  return write_text(inspect(&how, zx_get(args, 0), 0), 0);
}

static Value write_trace(Value unused, Value args) {
  (void)unused;
  Value line = zx("Trace");
  if (zx_length(args)) {
    line = zx_join(line, ": ", formatConsole(args));
  }
  Value stack = zx_get(zxv_error(zx("")), "stack");
  int calls = zxv_is_string(stack) ? (int)zxv_find(stack, zx("\n"), 0) : -1;
  if (calls >= 0) {
    line = zxv_concat(line, zxv_units_after(stack, calls));
  }
  return write_text(line, 1);
}

static Value cell_text(Value value) {
  Inspection how = {zx_array(), zx_array(), 0, 0, 1};
  if (object(value) && zxv_value_type(value) != ZXV_ARRAY &&
      zx_length(zxv_property_keys(value)) > 2) {
    how.limit = -1;
  }
  return with_breaks(inspect(&how, value, 0), zx(" "));
}

/* The text of the property KEY of ROW, which is not read if it has a getter. */
static Value property_cell(Value row, Value key) {
  Value property = own_property(row, key);
  if (!zx_truth(property)) {
    return cell_text(zx_get(row, key));
  }
  if (zx_truth(zx_get(property, "get"))) {
    return zx("[Getter]");
  }
  return cell_text(zx_get(property, "value"));
}

static Value rule_line(Value widths, const char *left, const char *cross,
                       const char *right) {
  Value line = zx(left);
  for (int i = 0; i < zx_length(widths); i++) {
    int width = (int)zx_number(zx_get(widths, i)) + 2;
    Value bar = zx("");
    while (width--) {
      bar = zxv_concat(bar, zx("─"));
    }
    line = zx_join(line, i ? cross : "", bar);
  }
  return zxv_concat(line, zx(right));
}

static Value cells_line(Value widths, Value columns, int row) {
  Value line = zx("");
  for (int i = 0; i < zx_length(widths); i++) {
    Value cell = zx_get(zx_get(columns, i), row);
    cell = zxv_is_string(cell) ? cell : zx("");
    line = zx_join(line, "│ ", cell,
                   spaces((int)zx_number(zx_get(widths, i)) - zx_length(cell) + 1));
  }
  return zxv_concat(line, zx("│"));
}

static Value write_columns(Value columns, int rows) {
  Value widths = zx_array(), lines = zx_array();
  for (int i = 0; i < zx_length(columns); i++) {
    int width = 0;
    for (int row = 0; row <= rows; row++) {
      Value cell = zx_get(zx_get(columns, i), row);
      if (zxv_is_string(cell) && zx_length(cell) > width) {
        width = zx_length(cell);
      }
    }
    zxv_append(widths, zxv_number(width));
  }
  zxv_append(lines, rule_line(widths, "┌", "┬", "┐"));
  zxv_append(lines, cells_line(widths, columns, 0));
  zxv_append(lines, rule_line(widths, "├", "┼", "┤"));
  for (int row = 1; row <= rows; row++) {
    zxv_append(lines, cells_line(widths, columns, row));
  }
  zxv_append(lines, rule_line(widths, "└", "┴", "┘"));
  return write_text(zxv_join_items(lines, zx("\n")), 0);
}

/* The column of KEY, made at its first use. Items below the heading are rows. */
static Value column_of(Value columns, Value keys, Value key) {
  int at = (int)zxv_index(keys, key, 0);
  if (at < 0) {
    at = zx_length(keys);
    zxv_append(keys, key);
    zxv_append(columns, zx_list(key));
  }
  return zx_get(columns, at);
}

static Value write_table(Value unused, Value args) {
  (void)unused;
  Value data = zx_get(args, 0), wanted = zx_get(args, 1);
  if (!object(data)) {
    return write_line(zxv_number(0), args);
  }
  int map = branded(data, "Map"), set = branded(data, "Set");
  Value index = zx_list(map || set ? "(iteration index)" : "(index)");
  Value values = zx_list("Values"), names = zx_list("Key");
  Value columns = zx_array(), keys = zx_array(), rows = zx_array();
  int plain = 0, fixed = zxv_value_type(wanted) == ZXV_ARRAY;
  if (map || set) {
    Value entries = map ? zx_method(data, "entries") : zx_method(data, "values");
    for (;;) {
      Value step = zx_method(entries, "next");
      if (zx_truth(zx_get(step, "done"))) {
        break;
      }
      zxv_append(rows, zx_get(step, "value"));
    }
  } else {
    Value all = zxv_property_keys(data);
    for (int i = 0; i < zx_length(all); i++) {
      Value property = own_property(data, zx_get(all, i));
      if (zxv_is_string(zx_get(all, i)) && zx_truth(property) &&
          zx_truth(zx_get(property, "enumerable"))) {
        zxv_append(rows, zx_get(all, i));
      }
    }
  }
  for (int i = 0; fixed && i < zx_length(wanted); i++) {
    column_of(columns, keys, zx_text(zx_get(wanted, i)));
  }
  int count = zx_length(rows);
  for (int i = 0; i < count; i++) {
    Value row = zx_get(rows, i);
    zx_set(index, i + 1, map || set ? number_text(i) : row);
    if (map) {
      zx_set(names, i + 1, cell_text(zx_get(row, 0)));
    }
    Value value = map ? zx_get(row, 1) : set ? row : zx_get(data, row);
    if (!object(value) || callable(value) || map || set) {
      zx_set(values, i + 1, cell_text(value));
      plain = 1;
      continue;
    }
    Value parts = fixed ? wanted : zxv_property_keys(value);
    for (int j = 0; j < zx_length(parts); j++) {
      Value key = fixed ? zx_text(zx_get(parts, j)) : zx_get(parts, j);
      Value property = own_property(value, key);
      int shown =
          zx_truth(property) && (fixed || zx_truth(zx_get(property, "enumerable")));
      if (!zxv_is_string(key) || !shown) {
        continue;
      }
      zx_set(column_of(columns, keys, key), i + 1, property_cell(value, key));
    }
  }
  Value shown = zx_list(index);
  if (map) {
    zxv_append(shown, names);
  }
  for (int i = 0; i < zx_length(columns); i++) {
    zxv_append(shown, zx_get(columns, i));
  }
  if (plain) {
    zxv_append(shown, values);
  }
  return write_columns(shown, count);
}

static Value getConsole(void) {
  if (zxv_value_type(console_object) != ZXV_OBJECT) {
    console_object = zx_object();
  }
  return console_object;
}

static void installConsole(void) {
  descriptor = ENGINE_OWN;
  parse_integer = ENGINE_PARSE_INT;
  parse_float = ENGINE_PARSE_FLOAT;
  primitive = WELL_KNOWN("toPrimitive");
}

/* A later module must not undo a replacement or deletion by user code. */
static Value installed;

static void installConsoleMember(Value name, Value method) {
  if (zxv_value_type(installed) != ZXV_OBJECT) {
    installed = zx_object();
  }
  if (zx_truth(zx_get(installed, name))) {
    return;
  }
  zx_set(installed, name, 1);
  zxv_define_property(method, zx("name"), zx_props("value", name, "configurable", 1));
  zxv_define_property(method, zx("length"), zx_props("value", 0, "configurable", 1));
  zx_set(getConsole(), name, method);
}

static void zx_module_init(void) {
  zxv_export("log", zxv_bind_method(write_line, zxv_number(0)));
  zxv_export("info", zxv_bind_method(write_line, zxv_number(0)));
  zxv_export("debug", zxv_bind_method(write_line, zxv_number(0)));
  zxv_export("warn", zxv_bind_method(write_line, zxv_number(2)));
  zxv_export("error", zxv_bind_method(write_line, zxv_number(1)));
  zxv_export("count", zxv_bind_method(count_calls, zxv_number(0)));
  zxv_export("countReset", zxv_bind_method(count_calls, zxv_number(1)));
  zxv_export("time", zxv_bind_method(time_label, zxv_number(TIME_START)));
  zxv_export("timeEnd", zxv_bind_method(time_label, zxv_number(TIME_END)));
  zxv_export("timeLog", zxv_bind_method(time_label, zxv_number(TIME_LOG)));
  zxv_export("timeStamp", zxv_bind_method(time_stamp, zxv_number(0)));
  zxv_export("assert", zxv_bind_method(assert_that, zxv_number(0)));
  zxv_export("clear", zxv_bind_method(clear_console, zxv_number(0)));
  zxv_export("dir", zxv_bind_method(write_object, zxv_number(0)));
  zxv_export("dirxml", zxv_bind_method(write_line, zxv_number(0)));
  zxv_export("group", zxv_bind_method(open_group, zxv_number(0)));
  zxv_export("groupCollapsed", zxv_bind_method(open_group, zxv_number(0)));
  zxv_export("groupEnd", zxv_bind_method(close_group, zxv_number(0)));
  zxv_export("table", zxv_bind_method(write_table, zxv_number(0)));
  zxv_export("trace", zxv_bind_method(write_trace, zxv_number(0)));
  zxv_export("installConsoleMember", zxv_callback(installConsoleMember));
  zxv_export("getConsole", zxv_callback(getConsole));
  zxv_export("installConsole", zxv_callback(installConsole));
  zxv_export("formatConsole", zxv_callback(formatConsole));
}
