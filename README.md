# ECMAScript compatibility for ZX

Portable ECMAScript Object, Reflect, Proxy, Promise, disposal and Math behavior for ZX applications.

## Console

`ziran/javascript/console` supplies every method of the Console standard: `log`,
`info`, `debug`, `warn`, `error`, `assert`, `clear`, `count`, `countReset`, `dir`,
`dirxml`, `group`, `groupCollapsed`, `groupEnd`, `table`, `time`, `timeEnd`,
`timeLog`, `timeStamp` and `trace`. `clear` and `timeStamp` print nothing. Timers
count whole milliseconds.
The compiler installs the realm’s property descriptor and numeric conversion
operations with `installConsole`. Each method has a separate export. The compiler
passes the requested exports to `installConsoleMember` before use. `getConsole()`
returns the shared namespace. Passing the namespace as a value or indexing it
dynamically exposes all declared methods. A standalone program that only
logs literal strings to stdout can emit those lines without a formatter.
`formatConsole(args)` accepts an array and returns the formatted line without
its newline. For example, `["%s: %O", "answer", { x: [1, "two"] }]` produces
`answer: { x: [ 1, 'two' ] }`.

The formatting and array layout follow [Node.js 22.23.5 util.inspect](https://github.com/nodejs/node/blob/v22.23.5/lib/internal/util/inspect.js)
(MIT, see `LICENSE.node`). Node’s V8 bindings cannot run in a portable image.
C99 `printf` lacks JavaScript property descriptors, collection iteration and
cycle tracking. The process adapter’s JSON output also loses those distinctions.
This implementation reuses the SDK’s ECMAScript number and JSON conversions,
uses descriptors to avoid invoking ordinary getters and writes UTF-8 through
C99 standard streams. `warn` and `error` use stderr. The other three use stdout.
It targets uncolored output. Node-specific custom inspection hooks, terminal
styling and V8-only internal slots are outside this entry’s scope.

## Boolean, Symbol and BigInt methods

`parents.c` makes the shared objects of plain values, once per realm and when code first
needs one. It takes these methods from three files, and an image has only the groups that
its live code can reach. In a browser the browser's own methods stay.

`plain_methods.h` defines `toString` and `valueOf` of `Boolean.prototype`,
`Symbol.prototype` and `BigInt.prototype`, and `Symbol.prototype.description`,
`[Symbol.toPrimitive]` and the two `[Symbol.toStringTag]` values. A method accepts the
plain value or an object that wraps one of its class, read with the engine's
`BOXED_VALUE`. `BigInt.prototype.toLocaleString` is in `locale.c`. Programs that read
the `Symbol` function itself also get its own properties: the well-known symbols, such
as `Symbol.iterator`, `for` and `keyFor`.

`function-prototype`: `functionPrototype` and `generatorPrototype` make the object a function or generator gets as its lazy `prototype` member.

`string-number`: the one reader of numeric text, such as `" 0x1f "` or `"1e3"`. `number.h` reads short plain decimals itself and calls this for every other string.

`object-statics`: `installObjectStatics` gives the `Object` function its static methods, such as
`Object.keys`, each with its `name` and `length`. The compiler calls them directly
where it names them, and calls this only in programs that read one as a value or
read the `Object` function itself.

## Function methods

`function_methods.h` defines `call`, `apply`, `bind` and `toString` of
`Function.prototype`. `call` and `apply` call through the engine's `CALL_THIS`.
`bind` makes the engine's bound function with `BIND`, which also constructs and
answers `instanceof` for its target, and gives it ECMAScript's `length` and
`bound` name. `toString` writes the native function form, because the engine
keeps no source text.

## Object.prototype methods

`record_methods.h` defines `hasOwnProperty`, `isPrototypeOf`,
`propertyIsEnumerable`, `toLocaleString`, `toString` and `valueOf` of
`Object.prototype`. `toString` gives the `[object Tag]` form: `Array`,
`Function`, `Error`, the wrapper kinds, the class name of a hidden state from
the engine's `STATE_NAME`, or `Object`, and a `Symbol.toStringTag` property
replaces it.

## Promise

`ziran/javascript/promise` implements `Promise` over the engine's awaitables. An
awaitable settles once and calls its reactions as jobs; this module adds `then`,
`catch`, `finally`, thenables, subclasses and `all`, `allSettled`, `any`, `race`,
`try`, `withResolvers`, `allKeyed` and `allSettledKeyed`. The compiler links it into
programs that use promises, calls `installPromise` once and uses `adopt` for
`await`. `getPromise()` returns the constructor, `create(executor)` makes a promise,
`resolve(promise, value)` settles one, and `promised(awaitable)` wraps an awaitable
that the engine settles later, such as an imported module.

`ziran/javascript/array-async` implements `Array.fromAsync` for the programs that
use it; `getFromAsync()` returns the function.

## Disposable stacks

`ziran/javascript/disposable` and `ziran/javascript/async-disposable` implement
`DisposableStack` and `AsyncDisposableStack`, which `using` and `await using` fill.
The compiler links and installs only the one a program needs. `getDisposable()` and
`getAsyncDisposable()` return the constructors.

## Intl and locale methods

`ziran/javascript/intl` is the `Intl` object: `Collator`, `DateTimeFormat`,
`DisplayNames`, `DurationFormat`, `ListFormat`, `Locale`, `NumberFormat`, `PluralRules`,
`RelativeTimeFormat` and `Segmenter`. `ziran/javascript/locale` holds
`toLocaleString` of numbers and BigInts, `localeCompare` and `normalize`. A program
links each one by using it.

The engine's `LOCALE` builtin supplies locale data without any JavaScript rule.
`locale_options.h` resolves tags and options, `locale_number.h` turns number options
into a skeleton, `locale_date.h` date options into a pattern, and `locale_text.h`
holds the collation options. A browser keeps its own `Intl`. Numbers format for common
locales without locale data, so `toLocaleString` with plain digits works on every host.

`Intl.DurationFormat` formats digital clocks and localized unit lists.
`Intl.Locale` reads the host's canonical tags, likely subtags and numbering
systems. `generate-locale-info.py` extracts regional preferences and script
direction from Unicode CLDR 48, collation names from ICU 76.1 and regional
time zones from IANA 2026f. The resulting tables travel with the C99 module,
so all targets use them without opening data files at run time. See
`LICENSE.unicode` for the Unicode terms. Luxon and `Intl.Locale` share the
week rules in `locale_week.h`. Formatted text can vary with host locale data.

Android apps use the locale data of the device, so older versions know less:

- `formatRangeToParts` of dates gives the start, the dash and the end as one literal each.
- Number ranges are always written in full, such as `3,00 € – 5,00 €`.
- Lists with "or" and lists of units are English before Android 13, all lists before
  Android 8. Quarters in relative times are English before Android 9, where words such
  as "tomorrow" are missing too. Units that the device doesn't know are English.
- Android 5 and 6 have no locale data for apps. Dates, numbers, currencies, names and
  sorting work there, but plural forms, lists, relative times, compact numbers and units
  are English, digits are always grouped by three, calendars other than the Gregorian
  one are missing, and sorting ignores `numeric` and `caseFirst`. This part is tested
  on a computer, not on such a device.

## Date

`ziran/javascript/date` is the complete `Date` class in portable C99. A program
that uses `Date` for more than `Date.now()` links it by itself. `time/gregorian.h`
and `time/zone.h` supply calendar arithmetic and offset inversion, `date_policy.h`
the ECMAScript rules, `date_text.h` the English and locale forms. Each date keeps
its time as hidden object state (`STATE_SET`).

`installDate` receives the engine operations and `LOCAL_TIME`; `getDate` returns the
class and `newDate` constructs from a list of arguments. `clipDateTime`,
`makeUTCDate` (seven numeric fields), `parseISODateUTC` and `formatISODate` work
without the class. Locale methods know `en-US`, `en-GB` and `de`, and the time
zones UTC and local; others raise a RangeError.

Reuse review: Date policy comes from the existing BSD-3-Clause ZX Date adapter;
shared Gregorian arithmetic and zone inversion already belong to `ziran/time`
at `7639f7bc`. Counted parsing removes sentinel-dependent reads. No libc date
parser or host Date implementation is used by this module.
The behavioral references are the [ECMAScript Date algorithms](https://tc39.es/ecma262/multipage/numbers-and-dates.html#sec-date-objects)
and [Temporal draft](https://tc39.es/proposal-temporal/), reviewed 2026-12-21.

## structuredClone

`clone.c` copies data like the HTML standard: cycles, shared references, array
holes, Map, Set, Date, RegExp, errors, boxed values, buffers and their views.
Functions, symbols, weak tables, promises, proxies and objects with another
module's hidden state throw a `DataCloneError`. `transfer` empties the listed
buffers once everything is copied. A module whose objects have a hidden state can
make them cloneable: `registerState(name, copier)`.

An `arguments` object is copied as a record, and so is a length-tracking view as
one of a fixed length; browsers refuse the first.

## Temporal

`ziran/javascript/temporal` implements Temporal with the calendars of the
[TC39 calendar tables](https://tc39.es/proposal-intl-era-monthcode/), UTC, fixed
offsets and named IANA zones. The ISO 8601, Gregorian, Buddhist, Republic of China and
Japanese calendars share the month and leap-day rules in `time/gregorian.h`.
`calendars.h` counts the days of the others: Coptic, Ethiopic, Indian, Persian, Hebrew,
Islamic, Chinese and Dangi. `temporal_calendar.h` adds and compares dates with their
leap months.

Chinese months from 1901 to 2100 are those of the Hong Kong Observatory's
[conversion tables](https://www.hko.gov.hk/en/gts/time/conversion.htm). Dangi months from
1912 come from the new moons and solar terms in Korean time and equal the table of ICU4X;
earlier ones follow the Chinese calendar. Other years use mean lunar months. Umm al-Qura
years 1300 to 1600 come from ICU, and other years are those of the civil Islamic calendar.
`Intl.DateTimeFormat` accepts Temporal values and shows the fields that they have. Its
Chinese and Dangi dates come from the computer's ICU, which can differ by a day.

`locale_id.h` checks the structure of locale identifiers, because ICU also reads tags that
ECMA-402 refuses. ICU keeps old language and region codes, such as `cmn` and `SU`, that
other engines replace.

Constructors and annotated strings use ISO coordinates. A program that uses `Temporal` or `toTemporalInstant` links it
by itself. Its arithmetic was the runner's own (BSD-3-Clause). `temporal_span.h` holds
exact nanosecond totals as days and a rest, `temporal_iso.h` the text forms and options,
`temporal_duration.h` durations. `temporal_zone.h` resolves gaps, folds and offset changes using the time module's TZif reader. Unknown zones raise a RangeError.
`generate-zone-ids.py` derives spelling, transition file and comparison identity
from the public-domain IANA database. Its input digests pin the table to 2026f.
Web builds package the zone files alongside the time provider. Calendar rounding
counts whole local days before balancing the elapsed clock remainder.

`ziran/javascript/json` provides `installJSON` and `getJSON` for explicit
compatibility linking. Its parser reuses `ziran/json/reader.h`, including optional
source records; the adapter owns reviver traversal and contexts, replacer and gap
conversion, callback receivers, boxed primitives, raw JSON identity and quoting.
Installation receives well-known symbols, the intrinsic SyntaxError constructor,
Object.freeze, Number/String/Boolean/BigInt valueOf methods and a private WeakMap.
The same C99 bodies execute on native and web ZX. This entry is not yet wired to
implicit JSON references: the existing runner implementations remain debt.
`number.h` shares the existing Math adapter's ToNumber and numeric text rules;
JSON introduces no second numeric parser.
`parseSafe` and `stringifyValue` expose these same bodies for pending C frontend
lowering. `parseSafe` retains the `{ok, value, error}` result shape with a stable
grammar code and UTF-16 offset on failure; it requires a string. Direct exports
do not consult mutable namespace methods. The frontend cutover is still pending.
It also owns Number decimal presentation, using `ziran/math/digits.h` for
shortest digits and applying ECMAScript signs and notation thresholds itself.
JSON concatenation and rope assembly pass only strings. Length and unit reads
operate on strings or internally created arrays, ready for the strict C value
API. BigInt text conversion and the remaining value/property operations still
use the pending compatibility boundaries.

`JSON.stringify` allows 512 simultaneously open arrays and objects. An empty
array or object still opens a container. A scalar inside the 512th container
is valid. After `toJSON` and replacer processing, an ancestor reference throws
`TypeError`, while opening a new 513th container throws `RangeError`. This
limit is local to the adapter. `JSON.parse` uses the reader's separate limit
of 512 pending nonempty containers, so a final empty container can be read
at a depth where it cannot be written. See `tests/json-depth.js` and its
Node comparison in `tests/json-depth.mjs`.

Reuse review: the existing BSD-3-Clause Ziran JSON reader and text rope already
preserve UTF-16 and bounded nesting. The local runtime's JSON adapter supplies
behavioral provenance. The prior jsmn/yyjson review in `ziran/json/RESEARCH.md`
still applies: neither supplies the language callbacks or avoids a second value
representation. No external implementation was copied. The behavioral reference
is [ECMAScript JSON](https://tc39.es/ecma262/multipage/structured-data.html#sec-json-object),
reviewed 2026-12-21. Focused Node/native/web differentials live in the SDK at
`tests/zx-image/js_json_adapter.py`. This is preparatory extraction, not a claim
that runtime JSON policy or all family gates have been removed.

`ziran/javascript/object` installs `Object.fromEntries`, `Object.hasOwn` and
`Object.is` once per realm. It also installs the legacy accessor methods
`__defineGetter__`, `__defineSetter__`, `__lookupGetter__` and `__lookupSetter__`
on `Object.prototype`. Their receiver boxing, property-key conversion,
callable validation, descriptor construction and prototype walk run in this
portable C99 body, including borrowed calls and proxy operations. The frontend
selects this entry for literal method references and computed property reads;
the engine no longer supplies these four methods. The frontend supplies the realm constructor,
original descriptor lookup and well-known symbols. Methods are writable,
configurable and non-enumerable. `common.h` shares the Math adapter's
conversion hooks, explicit receiver calls and iterator cleanup. The port
reuses the BSD-3-Clause ZX runtime at `8c998634` and this package at `9289759`.
No external implementation is linked. Descriptor lookup, property definition,
primitive text conversion and proxy machinery still depend on existing ZX
compatibility operations. A failing iterator step does not close its own
record. Failures while processing an entry close it and preserve the throw.

`ziran/javascript/reflect` owns the complete Reflect namespace: its thirteen
methods with names, lengths and attributes, `Symbol.toStringTag`, the
non-object TypeErrors, ToPropertyKey, receiver defaults, boolean results and
CreateListFromArrayLike for `apply` and `construct` (one length read, one
`[[Get]]` per index, at most 131,072 arguments checked before any index
read). `installReflect(operations, toStringTag, toPrimitive)` receives the
engine's strict object operations in a fixed order: get, set, has, own
descriptor, own keys, define, delete, get prototype, set prototype,
is-extensible, prevent extensions, call, construct and is-constructor. These
take only objects, property keys and dense argument arrays; their proxy
dispatch and descriptor validation are the next extraction steps, not part of
this adapter. Methods are non-constructible closures. The same C99 bodies
run on native and web ZX; 181 Node reference lines match on both. Frontend
linking and the retirement of the runner's Reflect builtins happen together.

Reuse review: behavior is extracted from the existing BSD-3-Clause ZX
runtime (`reflection.h`); no external implementation is linked or copied. The
behavioral reference is [ECMAScript Reflect](https://tc39.es/ecma262/multipage/reflection.html#sec-reflect-object)
and [CreateListFromArrayLike](https://tc39.es/ecma262/multipage/abstract-operations.html#sec-createlistfromarraylike),
reviewed 2026-12-21. Focused Node/native/web differentials live in the SDK at
`tests/zx-image/js_reflect_cases.mjs`.

`ziran/javascript/proxy` implements Proxy objects over the engine's
delegating objects: `installProxy(operations, exoticNew, exoticState,
toPrimitive)` receives the same strict operation table as Reflect plus the
delegating-object constructor and state reader. Each proxy is a delegating
object whose fourteen methods, in the ZX object-operation order, perform
trap lookup (GetMethod), the trap call, every ECMAScript invariant check and
revocation; a missing trap forwards the operation to the target through the
strict operations. ProxyCreate takes [[Call]] and [[Construct]] from the
target. The Proxy constructor is itself a delegating object whose ordinary
properties live in a plain record, so a call without `new` is a TypeError and
it has no `prototype`. IsArray looks through nested proxies and throws for a
revoked one. `descriptor.h` holds the descriptor records shared with the
descriptor family (ToPropertyDescriptor, completion, FromPropertyDescriptor and
IsCompatiblePropertyDescriptor); `engine.h` holds the strict operation table,
ToPropertyKey, SameValue and CreateListFromArrayLike for both adapters.

Reuse review: behavior is extracted from the existing BSD-3-Clause ZX runtime
(`proxy.h`, `reflection.h`); no external implementation is linked or copied.
The behavioral reference is [ECMAScript Proxy object internal methods](https://tc39.es/ecma262/multipage/ordinary-and-exotic-objects-behaviours.html#sec-proxy-object-internal-methods-and-internal-slots),
reviewed 2026-12-21. Focused differentials live in the SDK at
`tests/zx-image/js_proxy_cases.mjs`.

The same adapter exposes `deferredNamespace(evaluate, pairs)` for the compiler.
It implements the [deferred namespace operations](https://tc39.es/proposal-defer-import-eval/)
with the existing ZX delegating objects and descriptor helpers. `pairs` alternates
sorted export names with functions that read the live bindings. String lookups
other than `then` and key enumeration call the module evaluator. Symbols,
prototype queries and direct writes leave the module unevaluated. The namespace
has a null prototype and rejects writes, even to writable export descriptors.
`deferredRequest(base, specifier, options)` converts a computed specifier with
string hint, validates the options and resolves dot segments against the
importing module's image ID. The compiler matches that ID to a linked module.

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

`Math.name(x)` and `Reflect.get`, `has`, `set` and `apply` with their usual
number of arguments call a `direct_` function. It takes the method, read before the
arguments, and compares it with the original, so a replaced method counts.

Reuse review: the existing Ziran BSD-3-Clause runtime adapter supplies the
behavior being extracted; the existing value-free `ziran/math` accumulator
supplies the calculation. The TC39 ECMAScript draft's `Math.sumPrecise` and
`IteratorClose` algorithms are the behavioral reference, reviewed 2026-12-19:
https://tc39.es/ecma262/multipage/numbers-and-dates.html#sec-math.sumprecise
https://tc39.es/ecma262/multipage/abstract-operations.html#sec-iteratorclose
No external implementation code was copied. Upstream xsum (MIT) remains
unnecessary because the shared bounded accumulator already owns exact sums.

## Date library entries

With `ziran/javascript` in the project's dependencies, add these mappings to `ziran.toml` and run `ziran update`.

```toml
[imports]
"date-fns" = "ziran/javascript/date-fns"
dayjs = "ziran/javascript/dayjs"
luxon = "ziran/javascript/luxon"
```

```js
import { addMonths, format, parseISO } from "date-fns";
import dayjs from "dayjs";
import { DateTime } from "luxon";

const input = "2024-01-31";
console.log(format(addMonths(parseISO(input), 1), "yyyy-MM-dd"));
console.log(dayjs(input).add(1, "month").format("YYYY-MM-DD"));
console.log(DateTime.fromISO(input, { zone: "utc" }).plus({ months: 1 }).toISODate());
```

These C99 adapters use the existing Date entry and `ziran/time` Gregorian arithmetic.
The MIT-licensed reference packages date-fns 4.1.0, Day.js 1.11.13 and Luxon 3.6.1
run only in the differential tests. C `struct tm` has no millisecond precision
and `mktime` rolls overflowing dates into the next month. These entries clamp
month additions and preserve the input. Day.js also exports `dayjs` for callers
that need a named binding.

date-fns supports calendar and clock arithmetic, interval iteration, relative
and absolute formatting, parsing and week rules. Day.js and date-fns use local
time. Luxon includes durations, intervals and zone queries. DateTime comparisons
exercise local time and UTC. The probes cover selected English tokens and
options. Plugins, package subpaths and exhaustive overload coverage are outside
this scope. See `tests/coverage/dates/js_libraries_inventory.json` in the SDK
for the programs that exercise each member.
