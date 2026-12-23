/* TextEncoder and TextDecoder of the Encoding Standard. A decoder reads UTF-8, UTF-16
 * and Windows-1252, which are also the meaning of "latin1" and "ascii". */
#include <zx.h>
#include "common.h"
#include "../bytes/utf8.h"

enum { UTF_8, UTF_16LE, UTF_16BE, WINDOWS_1252, ENCODINGS };

static const char *const encoding_names[] = {"utf-8", "utf-16le", "utf-16be",
                                             "windows-1252"};
static Value encoder, decoder, states;

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static void coded_error(Value error, const char *code) {
  zx_set(error, "code", code);
  zxv_throw(error);
}

static void wrong_argument(const char *message) {
  coded_error(zxv_type_error(zx(message)), "ERR_INVALID_ARG_TYPE");
}

static int label_encoding(Value label) {
  static const struct {
    const char *name;
    int encoding;
  } labels[] = {
      {"utf-8", UTF_8},
      {"utf8", UTF_8},
      {"unicode-1-1-utf-8", UTF_8},
      {"unicode11utf8", UTF_8},
      {"unicode20utf8", UTF_8},
      {"x-unicode20utf8", UTF_8},
      {"utf-16", UTF_16LE},
      {"utf-16le", UTF_16LE},
      {"csunicode", UTF_16LE},
      {"iso-10646-ucs-2", UTF_16LE},
      {"ucs-2", UTF_16LE},
      {"unicode", UTF_16LE},
      {"unicodefeff", UTF_16LE},
      {"utf-16be", UTF_16BE},
      {"unicodefffe", UTF_16BE},
      {"windows-1252", WINDOWS_1252},
      {"ansi_x3.4-1968", WINDOWS_1252},
      {"ascii", WINDOWS_1252},
      {"cp1252", WINDOWS_1252},
      {"cp819", WINDOWS_1252},
      {"csisolatin1", WINDOWS_1252},
      {"ibm819", WINDOWS_1252},
      {"iso-8859-1", WINDOWS_1252},
      {"iso-ir-100", WINDOWS_1252},
      {"iso8859-1", WINDOWS_1252},
      {"iso88591", WINDOWS_1252},
      {"iso_8859-1", WINDOWS_1252},
      {"iso_8859-1:1987", WINDOWS_1252},
      {"l1", WINDOWS_1252},
      {"latin1", WINDOWS_1252},
      {"us-ascii", WINDOWS_1252},
      {"x-cp1252", WINDOWS_1252},
  };

  Value name = zx_method(zx_method(to_text(label), "trim"), "toLowerCase");
  for (size_t i = 0; i < sizeof labels / sizeof *labels; i++) {
    if (zx_equal(name, labels[i].name)) {
      return labels[i].encoding;
    }
  }
  Value error = zxv_range_error(
      zx_join("The \"", to_text(label), "\" encoding is not supported"));
  coded_error(error, "ERR_ENCODING_NOT_SUPPORTED");
  return 0;
}

static Value new_object(Value target, Value parent) {
  if (missing(target)) {
    type_error("Class constructor cannot be invoked without 'new'");
  }
  Value own = zx_get(target, "prototype"), made = zx_object();
  zxv_set_prototype(made, object(own) ? own : parent);
  return made;
}

static Value construct_encoder(Value target) {
  return new_object(target, zx_get(encoder, "prototype"));
}

static Value encode(Value unused, Value args) {
  (void)unused;
  Value source = zx_get(args, 1);
  return utf8_bytes(zxv_same(source, zx_undefined()) ? zx("") : to_text(source));
}

static Value encode_into(Value unused, Value args) {
  (void)unused;
  Value target = zx_get(args, 2);
  if (!object(target) ||
      !zx_equal(zx_get(target, WELL_KNOWN("toStringTag")), "Uint8Array")) {
    wrong_argument("The \"dest\" argument must be an instance of Uint8Array");
  }
  double read, written = write_utf8(to_text(zx_get(args, 1)), target, &read);
  return zx_props("read", read, "written", written);
}

static Value encoder_name(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx("utf-8");
}

static Value construct_decoder(Value target, Value label, Value options) {
  Value made = new_object(target, zx_get(decoder, "prototype"));
  int encoding = zxv_same(label, zx_undefined()) ? UTF_8 : label_encoding(label);
  int fatal = 0, ignore = 0;
  if (!missing(options)) {
    if (!object(options)) {
      wrong_argument("The \"options\" argument must be of type object");
    }
    fatal = zx_truth(zx_get(options, "fatal"));
    ignore = zx_truth(zx_get(options, "ignoreBOM"));
  }
  zx_method(states, "set", made,
            zx_props("encoding", encoding, "fatal", zx_bool(fatal), "ignoreBOM",
                     zx_bool(ignore), "started", 0, "pending", zx_undefined()));
  return made;
}

static Value decoder_state(Value args) {
  Value receiver = zx_get(args, 0);
  Value state = object(receiver) ? zx_method(states, "get", receiver) : zx_undefined();
  if (missing(state)) {
    coded_error(zxv_type_error(zx("Value of \"this\" must be of type TextDecoder")),
                "ERR_INVALID_THIS");
  }
  return state;
}

/* The bytes that a buffer or a view of any kind covers. */
static Value input_bytes(Value input) {
  if (zxv_same(input, zx_undefined())) {
    return zxv_new_bytes(zx(0));
  }
  Value tag = object(input) ? zx_get(input, WELL_KNOWN("toStringTag")) : zx("");
  if (zx_equal(tag, "Uint8Array")) {
    return input;
  }
  int whole = zx_equal(tag, "ArrayBuffer") || zx_equal(tag, "SharedArrayBuffer");
  if (!whole && (!object(input) || !zxv_is_number(zx_get(input, "byteOffset")) ||
                 !object(zx_get(input, "buffer")))) {
    wrong_argument("The \"input\" argument must be an instance of ArrayBuffer or "
                   "ArrayBufferView");
  }
  Value make = zx_get(zxv_new_bytes(zx(0)), "constructor");
  Value parts = whole ? zx_list(input)
                      : zx_list(zx_get(input, "buffer"), zx_get(input, "byteOffset"),
                                zx_get(input, "byteLength"));
  return zxv_call3(ENGINE_CONSTRUCT, make, parts, make);
}

static void invalid_data(int encoding) {
  Value error = zxv_type_error(zx_join("The encoded data was not valid for encoding ",
                                       encoding_names[encoding]));
  coded_error(error, "ERR_ENCODING_INVALID_ENCODED_DATA");
}

/* PENDING holds the bytes of an unfinished unit or pair from the last call. */
static Value read_utf16(Value bytes, Value *pending, int big, int stream, int fatal) {
  Text out = {zx_array(), zx(""), 0};
  Value before = *pending;
  *pending = zx_undefined();
  double i = missing(before) ? 0 : -zx_length(before), end = zx_length(bytes);
  while (i < end) {
    unsigned units[2];
    int have = 0;
    double at = i;
    for (; have < 2 && at + 1 < end; at += 2) {
      unsigned a = input_byte(bytes, at, before), b = input_byte(bytes, at + 1, before);
      units[have++] = big ? a << 8 | b : b << 8 | a;
      if (units[0] < 0xd800 || units[0] > 0xdbff) {
        break;
      }
    }
    int high = have && units[0] >= 0xd800 && units[0] <= 0xdbff;
    if (stream && (!have || (high && have < 2))) {
      *pending = zx_array();
      while (i < end) {
        zxv_append(*pending, zx((double)input_byte(bytes, i++, before)));
      }
      break;
    }
    if (high && have == 2 && units[1] >= 0xdc00 && units[1] <= 0xdfff) {
      append(&out, units[0]);
      append(&out, units[1]);
      i += 4;
      continue;
    }
    int broken = !have || (units[0] >= 0xd800 && units[0] <= 0xdfff);
    if (broken && fatal) {
      invalid_data(big ? UTF_16BE : UTF_16LE);
    }
    append(&out, broken ? 0xfffd : units[0]);
    /* A half pair before a half unit is one mistake. */
    i = !have || (high && have < 2) ? end : i + 2;
  }
  return joined(&out);
}

static Value read_windows(Value bytes) {
  static const unsigned short upper[] = {
      0x20ac, 0x81,   0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
      0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8d,   0x017d, 0x8f,
      0x90,   0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
      0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0x9d,   0x017e, 0x0178};
  Text out = {zx_array(), zx(""), 0};
  for (int i = 0, end = zx_length(bytes); i < end; i++) {
    unsigned byte = (unsigned)byte_at(bytes, i);
    append(&out, byte >= 0x80 && byte < 0xa0 ? upper[byte - 0x80] : byte);
  }
  return joined(&out);
}

static Value decode(Value unused, Value args) {
  (void)unused;
  Value state = decoder_state(args), bytes = input_bytes(zx_get(args, 1));
  Value options = zx_get(args, 2);
  int stream = object(options) && zx_truth(zx_get(options, "stream"));
  int encoding = (int)zx_number(zx_get(state, "encoding"));
  int fatal = zx_truth(zx_get(state, "fatal"));
  int started = zx_truth(zx_get(state, "started"));
  Value pending = zx_get(state, "pending");
  /* An error starts the decoder again too. */
  zx_set(state, "started", 0);
  zx_set(state, "pending", zx_undefined());
  Value text = encoding == UTF_8
                   ? read_utf8(bytes, 0, zx_length(bytes), &pending, stream, fatal)
               : encoding == WINDOWS_1252
                   ? read_windows(bytes)
                   : read_utf16(bytes, &pending, encoding == UTF_16BE, stream, fatal);
  if (stream) {
    zx_set(state, "started", started || zx_length(text) > 0);
    zx_set(state, "pending", pending);
  }
  if (!started && encoding != WINDOWS_1252 && zx_length(text) &&
      zx_char_code(text, 0) == 0xfeff && !zx_truth(zx_get(state, "ignoreBOM"))) {
    return zxv_units_after(text, 1);
  }
  return text;
}

static Value decoder_name(Value unused, Value args) {
  (void)unused;
  return zx(encoding_names[(int)zx_number(zx_get(decoder_state(args), "encoding"))]);
}

static Value decoder_option(Value name, Value args) {
  return zx_get(decoder_state(args), name);
}

/* The Web IDL lets scripts list the members of its classes. */
static void add_method(Value holder, const char *name, Value function) {
  zxv_define_property(
      holder, zx(name),
      zx_props("value", function, "writable", 1, "enumerable", 1, "configurable", 1));
}

static void add_getter(Value holder, const char *name, Value get) {
  zxv_define_property(holder, zx(name),
                      zx_props("get", get, "enumerable", 1, "configurable", 1));
}

#define GETTER(holder, name, function)                                                 \
  add_getter((holder), (name),                                                         \
             zxv_bind_receiver(function, zx(name), zx("get " name), zx(0)))
#define METHOD(holder, name, length, function)                                         \
  add_method((holder), (name),                                                         \
             zxv_bind_receiver(function, zx_undefined(), zx(name), zx(length)))

static Value make_class(const char *name, Value construct) {
  Value made = zx_call(ENGINE_WRAP, construct, 3, 0, 0);
  Value parent = zx_get(made, "prototype");
  zxv_define_property(made, zx("prototype"), zx_props("value", parent, "writable", 0));
  zxv_define_property(made, zx("name"), zx_props("value", name, "configurable", 1));
  zxv_define_property(parent, WELL_KNOWN("toStringTag"),
                      zx_props("value", name, "configurable", 1));
  return made;
}

static Value getTextEncoder(void) {
  if (missing(encoder)) {
    encoder = make_class("TextEncoder", zxv_callback(construct_encoder));
    Value parent = zx_get(encoder, "prototype");
    GETTER(parent, "encoding", encoder_name);
    METHOD(parent, "encode", 0, encode);
    METHOD(parent, "encodeInto", 2, encode_into);
  }
  return encoder;
}

static Value getTextDecoder(void) {
  if (missing(decoder)) {
    states = NEW_WEAK_MAP();
    decoder = make_class("TextDecoder", zxv_callback(construct_decoder));
    Value parent = zx_get(decoder, "prototype");
    METHOD(parent, "decode", 0, decode);
    GETTER(parent, "encoding", decoder_name);
    GETTER(parent, "fatal", decoder_option);
    GETTER(parent, "ignoreBOM", decoder_option);
  }
  return decoder;
}

static void zx_module_init(void) {
  encoder = decoder = states = zx_undefined();
  zxv_export("getTextEncoder", zxv_callback(getTextEncoder));
  zxv_export("getTextDecoder", zxv_callback(getTextDecoder));
}
