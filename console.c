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

/* Each active frame holds a value and its optional circular reference number.
 * Completed siblings leave the path, so shared children print normally. */
static Value inspect(Value value, Value path, Value refs, int depth, int limit,
                     int hidden) {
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
  Value label = zx("");
  if (kind == ZXV_FUNCTION) {
    Value name = zx_get(value, "name");
    Value proto = zxv_call2(descriptor, value, zx("prototype"));
    if (zx_truth(proto) && !zx_truth(zx_get(proto, "writable"))) {
      label =
          zx_truth(name) ? zx_join("[class ", name, "]") : zx("[class (anonymous)]");
    } else {
      label = zx_truth(name) ? zx_join("[Function: ", name, "]")
                             : zx("[Function (anonymous)]");
    }
  }
  for (int i = 0; i < depth; i++) {
    Value frame = zx_get(path, i);
    if (zxv_same(value, zx_get(frame, 0))) {
      Value id = zx_get(frame, 1);
      if (!zx_truth(id)) {
        int j = 0;
        while (j < zx_length(refs) && !zxv_same(zx_get(refs, j), value)) {
          j++;
        }
        if (j == zx_length(refs)) {
          zxv_append(refs, value);
        }
        id = number_text(j + 1);
        zx_set(frame, 1, id);
      }
      return zx_join("[Circular *", id, "]");
    }
  }
  int array = kind == ZXV_ARRAY, map = branded(value, "Map"),
      set = branded(value, "Set");
  Value keys = array || map || set ? zx_array() : zxv_property_keys(value);
  int n = array        ? zx_length(value)
          : map || set ? zx_number(zx_get(value, "size"))
                       : zx_length(keys);
  Value open = zx(array ? "[" : "{");
  if (map || set) {
    open = zx_join(map ? "Map(" : "Set(", number_text(n), ") {");
  }
  Value close = zx(array ? "]" : "}");
  if (kind == ZXV_FUNCTION && !hidden && !zx_length(zxv_keys(value))) {
    return label;
  }
  if (!n && !(hidden && array)) {
    return zx_join(open, close);
  }
  if (zx_length(label)) {
    open = zx_join(label, " ", open);
  }
  if (depth > limit && n) {
    return zx(array ? "[Array]" : map ? "[Map]" : set ? "[Set]" : "[Object]");
  }
  Value frame = zx_list(value, zx_undefined());
  zx_set(path, depth, frame);
  zx_set(path, "length", depth + 1);
  Value items = zx_array();
  Value iterator = map || set ? zx_method(value, "entries") : zx_undefined();
  int numbers = 1;
  int count = array && n > 100 ? 100 : n;
  for (int i = 0; i < count; i++) {
    Value prefix = zx(""), item;
    if (map || set) {
      Value pair = zx_get(zx_method(iterator, "next"), "value");
      if (map) {
        prefix = zx_join(inspect(zx_get(pair, 0), path, refs, depth + 1, limit, hidden),
                         " => ");
      }
      item = zx_get(pair, 1);
    } else {
      Value key = array ? number_text(i) : zx_get(keys, i);
      Value prop = zxv_call2(descriptor, value, key);
      if (!zx_truth(prop)) {
        if (array) {
          int start = i;
          while (i + 1 < count &&
                 !zx_truth(zxv_call2(descriptor, value, number_text(i + 1)))) {
            i++;
          }
          zxv_append(items, zx_join("<", number_text(i - start + 1),
                                    start == i ? " empty item>" : " empty items>"));
          numbers = 0;
        }
        continue;
      }
      int enumerable = zx_truth(zx_get(prop, "enumerable"));
      if (!hidden && !enumerable) {
        continue;
      }
      if (!array) {
        prefix = enumerable ? zx_join(key_text(key), ": ")
                            : zx_join("[", zx_text(key), "]: ");
      }
      int getter = zx_truth(zx_get(prop, "get")),
          setter = zx_truth(zx_get(prop, "set"));
      if (getter || setter) {
        zxv_append(items,
                   zx_join(prefix, getter ? (setter ? "[Getter/Setter]" : "[Getter]")
                                          : "[Setter]"));
        continue;
      }
      item = zx_get(prop, "value");
    }
    if (!zxv_is_number(item) && !branded(item, "BigInt")) {
      numbers = 0;
    }
    zxv_append(items,
               zx_join(prefix, inspect(item, path, refs, depth + 1, limit, hidden)));
  }
  if (count < n) {
    zxv_append(items, zx_join("... ", number_text(n - count),
                              n - count == 1 ? " more item" : " more items"));
  }
  if (array && hidden) {
    zxv_append(items, zx_join("[length]: ", number_text(n)));
  }
  if (zx_truth(zx_get(frame, 1))) {
    open = zx_join("<ref *", zx_get(frame, 1), "> ", open);
  }
  if (!zx_length(items)) {
    return zx_join(open, close);
  }
  int indent = depth * 2;
  Value rows = array && zx_length(items) > 6
                   ? group(items, indent, numbers, zx_length(items) - (count < n))
                   : items;
  Value line = zx_join(open, " ", zxv_join_items(rows, zx(", ")), " ", close);
  if (zxv_same(rows, items) && zx_length(line) + indent + 9 <= 80 &&
      zxv_find(line, zx("\n"), 0) < 0 && zx_length(path) - depth <= 3) {
    return line;
  }
  Value pad = spaces(indent);
  return zx_join(open, "\n", pad, "  ", zxv_join_items(rows, zx_join(",\n", pad, "  ")),
                 "\n", pad, close);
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
  return inspect(value, zx_array(), zx_array(), 0,
                 code == 's'   ? 0
                 : code == 'o' ? 4
                               : 2,
                 code == 'o');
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

static Value write_line(Value level, Value args) {
  Value line = formatConsole(args);
  int to = (int)zx_number(level);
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

static Value getConsole(void) {
  if (zxv_value_type(console_object) != ZXV_OBJECT) {
    console_object = zx_object();
  }
  return console_object;
}

static void installConsole(Value describe, Value integer, Value floating,
                           Value primitiveKey) {
  descriptor = describe;
  parse_integer = integer;
  parse_float = floating;
  primitive = primitiveKey;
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
  zxv_export("log", zxv_bind(write_line, zxv_number(0)));
  zxv_export("info", zxv_bind(write_line, zxv_number(0)));
  zxv_export("debug", zxv_bind(write_line, zxv_number(0)));
  zxv_export("warn", zxv_bind(write_line, zxv_number(2)));
  zxv_export("error", zxv_bind(write_line, zxv_number(1)));
  zxv_export("installConsoleMember", zxv_callback(installConsoleMember));
  zxv_export("getConsole", zxv_callback(getConsole));
  zxv_export("installConsole", zxv_callback(installConsole));
  zxv_export("formatConsole", zxv_callback(formatConsole));
}
