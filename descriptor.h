/* ECMAScript property descriptor records: conversion, completion and the
 * compatibility test of ValidateAndApplyPropertyDescriptor. A record is an
 * array [flags, value, get, set]. Include engine.h first. */
enum {
  HAS_VALUE = 1,
  HAS_WRITABLE = 2,
  HAS_GET = 4,
  HAS_SET = 8,
  HAS_ENUMERABLE = 16,
  HAS_CONFIGURABLE = 32,
  IS_WRITABLE = 64,
  IS_ENUMERABLE = 128,
  IS_CONFIGURABLE = 256
};

static int record_flags(Value record) {
  return (int)zx_number(zx_get(record, 0));
}

static int record_accessor(int flags) {
  return (flags & (HAS_GET | HAS_SET)) != 0;
}

static int record_data(int flags) {
  return (flags & (HAS_VALUE | HAS_WRITABLE)) != 0;
}

static int has_property(Value target, const char *name) {
  return zx_truth(zxv_call2(engine_has, target, zx(name)));
}

static Value read_property(Value target, const char *name) {
  return zxv_call3(engine_get, target, zx(name), target);
}

/* ToPropertyDescriptor: present fields in order, inherited ones included. */
static Value to_descriptor(Value input) {
  if (!object(input)) {
    type_error("property description must be an object");
  }
  int flags = 0;
  Value value = zx_undefined(), get = zx_undefined(), set = zx_undefined();
  if (has_property(input, "enumerable")) {
    flags |= HAS_ENUMERABLE |
             (zx_truth(read_property(input, "enumerable")) ? IS_ENUMERABLE : 0);
  }
  if (has_property(input, "configurable")) {
    flags |= HAS_CONFIGURABLE |
             (zx_truth(read_property(input, "configurable")) ? IS_CONFIGURABLE : 0);
  }
  if (has_property(input, "value")) {
    flags |= HAS_VALUE;
    value = read_property(input, "value");
  }
  if (has_property(input, "writable")) {
    flags |=
        HAS_WRITABLE | (zx_truth(read_property(input, "writable")) ? IS_WRITABLE : 0);
  }
  if (has_property(input, "get")) {
    flags |= HAS_GET;
    get = read_property(input, "get");
    if (!callable(get) && !zxv_same(get, zx_undefined())) {
      type_error("getter must be a function");
    }
  }
  if (has_property(input, "set")) {
    flags |= HAS_SET;
    set = read_property(input, "set");
    if (!callable(set) && !zxv_same(set, zx_undefined())) {
      type_error("setter must be a function");
    }
  }
  if (record_accessor(flags) && record_data(flags)) {
    type_error("a property cannot have both accessors and a value or writable");
  }
  return zx_list(flags, value, get, set);
}

/* The engine's complete descriptor of an own property, as a record. */
static Value own_record(Value target, Value key) {
  Value object = zxv_call2(engine_own, target, key);
  if (zxv_same(object, zx_undefined())) {
    return object;
  }
  int flags = HAS_ENUMERABLE | HAS_CONFIGURABLE;
  if (zx_truth(read_property(object, "enumerable"))) {
    flags |= IS_ENUMERABLE;
  }
  if (zx_truth(read_property(object, "configurable"))) {
    flags |= IS_CONFIGURABLE;
  }
  Value accessor = zxv_call2(engine_own, object, zx("get"));
  if (!zxv_same(accessor, zx_undefined())) {
    return zx_list(flags | HAS_GET | HAS_SET, zx_undefined(),
                   read_property(object, "get"), read_property(object, "set"));
  }
  flags |= HAS_VALUE | HAS_WRITABLE;
  if (zx_truth(read_property(object, "writable"))) {
    flags |= IS_WRITABLE;
  }
  return zx_list(flags, read_property(object, "value"), zx_undefined(), zx_undefined());
}

static Value complete_descriptor(Value record) {
  int flags = record_flags(record);
  if (!record_accessor(flags)) {
    flags |= HAS_VALUE | HAS_WRITABLE;
  } else {
    flags |= HAS_GET | HAS_SET;
  }
  flags |= HAS_ENUMERABLE | HAS_CONFIGURABLE;
  return zx_list(flags, zx_get(record, 1), zx_get(record, 2), zx_get(record, 3));
}

static void define_field(Value target, const char *name, Value value) {
  zxv_define_property(
      target, zx(name),
      zx_props("value", value, "writable", 1, "enumerable", 1, "configurable", 1));
}

/* FromPropertyDescriptor: a fresh object with the present fields. */
static Value from_descriptor(Value record) {
  int flags = record_flags(record);
  Value result = zx_object();
  if (flags & HAS_VALUE) {
    define_field(result, "value", zx_get(record, 1));
  }
  if (flags & HAS_WRITABLE) {
    define_field(result, "writable", zx_bool((flags & IS_WRITABLE) != 0));
  }
  if (flags & HAS_GET) {
    define_field(result, "get", zx_get(record, 2));
  }
  if (flags & HAS_SET) {
    define_field(result, "set", zx_get(record, 3));
  }
  if (flags & HAS_ENUMERABLE) {
    define_field(result, "enumerable", zx_bool((flags & IS_ENUMERABLE) != 0));
  }
  if (flags & HAS_CONFIGURABLE) {
    define_field(result, "configurable", zx_bool((flags & IS_CONFIGURABLE) != 0));
  }
  return result;
}

/* IsCompatiblePropertyDescriptor: ValidateAndApplyPropertyDescriptor with
 * no object, against the current record (or undefined). */
static int compatible_descriptor(int extensible, Value desc, Value current) {
  if (zxv_same(current, zx_undefined())) {
    return extensible;
  }
  int flags = record_flags(desc), now = record_flags(current);
  if (!(now & IS_CONFIGURABLE)) {
    if ((flags & HAS_CONFIGURABLE) && (flags & IS_CONFIGURABLE)) {
      return 0;
    }
    if ((flags & HAS_ENUMERABLE) &&
        ((flags & IS_ENUMERABLE) != 0) != ((now & IS_ENUMERABLE) != 0)) {
      return 0;
    }
    int generic = !record_accessor(flags) && !record_data(flags);
    if (!generic && record_accessor(flags) != record_accessor(now)) {
      return 0;
    }
    if (record_accessor(now)) {
      if ((flags & HAS_GET) && !same_value(zx_get(desc, 2), zx_get(current, 2))) {
        return 0;
      }
      if ((flags & HAS_SET) && !same_value(zx_get(desc, 3), zx_get(current, 3))) {
        return 0;
      }
    } else if (!(now & IS_WRITABLE)) {
      if ((flags & HAS_WRITABLE) && (flags & IS_WRITABLE)) {
        return 0;
      }
      if ((flags & HAS_VALUE) && !same_value(zx_get(desc, 1), zx_get(current, 1))) {
        return 0;
      }
    }
  }
  return 1;
}
