/* The function that throws where strict code may not look. Nothing about it can change.
 */
#ifndef JAVASCRIPT_RESTRICTED_H
#define JAVASCRIPT_RESTRICTED_H
#include "builtins.h"

static Value frozen_function(Value function) {
  define_builtin_property(function, zx("length"),
                          zx_props("value", 0, "writable", 0, "configurable", 0));
  define_builtin_property(function, zx("name"),
                          zx_props("value", "", "writable", 0, "configurable", 0));
  zxv_call1(ENGINE_PREVENT, function);
  return function;
}
#endif
