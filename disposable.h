/* The methods that DisposableStack and AsyncDisposableStack share. A stack's
 * state is a list of [method, value, takes no receiver], or null once it is
 * disposed; a weak map holds it, so scripts never see it. */
static const char *stack_name;
static Value stacks, stacks_get, stacks_set, stack_prototype;
static Value reference_error, suppressed_error;

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static Value new_stack(Value parent, Value entries) {
  Value stack = zx_object();
  zxv_set_prototype(stack, parent);
  zxv_call_this(stacks_set, stacks, zx_list(stack, entries));
  return stack;
}

/* The state of a stack, or undefined for any other value. */
static Value stack_state(Value stack) {
  return object(stack) ? zxv_call_this(stacks_get, stacks, zx_list(stack))
                       : zx_undefined();
}

static Value stack_entries(Value args) {
  Value entries = stack_state(zx_get(args, 0));
  if (zxv_same(entries, zx_undefined())) {
    type_error("expected a disposable stack receiver");
  }
  return entries;
}

static Value open_entries(Value args) {
  Value entries = stack_entries(args);
  if (zxv_same(entries, zx_null())) {
    zxv_throw(zx_call(reference_error, "disposable stack is already disposed"));
  }
  return entries;
}

static Value disposal_method(Value value, Value key) {
  Value method = zxv_get(value, key);
  if (missing(method)) {
    return zx_undefined();
  }
  if (zxv_value_type(method) != ZXV_FUNCTION) {
    type_error("expected a disposal callback");
  }
  return method;
}

static void mark_disposed(Value stack) {
  zxv_call_this(stacks_set, stacks, zx_list(stack, zx_null()));
}

static Value construct_stack(Value target, Value unused) {
  (void)unused;
  if (zxv_same(target, zx_undefined())) {
    type_error("a disposable stack requires new");
  }
  Value parent = zx_get(target, "prototype");
  return new_stack(target_parent(target, parent, stack_name, stack_prototype),
                   zx_array());
}

static Value adopt_method(Value unused, Value args) {
  (void)unused;
  Value entries = open_entries(args), dispose = zx_get(args, 2);
  if (zxv_value_type(dispose) != ZXV_FUNCTION) {
    type_error("expected a disposal callback");
  }
  zxv_append(entries, zx_list(dispose, zx_get(args, 1), 1));
  return zx_get(args, 1);
}

static Value defer_method(Value unused, Value args) {
  (void)unused;
  Value entries = open_entries(args), dispose = zx_get(args, 1);
  if (zxv_value_type(dispose) != ZXV_FUNCTION) {
    type_error("expected a disposal callback");
  }
  zxv_append(entries, zx_list(dispose, zx_undefined(), 0));
  return zx_undefined();
}

static Value move_method(Value unused, Value args) {
  (void)unused;
  Value entries = open_entries(args);
  mark_disposed(zx_get(args, 0));
  return new_stack(stack_prototype, entries);
}

static Value disposed_getter(Value unused, Value args) {
  (void)unused;
  return zx_bool(zxv_same(stack_entries(args), zx_null()));
}

/* ERROR on its own, or together with the error thrown before it. */
static Value add_error(Value error, int failed, Value before) {
  return failed ? zx_call(suppressed_error, error, before,
                          "An error was suppressed during disposal")
                : error;
}

static Value run_entry(Value entry, Value unused) {
  (void)unused;
  Value method = zx_get(entry, 0), value = zx_get(entry, 1);
  if (zxv_same(method, zx_undefined())) {
    return zx_undefined();
  }
  return zx_truth(zx_get(entry, 2)) ? zx_call(method, value)
                                    : zxv_call_this(method, value, zx_array());
}

#define METHOD(name, length, function)                                                 \
  define_method(stack_prototype, (name), (length),                                     \
                zxv_bind_receiver(function, zx_undefined(), zx(name), zx(length)))

static Value make_stack(const char *name) {
  stacks = NEW_WEAK_MAP();
  stacks_get = zx_get(stacks, "get");
  stacks_set = zx_get(stacks, "set");
  reference_error = ENGINE_REFERENCE_ERROR;
  suppressed_error = ENGINE_SUPPRESSED_ERROR;
  Value constructor = zx_call(ENGINE_WRAP, zxv_callback(construct_stack), 3, 0, 0);
  stack_prototype = zx_get(constructor, "prototype");
  stack_name = name;
  register_parent(name, stack_prototype);
  zxv_define_property(constructor, zx("prototype"),
                      zx_props("value", stack_prototype, "writable", 0));
  zxv_define_property(constructor, zx("name"),
                      zx_props("value", name, "configurable", 1));
  METHOD("adopt", 2, adopt_method);
  METHOD("defer", 1, defer_method);
  METHOD("move", 0, move_method);
  zxv_define_property(stack_prototype, zx("disposed"),
                      zx_props("get",
                               zxv_bind_receiver(disposed_getter, zx_undefined(),
                                                 zx("get disposed"), zx(0)),
                               "configurable", 1));
  zxv_define_property(stack_prototype, WELL_KNOWN("toStringTag"),
                      zx_props("value", name, "configurable", 1));
  return constructor;
}
