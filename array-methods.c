/* The algorithms of Array.prototype for everything the engine's operations leave
 * out: objects that only look like arrays, results made by a subclass or by
 * Symbol.species, and positions that still have to become numbers. */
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
  SPECIES,
  SPREADABLE
};

static Value operations;

static void installArray(Value table) {
  operations = table;
}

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

/* An own element, even where the prototype has a setter for its index. */
static void create(Value list, double index, Value value) {
  if (!zx_truth(zxv_call3(zx_get(operations, DEFINE), list, zx_text(index),
                          zx_props("value", value, "writable", 1, "enumerable", 1,
                                   "configurable", 1)))) {
    type_error("an array element cannot be added");
  }
}

static void drop(Value list, double index) {
  if (!zx_truth(zxv_call2(zx_get(operations, DELETE), list, zx_text(index)))) {
    type_error("an array element cannot be deleted");
  }
}

static void check_length(double length) {
  if (length > LAST_INDEX) {
    type_error("an array would become too long");
  }
}

static Value new_list(double length) {
  if (length > 4294967295.0) {
    zxv_throw(zxv_range_error(zx("Invalid array length")));
  }
  Value list = zx_array();
  if (length) {
    zx_set(list, "length", length);
  }
  return list;
}

/* The result belongs to the class of the source, or to its species. */
static Value species(Value list, double length) {
  Value class = zx_undefined();
  if (zx_truth(zxv_call1(zx_get(operations, IS_ARRAY), list))) {
    class = zx_get(list, "constructor");
    if (object(class)) {
      class = zxv_get(class, zx_get(operations, SPECIES));
      if (zxv_value_type(class) == ZXV_NULL) {
        class = zx_undefined();
      }
    }
  }
  if (missing(class)) {
    return new_list(length);
  }
  if (!zx_truth(zxv_call1(zx_get(operations, IS_CONSTRUCTOR), class))) {
    type_error("the species of an array is not a constructor");
  }
  return zxv_call3(zx_get(operations, CONSTRUCT), class, zx_list(length), class);
}

static Value callback(Value args) {
  Value body = zx_get(args, 0);
  if (zxv_value_type(body) != ZXV_FUNCTION) {
    type_error("an array callback must be a function");
  }
  return body;
}

enum { EVERY, SOME, EACH, MAP, FILTER, FIND, FIND_LAST, FIND_INDEX, FIND_LAST_INDEX };

static Value visit(Value receiver, Value args, int kind) {
  Value list = to_list(receiver);
  double length = length_of(list), count = 0;
  Value body = callback(args), self = zx_get(args, 1), out = zx_undefined();
  if (kind == MAP || kind == FILTER) {
    out = species(list, kind == MAP ? length : 0);
  }
  for (double step = 0; step < length; step++) {
    double at = kind == FIND_LAST || kind == FIND_LAST_INDEX ? length - 1 - step : step;
    if (kind < FIND && !has(list, at)) {
      continue;
    }
    Value item = zx_get(list, at);
    Value got = zxv_call_receiver(body, self, zx_list(item, at, list));
    if (kind == MAP) {
      create(out, at, got);
    } else if (kind != EACH && zx_truth(got) != (kind == EVERY)) {
      if (kind != FILTER) {
        return kind <= SOME ? zx_bool(kind == SOME) : kind <= FIND_LAST ? item : zx(at);
      }
      create(out, count++, item);
    }
  }
  return kind <= SOME ? zx_bool(kind == EVERY) : kind < FIND_INDEX ? out : zx(-1);
}

#define VISIT(name, kind)                                                              \
  static Value name(Value receiver, Value args, Value method) {                        \
    (void)method;                                                                      \
    return visit(receiver, args, kind);                                                \
  }

VISIT(every, EVERY)
VISIT(some, SOME)
VISIT(forEach, EACH)
VISIT(map, MAP)
VISIT(filter, FILTER)
VISIT(find, FIND)
VISIT(findLast, FIND_LAST)
VISIT(findIndex, FIND_INDEX)
VISIT(findLastIndex, FIND_LAST_INDEX)

static Value fold(Value receiver, Value args, int right) {
  Value list = to_list(receiver);
  double length = length_of(list), step = 0;
  Value body = callback(args), result = zx_get(args, 1);
  int started = zx_length(args) > 1;
  for (; step < length; step++) {
    double at = right ? length - 1 - step : step;
    if (has(list, at)) {
      Value item = zx_get(list, at);
      result = started ? zxv_call_receiver(body, zx_undefined(),
                                           zx_list(result, item, at, list))
                       : item;
      started = 1;
    }
  }
  if (!started) {
    type_error("Reduce of empty array with no initial value");
  }
  return result;
}

static Value reduce(Value receiver, Value args, Value method) {
  (void)method;
  return fold(receiver, args, 0);
}

static Value reduceRight(Value receiver, Value args, Value method) {
  (void)method;
  return fold(receiver, args, 1);
}

static double flatten(Value out, double count, Value list, double length, double depth,
                      Value body, Value self) {
  for (double at = 0; at < length; at++) {
    if (!has(list, at)) {
      continue;
    }
    Value item = zx_get(list, at);
    if (!missing(body)) {
      item = zxv_call_receiver(body, self, zx_list(item, at, list));
    }
    if (depth > 0 && zx_truth(zxv_call1(zx_get(operations, IS_ARRAY), item))) {
      count =
          flatten(out, count, item, length_of(item), depth - 1, zx_undefined(), self);
    } else {
      check_length(count + 1);
      create(out, count++, item);
    }
  }
  return count;
}

static Value flat(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver), depth = zx_get(args, 0);
  double length = length_of(list), levels = missing(depth) ? 1 : integer(depth);
  Value out = species(list, 0);
  flatten(out, 0, list, length, levels, zx_undefined(), zx_undefined());
  return out;
}

static Value flatMap(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list);
  Value body = callback(args), out = species(list, 0);
  flatten(out, 0, list, length, 1, body, zx_get(args, 1));
  return out;
}

static Value concat(Value receiver, Value args, Value method) {
  (void)method;
  Value item = to_list(receiver), out = species(item, 0);
  double count = 0;
  for (int i = 0; i <= zx_length(args); i++) {
    if (i) {
      item = zx_get(args, i - 1);
    }
    int spread = 0;
    if (object(item)) {
      Value flag = zxv_get(item, zx_get(operations, SPREADABLE));
      spread = zx_truth(missing(flag) ? zxv_call1(zx_get(operations, IS_ARRAY), item)
                                      : flag);
    }
    double length = spread ? length_of(item) : 1;
    check_length(count + length);
    for (double at = 0; at < length; at++) {
      if (!spread || has(item, at)) {
        create(out, count + at, spread ? zx_get(item, at) : item);
      }
    }
    count += length;
  }
  zx_set(out, "length", count);
  return out;
}

static Value slice(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), first = position(zx_get(args, 0), length, 0);
  double count = fmax(position(zx_get(args, 1), length, length) - first, 0);
  Value out = species(list, count);
  for (double at = 0; at < count; at++) {
    if (has(list, first + at)) {
      create(out, at, zx_get(list, first + at));
    }
  }
  zx_set(out, "length", count);
  return out;
}

static Value at(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), index = integer(zx_get(args, 0));
  index += index < 0 ? length : 0;
  return index < 0 || index >= length ? zx_undefined() : zx_get(list, index);
}

enum { INCLUDES, FIRST, LAST };

static Value search(Value receiver, Value args, int kind) {
  Value list = to_list(receiver), wanted = zx_get(args, 0);
  double length = length_of(list), step = kind == LAST ? -1 : 1;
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

static Value includes(Value receiver, Value args, Value method) {
  (void)method;
  return search(receiver, args, INCLUDES);
}

static Value indexOf(Value receiver, Value args, Value method) {
  (void)method;
  return search(receiver, args, FIRST);
}

static Value lastIndexOf(Value receiver, Value args, Value method) {
  (void)method;
  return search(receiver, args, LAST);
}

/* Moves COUNT elements, holes included, from one position to another. */
static void move(Value list, double from, double to, double count) {
  for (double step = 0; step < count; step++) {
    double at = from < to ? count - 1 - step : step;
    if (has(list, from + at)) {
      zx_set(list, to + at, zx_get(list, from + at));
    } else {
      drop(list, to + at);
    }
  }
}

/* Replaces REMOVE elements at FIRST by the arguments from SKIP on. */
static void replace(Value list, double length, double first, double remove, Value args,
                    int skip) {
  double count = fmax(zx_length(args) - skip, 0), size = length - remove + count;
  check_length(size);
  if (count != remove) {
    move(list, first + remove, first + count, length - remove - first);
  }
  for (double at = length; at > size; at--) {
    drop(list, at - 1);
  }
  for (int i = 0; i < count; i++) {
    zx_set(list, first + i, zx_get(args, skip + i));
  }
  zx_set(list, "length", size);
}

static Value push(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list);
  replace(list, length, length, 0, args, 0);
  return zx(length + zx_length(args));
}

static Value unshift(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list);
  replace(list, length, 0, 0, args, 0);
  return zx(length + zx_length(args));
}

static Value take(Value receiver, int last) {
  Value list = to_list(receiver);
  double length = length_of(list), at = last && length ? length - 1 : 0;
  Value item = length ? zx_get(list, at) : zx_undefined();
  replace(list, length, at, length ? 1 : 0, zx_array(), 0);
  return item;
}

static Value pop(Value receiver, Value args, Value method) {
  (void)args;
  (void)method;
  return take(receiver, 1);
}

static Value shift(Value receiver, Value args, Value method) {
  (void)args;
  (void)method;
  return take(receiver, 0);
}

static double removed(Value args, double length, double first) {
  return !zx_length(args) ? 0
         : zx_length(args) < 2
             ? length - first
             : fmin(fmax(integer(zx_get(args, 1)), 0), length - first);
}

static Value splice(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), first = position(zx_get(args, 0), length, 0);
  double remove = removed(args, length, first);
  check_length(length - remove + fmax(zx_length(args) - 2, 0));
  Value out = species(list, remove);
  for (double at = 0; at < remove; at++) {
    if (has(list, first + at)) {
      create(out, at, zx_get(list, first + at));
    }
  }
  zx_set(out, "length", remove);
  replace(list, length, first, remove, args, 2);
  return out;
}

static Value copyWithin(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), to = position(zx_get(args, 0), length, 0);
  double from = position(zx_get(args, 1), length, 0);
  double count = position(zx_get(args, 2), length, length) - from;
  move(list, from, to, fmin(count, length - to));
  return list;
}

static Value fill(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), first = position(zx_get(args, 1), length, 0);
  double end = position(zx_get(args, 2), length, length);
  for (; first < end; first++) {
    zx_set(list, first, zx_get(args, 0));
  }
  return list;
}

static Value reverse(Value receiver, Value args, Value method) {
  (void)args;
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list);
  for (double low = 0; low < floor(length / 2); low++) {
    double high = length - 1 - low;
    int has_low = has(list, low);
    Value left = has_low ? zx_get(list, low) : zx_undefined();
    int has_high = has(list, high);
    Value right = has_high ? zx_get(list, high) : zx_undefined();
    if (has_high) {
      zx_set(list, low, right);
    } else if (has_low) {
      drop(list, low);
    }
    if (has_low) {
      zx_set(list, high, left);
    } else if (has_high) {
      drop(list, high);
    }
  }
  return list;
}

/* The elements in order. The engine sorts a plain array. */
static Value sorted(Value list, double length, Value compare, int holes) {
  Value items = holes ? new_list(0) : zx_array();
  for (double at = 0; at < length; at++) {
    if (holes || has(list, at)) {
      zx_method(items, "push", zx_get(list, at));
    }
  }
  return zx_method(items, "sort", compare);
}

static Value comparator(Value args) {
  Value compare = zx_get(args, 0);
  if (!missing(compare) && zxv_value_type(compare) != ZXV_FUNCTION) {
    type_error("The comparison function must be either a function or undefined");
  }
  return compare;
}

static Value sort(Value receiver, Value args, Value method) {
  (void)method;
  Value compare = comparator(args), list = to_list(receiver);
  double length = length_of(list), at = 0;
  if (length < 2) {
    return list;
  }
  Value items = sorted(list, length, compare, 0);
  for (; at < zx_length(items); at++) {
    zx_set(list, at, zx_get(items, at));
  }
  for (; at < length; at++) {
    drop(list, at);
  }
  return list;
}

static Value toSorted(Value receiver, Value args, Value method) {
  (void)method;
  Value compare = comparator(args), list = to_list(receiver);
  double length = length_of(list);
  new_list(length);
  return sorted(list, length, compare, 1);
}

static Value toReversed(Value receiver, Value args, Value method) {
  (void)args;
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list);
  Value out = new_list(length);
  for (double at = 0; at < length; at++) {
    zx_set(out, at, zx_get(list, length - 1 - at));
  }
  return out;
}

static Value toSpliced(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), first = position(zx_get(args, 0), length, 0);
  double remove = removed(args, length, first);
  double count = fmax(zx_length(args) - 2, 0), size = length - remove + count;
  check_length(size);
  Value out = new_list(size);
  for (double at = 0; at < size; at++) {
    zx_set(out, at,
           at < first           ? zx_get(list, at)
           : at < first + count ? zx_get(args, at - first + 2)
                                : zx_get(list, at - count + remove));
  }
  return out;
}

static Value with(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver);
  double length = length_of(list), index = integer(zx_get(args, 0));
  index += index < 0 ? length : 0;
  if (index < 0 || index >= length) {
    zxv_throw(zxv_range_error(zx("Invalid index")));
  }
  Value out = new_list(length);
  for (double at = 0; at < length; at++) {
    zx_set(out, at, at == index ? zx_get(args, 1) : zx_get(list, at));
  }
  return out;
}

static Value join(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver), separator = zx_get(args, 0), out = zx("");
  double length = length_of(list);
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

static Value toString(Value receiver, Value args, Value method) {
  (void)args;
  (void)method;
  Value list = to_list(receiver), joins = zx_get(list, "join");
  if (zxv_value_type(joins) != ZXV_FUNCTION) {
    joins = zx_get(zx_object(), "toString");
  }
  return zxv_call_receiver(joins, list, zx_array());
}

/* The lists whose text is being made: one inside itself adds nothing. */
static Value open;

static Value locale_text(Value list, Value args) {
  double length = length_of(list);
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

static Value toLocaleString(Value receiver, Value args, Value method) {
  (void)method;
  Value list = to_list(receiver), outer = open;
  for (Value link = outer; object(link); link = zx_get(link, 1)) {
    if (zxv_same(zx_get(link, 0), list)) {
      return zx("");
    }
  }
  open = zx_list(list, outer);
  Value done = zx_protect(zxv_callback(locale_text), list, args);
  open = outer;
  if (!zx_truth(zx_get(done, 0))) {
    zxv_throw(zx_get(done, 1));
  }
  return zx_get(done, 1);
}

#define EXPORT(name) zxv_export(#name, zxv_callback(name))

static void zx_module_init(void) {
  EXPORT(installArray);
  EXPORT(at);
  EXPORT(slice);
  EXPORT(includes);
  EXPORT(indexOf);
  EXPORT(lastIndexOf);
  EXPORT(find);
  EXPORT(findLast);
  EXPORT(findIndex);
  EXPORT(findLastIndex);
  EXPORT(every);
  EXPORT(some);
  EXPORT(filter);
  EXPORT(forEach);
  EXPORT(map);
  EXPORT(flatMap);
  EXPORT(reduce);
  EXPORT(reduceRight);
  EXPORT(flat);
  EXPORT(concat);
  EXPORT(with);
  EXPORT(toReversed);
  EXPORT(toSorted);
  EXPORT(toSpliced);
  EXPORT(pop);
  EXPORT(shift);
  EXPORT(push);
  EXPORT(unshift);
  EXPORT(splice);
  EXPORT(reverse);
  EXPORT(sort);
  EXPORT(fill);
  EXPORT(copyWithin);
  EXPORT(join);
  EXPORT(toString);
  EXPORT(toLocaleString);
}
