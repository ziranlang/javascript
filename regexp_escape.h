/* ECMAScript RegExp.escape and EscapeRegExpPattern, extracted from the
 * BSD-3-Clause ZX adapter. Input and output are UTF-16 code units. Pass NULL
 * output to measure, then supply that many units; no terminator is written.
 * The importing compatibility adapter validates its input's value type. */
#ifndef ZIRAN_JAVASCRIPT_REGEXP_ESCAPE_H
#define ZIRAN_JAVASCRIPT_REGEXP_ESCAPE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static int js_regexp_space(unsigned c) {
  return (c >= 9 && c <= 13) || c == 0x20 || c == 0xa0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
         c == 0x205f || c == 0x3000 || c == 0xfeff;
}

static void js_regexp_emit_unit(uint16_t *output, size_t *length, unsigned unit) {
  if (output) {
    output[*length] = (uint16_t)unit;
  }
  (*length)++;
}

static size_t js_regexp_escape_units(const uint16_t *input, size_t count,
                                     uint16_t *output, int source) {
  size_t length = 0;
  int bracket = 0;
  if (source && !count) {
    const char empty[] = "(?:)";
    for (size_t i = 0; i < sizeof empty - 1; i++) {
      js_regexp_emit_unit(output, &length, empty[i]);
    }
    return length;
  }
  for (size_t i = 0; i < count; i++) {
    unsigned c = input[i];
    if (source && c == '\\' && i + 1 < count) {
      unsigned next = input[i + 1];
      if (next == '\n' || next == '\r' || next == 0x2028 || next == 0x2029) {
        continue; /* The line end becomes an escape of its own. */
      }
      js_regexp_emit_unit(output, &length, c);
      js_regexp_emit_unit(output, &length, input[++i]);
      continue;
    }
    if (c == '[') {
      bracket = 1;
    } else if (c == ']') {
      bracket = 0;
    }
    unsigned control = c == '\n'   ? 'n'
                       : c == '\r' ? 'r'
                       : source    ? 0
                       : c == '\t' ? 't'
                       : c == '\v' ? 'v'
                       : c == '\f' ? 'f'
                                   : 0;
    if (control || (source ? c == '/' && !bracket
                           : c && c < 128 && strchr("^$\\.*+?()[]{}|/", c))) {
      js_regexp_emit_unit(output, &length, '\\');
      js_regexp_emit_unit(output, &length, control ? control : c);
      continue;
    }
    if (!source && c >= 0xd800 && c <= 0xdbff && i + 1 < count &&
        input[i + 1] >= 0xdc00 && input[i + 1] <= 0xdfff) {
      js_regexp_emit_unit(output, &length, c);
      js_regexp_emit_unit(output, &length, input[++i]);
      continue;
    }
    int punctuator = !source && c < 128 &&
                     ((!i && ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                              (c >= '0' && c <= '9'))) ||
                      (c && strchr(",-=<>#&!%:;@~'`\" ", c)));
    if (punctuator || c == 0x2028 || c == 0x2029 ||
        (!source && (js_regexp_space(c) || (c >= 0xd800 && c <= 0xdfff)))) {
      int digits = c <= 0xff ? 2 : 4;
      js_regexp_emit_unit(output, &length, '\\');
      js_regexp_emit_unit(output, &length, digits == 2 ? 'x' : 'u');
      for (int j = digits - 1; j >= 0; j--) {
        js_regexp_emit_unit(output, &length, "0123456789abcdef"[(c >> (4 * j)) & 15]);
      }
    } else {
      js_regexp_emit_unit(output, &length, c);
    }
  }
  return length;
}

#endif
