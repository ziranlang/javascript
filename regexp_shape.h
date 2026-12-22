/* How a RegExp is described to the engine and to its own module. The compiler
 * packs literals the same way. */
#ifndef ZIRAN_JAVASCRIPT_REGEXP_SHAPE_H
#define ZIRAN_JAVASCRIPT_REGEXP_SHAPE_H

/* One bit for each flag, in the order of their letters. */
#define RX_LETTERS "dgimsuvy"

enum {
  RX_INDICES = 1,
  RX_GLOBAL = 2,
  RX_IGNORE = 4,
  RX_MULTI = 8,
  RX_DOT = 16,
  RX_UNICODE = 32,
  RX_SETS = 64,
  RX_STICKY = 128,
  /* Those that change what the text of a pattern means. */
  RX_TEXT_FLAGS = RX_IGNORE | RX_MULTI | RX_DOT | RX_UNICODE | RX_SETS
};

/* A shape holds the flags, a bit for a pattern that must search from the start
 * of the text, and the number of groups. */
enum { MODE_BITS = 255, LEADING_BIT = 256, COUNT_BIT = 512 };

/* The bits of PATTERN_COMPILE. */
enum { COMPILE_CASELESS = 1, COMPILE_POINTS = 2, COMPILE_LATEST = 4 };

#define RX_OPTIONS(mode)                                                               \
  (COMPILE_LATEST | ((mode) & RX_IGNORE ? COMPILE_CASELESS : 0) |                      \
   ((mode) & (RX_UNICODE | RX_SETS) ? COMPILE_POINTS : 0))

#endif
