/* The arguments object of a function, made from the list of its arguments. */
#include <zx.h>
#include "common.h"
#include "builtins.h"
#include "restricted.h"

static Value denied, iterator_key, key, linked;

static Value restricted(Value unused, Value args) {
  (void)unused;
  (void)args;
  type_error("'caller', 'callee', and 'arguments' properties may not be accessed on "
             "strict mode functions or the arguments objects for calls to them");
  return zx_undefined();
}

/* An ordinary object with the arguments of LIST. CALLEE describes its last property. */
static Value arguments_with(Value list, Value callee) {
  Value it = zxv_object();
  int count = zx_length(list);
  for (int i = 0; i < count; i++) {
    zx_set(it, zx_text(zx(i)), zx_get(list, i));
  }
  define_builtin_property(
      it, zx("length"),
      zx_props("value", count, "writable", 1, "enumerable", 0, "configurable", 1));
  define_builtin_property(it, zx("callee"), callee);
  define_builtin_property(it, iterator_key,
                          zx_props("value", zx_get(list, "values"), "writable", 1,
                                   "enumerable", 0, "configurable", 1));
  /* Object.prototype.toString answers with this name. */
  zxv_call(ENGINE_STATE_SET, zx_list(it, key, "Arguments", zx_undefined()));
  return it;
}

static Value argumentsObject(Value list) {
  return arguments_with(
      list, zx_props("get", denied, "set", denied, "enumerable", 0, "configurable", 0));
}

/* The arguments object of a sloppy function shares its elements with the parameters.
 * Its state is [object, links], where links has [read, write] under the name of each
 * element that is still shared. */
static Value link_of(Value state, Value name) {
  return zxv_value_type(name) == ZXV_STRING ? zx_get(zx_get(state, 1), name)
                                            : zx_undefined();
}

static int missing(Value value) {
  return zxv_same(value, zx_undefined());
}

static Value linked_get(Value unused, Value args) {
  (void)unused;
  Value state = zx_get(args, 0), name = zx_get(args, 1), link = link_of(state, name);
  return missing(link) ? zxv_call3(ENGINE_GET, zx_get(state, 0), name, zx_get(args, 2))
                       : zxv_call0(zx_get(link, 0));
}

static Value linked_set(Value unused, Value args) {
  (void)unused;
  return zxv_invoke(ENGINE_SET, zx_get(zx_get(args, 0), 0), zx_get(args, 1),
                    zx_get(args, 2), zx_get(args, 3));
}

static Value linked_has(Value unused, Value args) {
  (void)unused;
  return zxv_call2(ENGINE_HAS, zx_get(zx_get(args, 0), 0), zx_get(args, 1));
}

static Value linked_own(Value unused, Value args) {
  (void)unused;
  Value state = zx_get(args, 0), name = zx_get(args, 1), link = link_of(state, name);
  Value found = zxv_call2(ENGINE_OWN, zx_get(state, 0), name);
  if (!missing(link) && !missing(found)) {
    zx_set(found, "value", zxv_call0(zx_get(link, 0)));
  }
  return found;
}

static Value linked_keys(Value unused, Value args) {
  (void)unused;
  return zxv_call1(ENGINE_KEYS, zx_get(zx_get(args, 0), 0));
}

static int gives(Value attributes, const char *field) {
  return !missing(zxv_call2(ENGINE_OWN, attributes, zx(field)));
}

static Value linked_define(Value unused, Value args) {
  (void)unused;
  Value state = zx_get(args, 0), name = zx_get(args, 1), attributes = zx_get(args, 2);
  Value link = link_of(state, name);
  if (missing(link)) {
    return zxv_call3(ENGINE_DEFINE, zx_get(state, 0), name, attributes);
  }
  int accessor = gives(attributes, "get") || gives(attributes, "set");
  int fixed =
      gives(attributes, "writable") && !zx_truth(zx_get(attributes, "writable"));
  if (!accessor && !gives(attributes, "value")) {
    /* The element stays what the parameter is now. */
    zx_set(zx_get(state, 0), name, zxv_call0(zx_get(link, 0)));
  }
  if (!zx_truth(zxv_call3(ENGINE_DEFINE, zx_get(state, 0), name, attributes))) {
    return zx(0);
  }
  if (!accessor && gives(attributes, "value")) {
    zxv_call1(zx_get(link, 1), zx_get(attributes, "value"));
  }
  if (accessor || fixed) {
    zxv_call2(ENGINE_DELETE, zx_get(state, 1), name);
  }
  return zx(1);
}

static Value linked_delete(Value unused, Value args) {
  (void)unused;
  Value state = zx_get(args, 0), name = zx_get(args, 1);
  if (!zx_truth(zxv_call2(ENGINE_DELETE, zx_get(state, 0), name))) {
    return zx(0);
  }
  if (!missing(link_of(state, name))) {
    zxv_call2(ENGINE_DELETE, zx_get(state, 1), name);
  }
  return zx(1);
}

static Value linked_parent(Value unused, Value args) {
  (void)unused;
  return zxv_call1(ENGINE_PROTOTYPE, zx_get(zx_get(args, 0), 0));
}

static Value linked_set_parent(Value unused, Value args) {
  (void)unused;
  return zxv_call2(ENGINE_SET_PROTOTYPE, zx_get(zx_get(args, 0), 0), zx_get(args, 1));
}

static Value linked_extensible(Value unused, Value args) {
  (void)unused;
  return zxv_call1(ENGINE_EXTENSIBLE, zx_get(zx_get(args, 0), 0));
}

static Value linked_prevent(Value unused, Value args) {
  (void)unused;
  return zxv_call1(ENGINE_PREVENT, zx_get(zx_get(args, 0), 0));
}

static Value never(Value unused, Value args) {
  (void)unused;
  (void)args;
  return zx_undefined();
}

static Value linked_type(Value unused, Value args) {
  (void)unused;
  return zx(zxv_value_type(zx_get(zx_get(args, 0), 0)));
}

/* LINKS lists [read, write] for each parameter, and CALLEE is the function. */
static Value linkedArguments(Value list, Value links, Value callee) {
  Value it = arguments_with(list, zx_props("value", callee, "writable", 1, "enumerable",
                                           0, "configurable", 1));
  int count = zx_length(links), given = zx_length(list);
  if (given < count) {
    count = given;
  }
  if (!count) {
    return it;
  }
  if (!zx_truth(linked)) {
    Value none = zx_undefined(), no = zxv_bind_method(never, none);
    linked = zx_list(
        zxv_bind_method(linked_get, none), zxv_bind_method(linked_set, none),
        zxv_bind_method(linked_has, none), zxv_bind_method(linked_own, none),
        zxv_bind_method(linked_keys, none), zxv_bind_method(linked_define, none),
        zxv_bind_method(linked_delete, none), zxv_bind_method(linked_parent, none),
        zxv_bind_method(linked_set_parent, none),
        zxv_bind_method(linked_extensible, none), zxv_bind_method(linked_prevent, none),
        no, no, zxv_bind_method(linked_type, none));
  }
  Value map = zxv_object();
  zxv_set_prototype(map, zx_null());
  for (int i = 0; i < count; i++) {
    Value link = zx_get(links, i);
    if (zx_truth(link)) {
      zx_set(map, zx_text(zx(i)), link);
    }
  }
  Value result = zxv_invoke(ENGINE_EXOTIC_NEW, linked, zx_list(it, map), zx(0), it);
  zxv_call(ENGINE_STATE_SET, zx_list(result, key, "Arguments", zx_undefined()));
  return result;
}

static void zx_module_init(void) {
  key = zxv_object();
  denied =
      frozen_function(zxv_bind_receiver(restricted, zx_undefined(), zx(""), zx(0)));
  iterator_key = WELL_KNOWN("iterator");
  zxv_export("argumentsObject", zxv_callback(argumentsObject));
  zxv_export("linkedArguments", zxv_callback(linkedArguments));
}
