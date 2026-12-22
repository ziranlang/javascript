/* Opening, stepping and closing iterators; include common.h first. */
static Value end, iterator_key;

/* An open iterator is [iterator, next]. The iterator is undefined once it ended,
 * was closed or threw, so nothing closes it a second time. */
enum { ITERATOR, NEXT };

static int missing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

static int callable(Value value) {
  return zxv_value_type(value) == ZXV_FUNCTION;
}

static Value direct(Value iterator) {
  if (!object(iterator)) {
    type_error("expected an iterator object");
  }
  return zx_list(iterator, zx_get(iterator, "next"));
}

static Value iterable(Value value) {
  Value open = zxv_get(value, iterator_key);
  if (!callable(open)) {
    type_error("expected an iterable");
  }
  return direct(zxv_call_this(open, value, zx_array()));
}

/* The next item, or `end`. While script code runs the record counts as ended, so
 * an iterator that throws is not closed. */
static Value step(Value record, int wanted) {
  Value iterator = zx_get(record, ITERATOR);
  if (missing(iterator)) {
    return end;
  }
  zx_set(record, ITERATOR, zx_undefined());
  Value next = zx_get(record, NEXT);
  if (!callable(next)) {
    type_error("iterator method is not callable");
  }
  Value item = zxv_call_this(next, iterator, zx_array());
  if (!object(item)) {
    type_error("iterator next must return an object");
  }
  if (zx_truth(zx_get(item, "done"))) {
    return end;
  }
  Value value = wanted ? zx_get(item, "value") : zx_undefined();
  zx_set(record, ITERATOR, iterator);
  return value;
}

static Value close(Value record, Value unused) {
  Value iterator = zx_get(record, ITERATOR);
  if (missing(iterator)) {
    return zx_undefined();
  }
  zx_set(record, ITERATOR, zx_undefined());
  return close_iterator(iterator, unused);
}

static void iteration_install(Value iteratorKey) {
  end = zx_object();
  iterator_key = iteratorKey;
}
