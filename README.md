# ECMAScript compatibility for ZX

Portable ECMAScript Math behavior for ZX applications.

`math.c` implements the `Math.sumPrecise` iterable adapter in portable C99.
`createSumPrecise(iteratorKey)` returns a callable bound to the importing realm's
`Symbol.iterator`. The adapter owns input validation, iterator method caching,
receiver preservation, abrupt completion, the ECMAScript input limit,
exceptional values and signed zero. Numeric accumulation uses `math/sum.h`.
There are no host Math calls. Frontend linking installs the function and its
metadata once per realm. External-library builds declare the shared
`ziran/javascript/math` dependency.

The adapter also installs the remaining Math methods and constants.
Conversion order, variadic arguments, errors, descriptors and
random state belong here; `math/scalar.h`, `math/decimal.h`, `math/random.h` and `math/sum.h`
supply the numeric operations. Scalar rounding reuses the existing portable
BSD-3-Clause `bytes/ieee754.h` implementation through the math dependency.
Typed declarations and direct headless `globalThis.Math` accesses are lowered
by the ECMAScript frontend. The saved-image consumer passed on Alpha in the
core interpreter, native AOT, Node and headless Chromium. Negative TypeScript
fixtures check argument types, return types and readonly constants.
Primitive numeric text parsing owns ECMAScript whitespace, grammar, prefixes
and signs here; exact decimal/radix rounding reuses the value-free math core.
The standalone core passed Alpha sanitizer/reference checks. Separate-package
consumers passed on core, native AOT and Node, preserving method replacements
and aliases across reimports. A further 5,080 Node Math reference cases passed
on each of core, native AOT, Node and Chromium: discrete operations are exact, while
libm operations use an eight-ULP bound. Receiver checks include bound, partial
and proxy calls. Thirteen linkage fixtures passed dependency checks, with
headless execution on core, native AOT and Node; both cyclic website fixtures
also passed in private headless Chromium. Broader frontend coverage, app
execution and timing gates remain open, along with the wider conversion family.

Reuse review: the existing Ziran BSD-3-Clause runtime adapter supplies the
behavior being extracted; the existing value-free `ziran/math` accumulator
supplies the calculation. The TC39 ECMAScript draft's `Math.sumPrecise` and
`IteratorClose` algorithms are the behavioral reference, reviewed 2026-12-19:
https://tc39.es/ecma262/multipage/numbers-and-dates.html#sec-math.sumprecise
https://tc39.es/ecma262/multipage/abstract-operations.html#sec-iteratorclose
No external implementation code was copied. Upstream xsum (MIT) remains
unnecessary because the shared bounded accumulator already owns exact sums.
