/* A constructor that receives its new target, over the engine's delegating
 * objects. Property operations go to a callable record, which holds length,
 * name, prototype and the static methods. Include engine.h first. */
enum { KIND_CALLABLE = 1, KIND_CONSTRUCTIBLE = 2 };

static Value forward_get(Value unused, Value args) {
  (void)unused;
  return zxv_call3(engine_get, zx_get(args, 0), zx_get(args, 1), zx_get(args, 2));
}

static Value forward_set(Value unused, Value args) {
  (void)unused;
  return zxv_invoke(engine_set, zx_get(args, 0), zx_get(args, 1), zx_get(args, 2),
                    zx_get(args, 3));
}

static Value forward_key(Value operation, Value args) {
  return zxv_call2(operation, zx_get(args, 0), zx_get(args, 1));
}

static Value forward_object(Value operation, Value args) {
  return zxv_call1(operation, zx_get(args, 0));
}

static Value forward_define(Value unused, Value args) {
  (void)unused;
  return zxv_call3(engine_define, zx_get(args, 0), zx_get(args, 1), zx_get(args, 2));
}

static Value constructor_value_type(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx(ZXV_FUNCTION);
}

/* Bind a constructible intrinsic to get a fresh function without an own
 * prototype. Give the host the actual record, including fixed descriptors,
 * so integrity checks use the very same properties as the forwarding methods.
 * Calls and construction always go through the adapter methods below. */
static Value constructor_record(void) {
  return zxv_call3(ENGINE_BIND, ENGINE_OBJECT, zx_undefined(), zx_array());
}

/* CALL and CONSTRUCT run as f(context, [record, arguments, new target]). */
static Value constructor_new(Value record, Value context, Value (*call)(Value, Value),
                             Value (*construct)(Value, Value)) {
  Value none = zx_undefined();
  Value methods =
      zx_list(zxv_bind_method(forward_get, none), zxv_bind_method(forward_set, none),
              zxv_bind_method(forward_key, engine_has),
              zxv_bind_method(forward_key, engine_own),
              zxv_bind_method(forward_object, engine_keys),
              zxv_bind_method(forward_define, none),
              zxv_bind_method(forward_key, engine_delete),
              zxv_bind_method(forward_object, engine_prototype),
              zxv_bind_method(forward_key, engine_set_prototype),
              zxv_bind_method(forward_object, engine_extensible),
              zxv_bind_method(forward_object, engine_prevent),
              zxv_bind_method(call, context), zxv_bind_method(construct, context),
              zxv_bind_method(constructor_value_type, none));
  return zxv_invoke(ENGINE_EXOTIC_NEW, methods, record,
                    zx(KIND_CALLABLE | KIND_CONSTRUCTIBLE), record);
}
