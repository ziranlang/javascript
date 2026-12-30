/* The operand rules of String.prototype's methods. The engine's operations take
 * texts and numbers. Any other receiver or operand comes here, is converted as
 * ECMAScript requires, and goes back to the same method. */
#include <zx.h>

#include "common.h"
#include "number.h"

/* An omitted position stays omitted. */
static Value to_position(Value value) {
  int type = zxv_value_type(value);
  if (type == ZXV_NUMBER || type == ZXV_UNDEFINED) {
    return value;
  }
  return zx(to_number(value, WELL_KNOWN("toPrimitive")));
}

/* The arguments are a fresh array, so positions are converted in their place. */
static void positions(Value args, int first) {
  for (int i = first; i < zx_length(args); i++) {
    zx_set(args, i, to_position(zx_get(args, i)));
  }
}

static Value numberOperands(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  positions(args, 0);
  return zxv_call_this(method, receiver, args);
}

static Value textOperand(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value search = to_text(zx_get(args, 0));
  return zxv_call_this(method, receiver, zx_list(search, to_position(zx_get(args, 1))));
}

/* A search for a part refuses a pattern, which would never be found as text. */
static Value partOperand(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value part = zx_get(args, 0);
  int type = zxv_value_type(part);
  if (type == ZXV_OBJECT || type == ZXV_USERDATA || type == ZXV_FUNCTION ||
      type == ZXV_ARRAY) {
    Value matcher = zx_get(part, WELL_KNOWN("match"));
    if (zxv_value_type(matcher) == ZXV_UNDEFINED
            ? zx_equal(zxv_call1(ENGINE_STATE_NAME, part), "RegExp")
            : zx_truth(matcher)) {
      zxv_throw(zxv_type_error(zx("a regular expression is not a text to search for")));
    }
  }
  return textOperand(receiver, args, method);
}

static Value padOperands(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value width = to_position(zx_get(args, 0)), fill = zx_get(args, 1);
  /* ToLength truncates fractions. A short width or NaN skips ToString(fill). */
  if (!(zx_number(width) >= zx_length(receiver) + 1.0)) {
    return receiver;
  }
  if (zxv_value_type(fill) != ZXV_UNDEFINED) {
    fill = to_text(fill);
  }
  return zxv_call_this(method, receiver, zx_list(width, fill));
}

static Value textOperands(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  for (int i = 0; i < zx_length(args); i++) {
    zx_set(args, i, to_text(zx_get(args, i)));
  }
  return zxv_call_this(method, receiver, args);
}

static Value textReceiver(Value receiver, Value args, Value method) {
  return zxv_call_this(method, to_text(receiver), args);
}

/* One language tag or a list of them, of which the first one counts. */
static Value languageOperand(Value receiver, Value args, Value method) {
  receiver = to_text(receiver);
  Value tags = zx_get(args, 0), first = zx_undefined();
  int type = zxv_value_type(tags), count = 0;
  if (type == ZXV_STRING) {
    zxv_throw(zxv_range_error(zx("Incorrect locale information provided")));
  }
  if (type == ZXV_NULL) {
    zxv_throw(zxv_type_error(zx("Cannot convert undefined or null to object")));
  }
  Value key = zx_call(zx_import("./temporal-state.c", "localeKey"));
  if (type == ZXV_OBJECT &&
      zxv_value_type(zxv_call2(ENGINE_STATE_GET, tags, key)) == ZXV_ARRAY) {
    tags = zx_list(tags);
    count = 1;
  } else if (type == ZXV_OBJECT || type == ZXV_ARRAY || type == ZXV_USERDATA) {
    /* An object without a length is an empty list. */
    Value size = zx_get(tags, "length");
    double length = zxv_is_number(size) ? zx_number(size) : 0;
    count = length > 0 ? (int)(length < 0x7fffffff ? length : 0x7fffffff) : 0;
  }
  for (int i = 0; i < count; i++) {
    Value tag = zx_get(tags, i);
    int kind = zxv_value_type(tag);
    if (kind != ZXV_STRING && kind != ZXV_OBJECT && kind != ZXV_USERDATA) {
      zxv_throw(zxv_type_error(zx("Language ID should be string or object.")));
    }
    tag = to_text(tag);
    zxv_call_this(method, zx(""), zx_list(tag));
    first = i ? first : tag;
  }
  return zxv_call_this(method, receiver, zx_list(first));
}

/* Annex B CreateHTML quotes only double quotes in an attribute. The body
 * and all other UTF-16 code units are preserved verbatim. */
static Value quoted_attribute(Value input) {
  Value text = to_text(input), parts = zx_array();
  int start = 0;
  for (int i = 0; i < zx_length(text); i++) {
    if (zx_char_code(text, i) == '"') {
      zxv_append(parts, zxv_units(text, start, i - start));
      zxv_append(parts, zx("&quot;"));
      start = i + 1;
    }
  }
  if (!start) {
    return text;
  }
  zxv_append(parts, zxv_units_after(text, start));
  return zxv_join_items(parts, zx(""));
}

static Value markup(Value receiver, Value args, const char *opening,
                    const char *closing, int attribute) {
  if (zxv_value_type(receiver) == ZXV_NULL ||
      zxv_value_type(receiver) == ZXV_UNDEFINED) {
    type_error("String method requires a receiver");
  }
  Value body = to_text(receiver), prefix = zx(opening);
  if (attribute) {
    prefix = zx_join(prefix, quoted_attribute(zx_get(args, 0)), "\">");
  }
  return zx_join(prefix, body, closing);
}

static Value fixedText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<tt>", "</tt>", 0);
}

static Value anchorText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<a name=\"", "</a>", 1);
}

static Value bigText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<big>", "</big>", 0);
}

static Value blinkText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<blink>", "</blink>", 0);
}

static Value boldText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<b>", "</b>", 0);
}

static Value fontcolorText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<font color=\"", "</font>", 1);
}

static Value fontsizeText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<font size=\"", "</font>", 1);
}

static Value italicsText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<i>", "</i>", 0);
}

static Value linkText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<a href=\"", "</a>", 1);
}

static Value smallText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<small>", "</small>", 0);
}

static Value strikeText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<strike>", "</strike>", 0);
}

static Value subText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<sub>", "</sub>", 0);
}

static Value supText(Value receiver, Value args, Value method) {
  (void)method;
  return markup(receiver, args, "<sup>", "</sup>", 0);
}

static void zx_module_init(void) {
  zxv_export("numberOperands", zxv_callback(numberOperands));
  zxv_export("textOperand", zxv_callback(textOperand));
  zxv_export("partOperand", zxv_callback(partOperand));
  zxv_export("padOperands", zxv_callback(padOperands));
  zxv_export("textOperands", zxv_callback(textOperands));
  zxv_export("textReceiver", zxv_callback(textReceiver));
  zxv_export("languageOperand", zxv_callback(languageOperand));
  zxv_export("fixedText", zxv_callback(fixedText));
  zxv_export("anchorText", zxv_callback(anchorText));
  zxv_export("bigText", zxv_callback(bigText));
  zxv_export("blinkText", zxv_callback(blinkText));
  zxv_export("boldText", zxv_callback(boldText));
  zxv_export("fontcolorText", zxv_callback(fontcolorText));
  zxv_export("fontsizeText", zxv_callback(fontsizeText));
  zxv_export("italicsText", zxv_callback(italicsText));
  zxv_export("linkText", zxv_callback(linkText));
  zxv_export("smallText", zxv_callback(smallText));
  zxv_export("strikeText", zxv_callback(strikeText));
  zxv_export("subText", zxv_callback(subText));
  zxv_export("supText", zxv_callback(supText));
}
