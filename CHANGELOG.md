# Changelog

## Unreleased

- Own ECMAScript Math namespaces, constants, descriptors, argument conversions,
  defaults, exceptional values and caller-owned random state in portable C99.
  Share scalar arithmetic, exact numeric parsing and accumulation with ziran/math.
- Preserve realm and package identity, bound/proxy receivers and exact sum
  iterator closing. Verify source and saved-image behavior on interpreter,
  native, portable Node and Chromium backends.
