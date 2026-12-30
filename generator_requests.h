/* The requests of an async generator. STATE is a list: empty, or whether its task runs,
 * the first request that waits and the last. A request is [operation, value, promise,
 * the next request]. Each function gets its operands in one list. */
enum { STATE_BUSY, STATE_FIRST, STATE_LAST };

enum { REQUEST_KIND, REQUEST_VALUE, REQUEST_PROMISE, REQUEST_NEXT };

/* [state, task, operation, value]: the promise for the answer. */
static Value generatorRequest(Value args) {
  Value state = zx_get(args, 0), none = zx_undefined(), result = zxv_awaitable_new();
  Value request = zx_list(zx_get(args, 2), zx_get(args, 3), result, none);
  if (!zx_length(state)) {
    zxv_append(state, zx(0));
    zxv_append(state, none);
    zxv_append(state, none);
  }
  if (missing(zx_get(state, STATE_FIRST))) {
    zx_set(state, STATE_FIRST, request);
  } else {
    zx_set(zx_get(state, STATE_LAST), REQUEST_NEXT, request);
  }
  zx_set(state, STATE_LAST, request);
  if (!zx_truth(zx_get(state, STATE_BUSY))) {
    zx_set(state, STATE_BUSY, 1);
    zx_call(zx_get(args, 1));
  }
  return result;
}

/* [state]: the next request. Without one the task ends. */
static Value generatorTake(Value args) {
  Value state = zx_get(args, 0), request = zx_get(state, STATE_FIRST);
  if (missing(request)) {
    zx_set(state, STATE_BUSY, 0);
  } else {
    zx_set(state, STATE_FIRST, zx_get(request, REQUEST_NEXT));
  }
  return request;
}

/* [request, result] */
static Value generatorAnswer(Value args) {
  return resolve(zx_get(zx_get(args, 0), REQUEST_PROMISE), zx_get(args, 1));
}

/* [request, error] */
static Value generatorRefuse(Value args) {
  zxv_awaitable_settle(zx_get(zx_get(args, 0), REQUEST_PROMISE), zx_get(args, 1), 1);
  return zx_undefined();
}
