/* The ECMAScript RegExp class over the engine's neutral pattern operations.
 * Syntax, flags, names, match objects and the String protocols are here.
 *
 * A program gets only the parts it can reach. The compiler translates literals
 * itself, and core/regexp.h of the compiler lists the installers below with
 * the names that ask for them. A part must therefore not call another one that
 * is optional: it reads the static variable that part sets. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zx.h>
#include "common.h"
#include "number.h"

#include "engine.h"
#include "constructor.h"
#include "regexp_escape.h"
#include "regexp_shape.h"

/* The bits of PATTERN_MATCH. */
enum {
  MATCH_AT_START = 1,
  MATCH_FROM_ZERO = 2,
  MATCH_TEXTS = 4,
  MATCH_ALL = 8,
  MATCH_WHETHER = 16,
  MATCH_WHOLE = 32
};

/* The hidden state of a RegExp. SHAPE is described in regexp_shape.h. EXTRAS is
 * undefined or [groups, parents, names, engine groups]: GROUPS maps the program's group
 * numbers to the engine's, PARENTS gives each its enclosing repetition, and NAMES holds
 * [name, group] pairs. */
enum { PATTERN, SHAPE, SOURCE, EXTRAS, COMPILE_OWNER, MATCH_REALM };

enum { GROUPS, PARENTS, NAMES, ENGINE_GROUPS };

static int installed;
static Value state_key, class_name, last_index_key, last_index, field;
static Value regexp_prototype;
/* Set by the optional parts. */
static Value builtin_exec, regexp_constructor, species_key, make_state, set_prototype;
static int reads_flags, track_matches;
static Value match_realm;

enum { RX_CTOR, RX_ERROR, RX_INPUT, RX_SUBJECT, RX_STATE, RX_OFFSETS };

#define none() zx_undefined()

static int nothing(Value value) {
  return zxv_same(value, zx_undefined()) || zxv_same(value, zx_null());
}

#define function(value) (zxv_value_type(value) == ZXV_FUNCTION)

static Value regexp_state(Value value) {
  return zxv_state_get(value, state_key);
}

#define shape(state) ((int)zx_number(zx_get(state, SHAPE)))

#define rx_get(object, key) zx_get(object, key)
#define rx_put(object, key, value) zx_set(object, key, value)

/* Legacy RegExp methods are enabled only for the intrinsic new target.
 * Keep the creating realm on the instance even if its prototype changes.
 * A cached translation can supply any number of instances in any realm. */
static Value owned_state(Value state, Value owner, Value intrinsic) {
  return zx_list(zx_get(state, PATTERN), zx_get(state, SHAPE), zx_get(state, SOURCE),
                 zx_get(state, EXTRAS), owner, intrinsic);
}

static Value regexp_instance(Value state, Value prototype, Value owner,
                             Value intrinsic) {
  if (function(make_state)) {
    state = owned_state(state, owner, intrinsic);
  }
  Value object = zxv_state_new(zx_undefined(), state_key, class_name, state, prototype);
  zxv_define_property(object, last_index_key, last_index);
  return object;
}

static Value regexp_with(Value state, Value prototype) {
  return regexp_instance(state, prototype, regexp_prototype, regexp_prototype);
}

/* The compiler makes the state of a literal; each evaluation is a new object. */
static Value literalRegExp(Value state) {
  if (zxv_is_string(zx_get(state, PATTERN))) {
    /* Why the engine refuses it. */
    zxv_throw(zxv_call1(ENGINE_SYNTAX_ERROR, zx_get(state, PATTERN)));
  }
  return regexp_with(state, regexp_prototype);
}

/* For structuredClone, which starts a copy at index 0. */
static Value copyRegExp(Value value) {
  return literalRegExp(regexp_state(value));
}

/* Matching ----------------------------------------------------------------*/

/* The offsets of the next match, or null. FORM can ask for its texts and start, or
 * for the offsets of all matches. */
static Value find(Value state, Value input, double start, int form) {
  int mode = shape(state), options = form | (mode & RX_STICKY ? MATCH_AT_START : 0);
  if (start && start > zx_length(input)) {
    return zx_null();
  }
  if (start && (mode & (RX_UNICODE | RX_SETS)) && start < zx_length(input)) {
    /* A match never starts inside a character. */
    unsigned low = (unsigned)zx_char_code(input, start);
    unsigned high = (unsigned)zx_char_code(input, start - 1);
    start -= low >= 0xdc00 && low <= 0xdfff && high >= 0xd800 && high <= 0xdbff;
  }
  if (mode & LEADING_BIT) {
    options |= MATCH_FROM_ZERO;
  }
  return zxv_pattern_match(zx_get(state, PATTERN), input, start, options);
}

/* Where the offsets of GROUP are, for the match whose own are at FROM, or -1 when
 * the match does not have the group. */
static int group_at(Value state, Value offsets, int from, int group) {
  Value extras = zx_get(state, EXTRAS), parents = zx_undefined();
  int engine = group;
  if (!zxv_same(extras, zx_undefined())) {
    Value groups = zx_get(extras, GROUPS);
    parents = zx_get(extras, PARENTS);
    if (!zxv_same(groups, zx_undefined())) {
      engine = (int)zx_number(zx_get(groups, group));
    }
  }
  int at = from + 2 * engine;
  double start = zx_number(zx_get(offsets, at));
  if (start < 0) {
    return -1;
  }
  if (!zxv_same(parents, zx_undefined())) {
    double end = zx_number(zx_get(offsets, at + 1));
    for (int parent = (int)zx_number(zx_get(parents, engine)); parent;
         parent = (int)zx_number(zx_get(parents, parent))) {
      double first = zx_number(zx_get(offsets, from + 2 * parent));
      if (first < 0 || start < first ||
          end > zx_number(zx_get(offsets, from + 2 * parent + 1))) {
        return -1;
      }
    }
  }
  return at;
}

static Value group_text(Value state, Value offsets, int from, Value input, int group) {
  int at = group_at(state, offsets, from, group);
  if (at < 0) {
    return zx_undefined();
  }
  double start = zx_number(zx_get(offsets, at));
  return zxv_units(input, start, zx_number(zx_get(offsets, at + 1)) - start);
}

/* Adds an own property, also where Array.prototype has a setter of that name. The
 * description of it is always the same record. */
static void attach(Value target, Value key, Value value) {
  zx_set(field, "value", value);
  zxv_define_property(target, key, field);
}

/* The object of named groups for the VALUES of all groups. */
static Value named_groups(Value state, Value values) {
  Value extras = zx_get(state, EXTRAS);
  Value names = zxv_same(extras, zx_undefined()) ? extras : zx_get(extras, NAMES);
  if (zxv_same(names, zx_undefined())) {
    return names;
  }
  Value groups = zx_object();
  zxv_call2(set_prototype, groups, zx_null());
  for (int i = 0; i < zx_length(names); i++) {
    Value pair = zx_get(names, i), name = zx_get(pair, 0);
    Value value = zx_get(values, (int)zx_number(zx_get(pair, 1)));
    /* Of several groups with one name, at most one takes part. */
    if (!zxv_same(value, zx_undefined()) || !zx_truth(zxv_property_has(groups, name))) {
      attach(groups, name, value);
    }
  }
  return groups;
}

static Value complete(Value result, Value index, Value input, Value groups) {
  attach(result, zx("index"), index);
  attach(result, zx("input"), input);
  attach(result, zx("groups"), groups);
  return result;
}

static Value match_result(Value state, Value offsets, Value input) {
  int given = shape(state), count = given / COUNT_BIT;
  Value result = zx_array();
  for (int i = 0; i <= count; i++) {
    zxv_append(result, group_text(state, offsets, 0, input, i));
  }
  complete(result, zx_get(offsets, 0), input, named_groups(state, result));
  if (given & RX_INDICES) {
    Value indices = zx_array();
    for (int i = 0; i <= count; i++) {
      int at = group_at(state, offsets, 0, i);
      zxv_append(indices, at < 0
                              ? zx_undefined()
                              : zx_list(zx_get(offsets, at), zx_get(offsets, at + 1)));
    }
    attach(indices, zx("groups"), named_groups(state, indices));
    attach(result, zx("indices"), indices);
  }
  return result;
}

static double rx_length(Value value) {
  double length = zx_number(value);
  return length > 0 ? fmin(trunc(length), 9007199254740991.0) : 0;
}

/* RegExpBuiltinExec up to the match, in the FORM that find gives. */
static Value find_next(Value pattern, Value state, Value input, int form) {
  int stateful = shape(state) & (RX_GLOBAL | RX_STICKY);
  double start = rx_length(rx_get(pattern, "lastIndex"));
  Value found = find(state, input, stateful ? start : 0, form);
  if (stateful) {
    double end = 0;
    if (!zxv_same(found, zx_null())) {
      end = form ? zx_number(zx_get(found, zx_length(found) - 1)) +
                       zx_length(zx_get(found, 0))
                 : zx_number(zx_get(found, 1));
    }
    rx_put(pattern, "lastIndex", zx(end));
  }
  return found;
}

/* Whether the program's groups are the engine's, so that their texts will do. */
static int own_groups(Value state) {
  return zxv_same(zx_get(state, EXTRAS), zx_undefined());
}

/* The match object from the texts of all groups and then the start of the match. */
static Value complete_texts(Value found, Value input) {
  int last = zx_length(found) - 1;
  Value index = zx_get(found, last);
  zx_set(found, "length", last);
  return complete(found, index, input, zx_undefined());
}

static Value run_builtin(Value realm, Value pattern, Value state, Value input) {
  int texts = !track_matches && own_groups(state) && !(shape(state) & RX_INDICES);
  Value found = find_next(pattern, state, input, texts ? MATCH_TEXTS : 0);
  if (zxv_same(found, zx_null())) {
    return found;
  }
  /* Publish the private offsets only after lastIndex has been written.
   * A caller can freely edit its returned array without changing the statics. */
  if (track_matches && zxv_same(zx_get(state, MATCH_REALM), zx_get(realm, 0))) {
    Value last_match = zx_get(realm, 1);
    if (!zxv_same(zx_get(state, COMPILE_OWNER), none())) {
      zx_set(last_match, RX_INPUT, input);
      zx_set(last_match, RX_SUBJECT, input);
      zx_set(last_match, RX_STATE, state);
      zx_set(last_match, RX_OFFSETS, found);
    } else {
      zx_set(last_match, RX_INPUT, none());
      zx_set(last_match, RX_SUBJECT, none());
      zx_set(last_match, RX_STATE, none());
      zx_set(last_match, RX_OFFSETS, zx_null());
    }
  }
  return texts ? complete_texts(found, input) : match_result(state, found, input);
}

/* The exec that PATTERN shows. A program without that part names no exec, so a RegExp
 * cannot have one of its own. */
static Value rx_exec(Value pattern) {
  if (zxv_same(builtin_exec, none()) && !zxv_same(regexp_state(pattern), none())) {
    return none();
  }
  return rx_get(pattern, "exec");
}

/* The state of a RegExp whose exec is the class's own. Without that part in the
 * program, both are undefined. */
static Value own_exec(Value pattern, Value exec) {
  return zxv_same(exec, builtin_exec) ? regexp_state(pattern) : zx_undefined();
}

static Value flags_text(int mode) {
  Value text = zx("");
  for (int i = 0; i < 8; i++) {
    if (mode >> i & 1) {
      text = zxv_concat(text, zxv_units(zx(RX_LETTERS), i, 1));
    }
  }
  return text;
}

/* The flags PATTERN shows. A program that names no flag cannot change one, and
 * then the getters are not there. */
static Value rx_flags(Value pattern) {
  Value state = reads_flags ? zx_undefined() : regexp_state(pattern);
  return zxv_same(state, zx_undefined()) ? to_text(rx_get(pattern, "flags"))
                                         : flags_text(shape(state));
}

#include "regexp_protocol.h"

/* The methods -------------------------------------------------------------*/

/* ARGS is [receiver, ...arguments]. */
static Value receiver(Value args) {
  Value pattern = zx_get(args, 0);
  int type = zxv_value_type(pattern);
  if (type != ZXV_OBJECT && !object(pattern)) {
    type_error("RegExp method called on a non-object");
  }
  return pattern;
}

static Value subject(Value args) {
  return to_text(zx_get(args, 1));
}

static Value regexp_exec(Value realm, Value args) {
  Value pattern = receiver(args), state = regexp_state(pattern);
  if (zxv_same(state, zx_undefined())) {
    type_error("RegExp.prototype.exec called on an object that is not a RegExp");
  }
  return run_builtin(realm, pattern, state, subject(args));
}

static Value regexp_test(Value realm, Value args) {
  Value pattern = zx_get(args, 0), input = zx_get(args, 1);
  Value state = zxv_state_get(pattern, state_key);
  if (zxv_value_type(input) != ZXV_STRING) {
    input = to_text(input);
  }
  int known = !zxv_same(state, none()), named = !zxv_same(builtin_exec, none());
  if (!known || named) {
    Value exec = rx_get(pattern, "exec");
    if (function(exec) && (!known || !zxv_same(exec, builtin_exec))) {
      return zx_bool(!zxv_same(rx_call(exec, receiver(args), input), zx_null()));
    }
    if (!known) {
      type_error("RegExp method called on an object without exec");
    }
  }
  if (track_matches) {
    return zx_bool(!zxv_same(run_builtin(realm, pattern, state, input), zx_null()));
  }
  int mode = shape(state);
  if (mode & (RX_GLOBAL | RX_STICKY)) {
    return zx_bool(!zxv_same(find_next(pattern, state, input, 0), zx_null()));
  }
  Value last = rx_get(pattern, "lastIndex");
  if (!zxv_is_number(last)) {
    rx_length(last); /* Its conversion can run code of the program. */
  }
  return zxv_pattern_match(zx_get(state, PATTERN), input, 0,
                           MATCH_WHETHER | (mode & LEADING_BIT ? MATCH_FROM_ZERO : 0));
}

static Value regexp_text(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args), source = rx_get(pattern, "source");
  if (zxv_same(source, zx_undefined())) {
    /* The getter is not in the program, or another object lacks the property. */
    Value state = regexp_state(pattern);
    source = zxv_same(state, zx_undefined()) ? source : zx_get(state, SOURCE);
  }
  source = to_text(source);
  return zx_join("/", source, "/", rx_flags(pattern));
}

static Value regexp_match(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args);
  return rx_match(pattern, subject(args));
}

static Value regexp_match_all(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args);
  return rx_match_all(pattern, subject(args));
}

static Value regexp_replace(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args);
  return rx_replace(pattern, subject(args), zx_get(args, 2));
}

static Value regexp_search(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args);
  return rx_search(pattern, subject(args));
}

static Value regexp_split(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args);
  return rx_split(pattern, subject(args), zx_get(args, 2));
}

/* A method borrowed across realms still throws its own TypeError. */
static void realm_error(Value prototype, const char *message) {
  Value error = zxv_type_error(zx(message));
  zxv_set_prototype(error, prototype);
  zxv_throw(error);
}

/* What the getters of a realm have: its prototypes of patterns and of a TypeError. */
static Value getter_realm(void) {
  return zx_list(regexp_prototype, zx_get(ENGINE_TYPE_ERROR, "prototype"));
}

static Value getter_state(Value realm, Value pattern) {
  Value state = regexp_state(pattern);
  if (zxv_same(state, zx_undefined()) && !zxv_same(pattern, zx_get(realm, 0))) {
    realm_error(zx_get(realm, 1),
                "RegExp.prototype getter called on an object that is not a RegExp");
  }
  return state;
}

static Value regexp_source(Value realm, Value args) {
  Value state = getter_state(realm, zx_get(args, 0));
  return zxv_same(state, zx_undefined()) ? zx("(?:)") : zx_get(state, SOURCE);
}

/* CONTEXT is [realm, bit of the flag]. */
static Value regexp_flag(Value context, Value args) {
  Value state = getter_state(zx_get(context, 0), zx_get(args, 0));
  return zxv_same(state, zx_undefined())
             ? state
             : zx_bool((shape(state) & (int)zx_number(zx_get(context, 1))) != 0);
}

/* In the order of their letters. */
static Value flag_names(void) {
  return zx_list("hasIndices", "global", "ignoreCase", "multiline", "dotAll", "unicode",
                 "unicodeSets", "sticky");
}

static Value regexp_host_flags(Value unused, Value args) {
  (void)unused;
  return rx_flags(zx_get(args, 0));
}

static Value regexp_flags(Value unused, Value args) {
  (void)unused;
  Value pattern = receiver(args), names = flag_names();
  int mode = 0;
  for (int i = 0; i < 8; i++) {
    mode |= zx_truth(zxv_get(pattern, zx_get(names, i))) << i;
  }
  return flags_text(mode);
}

/* Patterns made while the program runs ------------------------------------*/

static Value syntax_error;

static int parse_flags(Value flags) {
  int mode = 0, length = zx_length(flags);
  for (int i = 0; i < length && mode >= 0; i++) {
    int letter = zxv_find(zx(RX_LETTERS), zxv_units(flags, i, 1), 0);
    mode = letter < 0 || (mode >> letter & 1) ? -1 : mode | 1 << letter;
  }
  if (mode < 0 || (mode & (RX_UNICODE | RX_SETS)) == (RX_UNICODE | RX_SETS)) {
    zxv_throw(zxv_call1(syntax_error,
                        zxv_concat(zx("Invalid regular expression flags: "), flags)));
  }
  return mode;
}

/* The states of recent patterns, by flags and source: programs often make the
 * same pattern again. */
enum { RECENT_LIMIT = 64 };

static Value recent;
static int recent_count;

static Value new_state(Value source, double mode);

static Value state_for(Value source, int mode) {
  Value key = zxv_concat(zxv_concat(to_text(zx(mode)), zx("/")), source);
  if (!recent_count || recent_count == RECENT_LIMIT) {
    recent = zx_object();
    zxv_call2(set_prototype, recent, zx_null());
    recent_count = 0;
  }
  Value state = zx_get(recent, key);
  if (zxv_same(state, zx_undefined())) {
    state = new_state(source, mode);
    zx_set(recent, key, state);
    recent_count++;
  }
  return state;
}

/* The translator is a module of its own, with its tables. */
static Value new_state(Value source, double mode) {
  Value state = zx_call(zx_import("./regexp-pattern.c", "makeState"), source, zx(mode));
  if (zxv_is_string(state)) {
    zxv_throw(
        zxv_call1(syntax_error, zxv_concat(zx("Invalid regular expression: "), state)));
  }
  return state;
}

/* The constructor ---------------------------------------------------------*/

/* IsRegExp reads the symbol even on a real RegExp. */
static int is_regexp(Value value) {
  if (!object(value)) {
    return 0;
  }
  Value match = zxv_get(value, WELL_KNOWN("match"));
  return zxv_same(match, zx_undefined())
             ? !zxv_same(regexp_state(value), zx_undefined())
             : zx_truth(match);
}

static Value create(Value input, Value flags, Value target, int called,
                    Value constructor, Value intrinsic) {
  int like = is_regexp(input);
  Value absent = zx_undefined();
  if (called && like && zxv_same(flags, absent) &&
      zxv_same(rx_get(input, "constructor"), constructor)) {
    return input;
  }
  Value original = regexp_state(input), source = input;
  if (!zxv_same(original, absent)) {
    source = zx_get(original, SOURCE);
  } else if (like) {
    source = rx_get(input, "source");
    flags = zxv_same(flags, absent) ? rx_get(input, "flags") : flags;
  }
  Value prototype = intrinsic;
  if (!zxv_same(target, constructor)) {
    prototype = rx_get(target, "prototype");
    prototype = target_parent(target, prototype, "RegExp", intrinsic);
  }
  source = zxv_same(source, absent) ? zx("") : to_text(source);
  int known = zxv_same(original, absent) ? 0 : shape(original);
  int mode = zxv_same(flags, absent) ? known & MODE_BITS : parse_flags(to_text(flags));
  Value state = !zxv_same(original, absent) && ((known ^ mode) & RX_TEXT_FLAGS) == 0
                    ? rx_state_with(original, mode)
                    : state_for(source, mode);
  Value owner = zxv_same(target, constructor) ? intrinsic : absent;
  return regexp_instance(state, prototype, owner, intrinsic);
}

/* Annex B.2.4.1 uses the pattern's internal slots, never Symbol.match or
 * the public source and flags getters. State is shared by literals and the
 * pattern cache, so replace this receiver's state without editing it. */
static Value regexp_compile(Value realm, Value args) {
  Value owner = zx_get(realm, 0), error = zx_get(realm, 1);
  Value pattern = zx_get(args, 0), current = regexp_state(pattern);
  if (zxv_same(current, none()) || !zxv_same(zx_get(current, COMPILE_OWNER), owner)) {
    realm_error(error, "RegExp.prototype.compile requires a RegExp of this realm");
  }
  Value input = zx_get(args, 1), flags = zx_get(args, 2);
  Value state = regexp_state(input);
  if (!zxv_same(state, none())) {
    if (!zxv_same(flags, none())) {
      realm_error(error, "Cannot supply flags when compiling a RegExp");
    }
  } else {
    Value source = zxv_same(input, none()) ? zx("") : to_text(input);
    int mode = zxv_same(flags, none()) ? 0 : parse_flags(to_text(flags));
    state = state_for(source, mode);
  }
  zxv_state_set(pattern, state_key, class_name, owned_state(state, owner, owner));
  rx_put(pattern, "lastIndex", zx(0));
  return pattern;
}

/* `new RegExp(...)` where the compiler knows the constructor. */
static Value newRegExp(Value args) {
  return create(zx_get(args, 0), zx_get(args, 1), regexp_constructor, 0,
                regexp_constructor, regexp_prototype);
}

/* [record, receiver, arguments]. */
static Value regexp_call(Value realm, Value call) {
  Value args = zx_get(call, 2), constructor = zx_get(realm, 0);
  return create(zx_get(args, 0), zx_get(args, 1), constructor, 1, constructor,
                zx_get(realm, 1));
}

/* [record, arguments, new target]. */
static Value regexp_construct(Value realm, Value call) {
  Value args = zx_get(call, 1);
  return create(zx_get(args, 0), zx_get(args, 1), zx_get(call, 2), 0, zx_get(realm, 0),
                zx_get(realm, 1));
}

static Value regexp_escape(Value unused, Value args) {
  (void)unused;
  Value input = zx_get(args, 0);
  if (!zxv_is_string(input)) {
    type_error("RegExp.escape requires a string");
  }
  unsigned length = (unsigned)zx_length(input);
  uint16_t *units = malloc((7 * (size_t)length + 1) * sizeof *units);
  if (!units) {
    zxv_throw(zxv_range_error(zx("text is too large to escape")));
  }
  zxv_unit_data(input, units, length);
  size_t size = js_regexp_escape_units(units, length, units + length, 0);
  Value result = zxv_units_from(units + length, (unsigned)size);
  free(units);
  return result;
}

static Value return_receiver(Value unused, Value args) {
  (void)unused;
  return zx_get(args, 0);
}

static Value getRegExp(void) {
  return regexp_constructor;
}

static Value regexpPrototype(void) {
  return regexp_prototype;
}

/* String methods ----------------------------------------------------------*/

/* The method an operand supplies under a well-known symbol, or undefined. */
static Value operand_method(Value operand, const char *name) {
  if (!object(operand)) {
    return zx_undefined();
  }
  Value method = zxv_get(operand, WELL_KNOWN(name));
  if (nothing(method)) {
    return zx_undefined();
  }
  /* document.all is the one host value that a program can call. */
  if (!function(method) && zxv_value_type(method) != ZXV_USERDATA) {
    type_error("a pattern's symbol method is not callable");
  }
  return method;
}

static void check_receiver(Value value) {
  if (nothing(value)) {
    type_error("String method called on null or undefined");
  }
}

static void check_global(Value operand) {
  if (is_regexp(operand)) {
    Value state = reads_flags ? zx_undefined() : regexp_state(operand);
    Value given = zxv_same(state, zx_undefined()) ? rx_get(operand, "flags")
                                                  : flags_text(shape(state));
    if (nothing(given) || !rx_has_flag(to_text(given), 'g')) {
      type_error("matchAll and replaceAll need a RegExp with the g flag");
    }
  }
}

static Value search_with(Value text, Value operand, const char *name, int mode) {
  check_receiver(text);
  if (mode) {
    check_global(operand);
  }
  Value method = operand_method(operand, name);
  if (!zxv_same(method, zx_undefined())) {
    return zxv_call_this(method, operand, zx_list(text));
  }
  text = to_text(text);
  Value source = zxv_same(operand, zx_undefined()) ? zx("") : to_text(operand);
  Value pattern =
      regexp_with(zxv_call2(make_state, source, zx(mode)), regexp_prototype);
  method = zxv_get(pattern, WELL_KNOWN(name));
  return zxv_call_this(method, pattern, zx_list(text));
}

static Value matchOperand(Value text, Value args, Value method) {
  (void)method;
  return search_with(text, zx_get(args, 0), "match", 0);
}

static Value matchAllOperand(Value text, Value args, Value method) {
  (void)method;
  return search_with(text, zx_get(args, 0), "matchAll", RX_GLOBAL);
}

static Value searchOperand(Value text, Value args, Value method) {
  (void)method;
  return search_with(text, zx_get(args, 0), "search", 0);
}

/* METHOD is the engine's own operation on plain operands. */
static Value replace_with(Value text, Value args, Value method, int all) {
  Value operand = zx_get(args, 0), replacement = zx_get(args, 1);
  check_receiver(text);
  if (all) {
    check_global(operand);
  }
  Value own = operand_method(operand, "replace");
  if (!zxv_same(own, zx_undefined())) {
    return zxv_call_this(own, operand, zx_list(text, replacement));
  }
  text = to_text(text);
  operand = to_text(operand);
  if (!function(replacement)) {
    replacement = to_text(replacement);
  }
  return zxv_call_this(method, text, zx_list(operand, replacement));
}

static Value replaceOperand(Value text, Value args, Value method) {
  return replace_with(text, args, method, 0);
}

static Value replaceAllOperand(Value text, Value args, Value method) {
  return replace_with(text, args, method, 1);
}

static Value splitOperand(Value text, Value args, Value method) {
  Value operand = zx_get(args, 0), limit = zx_get(args, 1);
  check_receiver(text);
  Value own = operand_method(operand, "split");
  if (!zxv_same(own, zx_undefined())) {
    return zxv_call_this(own, operand, zx_list(text, limit));
  }
  text = to_text(text);
  if (!zxv_same(limit, zx_undefined())) {
    limit = zx(split_limit(limit));
  }
  if (!zxv_same(operand, zx_undefined())) {
    operand = to_text(operand);
  }
  return zxv_call_this(method, text, zx_list(operand, limit));
}

/* Installation ------------------------------------------------------------*/

/* Every module that starts on its own installs the parts it needs, so each part
 * counts only once. */
static int defined;

enum {
  HAS_EXEC = 1,
  HAS_TEST = 2,
  HAS_SOURCE = 4,
  HAS_FLAGS = 8,
  HAS_MATCH = 16,
  HAS_MATCH_ALL = 32,
  HAS_REPLACE = 64,
  HAS_SEARCH = 128,
  HAS_SPLIT = 256,
  HAS_CONSTRUCTOR = 512,
  HAS_TEXT = 1024,
  HAS_COMPILE = 2048
};

static int first_time(int part) {
  int before = defined & part;
  defined |= part;
  return !before;
}

static void define_value(Value key, Value value) {
  zxv_define_property(regexp_prototype, key,
                      zx_props("value", value, "writable", 1, "configurable", 1));
}

static void define_getter(Value target, Value key, Value getter) {
  zxv_define_property(target, key, zx_props("get", getter, "configurable", 1));
}

static void installRegExp(void) {
  if (installed) {
    return;
  }
  installed = 1;
  state_key = zx_object();
  class_name = zx("RegExp");
  last_index_key = zx("lastIndex");
  last_index = zx_props("value", 0, "writable", 1);
  field = zx_props("value", none(), "writable", 1, "enumerable", 1, "configurable", 1);
  /* A static value starts as a number. */
  builtin_exec = regexp_constructor = none();
  regexp_prototype = zx_object();
  match_realm = zx_list(regexp_prototype, none());
  register_parent("RegExp", regexp_prototype);
}

static void installText(void) {
  if (first_time(HAS_TEXT)) {
    define_value(zx("toString"),
                 zxv_bind_receiver(regexp_text, none(), zx("toString"), zx(0)));
  }
}

static void installExec(void) {
  if (first_time(HAS_EXEC)) {
    builtin_exec = zxv_bind_receiver(regexp_exec, match_realm, zx("exec"), zx(1));
    define_value(zx("exec"), builtin_exec);
  }
}

static void installTest(void) {
  if (first_time(HAS_TEST)) {
    define_value(zx("test"),
                 zxv_bind_receiver(regexp_test, match_realm, zx("test"), zx(1)));
  }
}

static void installSource(void) {
  if (first_time(HAS_SOURCE)) {
    define_getter(
        regexp_prototype, zx("source"),
        zxv_bind_receiver(regexp_source, getter_realm(), zx("get source"), zx(0)));
  }
}

static void installFlags(void) {
  if (first_time(HAS_FLAGS)) {
    reads_flags = 1;
    Value names = flag_names(), realm = getter_realm();
    for (int i = 0; i < 8; i++) {
      Value name = zx_get(names, i);
      define_getter(regexp_prototype, name,
                    zxv_bind_receiver(regexp_flag, zx_list(realm, 1 << i),
                                      zx_join("get ", name), zx(0)));
    }
    define_getter(regexp_prototype, zx("flags"),
                  zxv_bind_receiver(regexp_flags, none(), zx("get flags"), zx(0)));
  }
}

/* A program that names no flag still needs this one where the host's own matchAll and
 * replaceAll read it. */
static void installHostFlags(void) {
  if (!(defined & HAS_FLAGS)) {
    define_getter(regexp_prototype, zx("flags"),
                  zxv_bind_receiver(regexp_host_flags, none(), zx("get flags"), zx(0)));
  }
}

static void installMatch(void) {
  if (first_time(HAS_MATCH)) {
    define_value(WELL_KNOWN("match"),
                 zxv_bind_receiver(regexp_match, none(), zx("[Symbol.match]"), zx(1)));
  }
}

static void installMatchAll(void) {
  if (first_time(HAS_MATCH_ALL)) {
    define_value(
        WELL_KNOWN("matchAll"),
        zxv_bind_receiver(regexp_match_all, none(), zx("[Symbol.matchAll]"), zx(1)));
    iterator_key = zx_object();
    iterator_prototype = zx_object();
    zxv_call2(set_prototype, iterator_prototype, SHARED("Iterator"));
    zxv_define_property(iterator_prototype, zx("next"),
                        zx_props("value",
                                 zxv_bind_receiver(rx_next, none(), zx("next"), zx(0)),
                                 "writable", 1, "configurable", 1));
    zxv_define_property(iterator_prototype, WELL_KNOWN("toStringTag"),
                        zx_props("value", "RegExp String Iterator", "configurable", 1));
  }
}

static void installReplace(void) {
  if (first_time(HAS_REPLACE)) {
    define_value(
        WELL_KNOWN("replace"),
        zxv_bind_receiver(regexp_replace, none(), zx("[Symbol.replace]"), zx(2)));
  }
}

static void installSearch(void) {
  if (first_time(HAS_SEARCH)) {
    define_value(WELL_KNOWN("search"), zxv_bind_receiver(regexp_search, none(),
                                                         zx("[Symbol.search]"), zx(1)));
  }
}

static void installSplit(void) {
  if (first_time(HAS_SPLIT)) {
    define_value(WELL_KNOWN("split"),
                 zxv_bind_receiver(regexp_split, none(), zx("[Symbol.split]"), zx(2)));
  }
}

/* Objects without a prototype, for named groups. */
static void installGroups(void) {
  set_prototype = ENGINE_SET_PROTOTYPE;
}

static void installTranslator(void) {
  syntax_error = ENGINE_SYNTAX_ERROR;
  make_state = zxv_callback(new_state);
  if (first_time(HAS_COMPILE)) {
    define_value(zx("compile"),
                 zxv_bind_receiver(
                     regexp_compile,
                     zx_list(regexp_prototype, zx_get(ENGINE_TYPE_ERROR, "prototype")),
                     zx("compile"), zx(2)));
  }
}

/* The receiver must be the intrinsic constructor that owns this particular
 * accessor. Each realm has its own private match and TypeError prototype. */
static Value legacy_receiver(Value store, Value args) {
  if (!zxv_same(zx_get(args, 0), zx_get(store, RX_CTOR))) {
    realm_error(zx_get(store, RX_ERROR), "Invalid RegExp static property receiver");
  }
  return store;
}

static Value legacy_input(Value store, Value args) {
  legacy_receiver(store, args);
  zx_set(store, RX_INPUT, to_text(zx_get(args, 1)));
  return none();
}

enum { LEGACY_INPUT = -4, LEGACY_LEFT, LEGACY_RIGHT, LEGACY_PAREN };

static Value legacy_get(Value context, Value args) {
  Value store = legacy_receiver(zx_get(context, 0), args);
  int group = (int)zx_number(zx_get(context, 1));
  Value offsets = zx_get(store, RX_OFFSETS);
  if (group == LEGACY_INPUT && !zxv_same(zx_get(store, RX_INPUT), none())) {
    return zx_get(store, RX_INPUT);
  }
  if (zxv_same(offsets, zx_null())) {
    realm_error(zx_get(store, RX_ERROR), "Invalidated RegExp match state");
  }
  if (zxv_same(offsets, none())) {
    return zx("");
  }
  Value subject = zx_get(store, RX_SUBJECT), state = zx_get(store, RX_STATE);
  if (group == LEGACY_LEFT) {
    return zxv_units(subject, 0, zx_number(zx_get(offsets, 0)));
  }
  if (group == LEGACY_RIGHT) {
    double end = zx_number(zx_get(offsets, 1));
    return zxv_units(subject, end, zx_length(subject) - end);
  }
  int count = shape(state) / COUNT_BIT;
  if (group == LEGACY_PAREN) {
    group = count ? count : -1;
  }
  if (group < 0 || group > count) {
    return zx("");
  }
  Value text = group_text(state, offsets, 0, subject, group);
  return zxv_same(text, none()) ? zx("") : text;
}

static void legacy_property(Value record, Value name, int group) {
  Value last_match = zx_get(match_realm, 1);
  Value context = zx_list(last_match, zx(group));
  Value getter = zxv_bind_receiver(legacy_get, context, zx_join("get ", name), zx(0));
  if (group == LEGACY_INPUT) {
    Value setter =
        zxv_bind_receiver(legacy_input, last_match, zx_join("set ", name), zx(1));
    zxv_define_property(record, name,
                        zx_props("get", getter, "set", setter, "configurable", 1));
  } else {
    define_getter(record, name, getter);
  }
}

static void installConstructor(void) {
  if (!first_time(HAS_CONSTRUCTOR)) {
    return;
  }
  engine_install();
  Value record = constructor_record(), escape = zxv_bind_method(regexp_escape, none());
  zxv_call2(engine_set_prototype, record, zxv_call1(engine_prototype, escape));
  zxv_define_property(record, zx("length"), zx_props("value", 2, "configurable", 1));
  zxv_define_property(record, zx("name"),
                      zx_props("value", class_name, "configurable", 1));
  zxv_define_property(record, zx("prototype"),
                      zx_props("value", regexp_prototype, "writable", 0));
  define_method(record, "escape", 1, escape);
  species_key = WELL_KNOWN("species");
  define_getter(
      record, species_key,
      zxv_bind_receiver(return_receiver, none(), zx("get [Symbol.species]"), zx(0)));
  Value realm = zx_list(none(), regexp_prototype);
  regexp_constructor = constructor_new(record, realm, regexp_call, regexp_construct);
  zx_set(realm, 0, regexp_constructor);
  Value last_match = zx_list(regexp_constructor, zx_get(ENGINE_TYPE_ERROR, "prototype"),
                             zx(""), none(), none(), none());
  zx_set(match_realm, 1, last_match);
  track_matches = 1;
  legacy_property(record, zx("input"), LEGACY_INPUT);
  legacy_property(record, zx("$_"), LEGACY_INPUT);
  legacy_property(record, zx("lastMatch"), 0);
  legacy_property(record, zx("$&"), 0);
  legacy_property(record, zx("lastParen"), LEGACY_PAREN);
  legacy_property(record, zx("$+"), LEGACY_PAREN);
  legacy_property(record, zx("leftContext"), LEGACY_LEFT);
  legacy_property(record, zx("$`"), LEGACY_LEFT);
  legacy_property(record, zx("rightContext"), LEGACY_RIGHT);
  legacy_property(record, zx("$'"), LEGACY_RIGHT);
  for (int i = 1; i <= 9; i++) {
    legacy_property(record, zx_join("$", zxv_char('0' + i)), i);
  }
  define_value(zx("constructor"), regexp_constructor);
}

static void zx_module_init(void) {
  zxv_export("installRegExp", zxv_callback(installRegExp));
  zxv_export("installText", zxv_callback(installText));
  zxv_export("installExec", zxv_callback(installExec));
  zxv_export("installTest", zxv_callback(installTest));
  zxv_export("installSource", zxv_callback(installSource));
  zxv_export("installFlags", zxv_callback(installFlags));
  zxv_export("installHostFlags", zxv_callback(installHostFlags));
  zxv_export("installMatch", zxv_callback(installMatch));
  zxv_export("installMatchAll", zxv_callback(installMatchAll));
  zxv_export("installReplace", zxv_callback(installReplace));
  zxv_export("installSearch", zxv_callback(installSearch));
  zxv_export("installSplit", zxv_callback(installSplit));
  zxv_export("installGroups", zxv_callback(installGroups));
  zxv_export("installTranslator", zxv_callback(installTranslator));
  zxv_export("installConstructor", zxv_callback(installConstructor));
  zxv_export("getRegExp", zxv_callback(getRegExp));
  zxv_export("regexpPrototype", zxv_callback(regexpPrototype));
  zxv_export("newRegExp", zxv_callback(newRegExp));
  zxv_export("copyRegExp", zxv_callback(copyRegExp));
  zxv_export("literalRegExp", zxv_callback(literalRegExp));
  zxv_export("matchOperand", zxv_callback(matchOperand));
  zxv_export("matchAllOperand", zxv_callback(matchAllOperand));
  zxv_export("searchOperand", zxv_callback(searchOperand));
  zxv_export("replaceOperand", zxv_callback(replaceOperand));
  zxv_export("replaceAllOperand", zxv_callback(replaceAllOperand));
  zxv_export("splitOperand", zxv_callback(splitOperand));
}
