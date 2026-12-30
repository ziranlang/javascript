/* A module namespace has live, read-only exports. Its backing object holds only the
 * shape. Reading the value calls the binding reader. The namespace of a deferred module
 * first lets the linker-supplied evaluator complete synchronously. */
static void namespace_evaluate(Value state) {
  Value evaluate = zx_get(state, 0);
  if (!absent(evaluate)) {
    zxv_call0(evaluate);
  }
}

static int namespace_export_key(Value state, Value key) {
  if (symbol(key) || (zx_equal(key, "then") && !absent(zx_get(state, 0)))) {
    return 0;
  }
  namespace_evaluate(state);
  return 1;
}

static Value namespace_get(Value state, Value args) {
  Value key = zx_get(args, 1);
  if (!namespace_export_key(state, key)) {
    return forward_get(zx_undefined(), args);
  }
  Value read = zx_get(zx_get(state, 1), key);
  return absent(read) ? zx_undefined() : zxv_call0(read);
}

static Value namespace_set(Value state, Value args) {
  (void)state;
  (void)args;
  return zx(0);
}

static Value namespace_has(Value state, Value args) {
  namespace_export_key(state, zx_get(args, 1));
  return forward_key(engine_has, args);
}

static Value namespace_own(Value state, Value args) {
  Value key = zx_get(args, 1);
  int binding = namespace_export_key(state, key);
  Value desc = forward_key(engine_own, args);
  if (binding && !absent(desc)) {
    zx_set(desc, "value", zxv_call0(zx_get(zx_get(state, 1), key)));
  }
  return desc;
}

static Value namespace_keys(Value state, Value args) {
  (void)args;
  namespace_evaluate(state);
  Value keys = zx_get(state, 2);
  return zxv_range(keys, 0, zx_length(keys));
}

static Value namespace_define(Value state, Value args) {
  Value key = zx_get(args, 1);
  if (!namespace_export_key(state, key)) {
    return forward_define(zx_undefined(), args);
  }
  Value read = zx_get(zx_get(state, 1), key);
  if (absent(read)) {
    return zx(0);
  }
  Value current = zxv_call0(read);
  Value desc = to_descriptor(zx_get(args, 2));
  int flags = record_flags(desc);
  return zx(!record_accessor(flags) && !(flags & IS_CONFIGURABLE) &&
            (!(flags & HAS_ENUMERABLE) || (flags & IS_ENUMERABLE)) &&
            (!(flags & HAS_WRITABLE) || (flags & IS_WRITABLE)) &&
            (!(flags & HAS_VALUE) || same_value(current, zx_get(desc, 1))));
}

static Value namespace_delete(Value state, Value args) {
  namespace_export_key(state, zx_get(args, 1));
  return forward_key(engine_delete, args);
}

static Value namespace_type(Value state, Value args) {
  (void)state;
  (void)args;
  return zx(ZXV_OBJECT);
}

static Value namespace_new(Value evaluate, Value pairs, const char *name) {
  engine_install();
  Value record = zx_object(), readers = zx_object(), keys = zx_array();
  zxv_set_prototype(record, zx_null());
  zxv_set_prototype(readers, zx_null());
  for (int i = 0; i < zx_length(pairs); i += 2) {
    Value key = zx_get(pairs, i);
    zxv_append(keys, key);
    zx_set(readers, key, zx_get(pairs, i + 1));
    define_builtin_property(record, key, zx_props("writable", 1, "enumerable", 1));
  }
  Value tag = WELL_KNOWN("toStringTag");
  zxv_append(keys, tag);
  define_builtin_property(record, tag, zx_props("value", name));
  zxv_call1(engine_prevent, record);
  Value state = zx_list(evaluate, readers, keys);
  Value methods = zx_list(
      zxv_bind_method(namespace_get, state), zxv_bind_method(namespace_set, state),
      zxv_bind_method(namespace_has, state), zxv_bind_method(namespace_own, state),
      zxv_bind_method(namespace_keys, state), zxv_bind_method(namespace_define, state),
      zxv_bind_method(namespace_delete, state),
      zxv_bind_method(forward_object, engine_prototype),
      zxv_bind_method(forward_key, engine_set_prototype),
      zxv_bind_method(forward_object, engine_extensible),
      zxv_bind_method(forward_object, engine_prevent), zx_undefined(), zx_undefined(),
      zxv_bind_method(namespace_type, state));
  return zxv_invoke(ENGINE_EXOTIC_NEW, methods, record, zx(0), record);
}

static Value deferredNamespace(Value evaluate, Value pairs) {
  return namespace_new(evaluate, pairs, "Deferred Module");
}

static Value moduleNamespace(Value pairs) {
  return namespace_new(zx_undefined(), pairs, "Module");
}

/* The arguments have already been evaluated by the caller. Convert the
 * specifier before observing options, inside the import promise. Only the
 * JavaScript modules linked into this image can be resolved here. */
static Value deferredRequest(Value base, Value specifier, Value options) {
  Value path = to_text(to_primitive(specifier, primitive_key, HINT_STRING));
  if (!absent(options)) {
    if (!object(options)) {
      type_error("invalid import options");
    }
    Value attrs = read_property(options, "with");
    if (!absent(attrs)) {
      if (!object(attrs)) {
        type_error("invalid import attributes");
      }
      Value keys = zxv_call1(engine_keys, attrs);
      int unsupported = 0;
      for (int i = 0; i < zx_length(keys); i++) {
        Value key = zx_get(keys, i);
        if (symbol(key)) {
          continue;
        }
        Value desc = zxv_call2(engine_own, attrs, key);
        if (!absent(desc) && zx_truth(read_property(desc, "enumerable"))) {
          Value value = zxv_call3(engine_get, attrs, key, attrs);
          if (!zxv_is_string(value)) {
            type_error("import attribute values must be strings");
          }
          unsupported = 1;
        }
      }
      if (unsupported) {
        type_error("unsupported JavaScript import attribute");
      }
    }
  }
  int length = zx_length(path);
  if (length < 2 || zxv_char_code(path, 0) != '.' ||
      (zxv_char_code(path, 1) != '/' && (length < 3 || zxv_char_code(path, 1) != '.' ||
                                         zxv_char_code(path, 2) != '/'))) {
    type_error("expected a relative module specifier");
  }
  int prefix = zx_length(base);
  while (prefix && zxv_char_code(base, prefix - 1) != '/') {
    prefix--;
  }
  Value full = zxv_concat(zxv_units(base, 0, prefix), path);
  Value parts = zx_array();
  int count = 0;
  for (int i = 0; i < zx_length(full); i++) {
    int start = i;
    while (i < zx_length(full) && zxv_char_code(full, i) != '/') {
      i++;
    }
    Value part = zxv_units(full, start, i - start);
    if (i == start || zx_equal(part, ".")) {
      continue;
    }
    if (zx_equal(part, "..") && count && !zx_equal(zx_get(parts, count - 1), "..")) {
      count--;
    } else {
      zx_set(parts, count, part);
      count++;
    }
  }
  return zxv_join_items(zxv_range(parts, 0, count), zx("/"));
}
