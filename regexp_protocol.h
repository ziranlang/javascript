/* The protocols behind match, matchAll, replace, search and split, which work
 * on any object with an exec method. Included by regexp.c. */
#ifndef ZIRAN_JAVASCRIPT_REGEXP_PROTOCOL_H
#define ZIRAN_JAVASCRIPT_REGEXP_PROTOCOL_H

static int rx_has_flag(Value flags, unsigned unit) {
  return zxv_find(flags, zxv_char(unit), 0) >= 0;
}

static int rx_unicode(Value flags) {
  return rx_has_flag(flags, 'u') || rx_has_flag(flags, 'v');
}

static double rx_advance(Value input, double index, int unicode) {
  if (unicode && index + 1 < zx_length(input)) {
    unsigned high = (unsigned)zx_char_code(input, index);
    unsigned low = (unsigned)zx_char_code(input, index + 1);
    if (high >= 0xd800 && high <= 0xdbff && low >= 0xdc00 && low <= 0xdfff) {
      return index + 2;
    }
  }
  return index + 1;
}

static void rx_advance_empty(Value pattern, Value input, int unicode) {
  double last = rx_length(rx_get(pattern, "lastIndex"));
  rx_put(pattern, "lastIndex", zx(rx_advance(input, last, unicode)));
}

/* A match object or null from an EXEC of the program. */
static Value rx_call(Value exec, Value pattern, Value input) {
  Value result = zxv_call_this(exec, pattern, zx_list(input));
  if (!zxv_same(result, zx_null()) && !object(result)) {
    type_error("RegExp exec must return an object or null");
  }
  return result;
}

/* RegExpExec with the EXEC that PATTERN gave. */
static Value rx_apply(Value exec, Value pattern, Value input) {
  if (function(exec)) {
    return rx_call(exec, pattern, input);
  }
  Value state = regexp_state(pattern);
  if (zxv_same(state, zx_undefined())) {
    type_error("RegExp method called on an object without exec");
  }
  return run_builtin(pattern, state, input);
}

/* The state of PATTERN when nothing can watch its matches one by one. */
static Value rx_plain(Value pattern) {
  return own_exec(pattern, rx_get(pattern, "exec"));
}

/* The same where all matches are taken at once: only when the FLAGS that the program
 * sees are those of the pattern. */
static Value rx_plain_with(Value pattern, Value flags) {
  Value state = rx_plain(pattern);
  if (zxv_same(state, zx_undefined())) {
    return state;
  }
  int mode = shape(state);
  return rx_has_flag(flags, 'g') == !!(mode & RX_GLOBAL) &&
                 rx_unicode(flags) == !!(mode & (RX_UNICODE | RX_SETS))
             ? state
             : zx_undefined();
}

/* exec is read again for each match: a program may change it in between. */
static Value rx_run(Value pattern, Value input) {
  Value exec = rx_get(pattern, "exec"), state = own_exec(pattern, exec);
  return zxv_same(state, zx_undefined()) ? rx_apply(exec, pattern, input)
                                         : run_builtin(pattern, state, input);
}

static int rx_same_index(Value a, Value b) {
  if (!zxv_is_number(a) || !zxv_is_number(b)) {
    return zxv_same(a, b);
  }
  double x = zx_number(a), y = zx_number(b);
  return x == y ? x != 0 || signbit(x) == signbit(y) : x != x && y != y;
}

static Value rx_search(Value pattern, Value input) {
  Value previous = rx_get(pattern, "lastIndex");
  if (!rx_same_index(previous, zx(0))) {
    rx_put(pattern, "lastIndex", zx(0));
  }
  Value result = rx_run(pattern, input);
  if (!rx_same_index(rx_get(pattern, "lastIndex"), previous)) {
    rx_put(pattern, "lastIndex", previous);
  }
  return zxv_same(result, zx_null()) ? zx(-1) : rx_get(result, "index");
}

/* The offsets of all matches of a global pattern, whose lastIndex is 0 already, or
 * of its next one, one after the other. */
static Value rx_offsets(Value pattern, Value state, Value input, int global) {
  Value offsets =
      global ? find(state, input, 0, MATCH_ALL) : find_next(pattern, state, input, 0);
  return zxv_same(offsets, zx_null()) ? zx_array() : offsets;
}

/* How many offsets one match has. */
static int rx_step(Value state) {
  Value extras = zx_get(state, EXTRAS);
  int groups = zxv_same(extras, zx_undefined())
                   ? shape(state) / COUNT_BIT
                   : (int)zx_number(zx_get(extras, ENGINE_GROUPS));
  return 2 * (groups + 1);
}

static Value rx_first(Value match) {
  return to_text(zx_get(match, 0));
}

/* The match objects that PATTERN's own exec gives. */
static Value rx_collect(Value pattern, Value input, int global, int unicode) {
  Value matches = zx_array();
  for (;;) {
    Value result = rx_run(pattern, input);
    if (zxv_same(result, zx_null())) {
      return matches;
    }
    zxv_append(matches, result);
    if (!global) {
      return matches;
    }
    if (!zx_length(rx_first(result))) {
      rx_advance_empty(pattern, input, unicode);
    }
  }
}

static Value rx_match(Value pattern, Value input) {
  Value flags = rx_flags(pattern);
  if (!rx_has_flag(flags, 'g')) {
    return rx_run(pattern, input);
  }
  rx_put(pattern, "lastIndex", zx(0));
  Value state = rx_plain_with(pattern, flags), matches;
  if (zxv_same(state, zx_undefined())) {
    matches = rx_collect(pattern, input, 1, rx_unicode(flags));
    for (int i = 0; i < zx_length(matches); i++) {
      zx_set(matches, i, rx_first(zx_get(matches, i)));
    }
  } else {
    Value offsets = rx_offsets(pattern, state, input, 1);
    int length = zx_length(offsets), step = rx_step(state);
    matches = zx_array();
    for (int i = 0; i < length; i += step) {
      double start = zx_number(zx_get(offsets, i));
      zxv_append(matches,
                 zxv_units(input, start, zx_number(zx_get(offsets, i + 1)) - start));
    }
  }
  return zx_length(matches) ? matches : zx_null();
}

static double split_limit(Value limit) {
  double number = zx_number(limit);
  double bound =
      !isfinite(number) || number == 0 ? 0 : fmod(trunc(number), 4294967296.0);
  return bound < 0 ? bound + 4294967296.0 : bound;
}

/* The species constructor, or undefined for the class's own. */
static Value rx_species(Value pattern) {
  Value none = zx_undefined();
  if (zxv_same(regexp_constructor, none)) {
    return none; /* Nothing in the program names a constructor. */
  }
  Value ctor = rx_get(pattern, "constructor");
  if (zxv_same(ctor, none)) {
    return none;
  }
  if (!object(ctor)) {
    type_error("invalid RegExp constructor");
  }
  ctor = zxv_get(ctor, species_key);
  if (nothing(ctor) || zxv_same(ctor, regexp_constructor)) {
    return none;
  }
  if (!zx_truth(zxv_is_constructor(ctor))) {
    type_error("invalid RegExp species");
  }
  return ctor;
}

/* STATE with other flags that do not change the pattern: d, g and y. */
static Value rx_state_with(Value state, int mode) {
  return zx_list(zx_get(state, PATTERN),
                 shape(state) - (shape(state) & MODE_BITS) + mode,
                 zx_get(state, SOURCE), zx_get(state, EXTRAS));
}

/* A RegExp like PATTERN with FLAGS, as SpeciesConstructor makes it. */
static Value rx_copy(Value pattern, Value flags) {
  Value ctor = rx_species(pattern), state = regexp_state(pattern);
  if (!zxv_same(ctor, zx_undefined())) {
    return zxv_construct(ctor, zx_list(pattern, flags), ctor);
  }
  if (zxv_same(regexp_constructor, zx_undefined())) {
    if (zxv_same(state, zx_undefined())) {
      type_error("RegExp method called on an object that is not a RegExp");
    }
    int mode = shape(state) & MODE_BITS & ~RX_STICKY;
    return regexp_with(
        rx_state_with(state, mode | (rx_has_flag(flags, 'y') ? RX_STICKY : 0)),
        regexp_prototype);
  }
  return zxv_construct(regexp_constructor, zx_list(pattern, flags), regexp_constructor);
}

static Value rx_split(Value pattern, Value input, Value limit) {
  Value flags = rx_flags(pattern);
  int unicode = rx_unicode(flags);
  if (!rx_has_flag(flags, 'y')) {
    flags = zxv_concat(flags, zx("y"));
  }
  Value splitter = rx_copy(pattern, flags), state = rx_plain(splitter);
  int plain = !zxv_same(state, zx_undefined());
  if (plain) {
    /* Trying each position in turn finds what one search finds. */
    state = rx_state_with(state, shape(state) & MODE_BITS & ~RX_STICKY);
  }
  double bound = zxv_same(limit, zx_undefined()) ? 4294967295.0 : split_limit(limit);
  Value result = zx_array();
  if (bound == 0) {
    return result;
  }
  double size = zx_length(input), end = 0, at = 0;
  if (!size) {
    Value found = plain ? find(state, input, 0, 0) : rx_run(splitter, input);
    if (zxv_same(found, zx_null())) {
      zxv_append(result, input);
    }
    return result;
  }
  while (at < size) {
    Value match;
    double next;
    if (plain) {
      match = find(state, input, at, 0);
      if (zxv_same(match, zx_null())) {
        break;
      }
      at = zx_number(zx_get(match, 0));
      next = zx_number(zx_get(match, 1));
      if (at >= size) {
        break;
      }
    } else {
      rx_put(splitter, "lastIndex", zx(at));
      match = rx_run(splitter, input);
      if (zxv_same(match, zx_null())) {
        at = rx_advance(input, at, unicode);
        continue;
      }
      next = fmin(size, rx_length(rx_get(splitter, "lastIndex")));
    }
    if (next == end) {
      at = rx_advance(input, at, unicode);
      continue;
    }
    zxv_append(result, zxv_units(input, end, at - end));
    if (zx_length(result) == bound) {
      return result;
    }
    double captures =
        plain ? shape(state) / COUNT_BIT + 1 : rx_length(rx_get(match, "length"));
    for (double i = 1; i < captures; i++) {
      zxv_append(result,
                 plain ? group_text(state, match, 0, input, (int)i) : zx_get(match, i));
      if (zx_length(result) == bound) {
        return result;
      }
    }
    at = end = next;
  }
  zxv_append(result, zxv_units(input, end, size - end));
  return result;
}

static Value iterator_key, iterator_prototype;

/* [receiver] -> the next match. A finished iterator lets go of its pattern and
 * never calls exec again. */
static Value rx_next(Value unused, Value args) {
  (void)unused;
  Value state = zxv_state_get(zx_get(args, 0), iterator_key);
  if (zxv_value_type(state) != ZXV_ARRAY) {
    type_error("next called on an object that is not a RegExp String Iterator");
  }
  Value pattern = zx_get(state, 0);
  if (zxv_same(pattern, zx_undefined())) {
    return zx_props("value", zx_undefined(), "done", zx_bool(1));
  }
  Value input = zx_get(state, 1), result = rx_run(pattern, input);
  int done = zxv_same(result, zx_null());
  if (done || !zx_truth(zx_get(state, 2))) {
    zx_set(state, 0, zx_undefined());
    zx_set(state, 1, zx_undefined());
  } else if (!zx_length(rx_first(result))) {
    rx_advance_empty(pattern, input, zx_truth(zx_get(state, 3)));
  }
  return zx_props("value", done ? zx_undefined() : result, "done", zx_bool(done));
}

static Value rx_match_all(Value pattern, Value input) {
  Value flags = rx_flags(pattern), matcher = rx_copy(pattern, flags);
  rx_put(matcher, "lastIndex", zx(rx_length(rx_get(pattern, "lastIndex"))));
  Value state = zx_list(matcher, input, zx_bool(rx_has_flag(flags, 'g')),
                        zx_bool(rx_unicode(flags)));
  return zxv_state_new(zx_undefined(), iterator_key, zx("RegExp String Iterator"),
                       state, iterator_prototype);
}

/* GetSubstitution consumes already converted capture strings. Named gets
 * occur once in replacement order and retain ordinary inherited lookup. */
static Value rx_substitution(Value replacement, Value input, double at, Value matched,
                             Value captures, Value groups) {
  Value output = zx("");
  double length = zx_length(replacement), count = zx_length(captures);
  double end = at + zx_length(matched), copied = 0;
  for (double i = 0; i + 1 < length; i++) {
    if (zx_char_code(replacement, i) != '$') {
      continue;
    }
    unsigned token = (unsigned)zx_char_code(replacement, i + 1);
    double last = i + 1;
    Value part;
    if (token == '$') {
      part = zx("$");
    } else if (token == '&') {
      part = matched;
    } else if (token == '`') {
      part = zxv_units(input, 0, at);
    } else if (token == '\'') {
      part = zxv_units(input, end, zx_length(input) - end);
    } else if (token >= '0' && token <= '9') {
      unsigned index = token - '0';
      if (last + 1 < length) {
        unsigned next = (unsigned)zx_char_code(replacement, last + 1);
        if (next >= '0' && next <= '9' && index * 10 + next - '0' < count) {
          index = index * 10 + next - '0';
          last++;
        }
      }
      if (!index || index >= count) {
        continue;
      }
      part = zx_get(captures, index);
      if (zxv_same(part, zx_undefined())) {
        part = zx("");
      }
    } else if (token == '<' && !zxv_same(groups, zx_undefined())) {
      last = zxv_find(replacement, zx(">"), i + 2);
      if (last < 0) {
        continue;
      }
      Value key = zxv_units(replacement, i + 2, last - i - 2);
      part = zxv_get(groups, key);
      part = zxv_same(part, zx_undefined()) ? zx("") : to_text(part);
    } else {
      continue;
    }
    output = zxv_concat(output, zxv_units(replacement, copied, i - copied));
    output = zxv_concat(output, part);
    copied = last + 1;
    i = last;
  }
  return zxv_concat(output, zxv_units(replacement, copied, length - copied));
}

static Value rx_replace(Value pattern, Value input, Value replacement) {
  int callback = function(replacement);
  if (!callback) {
    replacement = to_text(replacement);
  }
  /* Without "$" the replacement is the same for every match. */
  int fixed = !callback && !rx_has_flag(replacement, '$');
  Value flags = rx_flags(pattern);
  int global = rx_has_flag(flags, 'g'), unicode = rx_unicode(flags);
  if (global) {
    rx_put(pattern, "lastIndex", zx(0));
  }
  Value state = rx_plain_with(pattern, flags), output = zx("");
  int plain = !zxv_same(state, zx_undefined());
  Value matches = plain ? rx_offsets(pattern, state, input, global)
                        : rx_collect(pattern, input, global, unicode);
  double copied = 0, size = zx_length(input);
  int found = zx_length(matches), step = plain ? rx_step(state) : 1;
  for (int i = 0; i < found; i += step) {
    Value match = plain ? matches : zx_get(matches, i), matched, part = replacement;
    double at, length;
    if (plain) {
      at = zx_number(zx_get(matches, i));
      length = zx_number(zx_get(matches, i + 1)) - at;
    } else {
      length = rx_length(rx_get(match, "length"));
      if (length > 131072) {
        zxv_throw(zxv_range_error(zx("too many RegExp captures")));
      }
      matched = rx_first(match);
      double position = zx_number(rx_get(match, "index"));
      at = isnan(position) ? 0 : fmin(size, fmax(0, trunc(position)));
    }
    if (!plain || !fixed) {
      Value captures = zx_array(), groups;
      if (plain) {
        int count = shape(state) / COUNT_BIT;
        for (int j = 0; j <= count; j++) {
          zxv_append(captures, group_text(state, matches, i, input, j));
        }
        groups = named_groups(state, captures);
        matched = zx_get(captures, 0);
      } else {
        zxv_append(captures, matched);
        for (double j = 1; j < length; j++) {
          Value capture = zx_get(match, j);
          zxv_append(captures,
                     zxv_same(capture, zx_undefined()) ? capture : to_text(capture));
        }
        groups = rx_get(match, "groups");
        length = zx_length(matched);
      }
      if (callback) {
        zxv_append(captures, zx(at));
        zxv_append(captures, input);
        if (!zxv_same(groups, zx_undefined())) {
          zxv_append(captures, groups);
        }
        part = to_text(zxv_call_this(replacement, zx_undefined(), captures));
      } else {
        if (zxv_same(groups, zx_null())) {
          type_error("invalid named capture groups");
        }
        part = rx_substitution(replacement, input, at, matched, captures, groups);
      }
    }
    if (at >= copied) {
      output = zxv_concat(output, zxv_units(input, copied, at - copied));
      output = zxv_concat(output, part);
      copied = at + length;
    }
  }
  return zxv_concat(output, zxv_units(input, copied, size - copied));
}

#endif
