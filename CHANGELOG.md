# Changelog

## Unreleased

- `Object.prototype`'s methods are a C module, kept only where a program can reach them.
- Supply `Intl`, `toLocaleString` of numbers, `localeCompare` and `normalize`, with every number and date option.
- `toFixed`, `toPrecision`, `toExponential` and `toString` of numbers convert text, `null` and objects in a C module, linked only when needed.
- `Function.prototype.call`, `apply`, `bind` and `toString` are a C module, linked only into programs that can reach them.
- Operators on declared numbers and text that may be missing are small functions of their own. Programs don't use them yet.
- Short decimal texts become numbers many times faster.
- The operators' rules for objects, strings, BigInts and symbols are a C module. Programs don't use it yet.
- Supply `Temporal`, with exact totals and the standard function lengths and names.
- Supply the complete `Date` class, including `getYear`, `setYear` and `toGMTString`.
- `Iterator` with its helpers, `concat`, `zip` and `zipKeyed` is a C module, linked only when used. Async iterators get `Symbol.asyncDispose` with the async stack.
- Promises are a C module now: `then`, subclasses and the combinators run over neutral awaitables of the engine.
- `Array.fromAsync`, `DisposableStack` and `AsyncDisposableStack` are C modules too, linked only when used.
- `JSON.stringify` and `JSON.parse` are many times faster. Nesting beyond 512 levels raises a `RangeError`.
- Own legacy object accessor definition and lookup in the portable Object adapter.
- `JSON.stringify` raises an error for bytes that are not text instead of writing other characters.
- Export console methods independently and install each requested method once.

- Add portable console formatting, object inspection and separate standard streams.

- Build Reflect argument lists without converting each index through exact digits.

- Revoke a proxy through the engine's EXOTIC_REVOKE as well as its state, so
  operations that never reach a trap, such as Array.isArray, also see the
  revocation; the revoker forgets the proxy after its first call.
- Own the Reflect namespace in portable C99 over strict engine object
  operations: metadata, argument validation, property keys, receivers,
  boolean results and argument lists. Math methods are no longer constructors.
- Implement Proxy objects over the engine's delegating objects: trap
  lookup, invariant checks, revocation, Proxy.revocable and the constructor.
  Share descriptor records, ToPropertyKey, SameValue and argument lists
  between the Reflect and Proxy adapters.

- Prepare portable Date clipping, UTC normalization, counted ISO parsing and
  ISO output using the existing shared Gregorian and zone cores. Constructor,
  local providers, Temporal and runtime retirement remain pending.
  Provide Date.UTC's variadic conversion and metadata adapter for later linking.

- Format JSON numbers and numeric keys in the compatibility module with the
  shared shortest-digit core; string assembly accepts only strings.
  Export safe parsing and direct stringification for the pending C frontend
  cutover to those same portable bodies.
- Add an explicit portable JSON adapter with reviver source contexts, replacers,
  gap conversion, raw JSON identity, boxed primitives and UTF-16 quoting.
  Runtime and frontend integration remains pending.

- Give `Math.random` its own callback and seed its generator on first use.
  Other Math methods no longer require host entropy at installation.

- Install Object.fromEntries, Object.hasOwn and Object.is once per realm.
  Share conversion order, iterator close and method metadata with Math.
- Own ECMAScript Math namespaces, constants, descriptors, argument conversions,
  defaults, exceptional values and caller-owned random state in portable C99.
  Share scalar arithmetic, exact numeric parsing and accumulation with ziran/math.
- Preserve realm and package identity, bound/proxy receivers and exact sum
  iterator closing. Verify source and saved-image behavior on interpreter,
  native, portable Node and Chromium backends.
- Provide direct `Math` and `Reflect` calls which still honour a replaced method.
- `Math.pow` always returns the ordinary NaN.
