/* What the methods of arrays and of typed arrays have in common. */
#include <math.h>
#include <zx.h>

#include "common.h"

#define LAST_INDEX 9007199254740991.0

/* The order in which an importing frontend supplies the operations. */
enum {
  HAS,
  DEFINE,
  DELETE,
  CONSTRUCT,
  IS_CONSTRUCTOR,
  IS_ARRAY,
  TO_OBJECT,
  NUMERIC,
  SPECIES,
  SPREADABLE
};

static Value operations;

static int missing(Value value) {
  return zxv_value_type(value) == ZXV_UNDEFINED;
}

static Value to_list(Value receiver) {
  int type = zxv_value_type(receiver);
  if (type == ZXV_UNDEFINED || type == ZXV_NULL) {
    type_error("an array method was called on null or undefined");
  }
  return object(receiver) ? receiver
                          : zxv_call1(zx_get(operations, TO_OBJECT), receiver);
}

static double integer(Value value) {
  double number = missing(value) ? 0 : zx_number(value);
  return number != number ? 0 : trunc(number);
}

static double length_of(Value list) {
  double length = integer(zx_get(list, "length"));
  return length > 0 ? fmin(length, LAST_INDEX) : 0;
}

/* A position counted from either end and kept inside the list. */
static double position(Value value, double length, double otherwise) {
  if (missing(value)) {
    return otherwise;
  }
  double at = integer(value);
  return at < 0 ? fmax(at + length, 0) : fmin(at, length);
}

static int has(Value list, double index) {
  return zx_truth(zxv_call2(zx_get(operations, HAS), list, zx_text(index)));
}

/* The class that makes the results of LIST's methods, undefined for the plain one. */
static Value species_class(Value class) {
  if (object(class)) {
    class = zxv_get(class, zx_get(operations, SPECIES));
    if (zxv_value_type(class) == ZXV_NULL) {
      class = zx_undefined();
    }
  }
  if (!missing(class) &&
      !zx_truth(zxv_call1(zx_get(operations, IS_CONSTRUCTOR), class))) {
    type_error("the species of a list is not a constructor");
  }
  return class;
}

static Value construct(Value class, Value args) {
  return zxv_call3(zx_get(operations, CONSTRUCT), class, args, class);
}

static Value callback(Value args) {
  Value body = zx_get(args, 0);
  if (zxv_value_type(body) != ZXV_FUNCTION) {
    type_error("an array callback must be a function");
  }
  return body;
}

enum { INCLUDES, FIRST, LAST };

static Value search(Value list, Value args, double length, int kind) {
  Value wanted = zx_get(args, 0);
  double step = kind == LAST ? -1 : 1;
  double at = kind == LAST ? length - 1 : 0;
  if (length && zx_length(args) > 1) {
    at = integer(zx_get(args, 1));
    at += at < 0 ? length : 0;
    at = kind == LAST ? fmin(at, length - 1) : fmax(at, 0);
  }
  for (; at >= 0 && at < length; at += step) {
    if (kind == INCLUDES || has(list, at)) {
      Value item = zx_get(list, at);
      if (zx_equal(item, wanted) ||
          (kind == INCLUDES && zxv_is_number(item) && zxv_is_number(wanted) &&
           zx_number(item) != zx_number(item) &&
           zx_number(wanted) != zx_number(wanted))) {
        return kind == INCLUDES ? zx_bool(1) : zx(at + 0.0);
      }
    }
  }
  return kind == INCLUDES ? zx_bool(0) : zx(-1);
}

static Value joined(Value list, Value args, double length) {
  Value separator = zx_get(args, 0), out = zx("");
  separator = missing(separator) ? zx(",") : to_text(separator);
  for (double at = 0; at < length; at++) {
    Value item = zx_get(list, at);
    int type = zxv_value_type(item);
    out = at ? zxv_concat(out, separator) : out;
    if (type != ZXV_UNDEFINED && type != ZXV_NULL) {
      out = zxv_concat(out, to_text(item));
    }
  }
  return out;
}

/* The texts of the elements for the language and options in ARGS. */
static Value locale_text(Value list, Value args, double length) {
  Value out = zx(""), operands = zx_list(zx_get(args, 0), zx_get(args, 1));
  for (double at = 0; at < length; at++) {
    Value item = zx_get(list, at);
    int type = zxv_value_type(item);
    out = at ? zx_join(out, ",") : out;
    if (type != ZXV_UNDEFINED && type != ZXV_NULL) {
      Value own = zx_get(item, "toLocaleString");
      if (zxv_value_type(own) != ZXV_FUNCTION) {
        type_error("toLocaleString is not a function");
      }
      out = zxv_concat(out, to_text(zxv_call_receiver(own, item, operands)));
    }
  }
  return out;
}
