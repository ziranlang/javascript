# Changelog

## Unreleased

- Lookbehinds of any length work and run from right to left, so their groups hold what they hold in Node. A pattern the engine refuses is a SyntaxError.
- `localeCompare`, `Intl.Collator` and formatting without a named language say when the computer has no language data.
- `toLocaleString`, `toLocaleDateString` and `toLocaleTimeString` of a date take every language and option. On a computer without language data they are English, in the right time zone.
- `console.log` writes classes, dates, patterns, errors, typed arrays, weak collections, promises and values that hold themselves as Node does.
- `encoding` has `TextEncoder` and `TextDecoder` for UTF-8, UTF-16 and Windows-1252; `escape` has `escape` and `unescape`.
- `Error.captureStackTrace` gives an object a `stack` that ends before a function.
- What `JSON.parse` says about a wrong text names the sign, its place and the line, as V8 does.
- An object that extends an error can be given a `stack` of its own.
- `arguments` makes the arguments object of a function, which the runner made before, now with its iterator.
- `object` has eight functions of `Object` that the runner had: `groupBy`, `defineProperties`, `seal`, `isSealed`, `isFrozen`, `getOwnPropertyDescriptors`, `getOwnPropertyNames` and `getOwnPropertySymbols`.
- `map`, `slice` and the like give an array of the calling realm for one from another realm.
- `object` has an installer for each of `Object.fromEntries`, `Object.is`, `Object.hasOwn` and the accessor methods, so a program gets only those that it names.
- A program carries the functions `Symbol` and `BigInt` only when it can reach them.
- `Symbol` and `BigInt` are functions of this module, in every realm; the runner makes keys and integers from plain values only.
- Every realm has the methods of `Object.prototype`, `Function.prototype` and plain values: `parents` makes them, and the entries `primitive`, `function` and `object-prototype` are gone.
- The modules get the runner's functions and symbols themselves; the installers take no operands.
- `JSON.stringify` takes 3 KB of the C memory stack instead of 38, so a `toJSON` that writes JSON itself nests over 300 deep, and 19 in async functions.
- Small programs carry less of `parents`: an image has only the parts that its code names, and each realm gets its own shared objects.
- Iterators have the tag `Iterator` in every program, and what another realm's `Function` makes belongs to that realm.
- `parents` makes `Object.prototype`, `Array.prototype` and the other shared objects of plain values, for when the compiler names them in an image.
- `toLocaleLowerCase` and `toLocaleUpperCase` take an `Intl.Locale`, and an object without a length as an empty list.
- `JSON.parse` and `JSON.stringify` handle ordinary data as a whole: 2 to 40 times faster in native programs, and with less memory for large documents.
- `JSON.stringify` joins large output once instead of at every 16 KB, and writes an indent without joining strings.
- `structuredClone` is a C module and copies errors, patterns, boxed values, BigInt and array holes too.
- `RegExp` is a C module over the engine's neutral patterns, linked in parts.
- The `Symbol` function's own properties, the well-known symbols, `for` and `keyFor`, are defined here, kept only where a program can reach them.
- Modules share one reader of numeric text, `string-number`, instead of a copy each: 11.5 KB less in a program with JSON, Date, Math and console.
- `function-prototype` makes the lazy `prototype` of functions and generators, for when the compiler names it in their records.
- The `Object` function's static methods are defined here, with their names and lengths, for programs that read one as a value.
- Dates write the years -99 to 99 with four digits, as in `-0012`.
- Operators on declared numbers and text that may be missing are small functions of their own.
- `Object.prototype`'s methods are a C module, kept only where a program can reach them.
- Supply `Intl`, `toLocaleString` of numbers, `localeCompare` and `normalize`, with every number and date option.
- Methods of numbers, strings and arrays take other operands, such as objects or `null`, in C modules, linked only when needed.
- Array methods on subclasses, proxies and array-like objects follow ECMAScript in a C module. `"x".toLocaleString()` works again.
- Typed array methods on subclasses and with operands to convert do too.
- `Function.prototype.call`, `apply`, `bind` and `toString` are a C module, linked only into programs that can reach them.
- Short decimal texts become numbers many times faster.
- The operators' rules for objects, strings, BigInts and symbols are a C module, linked only when a program can need it.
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
