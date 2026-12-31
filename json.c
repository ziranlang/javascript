#include <math.h>
#include <zx.h>
#include "../json/reader.h"
#include "../json/tree.h"
#include "common.h"
#include "number.h"
#include "json_message.h"

static Value namespace_value, primitive_key, raw_values, raw_get, raw_set;
static Value syntax_error, freeze_object, number_value, string_value;
static Value boolean_value, bigint_value;
static Value bare; /* an empty array, to ask what plain values inherit */
static int installed, raw_made, has_view;
static Value container_view;

/* The format's numbers for the kinds of boxed values. */
enum { BOXED_STRING = 2, BOXED_NUMBER = 32, BOXED_BIGINT = 114, BOXED_BOOLEAN = 177 };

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

/* The boxed test reads the internal slot, so it runs no user code. Number and
 * String conversion afterwards must observe user hooks. */
static Value unbox(Value value, int gap) {
  if (zxv_value_type(value) != ZXV_OBJECT) {
    return value;
  }
  if (zxv_boxed_is(value, BOXED_NUMBER)) {
    return zxv_number(to_number(value, primitive_key));
  }
  if (zxv_boxed_is(value, BOXED_STRING)) {
    return text_value(value);
  }
  if (!gap && zxv_boxed_is(value, BOXED_BOOLEAN)) {
    return zxv_call_receiver(boolean_value, value, zx_array());
  }
  if (!gap && zxv_boxed_is(value, BOXED_BIGINT)) {
    return zxv_call_receiver(bigint_value, value, zx_array());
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

static Value parse_each(Value text, Value callback) {
  ZxJsonReadOptions options = zx_json_read_defaults();
  options.retain_source = zxv_value_type(callback) == ZXV_FUNCTION;
  ZxJsonRead result = zx_json_read(text, &options);
  if (result.diagnostic.code != ZX_JSON_OK) {
    zxv_throw(zxv_call1(syntax_error, json_message(text)));
  }
  if (!options.retain_source) {
    return result.value;
  }
  Value holder = zx_object();
  data(holder, zx(""), result.value);
  return revive(holder, zx(""), result.record, callback, 0);
}

static Value parse(Value unused, Value args) {
  (void)unused;
  Value text = zx_get(args, 0);
  if (!zxv_is_string(text)) {
    text = text_value(text);
  }
  /* Asking for a missing argument would search the prototypes. */
  Value callback = zxv_length(args) < 2 ? zx_undefined() : zx_get(args, 1), plain;
  if (zxv_value_type(callback) != ZXV_FUNCTION && zx_json_tree_read(text, &plain)) {
    return plain;
  }
  return parse_each(text, callback);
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
  raw_made = 1;
  return result;
}

static Value is_raw_json(Value unused, Value args) {
  (void)unused;
  return zx_bool(
      zxv_is_string(zxv_call_receiver(raw_get, raw_values, zx_list(zx_get(args, 0)))));
}

/* Member names as they stand in the output, kept from call to call because most
 * documents repeat a few. A slot belongs to a place in an object. */
enum { NAMES = 64, NAME_ROOM = 48 };

static Value name_keys[NAMES];
static unsigned char name_bytes[NAMES][NAME_ROOM];
static int name_sizes[NAMES];

/* An open object or array and the place reached in it. A toJSON method can write
 * JSON itself, so one call holds only a few of them; deeper ones take a call. */
enum { DEPTH = 512, FRAMES = 12 };

typedef struct Frame {
  struct Frame *outer;
  Value origin, value, keys;
  double length, at;
  int array, plain, count;
} Frame;

/* The output is UTF-8 in a block of the caller's frame. A full block becomes a
 * string, so nothing is left to free when a getter throws, and the strings are
 * joined once at the end. Text that UTF-8 can't carry, from rawJSON() or an
 * indent, stands between those strings as it is. */
enum { ROOM = 3200, SMALL = 512, GAP = 32 };

typedef struct {
  unsigned char *bytes;
  size_t length;
  Value replacer, keys, gap, parts, to_json;
  int indented, replaced, flushes, gap_size;
  char gap_bytes[GAP];
} Writer;

static void add_part(Writer *w, Value text) {
  if (!w->flushes++) {
    w->parts = zx_array();
  }
  zxv_append(w->parts, text);
}

static void flush(Writer *w) {
  if (w->length) {
    add_part(w, zxv_string_from_utf8(w->bytes, (unsigned)w->length));
    w->length = 0;
  }
}

static void put(Writer *w, const char *bytes, size_t length) {
  if (w->length + length > ROOM) {
    flush(w);
  }
  memcpy(w->bytes + w->length, bytes, length);
  w->length += length;
}

static void put_byte(Writer *w, unsigned c) {
  if (w->length == ROOM) {
    flush(w);
  }
  w->bytes[w->length++] = (unsigned char)c;
}

static void put_text(Writer *w, Value text) {
  flush(w);
  add_part(w, text);
}

/* An escape for a quote, a backslash or a control; gives its size. */
static int put_escape(unsigned char *out, unsigned c) {
  const char *hex = "0123456789abcdef";
  unsigned letter = c == 10                 ? 'n'
                    : c == '"' || c == '\\' ? c
                    : c == 9                ? 't'
                    : c == 13               ? 'r'
                    : c == 8                ? 'b'
                    : c == 12               ? 'f'
                                            : 'u';
  *(uint16_t *)out = (uint16_t)('\\' | letter << 8);
  if (letter != 'u') {
    return 2;
  }
  for (int i = 0; i < 4; i++) {
    out[2 + i] = (unsigned char)hex[(c >> (12 - 4 * i)) & 15];
  }
  return 6;
}

enum { REPLACED = 1 << 20 };

/* Escape at most SMALL bytes of UTF-8 into the block, which has room for them.
 * Gives how many more bytes than UTF-16 units they are, plus REPLACED if U+FFFD
 * may be among them, which is also what a lone surrogate looks like here. */
static int put_escaped(Writer *w, const unsigned char *bytes, size_t size) {
  unsigned char *out = w->bytes + w->length;
  int extra = 0;
  for (size_t at = 0; at < size; at += 4) {
    size_t left = size - at;
    uint32_t four, real = 0x80808080u;
    if (left >= 4) {
      four = *(const uint32_t *)(bytes + at);
      left = 4;
    } else {
      if (size >= 4) {
        four = *(const uint32_t *)(bytes + size - 4) >> (32 - left * 8);
      } else {
        four = bytes[at] | (left > 1 ? bytes[at + 1] << 8 : 0) |
               (left > 2 ? bytes[at + 2] << 16 : 0);
      }
      real >>= 32 - left * 8;
    }
    uint32_t high = four & 0x80808080u;
    uint32_t quote = four ^ 0x22222222u, slash = four ^ 0x5c5c5c5cu;
    uint32_t marks =
        ((four - 0x20202020u) | (quote - 0x01010101u) | (slash - 0x01010101u)) & ~four &
        real;
    if (high) {
      uint32_t rest = high & ~(four << 1);
      uint32_t wide = high & (four << 1) & (four << 2) & (four << 3);
      uint32_t last = four ^ 0xefefefefu;
      extra += (int)(((rest >> 7) * 0x01010101u) >> 24) -
               (int)(((wide >> 7) * 0x01010101u) >> 24);
      if ((last - 0x01010101u) & ~last & 0x80808080u) {
        extra |= REPLACED;
      }
    }
    if (!marks) {
      *(uint32_t *)out = four;
      out += left;
      continue;
    }
    for (size_t i = 0; i < left; i++) {
      unsigned c = four & 255;
      four >>= 8;
      if (c < 32 || c == '"' || c == '\\') {
        out += put_escape(out, c);
      } else {
        *out++ = (unsigned char)c;
      }
    }
  }
  w->length = (size_t)(out - w->bytes);
  return extra;
}

/* Text with a zero character or a lone surrogate, one character at a time. */
static void put_units(Writer *w, Value text) {
  double length = zxv_length(text);
  for (double at = 0; at < length;) {
    unsigned c = zx_text_scalar(text, &at, length);
    if (w->length + 16 > ROOM) {
      flush(w);
    }
    unsigned char *out = w->bytes + w->length;
    w->length += c < 32 || c == '"' || c == '\\' || (c >= 0xd800 && c < 0xe000)
                     ? (size_t)put_escape(out, c)
                     : zx_text_utf8_sequence(c, out);
  }
}

static void quote(Writer *w, Value text) {
  unsigned char *bytes = (unsigned char *)zxv_utf8(text);
  size_t size = strlen((const char *)bytes), units = (size_t)zxv_length(text);
  /* As many ASCII bytes as units: nothing was cut short or replaced. */
  if (size == units && zx_json_run(bytes, 0, size) == size) {
    if (size > SMALL && !zxv_is_bytes(text)) {
      put_byte(w, '"');
      put_text(w, text);
      put_byte(w, '"');
      free(bytes);
      return;
    }
    if (size <= SMALL) {
      if (w->length + size + 2 > ROOM) {
        flush(w);
      }
      unsigned char *out = w->bytes + w->length;
      *out = '"';
      memcpy(out + 1, bytes, size);
      out[size + 1] = '"';
      w->length += size + 2;
      free(bytes);
      return;
    }
  }
  if (size <= SMALL) {
    if (w->length + size * 6 + 8 > ROOM) {
      flush(w);
    }
    size_t before = w->length;
    w->bytes[w->length++] = '"';
    int extra = put_escaped(w, bytes, size);
    if (extra ? !(extra & REPLACED) && size - (size_t)extra == units &&
                    !zxv_is_bytes(text)
              : size == units) {
      w->bytes[w->length++] = '"';
      free(bytes);
      return;
    }
    w->length = before;
  }
  int raw = zxv_is_bytes(text);
  /* A zero character cuts the bytes short, a lone surrogate becomes U+FFFD. */
  int exact = !raw && zxv_same(zxv_string_from_utf8(bytes, (unsigned)size), text);
  if (raw) {
    for (size_t i = 0; i < units; i++) {
      if (zxv_char_code(text, (double)i) > 127) {
        /* A byte string that were text would have arrived as text. */
        free(bytes);
        zxv_throw(zxv_type_error(zx(
            "JSON holds text; pass bytes that are not UTF-8 as an array of numbers")));
      }
    }
  }
  put_byte(w, '"');
  if (exact) {
    for (size_t at = 0; at < size;) {
      size_t end = size - at > SMALL ? at + SMALL : size;
      while (end < size && (bytes[end] & 0xc0) == 0x80) {
        end--;
      }
      if (w->length + (end - at) * 6 + 8 > ROOM) {
        flush(w);
      }
      put_escaped(w, bytes + at, end - at);
      at = end;
    }
  } else {
    put_units(w, text);
  }
  put_byte(w, '"');
  free(bytes);
}

/* The digits of WHOLE at OUT; gives how many bytes they take. */
static int put_whole(unsigned char *out, int32_t whole) {
  int sign = whole < 0, width = 1;
  uint32_t rest = sign ? 0u - (uint32_t)whole : (uint32_t)whole;
  if (sign) {
    *out++ = '-';
  }
  for (uint32_t high = rest; high >= 10; high /= 10) {
    width++;
  }
  for (int i = width - 1; i >= 0; i--) {
    out[i] = (unsigned char)('0' + rest % 10);
    rest /= 10;
  }
  return width + sign;
}

#include "json_tree.h"

static void put_number(Writer *w, double value) {
  if (!isfinite(value)) {
    put(w, "null", 4);
    return;
  }
  int32_t whole = value > -1e9 && value < 1e9 ? (int32_t)value : 0;
  if (whole == value) {
    if (w->length + 12 > ROOM) {
      flush(w);
    }
    w->length += (size_t)put_whole(w->bytes + w->length, whole);
    return;
  }
  char *text = zxv_utf8(zxv_to_string(zxv_number(value)));
  put(w, text, strlen(text));
  free(text);
}

static Value property(Writer *w, Value holder, Value key, Value value) {
  if (object(value) || bigint(value)) {
    Value method = zxv_get(value, w->to_json);
    if (zxv_value_type(method) == ZXV_FUNCTION) {
      value = zxv_call_receiver(
          method, value,
          zx_list(zxv_is_number(key) ? number_text(zx_number(key)) : key));
    }
  }
  if (w->replaced) {
    value = zxv_call_receiver(
        w->replacer, holder,
        zx_list(zxv_is_number(key) ? number_text(zx_number(key)) : key, value));
  }
  int type = zxv_value_type(value);
  if (type == ZXV_OBJECT) {
    value = unbox(value, 0);
    type = zxv_value_type(value);
  }
  if (type == ZXV_FUNCTION) {
    return zx_undefined();
  }
  if (type == ZXV_USERDATA) {
    Value name = zxv_userdata_class(value);
    if (zx_equal(name, "BigInt")) {
      type_error("cannot serialize a BigInt as JSON");
    }
    if (zx_equal(name, "Symbol")) {
      return zx_undefined();
    }
  }
  return value;
}

static void indent(Writer *w, int depth) {
  if (w->indented) {
    put_byte(w, '\n');
    for (int i = 0; i < depth; i++) {
      if (w->gap_size) {
        put(w, w->gap_bytes, (size_t)w->gap_size);
      } else {
        put_text(w, w->gap);
      }
    }
  }
}

static void write_name(Writer *w, int slot, Value key) {
  if (w->length + SMALL > ROOM) {
    flush(w);
  }
  int flushes = w->flushes;
  size_t before = w->length;
  quote(w, key);
  size_t size = w->length - before;
  if (w->length > before && size <= NAME_ROOM && flushes == w->flushes) {
    memcpy(name_bytes[slot], w->bytes + before, size);
    name_keys[slot] = key;
    name_sizes[slot] = (int)size;
  }
}

/* Write a value that is not a container, or give 0. */
static int write_simple(Writer *w, Value value) {
  int type = zxv_value_type(value);
  if (type == ZXV_STRING) {
    quote(w, value);
  } else if (type == ZXV_NUMBER) {
    put_number(w, zx_number(value));
  } else if (type == ZXV_BOOLEAN) {
    int yes = zx_truth(value);
    put(w, yes ? "true" : "false", yes ? 4 : 5);
  } else if (type == ZXV_NULL) {
    put(w, "null", 4);
  } else if (!object(value)) {
    put_text(w, text_value(value));
  } else {
    Value raw = raw_made ? zxv_call_receiver(raw_get, raw_values, zx_list(value))
                         : zx_undefined();
    if (!zxv_is_string(raw)) {
      return 0;
    }
    put_text(w, raw);
  }
  return 1;
}

static void open_container(Writer *w, Frame *frame, Frame *outer, Value value,
                           int depth) {
  /* A reference to an ancestor is a cycle, not a new container. Check it
   * before charging a level, including when all 512 levels are occupied. */
  for (Frame *open = outer; open; open = open->outer) {
    if (zxv_same(open->origin, value)) {
      type_error("cyclic JSON value");
    }
  }
  if (depth >= DEPTH) {
    zxv_throw(zxv_range_error(zx("JSON nesting exceeds 512")));
  }
  frame->outer = outer;
  /* Compare original identities above, even when the supplying module
   * exposes a fresh enumerable view of the same container on each visit. */
  frame->origin = value;
  if (has_view) {
    value = zxv_call1(container_view, value);
  }
  frame->value = value;
  frame->array = zxv_is_array(value);
  /* A plain array takes numbers; anything else sees the name as text. */
  frame->plain = zxv_value_type(value) == ZXV_ARRAY;
  frame->keys = frame->array            ? zx_undefined()
                : zxv_is_array(w->keys) ? w->keys
                                        : zxv_keys(value);
  frame->length =
      frame->array ? zx_number(zx_get(value, "length")) : zxv_length(frame->keys);
  frame->at = 0;
  frame->count = 0;
  put_byte(w, frame->array ? '[' : '{');
}

/* Containers wait in frames, so nesting takes few calls. A call costs as much as
 * writing ten bytes; known names and whole numbers are therefore handled here. */
static void write_container(Writer *w, Frame *outer, Value root, int depth) {
  Frame frames[FRAMES], *frame = frames;
  open_container(w, frame, outer, root, depth);
  while (frame != outer) {
    Value value = frame->value, keys = frame->keys, child = zx_undefined();
    int array = frame->array, plain = frame->plain, count = frame->count, opened = 0;
    double length = frame->length, i = frame->at;
    for (; i < length; i++) {
      Value key = !array ? zx_get(keys, i) : plain ? zxv_number(i) : number_text(i);
      child = zxv_get(value, key);
      int type = zxv_value_type(child);
      if (w->replaced || (type > ZXV_STRING && type != ZXV_NULL)) {
        child = property(w, value, key, child);
        type = zxv_value_type(child);
      }
      if (type == ZXV_UNDEFINED) {
        if (!array) {
          continue;
        }
        child = zx_null();
      }
      if (w->length + NAME_ROOM + 16 > ROOM) {
        flush(w);
      }
      if (count++) {
        w->bytes[w->length++] = ',';
      }
      if (w->indented) {
        indent(w, depth + 1);
      }
      if (!array) {
        int slot = (depth * 13 + (int)i) & (NAMES - 1), size = name_sizes[slot];
        if (size && zxv_same(name_keys[slot], key)) {
          memcpy(w->bytes + w->length, name_bytes[slot], (size_t)size);
          w->length += (size_t)size;
        } else {
          write_name(w, slot, key);
        }
        put(w, ": ", w->indented ? 2 : 1);
      }
      if (type == ZXV_NUMBER) {
        put_number(w, zx_number(child));
      } else if (!write_simple(w, child)) {
        opened = 1;
        break;
      }
    }
    if (opened) {
      frame->at = i + 1;
      frame->count = count;
      if (frame == frames + FRAMES - 1) {
        write_container(w, frame, child, depth + 1);
      } else {
        open_container(w, frame + 1, frame, child, ++depth);
        frame++;
      }
      continue;
    }
    if (count) {
      indent(w, depth);
    }
    put_byte(w, array ? ']' : '}');
    frame = frame->outer;
    depth--;
  }
}

static Value stringify_each(Value args) {
  Value text;
  Writer w;
  unsigned char block[ROOM];
  w.bytes = block;
  w.length = 0;
  w.parts = zx_undefined();
  w.flushes = 0;
  w.to_json = zx("toJSON");
  w.replacer = zx_get(args, 1);
  w.keys = zx_undefined();
  if (zxv_is_array(w.replacer)) {
    w.keys = zx_array();
    double length = zx_number(zx_get(w.replacer, "length"));
    for (double i = 0; i < length; i++) {
      Value item = zx_get(w.replacer, i);
      if (!zxv_is_string(item) && !zxv_is_number(item)) {
        if (!object(item)) {
          continue;
        }
        if (!zxv_boxed_is(item, BOXED_NUMBER) && !zxv_boxed_is(item, BOXED_STRING)) {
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
    double width = zx_number(space);
    width = isnan(width) ? 0 : floor(fmin(10, width));
    for (int i = 0; i < width; i++) {
      w.gap = zxv_concat(w.gap, zx(" "));
    }
  }
  w.replaced = zxv_value_type(w.replacer) == ZXV_FUNCTION;
  w.indented = zxv_length(w.gap) != 0;
  w.gap_size = 0;
  if (w.indented) {
    char *bytes = zxv_utf8(w.gap);
    size_t size = strlen(bytes);
    /* At most ten characters. A zero or a lone surrogate stays a string. */
    if (size < GAP && zxv_same(zxv_string_from_utf8(bytes, (unsigned)size), w.gap)) {
      memcpy(w.gap_bytes, bytes, size);
      w.gap_size = (int)size;
    }
    free(bytes);
    if (!has_view && w.gap_size && !w.replaced && !zxv_is_array(w.keys) &&
        tree_stringify(zx_get(args, 0), w.gap_bytes, w.gap_size, &text)) {
      return text;
    }
  }
  Value value = zx_get(args, 0), holder = zx_undefined();
  if (w.replaced) {
    holder = zx_object();
    data(holder, zx(""), value);
  }
  value = property(&w, holder, zx(""), value);
  if (zxv_same(value, zx_undefined())) {
    return value;
  }
  if (!write_simple(&w, value)) {
    write_container(&w, NULL, value, 0);
  }
  if (!w.flushes) {
    return zxv_string_from_utf8(block, (unsigned)w.length);
  }
  flush(&w);
  return zxv_join_items(w.parts, zx(""));
}

static Value stringify(Value unused, Value args) {
  (void)unused;
  Value text;
  double given = zxv_length(args);
  if (!has_view && (given < 2 || zxv_same(zx_get(args, 1), zx_undefined())) &&
      (given < 3 || zxv_same(zx_get(args, 2), zx_undefined())) &&
      tree_stringify(zx_get(args, 0), "", 0, &text)) {
    return text;
  }
  return stringify_each(args);
}

static void installJSON(Value view) {
  if (zxv_value_type(view) == ZXV_FUNCTION) {
    container_view = view;
    has_view = 1;
  }
  if (installed) {
    return;
  }
  primitive_key = WELL_KNOWN("toPrimitive");
  syntax_error = ENGINE_SYNTAX_ERROR;
  freeze_object = ENGINE_FREEZE;
  number_value = zx_get(SHARED("Number"), "valueOf");
  string_value = zx_get(SHARED("String"), "valueOf");
  boolean_value = zx_get(SHARED("Boolean"), "valueOf");
  bigint_value = zx_get(SHARED("BigInt"), "valueOf");
  raw_values = NEW_WEAK_MAP();
  raw_get = zx_get(raw_values, "get");
  raw_set = zx_get(raw_values, "set");
  zxv_define_property(namespace_value, WELL_KNOWN("toStringTag"),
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
  bare = zx_array();
  zxv_export("installJSON", zxv_callback(installJSON));
  zxv_export("getJSON", zxv_callback(getJSON));
  zxv_export("stringifyValue", zxv_callback(stringifyValue));
  zxv_export("parseSafe", zxv_callback(parseSafe));
}
