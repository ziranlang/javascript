/* The algorithms of the typed arrays' prototype for everything the engine's
 * operations leave out: receivers that are no typed arrays, operands that still have
 * to become numbers, and results made by a subclass or by Symbol.species. */
#include "array.h"

/* What NUMERIC does with its first operand, and two kinds it counts. */
enum {
  NEW_VIEW = 0,
  KIND_OF = 6,
  LENGTH_OF,
  TRACKS,
  INITIAL_OFFSET,
  BUFFER = 1,
  BIG_INT64 = 13
};

static Value ask(int question, Value value) {
  return zxv_call3(ENGINE_NUMERIC, zx(BUFFER), zx(question), value);
}

static int view_kind(Value value) {
  return (int)zx_number(ask(KIND_OF, value));
}

/* The engine's own length, whatever property has that name. Negative while the view
 * lies outside its buffer. */
static double raw_length(Value value) {
  if (!view_kind(value)) {
    type_error("this is not a typed array");
  }
  return zx_number(ask(LENGTH_OF, value));
}

static double view_length(Value value) {
  double length = raw_length(value);
  if (length < 0) {
    type_error("the typed array lost its buffer");
  }
  return length;
}

static Value plain_view(Value view, double length) {
  return zxv_call3(ENGINE_NUMERIC, zx(view_kind(view)), zx(NEW_VIEW), zx(length));
}

/* VALUE as the view would store it. */
static Value element(Value view, Value value) {
  Value cell = plain_view(view, 1);
  zx_set(cell, 0, value);
  return zx_get(cell, 0);
}

/* A view for the results of VIEW's methods, which CLASS makes from ARGS. */
static Value make(Value class, Value view, Value args) {
  Value out = construct(class, args);
  double length = view_length(out);
  if ((view_kind(out) >= BIG_INT64) != (view_kind(view) >= BIG_INT64)) {
    type_error("the species made a typed array of another content type");
  }
  if (zx_length(args) == 1 && length < zx_number(zx_get(args, 0))) {
    type_error("the species made a typed array that is too short");
  }
  return out;
}

static Value own_class(Value view) {
  Value class = zx_get(view, "constructor");
  if (!missing(class) && !object(class)) {
    type_error("the constructor of a typed array is not an object");
  }
  return class;
}

static Value species_view(Value view, double length) {
  Value class = species_class(own_class(view));
  return missing(class) ? plain_view(view, length) : make(class, view, zx_list(length));
}

static Value at(Value receiver, Value args, Value method) {
  (void)method;
  double length = view_length(receiver), index = integer(zx_get(args, 0));
  index += index < 0 ? length : 0;
  return index < 0 || index >= length ? zx_undefined() : zx_get(receiver, index);
}

static Value slice(Value receiver, Value args, Value method) {
  (void)method;
  double length = view_length(receiver), first = position(zx_get(args, 0), length, 0);
  double count = fmax(position(zx_get(args, 1), length, length) - first, 0);
  Value out = species_view(receiver, count);
  if (count) {
    count = fmin(count, view_length(receiver) - first);
  }
  for (double at = 0; at < count; at++) {
    zx_set(out, at, zx_get(receiver, first + at));
  }
  return out;
}

static Value subarray(Value receiver, Value args, Value method) {
  double length = fmax(raw_length(receiver), 0);
  /* The public byteOffset is zero while the view is out of bounds. */
  double offset = zx_number(ask(INITIAL_OFFSET, receiver));
  double first = position(zx_get(args, 0), length, 0);
  int open = missing(zx_get(args, 1)) && zx_truth(ask(TRACKS, receiver));
  double count = fmax(position(zx_get(args, 1), length, length) - first, 0);
  (void)method;
  Value class = species_class(own_class(receiver));
  double width = zx_number(zx_get(receiver, "BYTES_PER_ELEMENT"));
  Value buffer = zx_get(receiver, "buffer");
  offset += first * width;
  if (missing(class)) {
    return zxv_call(ENGINE_NUMERIC, zx_list(view_kind(receiver), NEW_VIEW, buffer,
                                            offset, open ? zx_undefined() : zx(count)));
  }
  return make(class, receiver,
              open ? zx_list(buffer, offset) : zx_list(buffer, offset, count));
}

static Value filter(Value receiver, Value args, Value method) {
  double length = view_length(receiver), count = 0;
  Value body = callback(args), self = zx_get(args, 1), kept = zx_array();
  (void)method;
  for (double at = 0; at < length; at++) {
    Value item = zx_get(receiver, at);
    if (zx_truth(zxv_call_receiver(body, self, zx_list(item, at, receiver)))) {
      zx_set(kept, count++, item);
    }
  }
  Value out = species_view(receiver, count);
  for (double at = 0; at < count; at++) {
    zx_set(out, at, zx_get(kept, at));
  }
  return out;
}

static Value map(Value receiver, Value args, Value method) {
  double length = view_length(receiver);
  Value body = callback(args), self = zx_get(args, 1);
  Value out = species_view(receiver, length);
  (void)method;
  for (double at = 0; at < length; at++) {
    Value item = zx_get(receiver, at);
    zx_set(out, at, zxv_call_receiver(body, self, zx_list(item, at, receiver)));
  }
  return out;
}

/* Copies the elements of any object with a length. */
static Value set(Value receiver, Value args, Value method) {
  raw_length(receiver);
  Value source = zx_get(args, 0);
  double offset = integer(zx_get(args, 1));
  if (offset < 0) {
    zxv_throw(zxv_range_error(zx("offset is out of bounds")));
  }
  if (view_kind(source)) {
    return zxv_call_this(method, receiver, zx_list(source, offset));
  }
  double length = view_length(receiver);
  source = to_list(source);
  double count = length_of(source);
  if (offset + count > length) {
    zxv_throw(zxv_range_error(zx("offset is out of bounds")));
  }
  for (double at = 0; at < count; at++) {
    zx_set(receiver, offset + at, zx_get(source, at));
  }
  return zx_undefined();
}

static Value fill(Value receiver, Value args, Value method) {
  double length = view_length(receiver);
  Value value = element(receiver, zx_get(args, 0));
  double first = position(zx_get(args, 1), length, 0);
  double end = position(zx_get(args, 2), length, length);
  return zxv_call_this(method, receiver, zx_list(value, first, end));
}

static Value with(Value receiver, Value args, Value method) {
  double length = view_length(receiver), index = integer(zx_get(args, 0));
  Value value = element(receiver, zx_get(args, 1));
  index += index < 0 ? length : 0;
  (void)method;
  if (index < 0 || index >= raw_length(receiver)) {
    zxv_throw(zxv_range_error(zx("Invalid typed array index")));
  }
  Value out = plain_view(receiver, length);
  for (double at = 0; at < length; at++) {
    zx_set(out, at, at == index ? value : zx_get(receiver, at));
  }
  return out;
}

static Value copyWithin(Value receiver, Value args, Value method) {
  double length = view_length(receiver), to = position(zx_get(args, 0), length, 0);
  double from = position(zx_get(args, 1), length, 0);
  double end = position(zx_get(args, 2), length, length);
  return zxv_call_this(method, receiver,
                       zx_list(to, from, fmin(end, from + length - to)));
}

static Value find_value(Value receiver, Value args, int kind) {
  double length = view_length(receiver);
  if (!length) {
    return kind == INCLUDES ? zx_bool(0) : zx(-1);
  }
  return search(receiver, args, length, kind);
}

static Value includes(Value receiver, Value args, Value method) {
  (void)method;
  return find_value(receiver, args, INCLUDES);
}

static Value indexOf(Value receiver, Value args, Value method) {
  (void)method;
  return find_value(receiver, args, FIRST);
}

static Value lastIndexOf(Value receiver, Value args, Value method) {
  (void)method;
  return find_value(receiver, args, LAST);
}

static Value join(Value receiver, Value args, Value method) {
  (void)method;
  double length = view_length(receiver);
  return joined(receiver, args, length);
}

static Value toLocaleString(Value receiver, Value args, Value method) {
  (void)method;
  return locale_text(receiver, args, view_length(receiver));
}

#define EXPORT(name) zxv_export(#name, zxv_callback(name))

static void zx_module_init(void) {
  EXPORT(at);
  EXPORT(slice);
  EXPORT(subarray);
  EXPORT(filter);
  EXPORT(map);
  EXPORT(set);
  EXPORT(fill);
  EXPORT(with);
  EXPORT(copyWithin);
  EXPORT(includes);
  EXPORT(indexOf);
  EXPORT(lastIndexOf);
  EXPORT(join);
  EXPORT(toLocaleString);
}
