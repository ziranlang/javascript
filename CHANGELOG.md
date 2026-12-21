# Changelog

## Unreleased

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
