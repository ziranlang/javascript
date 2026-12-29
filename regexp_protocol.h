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
  return run_builtin(match_realm, pattern, state, input);
}

/* The state of PATTERN, whose exec is EXEC, when nothing can watch its matches one by
 * one: only when the FLAGS that the program sees are those of the pattern. */
static Value rx_plain_with(Value pattern, Value exec, Value flags) {
  Value state = own_exec(pattern, exec);
  if (track_matches || zxv_same(state, zx_undefined())) {
    return zx_undefined();
  }
  int mode = shape(state);
  return rx_has_flag(flags, 'g') == !!(mode & RX_GLOBAL) &&
                 rx_unicode(flags) == !!(mode & (RX_UNICODE | RX_SETS))
             ? state
             : zx_undefined();
}

/* The next match by the EXEC of PATTERN. It is read once for each match: a program may
 * change it in between, and can see the read. */
static Value rx_run(Value pattern, Value exec, Value input) {
  Value state = own_exec(pattern, exec);
  return zxv_same(state, zx_undefined())
             ? rx_apply(exec, pattern, input)
             : run_builtin(match_realm, pattern, state, input);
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
  Value result = rx_run(pattern, rx_exec(pattern), input);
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
static Value rx_collect(Value pattern, Value exec, Value input, int global,
                        int unicode) {
  Value matches = zx_array();
  for (;;) {
    Value result = rx_run(pattern, exec, input);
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
    exec = rx_exec(pattern);
  }
}

static Value rx_match(Value pattern, Value input) {
  Value flags = rx_flags(pattern);
  if (!rx_has_flag(flags, 'g')) {
    return rx_run(pattern, rx_exec(pattern), input);
  }
  rx_put(pattern, "lastIndex", zx(0));
  Value exec = rx_exec(pattern), state = rx_plain_with(pattern, exec, flags), matches;
  if (zxv_same(state, zx_undefined())) {
    matches = rx_collect(pattern, exec, input, 1, rx_unicode(flags));
    for (int i = 0; i < zx_length(matches); i++) {
      zx_set(matches, i, rx_first(zx_get(matches, i)));
    }
  } else {
    matches = find(state, input, 0, MATCH_ALL | MATCH_WHOLE);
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
  Value splitter = rx_copy(pattern, flags);
  double bound = zxv_same(limit, zx_undefined()) ? 4294967295.0 : split_limit(limit);
  Value result = zx_array();
  if (bound == 0) {
    return result;
  }
  Value exec = rx_exec(splitter), state = own_exec(splitter, exec);
  int plain = !track_matches && !zxv_same(state, zx_undefined());
  if (plain) {
    /* Trying each position in turn finds what one search finds. */
    state = rx_state_with(state, shape(state) & MODE_BITS & ~RX_STICKY);
  }
  double size = zx_length(input), end = 0, at = 0;
  if (!size) {
    Value found = plain ? find(state, input, 0, 0) : rx_run(splitter, exec, input);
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
      match =
          rx_run(splitter, zxv_same(exec, zx_null()) ? rx_exec(splitter) : exec, input);
      exec = zx_null(); /* Read again for the next one. */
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

/* What an iterator of matchAll holds. ROWS has the texts of all matches, taken at
 * the first step, while nothing can watch the matches one by one. */
enum { MATCHER, INPUT, EACH, POINTS, ROWS, NEXT_ROW };

/* The next match from the rows, null after the last one, or undefined where the
 * program could see that they were taken at once. */
static Value rx_next_row(Value state, Value pattern, Value exec, Value input) {
  Value rows = zx_get(state, ROWS), none = zx_undefined();
  if (zxv_same(rows, zx_null())) {
    return none;
  }
  double at = zx_number(zx_get(state, NEXT_ROW));
  Value own = zx_truth(zx_get(state, EACH)) ? own_exec(pattern, exec) : none;
  if (track_matches || zxv_same(own, none) || !(shape(own) & RX_GLOBAL) ||
      !own_groups(own) || shape(own) & RX_INDICES) {
    zx_set(state, ROWS, zx_null());
    if (at) {
      /* exec was replaced on the way: go on behind the last match. */
      Value last = regexp_state(pattern);
      double start = rx_length(rx_get(pattern, "lastIndex"));
      Value offsets = find(last, input, start, MATCH_ALL);
      int from = ((int)at - 1) * rx_step(last);
      double end = zx_number(zx_get(offsets, from + 1));
      int empty = end == zx_number(zx_get(offsets, from));
      int points = zx_truth(zx_get(state, POINTS));
      rx_put(pattern, "lastIndex", zx(empty ? rx_advance(input, end, points) : end));
    }
    return none;
  }
  if (zxv_same(rows, none)) {
    double start = rx_length(rx_get(pattern, "lastIndex"));
    rows = find(own, input, start, MATCH_ALL | MATCH_TEXTS);
    rows = zxv_same(rows, zx_null()) ? zx_array() : rows;
    zx_set(state, ROWS, rows);
  }
  if (at >= zx_length(rows)) {
    return zx_null();
  }
  zx_set(state, NEXT_ROW, zx(at + 1));
  return complete_texts(zx_get(rows, at), input);
}

/* [receiver] -> the next match. A finished iterator lets go of its pattern and
 * never calls exec again. */
static Value rx_next(Value unused, Value args) {
  (void)unused;
  Value state = zxv_state_get(zx_get(args, 0), iterator_key);
  if (zxv_value_type(state) != ZXV_ARRAY) {
    type_error("next called on an object that is not a RegExp String Iterator");
  }
  Value pattern = zx_get(state, MATCHER);
  if (zxv_same(pattern, zx_undefined())) {
    return zx_props("value", zx_undefined(), "done", zx_bool(1));
  }
  Value input = zx_get(state, INPUT), exec = rx_exec(pattern);
  Value result = rx_next_row(state, pattern, exec, input);
  int row = !zxv_same(result, zx_undefined());
  if (!row) {
    result = rx_run(pattern, exec, input);
  }
  int done = zxv_same(result, zx_null());
  if (done || !zx_truth(zx_get(state, EACH))) {
    zx_set(state, MATCHER, zx_undefined());
    zx_set(state, INPUT, zx_undefined());
    zx_set(state, ROWS, zx_null());
  } else if (!row && !zx_length(rx_first(result))) {
    rx_advance_empty(pattern, input, zx_truth(zx_get(state, POINTS)));
  }
  return zx_props("value", done ? zx_undefined() : result, "done", zx_bool(done));
}

static Value rx_match_all(Value pattern, Value input) {
  Value flags = rx_flags(pattern), matcher = rx_copy(pattern, flags);
  rx_put(matcher, "lastIndex", zx(rx_length(rx_get(pattern, "lastIndex"))));
  Value state = zx_list(matcher, input, zx_bool(rx_has_flag(flags, 'g')),
                        zx_bool(rx_unicode(flags)), zx_undefined(), 0);
  return zxv_state_new(zx_undefined(), iterator_key, zx("RegExp String Iterator"),
                       state, iterator_prototype);
}

/* What GetSubstitution puts in for a piece of the replacement. */
enum { PIECE_TEXT, PIECE_MATCH, PIECE_BEFORE, PIECE_AFTER, PIECE_GROUP, PIECE_NAME };

static void rx_piece(Value pieces, int kind, Value value) {
  if (kind != PIECE_TEXT || zx_length(value)) {
    zxv_append(pieces, zx(kind));
    zxv_append(pieces, value);
  }
}

/* The pieces of a REPLACEMENT for a match with COUNT captures and the match itself, as
 * a kind and a value each. NAMED says whether the match has named groups. */
static Value rx_pieces(Value replacement, double count, int named) {
  Value pieces = zx_array(), none = zx_undefined();
  double length = zx_length(replacement), copied = 0;
  for (double i = 0; i + 1 < length; i++) {
    i = zxv_find(replacement, zx("$"), i);
    if (i < 0 || i + 1 >= length) {
      break;
    }
    unsigned token = (unsigned)zx_char_code(replacement, i + 1);
    double last = i + 1;
    int kind = token == '&'    ? PIECE_MATCH
               : token == '`'  ? PIECE_BEFORE
               : token == '\'' ? PIECE_AFTER
                               : PIECE_TEXT;
    Value value = token == '$' ? zx("$") : none;
    if (token >= '0' && token <= '9') {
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
      kind = PIECE_GROUP;
      value = zx(index);
    } else if (token == '<' && named) {
      last = zxv_find(replacement, zx(">"), i + 2);
      if (last < 0) {
        continue;
      }
      kind = PIECE_NAME;
      value = zxv_units(replacement, i + 2, last - i - 2);
    } else if (kind == PIECE_TEXT && token != '$') {
      continue;
    }
    rx_piece(pieces, PIECE_TEXT, zxv_units(replacement, copied, i - copied));
    rx_piece(pieces, kind, value);
    copied = last + 1;
    i = last;
  }
  rx_piece(pieces, PIECE_TEXT, zxv_units(replacement, copied, length - copied));
  return pieces;
}

/* OUTPUT and the PIECES for one match, whose CAPTURES are texts already. Named gets
 * occur once in replacement order and retain ordinary inherited lookup. */
static Value rx_substitute(Value output, Value pieces, Value input, double at,
                           Value captures, Value groups) {
  int length = zx_length(pieces);
  for (int i = 0; i < length; i += 2) {
    int kind = (int)zx_number(zx_get(pieces, i));
    Value part = zx_get(pieces, i + 1);
    if (kind == PIECE_GROUP) {
      part = zx_get(captures, part);
    } else if (kind == PIECE_MATCH) {
      part = zx_get(captures, 0);
    } else if (kind == PIECE_BEFORE) {
      part = zxv_units(input, 0, at);
    } else if (kind == PIECE_AFTER) {
      double end = at + zx_length(zx_get(captures, 0));
      part = zxv_units(input, end, fmax(0, zx_length(input) - end));
    } else if (kind == PIECE_NAME) {
      part = zxv_get(groups, part);
      part = zxv_same(part, zx_undefined()) ? part : to_text(part);
    }
    if (!zxv_same(part, zx_undefined())) {
      output = zxv_concat(output, part);
    }
  }
  return output;
}

/* The texts of every match with its start behind them, while nothing can watch the
 * matches. */
static Value rx_rows(Value pattern, Value state, Value input, int global) {
  if (global) {
    return find(state, input, 0, MATCH_ALL | MATCH_TEXTS);
  }
  Value row = find_next(pattern, state, input, MATCH_TEXTS);
  return zxv_same(row, zx_null()) ? zx_array() : zx_list(row);
}

/* Replacing where the program's groups are the engine's: the usual case. */
static Value rx_replace_rows(Value rows, Value input, Value replacement, int callback) {
  int found = zx_length(rows), last = found ? zx_length(zx_get(rows, 0)) - 1 : 0;
  Value output = zx(""), pieces = zx_undefined(), none = zx_undefined();
  if (!callback) {
    pieces = rx_pieces(replacement, last, 0);
  }
  double copied = 0;
  for (int i = 0; i < found; i++) {
    Value row = zx_get(rows, i);
    double at = zx_number(zx_get(row, last)), end = at + zx_length(zx_get(row, 0));
    output = zxv_concat(output, zxv_units(input, copied, at - copied));
    if (callback) {
      zxv_append(row, input);
      output = zxv_concat(output, to_text(zxv_call_this(replacement, none, row)));
    } else {
      output = rx_substitute(output, pieces, input, at, row, none);
    }
    copied = end;
  }
  return zxv_concat(output, zxv_units(input, copied, zx_length(input) - copied));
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
  Value exec = rx_exec(pattern), output = zx("");
  Value state = rx_plain_with(pattern, exec, flags);
  int plain = !zxv_same(state, zx_undefined());
  if (plain && !fixed && own_groups(state)) {
    return rx_replace_rows(rx_rows(pattern, state, input, global), input, replacement,
                           callback);
  }
  Value matches = plain ? rx_offsets(pattern, state, input, global)
                        : rx_collect(pattern, exec, input, global, unicode);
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
        int named = !zxv_same(groups, zx_undefined());
        Value pieces = rx_pieces(replacement, zx_length(captures), named);
        part = rx_substitute(zx(""), pieces, input, at, captures, groups);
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
