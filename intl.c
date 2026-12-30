/* ECMA-402: the Intl object, its classes and their messages. The engine
 * supplies locale data only; a host with an Intl object of its own keeps it. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zx.h>
#include "common.h"
#include "number.h"
#include "engine.h"
#include "constructor.h"
#include "locale_options.h"
#include "locale_number.h"
#include "locale_text.h"
#include "locale_date.h"
#include "temporal_span.h"
#include "temporal_state.h"
#include "locale_temporal.h"
#include "../time/gregorian.h"

enum {
  I_COLLATOR,
  I_DATE,
  I_NAMES,
  I_DURATION,
  I_LIST,
  I_LOCALE,
  I_NUMBER,
  I_PLURAL,
  I_RELATIVE,
  I_SEGMENTER,
  I_CLASSES,
  I_SEGMENTS = I_CLASSES,
  I_SEGMENT_ITERATOR,
  I_KINDS
};

static const char *const class_names[] = {
    "Intl.Collator",       "Intl.DateTimeFormat", "Intl.DisplayNames",
    "Intl.DurationFormat", "Intl.ListFormat",     "Intl.Locale",
    "Intl.NumberFormat",   "Intl.PluralRules",    "Intl.RelativeTimeFormat",
    "Intl.Segmenter",      "Intl.Segments",       "Segmenter String Iterator"};

/* The key only this module holds, and the engine's operations. */
static Value state_key, state_set, state_get, intl_object, prototypes, iterator_key;
static Value temporal_key, locale_key;

static Value argument(Value call, int i) {
  return i < zx_length(call) ? zx_get(call, i) : zx_undefined();
}

/* An instance's state is [kind, formatter, ...]. */
static Value instance(int kind, Value format) {
  Value key = kind == I_LOCALE ? locale_key : state_key;
  return zxv_invoke(state_set, zx_undefined(), key, zx("Object"),
                    zx_list(kind, format, zx_undefined()), zx_get(prototypes, kind));
}

static Value state_of(Value self, int kind, const char *method) {
  Value key = kind == I_LOCALE ? locale_key : state_key;
  Value state = object(self) ? zxv_call2(state_get, self, key) : zx_undefined();
  if (absent(state) || (int)zx_number(zx_get(state, 0)) != kind) {
    Value name = zxv_concat(zxv_concat(zx("Method "), zx(class_names[kind])),
                            zxv_concat(zx(".prototype."), zx(method)));
    zxv_throw(zxv_type_error(zxv_concat(name, zx(" called on incompatible receiver"))));
  }
  return state;
}

/* Formatted text as parts. */

static const char *const field_names[] = {"literal",
                                          "integer",
                                          "fraction",
                                          "decimal",
                                          "exponentSeparator",
                                          "exponentMinusSign",
                                          "exponentInteger",
                                          "group",
                                          "currency",
                                          "percentSign",
                                          "perMilleSign",
                                          "minusSign",
                                          "unit",
                                          "compact",
                                          "approximatelySign",
                                          "plusSign",
                                          "infinity",
                                          "nan",
                                          "element",
                                          "era",
                                          "year",
                                          "month",
                                          "day",
                                          "weekday",
                                          "hour",
                                          "minute",
                                          "second",
                                          "fractionalSecond",
                                          "dayPeriod",
                                          "timeZoneName",
                                          "relatedYear",
                                          "yearName"};

enum { FIELD_INTEGER = 1, FIELD_PERCENT = 9, FIELD_NAN = 17 };

static Value text_parts(Value formatted, int measured, int range, const char *unit) {
  static const char *const sides[] = {"shared", "startRange", "endRange"};
  Value text = plain_text(formatted), runs = zx_get(formatted, 1), parts = zx_array();
  int count = zx_length(runs), start = 0;
  for (int i = 0; i < count; i += 3) {
    int end = (int)zx_number(zx_get(runs, i));
    int field = (int)zx_number(zx_get(runs, i + 1));
    int side = (int)zx_number(zx_get(runs, i + 2));
    Value part = zx_object();
    put(part, "type",
        zx(measured && field == FIELD_PERCENT ? "unit" : field_names[field]));
    put(part, "value", zxv_units(text, start, end - start));
    if (range) {
      put(part, "source", zx(sides[side]));
    }
    if (unit && field) {
      put(part, "unit", zx(unit));
    }
    zxv_append(parts, part);
    start = end;
  }
  return parts;
}

static Value copied(Value record) {
  Value names = zxv_own_keys(record), out = zx_object();
  int count = zx_length(names);
  for (int i = 0; i < count; i++) {
    Value name = zx_get(names, i);
    define_builtin_property(out, name,
                            zx_props("value", zxv_get(record, name), "writable", 1,
                                     "enumerable", 1, "configurable", 1));
  }
  return out;
}

/* Constructors. */

static Value required_type(Value options, int kind, const char *words) {
  if (absent(options)) {
    type_error("Cannot convert undefined or null to object");
  }
  Value type =
      choice_option(object_options(options), class_names[kind], "type", words, NULL);
  if (absent(type)) {
    type_error("Required option \"type\" must not be undefined");
  }
  return type;
}

/* A formatter with only options: [tag, resolved options, numbers...]. */
static Value names_format(Value locales, Value options) {
  static const char *const owner = "Intl.DisplayNames";
  static const char *const types =
      "region script language calendar currency dateTimeField";
  Value requested = canonical_locales(locales);
  if (!object(options)) {
    type_error("Incorrect options information provided");
  }
  matcher_option(options, owner, "localeMatcher", "lookup");
  Value style = choice_option(options, owner, "style", "long short narrow", "long");
  Value type = required_type(options, I_NAMES, types);
  Value fallback = choice_option(options, owner, "fallback", "code none", "code");
  Resolved locale = resolve_locale(requested);
  Value record = zx_object();
  put(record, "locale", locale.report);
  put(record, "style", style);
  put(record, "type", type);
  put(record, "fallback", fallback);
  Value dialect =
      choice_option(options, owner, "languageDisplay", "dialect standard", "dialect");
  if (named(type, "language")) {
    put(record, "languageDisplay", dialect);
  }
  return zx_list(data_tag(&locale), record, word_index(type, types),
                 word_index(style, "long short narrow"), named(dialect, "standard"),
                 named(fallback, "code"));
}

static Value list_format(Value locales, Value options) {
  static const char *const owner = "Intl.ListFormat";
  static const char *const types = "conjunction disjunction unit";
  Value requested = canonical_locales(locales);
  object_options(options);
  matcher_option(options, owner, "localeMatcher", "lookup");
  Value type = choice_option(options, owner, "type", types, "conjunction");
  Value style = choice_option(options, owner, "style", "long short narrow", "long");
  Resolved locale = resolve_locale(requested);
  return zx_list(data_tag(&locale),
                 zx_props("locale", locale.report, "type", type, "style", style),
                 word_index(type, types), word_index(style, "long short narrow"));
}

static Value relative_format(Value locales, Value options) {
  static const char *const owner = "Intl.RelativeTimeFormat";
  Value requested = canonical_locales(locales);
  options = coerced_options(options);
  matcher_option(options, owner, "localeMatcher", "lookup");
  Resolved locale = resolve_locale(requested);
  Value digits = resolve_key(&locale, "nu", digits_option(options), NULL);
  Value style = choice_option(options, owner, "style", "long short narrow", "long");
  Value numeric = choice_option(options, owner, "numeric", "always auto", "always");
  Value tag = data_tag(&locale);
  if (absent(digits)) {
    digits = zx_get(zxv_locale(DATA_DEFAULTS, zx_list(tag)), 1);
  }
  return zx_list(tag,
                 zx_props("locale", locale.report, "style", style, "numeric", numeric,
                          "numberingSystem", digits),
                 word_index(style, "long short narrow"), named(numeric, "auto"));
}

/* DurationFormat keeps the calendar units separate and groups the adjacent
 * numeric time fields into one element of the locale's unit list. */
static const char *const duration_unit[] = {
    "year",   "month",  "week",        "day",         "hour",
    "minute", "second", "millisecond", "microsecond", "nanosecond"};

static int duration_numeric(Value style) {
  return named(style, "numeric") || named(style, "2-digit");
}

static Value duration_format(Value locales, Value options) {
  const char *owner = class_names[I_DURATION];
  Value requested = canonical_locales(locales);
  object_options(options);
  matcher_option(options, owner, "localeMatcher", "lookup");
  Resolved locale = resolve_locale(requested);
  Value digits = resolve_key(&locale, "nu", digits_option(options), NULL);
  Value tag = data_tag(&locale);
  if (absent(digits)) {
    digits = zx_get(zxv_locale(DATA_DEFAULTS, zx_list(tag)), 1);
  }
  Value style =
      choice_option(options, owner, "style", "long short narrow digital", "short");
  int digital = named(style, "digital"), numeric = 0;
  Value record =
      zx_props("locale", locale.report, "numberingSystem", digits, "style", style);
  for (int i = 0; i < 10; i++) {
    const char *unit = duration_fields[i];
    const char *allowed = i < 4   ? "long short narrow"
                          : i < 7 ? "long short narrow numeric 2-digit"
                                  : "long short narrow numeric";
    Value width = choice_option(options, owner, unit, allowed, NULL);
    int always = 1;
    if (absent(width)) {
      width = digital   ? zx(i < 4 ? "short" : "numeric")
              : numeric ? zx("numeric")
                        : style;
      always = (digital || numeric) && i >= 4 && i <= 6;
    }
    int fractional = i > 6 && duration_numeric(width);
    char key[32];
    snprintf(key, sizeof key, "%sDisplay", unit);
    Value display = choice_option(options, owner, key, "auto always",
                                  always && !fractional ? "always" : "auto");
    if ((fractional && named(display, "always")) ||
        (numeric && !duration_numeric(width))) {
      range_error(zx("inconsistent duration unit options"));
    }
    if (numeric && (i == 5 || i == 6)) {
      width = zx("2-digit");
    }
    put(record, unit, width);
    put(record, key, display);
    numeric = duration_numeric(width);
  }
  Value precision = option_of(options, "fractionalDigits");
  if (!absent(precision)) {
    put(record, "fractionalDigits",
        zx(number_in(precision, "fractionalDigits", 0, 9, 0)));
  }
  return zx_list(tag, record, digital ? 1 : word_index(style, "long short narrow"));
}

/* Get the locale's clock delimiters from its hour-minute-second pattern. */
static Value clock_separator(Value tag, int minutes) {
  Value pattern = zxv_locale(DATA_PATTERN, zx_list(tag, "Hms"));
  int start = -1, quoted = 0;
  Value separator = zx("");
  for (int i = 0; i < zx_length(pattern); i++) {
    int c = (int)zx_char_code(pattern, i);
    if (c == '\'') {
      quoted = !quoted;
    } else if (!quoted && (minutes ? c == 'H' || c == 'k' : c == 'm')) {
      start = i;
    } else if (start >= 0) {
      if (!quoted && c == (minutes ? 'm' : 's')) {
        return separator;
      }
      separator = zxv_concat(separator, zxv_units(pattern, i, 1));
    }
  }
  range_error(zx("missing duration clock separator"));
  return zx_undefined();
}

/* Insert the decimal point in the exact nanosecond count. No binary
 * fraction or unsafe integer is rounded before locale formatting. */
static Value duration_decimal(Span span, int unit, int negative) {
  char text[48];
  span_text(span_magnitude(span), text);
  int digits = (9 - unit) * 3, point = (int)strlen(text) - digits;
  Value whole = zxv_string_from_utf8(text, point);
  Value decimal = zxv_concat(zxv_concat(whole, zx(".")), zx(text + point));
  return negative ? zxv_concat(zx("-"), decimal) : decimal;
}

static Value duration_number(Value tag, Value style, int unit, Value amount,
                             int fractional, Value precision) {
  char skeleton[SKELETON] = "";
  if (!duration_numeric(style)) {
    snprintf(skeleton, sizeof skeleton, "unit/%s unit-width-%s", duration_unit[unit],
             named(style, "long")     ? "full-name"
             : named(style, "narrow") ? "narrow"
                                      : "short");
  } else {
    strcat(skeleton, "group-off");
    strcat(skeleton, named(style, "2-digit") ? " integer-width/*00" : "");
  }
  if (fractional) {
    int digits = absent(precision) ? 9 : (int)zx_number(precision);
    strcat(skeleton, " rounding-mode-down ");
    if (digits) {
      strcat(skeleton, ".");
      repeat(skeleton, absent(precision) ? '#' : '0', digits);
    } else {
      strcat(skeleton, "precision-integer");
    }
  }
  return zxv_locale(DATA_NUMBER, zx_list(tag, skeleton, amount));
}

static Value duration_text(Value context, Value call) {
  int parts = (int)zx_number(context);
  Value format = zx_get(
      state_of(argument(call, 0), I_DURATION, parts ? "formatToParts" : "format"), 1);
  Value input = argument(call, 1), record = zx_get(format, 1), tag = zx_get(format, 0);
  char iso[TEXT_LIMIT];
  TemporalDuration d = {0};
  Value state =
      object(input) ? zxv_call2(state_get, input, temporal_key) : zx_undefined();
  if (!absent(state) && zx_number(zx_get(state, 0)) == T_DURATION) {
    for (int i = 0; i < 10; i++) {
      d.fields[i] = zx_number(zx_get(state, i + 1));
    }
  } else {
    d = zxv_is_string(input) ? duration_parse(temporal_ascii(input, iso, sizeof iso))
                             : duration_fields_from(input, d);
  }
  int negative = duration_sign(&d) < 0;
  Value styles[10];
  int show[10], last = 9;
  for (int i = 0; i < 10; i++) {
    char key[32];
    snprintf(key, sizeof key, "%sDisplay", duration_fields[i]);
    styles[i] = zx_get(record, duration_fields[i]);
    show[i] = d.fields[i] != 0 || named(zx_get(record, key), "always");
    if (i > 6 && duration_numeric(styles[i]) && i <= last) {
      last = i - 1;
    }
  }
  Span fraction = {0, 0};
  if (last < 9) {
    fraction = duration_ns(&d, last);
    show[last] |= span_sign(fraction) != 0;
  }
  if (duration_numeric(styles[4]) && show[4] && show[6]) {
    show[5] = 1;
  }
  Value items = zx_array(), groups = zx_array(), group = zx_undefined();
  Value text = zx(""), precision = zx_get(record, "fractionalDigits");
  int clock = 0;
  for (int i = 0; i <= last; i++) {
    if (!show[i]) {
      continue;
    }
    int numeric = duration_numeric(styles[i]);
    if (!clock) {
      group = zx_array();
      zxv_append(groups, group);
      text = zx("");
    } else {
      Value separator = clock_separator(tag, i == 5);
      text = zxv_concat(text, separator);
      zxv_append(group, zx_props("type", "literal", "value", separator));
    }
    int combined = i == last && last < 9;
    double magnitude = fabs(d.fields[i]);
    Value amount = combined ? duration_decimal(fraction, i, negative)
                            : zx(negative ? -magnitude : magnitude);
    negative = 0;
    Value result = duration_number(tag, styles[i], i, amount, combined, precision);
    text = zxv_concat(text, plain_text(result));
    if (parts) {
      Value unit_parts = text_parts(result, 0, 0, NULL);
      for (int j = 0; j < zx_length(unit_parts); j++) {
        Value part = zx_get(unit_parts, j);
        put(part, "unit", zx(duration_unit[i]));
        zxv_append(group, part);
      }
    }
    clock = numeric;
    if (!clock) {
      zxv_append(items, text);
    }
  }
  if (clock) {
    zxv_append(items, text);
  }
  Value result = zxv_locale(DATA_LIST, zx_list(tag, 2, zx_get(format, 2), items));
  if (!parts) {
    return plain_text(result);
  }
  Value list = text_parts(result, 0, 0, NULL), out = zx_array();
  int index = 0;
  for (int i = 0; i < zx_length(list); i++) {
    Value part = zx_get(list, i);
    if (named(zx_get(part, "type"), "element")) {
      group = zx_get(groups, index++);
      for (int j = 0; j < zx_length(group); j++) {
        zxv_append(out, zx_get(group, j));
      }
    } else {
      zxv_append(out, part);
    }
  }
  return out;
}

static Value plural_format(Value locales, Value options) {
  static const char *const owner = "Intl.PluralRules";
  char skeleton[SKELETON] = "";
  Value requested = canonical_locales(locales);
  options = coerced_options(options);
  matcher_option(options, owner, "localeMatcher", "lookup");
  Value type = choice_option(options, owner, "type", "cardinal ordinal", "cardinal");
  Value notation = choice_option(options, owner, "notation",
                                 "standard scientific engineering compact", "standard");
  Value length = choice_option(options, owner, "compactDisplay", "short long", "short");
  int compact = named(notation, "compact");
  Digits d = digit_options(options, owner, 0, compact ? 0 : 3, compact);
  Resolved locale = resolve_service_locale(requested, PLURAL_LOCALES);
  Value tag = data_tag(&locale), record = zx_object();
  int ordinal = named(type, "ordinal");
  digit_skeleton(&d, skeleton);
  if (compact) {
    strcat(skeleton, named(length, "long") ? " compact-long" : " compact-short");
  } else if (!named(notation, "standard")) {
    strcat(skeleton, named(notation, "scientific") ? " scientific" : " engineering");
  }
  put(record, "locale", locale.report);
  put(record, "type", type);
  put(record, "notation", notation);
  put(record, "compactDisplay", compact ? length : zx_undefined());
  put_digit_limits(record, &d);
  /* In the order the forms are listed by the standard. */
  Value forms = zxv_locale(DATA_PLURAL_FORMS, zx_list(tag, ordinal)),
        sorted = zx_array();
  static const char *const order[] = {"zero", "one", "two", "few", "many", "other"};
  for (int i = 0; i < 6; i++) {
    if (zxv_index(forms, zx(order[i]), 0) >= 0) {
      zxv_append(sorted, zx(order[i]));
    }
  }
  put(record, "pluralCategories", sorted);
  put_rounding(record, &d);
  return zx_list(tag, record, ordinal, skeleton);
}

static Value segment_format(Value locales, Value options) {
  static const char *const kinds = "grapheme word sentence";
  Value requested = canonical_locales(locales);
  object_options(options);
  matcher_option(options, "Intl.Segmenter", "localeMatcher", "lookup");
  Resolved locale = resolve_locale(requested);
  Value kind =
      choice_option(options, "Intl.Segmenter", "granularity", kinds, "grapheme");
  return zx_list(data_tag(&locale),
                 zx_props("locale", locale.report, "granularity", kind),
                 word_index(kind, kinds));
}

/* The variants of a tag, or undefined. */
static Value tag_variants(Value tag) {
  char id[ID_LIMIT];
  const char *variants, *rest;
  if (!locale_id(id_text(tag, id), 0, &variants, &rest) || variants == rest) {
    return zx_undefined();
  }
  int length = (int)(rest - variants) - (*rest != 0);
  return zxv_string_from_utf8(variants, length);
}

static Value with_variants(Value tag, Value given) {
  char id[ID_LIMIT];
  const char *variants, *rest;
  if (!locale_id(id_text(tag, id), 0, &variants, &rest)) {
    return tag;
  }
  int before = (int)(variants - id) - (*variants != 0);
  Value result = zx_join(zxv_units(tag, 0, before), "-", given);
  return *rest ? zx_join(result, "-", zx(rest)) : result;
}

/* Intl.Locale keeps its tag. */
static Value locale_format(Value tag, Value options) {
  static const char *const owner = "Intl.Locale";
  if (!zxv_is_string(tag) && !object(tag)) {
    type_error("First argument to Intl.Locale constructor can't be empty or missing");
  }
  tag = canonical_tag(tag);
  options = coerced_options(options);
  if (absent(options)) {
    return tag;
  }
  static const char *const parts[] = {"language", "script", "region", "variants"};
  static const char *const before[] = {"", "und-", "und-", "und-"};
  Value given[4], keys = zx_array(), type;
  for (int i = 0; i < 4; i++) {
    given[i] = option_of(options, parts[i]);
    if (absent(given[i])) {
      continue;
    }
    /* The option holds its own part and no other: as an identifier it has variants
     * or not, and "root" is no language. */
    char id[ID_LIMIT];
    const char *variants, *rest;
    given[i] = string_of(given[i]);
    int dash = zxv_find(given[i], zx("-"), 0) >= 0;
    Value text = zxv_concat(zx(before[i]), given[i]);
    int valid =
        zx_length(given[i]) && locale_id(id_text(text, id), 1, &variants, &rest);
    int size = zx_length(given[i]);
    if (!valid || (i < 3 ? dash || *variants : variants != id + 4) ||
        (i == 1 && size != 4) || (i == 2 && size == 4)) {
      locale_error();
    }
  }
  tag = absent(given[3]) ? tag : with_variants(tag, given[3]);
#define KEY(key, value)                                                                \
  type = (value);                                                                      \
  if (!absent(type)) {                                                                 \
    zxv_append(keys, zx(key));                                                         \
    zxv_append(keys, type);                                                            \
  }
  KEY("ca", type_option(options, "calendar"))
  KEY("co", type_option(options, "collation"))
  KEY("fw", type_option(options, "firstDayOfWeek"))
  KEY("hc", choice_option(options, owner, "hourCycle", cycle_words, NULL))
  KEY("kf", choice_option(options, owner, "caseFirst", "upper lower false", NULL))
  Value numeric = option_of(options, "numeric");
  KEY("kn", absent(numeric) ? numeric : zx(zx_truth(numeric) ? "true" : "false"))
  KEY("nu", type_option(options, "numberingSystem"))
#undef KEY
  Value original = tag;
  tag = zxv_locale(DATA_TAG, zx_list(tag, given[0], given[1], given[2], keys));
  if (absent(tag)) {
    locale_error();
  }
  return preserve_keyword_types(tag, original, keys);
}

static Value new_format(int kind, Value locales, Value options) {
  switch (kind) {
  case I_COLLATOR:
    return collator(locales, options);
  case I_DATE:
    return date_format(locales, options, NEEDS_DATE | NEEDS_TIME, NEEDS_DATE);
  case I_NAMES:
    return names_format(locales, options);
  case I_DURATION:
    return duration_format(locales, options);
  case I_LIST:
    return list_format(locales, options);
  case I_LOCALE:
    return locale_format(locales, options);
  case I_NUMBER:
    return number_format(locales, options);
  case I_PLURAL:
    return plural_format(locales, options);
  case I_RELATIVE:
    return relative_format(locales, options);
  default:
    return segment_format(locales, options);
  }
}

/* CONTEXT is the kind; CALL is [record, arguments, new target]. */
static Value class_construct(Value context, Value call) {
  int kind = (int)zx_number(context);
  Value args = zx_get(call, 1), target = zx_get(call, 2);
  Value prototype = zxv_call3(engine_get, target, zx("prototype"), target);
  Value made = instance(kind, new_format(kind, argument(args, 0), argument(args, 1)));
  Value local = zx_get(prototypes, kind);
  prototype = target_parent(target, prototype, class_names[kind], local);
  if (!zxv_same(prototype, local)) {
    zxv_call2(engine_set_prototype, made, prototype);
  }
  return made;
}

/* The three oldest classes also work without `new`. */
static Value class_call(Value context, Value call) {
  int kind = (int)zx_number(context);
  Value args = zx_get(call, 2); /* CALL is [record, receiver, arguments]. */
  if (kind != I_COLLATOR && kind != I_DATE && kind != I_NUMBER) {
    zxv_throw(zxv_type_error(
        join3("Constructor ", zx(class_names[kind]), " requires 'new'")));
  }
  return instance(kind, new_format(kind, argument(args, 0), argument(args, 1)));
}

/* Methods. Each receives [receiver, ...arguments]. */

static Value resolved_options(Value context, Value call) {
  int kind = (int)zx_number(context);
  Value format = zx_get(state_of(argument(call, 0), kind, "resolvedOptions"), 1);
  Value record = copied(zx_get(format, 1));
  if (kind == I_PLURAL) {
    Value forms = zx_get(record, "pluralCategories");
    put(record, "pluralCategories", zxv_range(forms, 0, zx_length(forms)));
  }
  return record;
}

static Value supported_locales(Value service, Value call) {
  Value list = canonical_locales(argument(call, 1)), out = zx_array();
  matcher_option(coerced_options(argument(call, 2)), "Intl", "localeMatcher", "lookup");
  int count = zx_length(list);
  for (int i = 0; i < count; i++) {
    if (!absent(zxv_locale(DATA_AVAILABLE, zx_list(zx_get(list, i), service)))) {
      zxv_append(out, zx_get(list, i));
    }
  }
  return out;
}

static Value number_formatted(Value format, Value value) {
  return format_number(format, mathematical_value(value), zx_undefined());
}

/* The functions that `format` and `compare` give; they need no receiver. */
static Value bound_number(Value format, Value args) {
  return plain_text(number_formatted(format, argument(args, 0)));
}

/* The kind of a Temporal value that a date format accepts, or -1. */
static int formatted_kind(Value value) {
  Value state =
      object(value) ? zxv_call2(state_get, value, temporal_key) : zx_undefined();
  int kind = absent(state) ? -1 : (int)zx_number(zx_get(state, 0));
  return kind == T_DURATION ? -1 : kind;
}

/* The milliseconds of a date or Temporal value. Plain values use UTC. */
static double formatted_time(Value format, Value value, int kind) {
  if (kind < 0) {
    return date_time_of(value);
  }
  if (kind == T_ZONED) {
    type_error("a date format takes no Temporal.ZonedDateTime, use toLocaleString");
  }
  Value state = zxv_call2(state_get, value, temporal_key);
  int fields[3];
  for (int i = 0; i < 3; i++) {
    fields[i] = (int)zx_number(zx_get(state, i + 1));
  }
  temporal_same_calendar(format, kind, (int)zx_number(zx_get(state, 7)));
  return ziran_days_from_civil(fields[0], fields[1], fields[2]) * 86400000.0 +
         floor(zx_number(zx_get(state, 4)) / 1000000);
}

static Value bound_date(Value format, Value args) {
  Value value = argument(args, 0);
  int kind = formatted_kind(value);
  double time = formatted_time(format, value, kind);
  return date_text(kind < 0 ? format : temporal_format(format, kind), time);
}

static Value bound_compare(Value format, Value args) {
  return compare_text(format, string_of(argument(args, 0)),
                      string_of(argument(args, 1)));
}

static Value bound_getter(Value context, Value call) {
  int kind = (int)zx_number(context);
  Value state =
      state_of(argument(call, 0), kind, kind == I_COLLATOR ? "compare" : "format");
  Value bound = zx_get(state, 2);
  if (absent(bound)) {
    Value format = zx_get(state, 1);
    bound = kind == I_NUMBER ? zxv_bind_method(bound_number, format)
            : kind == I_DATE ? zxv_bind_method(bound_date, format)
                             : zxv_bind_method(bound_compare, format);
    zxv_define_property(bound, zx("name"), zx_props("value", "", "configurable", 1));
    zxv_define_property(
        bound, zx("length"),
        zx_props("value", kind == I_COLLATOR ? 2 : 1, "configurable", 1));
    zx_set(state, 2, bound);
  }
  return bound;
}

static int not_a_number(Value value) {
  return zxv_is_number(value) && isnan(zx_number(value));
}

static Value format_to_parts(Value context, Value call) {
  int kind = (int)zx_number(context);
  Value format = zx_get(state_of(argument(call, 0), kind, "formatToParts"), 1);
  Value value = argument(call, 1);
  if (kind == I_DATE) {
    int plain = formatted_kind(value);
    double time = formatted_time(format, value, plain);
    format = plain < 0 ? format : temporal_format(format, plain);
    return text_parts(format_date(format, time), 0, 0, NULL);
  }
  value = mathematical_value(value);
  Value formatted = format_number(format, value, zx_undefined());
  if (not_a_number(value) && !absent(formatted)) {
    /* The words of some locales look like any other digits. */
    Value runs = zx_get(formatted, 1);
    for (int i = 1; i < zx_length(runs); i += 3) {
      if (zx_number(zx_get(runs, i)) == FIELD_INTEGER) {
        zx_set(runs, i, FIELD_NAN);
      }
    }
  }
  return text_parts(formatted, (int)zx_number(zx_get(format, 3)), 0, NULL);
}

/* CONTEXT is [kind, 1 for parts]. */
static Value format_range(Value context, Value call) {
  int kind = (int)zx_number(zx_get(context, 0));
  int parts = (int)zx_number(zx_get(context, 1)), measured = 0;
  Value format = zx_get(
      state_of(argument(call, 0), kind, parts ? "formatRangeToParts" : "formatRange"),
      1);
  Value start = argument(call, 1), end = argument(call, 2), result;
  if (absent(start) || absent(end)) {
    type_error(kind == I_DATE ? "startDate or endDate cannot be undefined"
                              : "start or end cannot be undefined");
  }
  if (kind == I_DATE) {
    int from_kind = formatted_kind(start), to_kind = formatted_kind(end);
    if (from_kind != to_kind) {
      if (from_kind < 0) {
        to_number(start, primitive_key);
      }
      if (to_kind < 0) {
        to_number(end, primitive_key);
      }
      type_error("a date range takes two values of one kind");
    }
    if (from_kind >= 0) {
      Value one = zxv_call2(state_get, start, temporal_key);
      Value other = zxv_call2(state_get, end, temporal_key);
      if (!zx_equal(zx_get(one, 7), zx_get(other, 7))) {
        range_error(zx("mismatched calendars"));
      }
    }
    double from = formatted_time(format, start, from_kind);
    double to = formatted_time(format, end, to_kind);
    if (from_kind >= 0) {
      format = temporal_format(format, from_kind);
    }
    result = format_dates(format, from, to);
    if (!two_dates(result)) {
      if (!parts) {
        return date_text(format, from);
      }
      result = format_date(format, from);
    }
  } else {
    start = mathematical_value(start);
    end = mathematical_value(end);
    if (not_a_number(start) || not_a_number(end)) {
      range_error(zx("start or end cannot be NaN"));
    }
    result = format_number(format, start, end);
    measured = (int)zx_number(zx_get(format, 3));
  }
  return parts ? text_parts(result, measured, 1, NULL) : plain_text(result);
}

static const char *const time_units = "year quarter month week day hour minute second";

static Value relative_text(Value context, Value call) {
  static const char *const plurals =
      "years quarters months weeks days hours minutes seconds";
  static const char *const names[] = {"year", "quarter", "month",  "week",
                                      "day",  "hour",    "minute", "second"};
  int parts = (int)zx_number(context);
  const char *method = parts ? "formatToParts" : "format";
  Value format = zx_get(state_of(argument(call, 0), I_RELATIVE, method), 1);
  double amount = to_number(argument(call, 1), primitive_key);
  Value unit = string_of(argument(call, 2));
  int index = word_index(unit, time_units);
  index = index < 0 ? word_index(unit, plurals) : index;
  if (!isfinite(amount)) {
    range_error(join3("Value need to be finite number for Intl.RelativeTimeFormat"
                      ".prototype.",
                      zx(method), "()"));
  }
  if (index < 0) {
    range_error(zxv_concat(join3("Invalid unit argument for ", zx(method), "() '"),
                           zxv_concat(unit, zx("'"))));
  }
  Value result = zxv_locale(DATA_RELATIVE, zx_list(zx_get(format, 0), zx_get(format, 2),
                                                   index, amount, zx_get(format, 3)));
  return parts ? text_parts(result, 0, 0, names[index]) : plain_text(result);
}

static Value list_text(Value context, Value call) {
  int parts = (int)zx_number(context);
  Value format = zx_get(
      state_of(argument(call, 0), I_LIST, parts ? "formatToParts" : "format"), 1);
  Value input = argument(call, 1), items = zx_array();
  if (!absent(input)) {
    Value open = object(input) || zxv_is_string(input) ? zxv_get(input, iterator_key)
                                                       : zx_undefined();
    if (!callable(open)) {
      type_error("Iterable expected");
    }
    Value iterator = zxv_call_this(open, input, zx_array());
    Value next = zx_get(iterator, "next");
    for (;;) {
      Value step = zxv_call_this(next, iterator, zx_array());
      if (!object(step)) {
        type_error("iterator next must return an object");
      }
      if (zx_truth(zx_get(step, "done"))) {
        break;
      }
      Value item = zx_get(step, "value");
      if (!zxv_is_string(item)) {
        close_and_throw(iterator, zxv_type_error(zx("Iterable yielded a value which is "
                                                    "not a string")));
      }
      zxv_append(items, item);
    }
  }
  Value result = zxv_locale(DATA_LIST, zx_list(zx_get(format, 0), zx_get(format, 2),
                                               zx_get(format, 3), items));
  return parts ? text_parts(result, 0, 0, NULL) : plain_text(result);
}

static Value plural_select(Value context, Value call) {
  int range = (int)zx_number(context);
  Value format = zx_get(
      state_of(argument(call, 0), I_PLURAL, range ? "selectRange" : "select"), 1);
  Value operands = zx_list(zx_get(format, 0), zx_get(format, 2), zx_get(format, 3));
  for (int i = 1; i <= 1 + range; i++) {
    Value value = argument(call, i);
    if (range && absent(value)) {
      type_error("start or end cannot be undefined");
    }
    double number = to_number(value, primitive_key);
    if (range && isnan(number)) {
      range_error(zx("start or end cannot be NaN"));
    }
    zxv_append(operands, zx(number));
  }
  return zxv_locale(DATA_PLURAL, operands);
}

static int letters(Value text, int digits, int low, int high) {
  int length = zx_length(text), valid = length >= low && length <= high;
  for (int i = 0; valid && i < length; i++) {
    int c = (int)zx_char_code(text, i);
    valid = digits ? c >= '0' && c <= '9' : (c | 32) >= 'a' && (c | 32) <= 'z';
  }
  return valid;
}

/* The code of a name as the locale data spells it, or undefined. */
static Value name_code(int type, Value code) {
  if (type == 0) {
    return letters(code, 0, 2, 2) || letters(code, 1, 3, 3)
               ? zx_method(code, "toUpperCase")
               : zx_undefined();
  }
  if (type == 1) {
    return letters(code, 0, 4, 4)
               ? zxv_concat(zx_method(zxv_units(code, 0, 1), "toUpperCase"),
                            zx_method(zxv_units_after(code, 1), "toLowerCase"))
               : zx_undefined();
  }
  if (type == 2) {
    char id[ID_LIMIT];
    const char *variants, *rest;
    int whole = locale_id(id_text(code, id), 1, &variants, &rest);
    return whole ? zxv_locale(DATA_TAG, zx_list(code)) : zx_undefined();
  }
  if (type == 3) {
    char id[ID_LIMIT];
    const char *rest = id_values(id_text(code, id), 3);
    return rest && !*rest && rest[-1] != '-' ? zx_method(code, "toLowerCase")
                                             : zx_undefined();
  }
  return valid_currency(code) ? zx_method(code, "toUpperCase") : zx_undefined();
}

static Value name_of(Value unused, Value call) {
  (void)unused;
  static const char *const fields =
      "era year quarter month weekOfYear weekOfMonth weekday dayOfYear "
      "dayOfWeekInMonth day dayPeriod hour minute second fractionalSecond "
      "timeZoneName";
  Value format = zx_get(state_of(argument(call, 0), I_NAMES, "of"), 1);
  int type = (int)zx_number(zx_get(format, 2));
  Value code = string_of(argument(call, 1)), known;
  if (type == 5) {
    int index = listed(code, "weekOfMonth dayOfYear dayOfWeekInMonth fractionalSecond")
                    ? -1
                    : word_index(code, fields);
    known = index < 0 ? zx_undefined() : zx(index);
  } else {
    known = name_code(type, code);
  }
  if (absent(known)) {
    range_error(
        zxv_concat(zx("Invalid argument to Intl.DisplayNames.prototype.of"), zx("")));
  }
  Value name = zxv_locale(DATA_NAME, zx_list(zx_get(format, 0), type, known,
                                             zx_get(format, 3), zx_get(format, 4)));
  if (type != 5 && (absent(name) || zxv_same(name, known))) {
    return zx_truth(zx_get(format, 5)) ? known : zx_undefined();
  }
  return name;
}

/* Segments. A segments object is [segmenter, string]; an iterator adds the
 * index it has reached. */

static Value segment_text(Value unused, Value call) {
  (void)unused;
  Value format = zx_get(state_of(argument(call, 0), I_SEGMENTER, "segment"), 1);
  return instance(I_SEGMENTS, zx_list(format, string_of(argument(call, 1))));
}

static Value segment_at(Value segments, double index, double *end) {
  Value format = zx_get(segments, 0), text = zx_get(segments, 1);
  Value bounds = zxv_locale(DATA_BOUNDARY,
                            zx_list(zx_get(format, 0), zx_get(format, 2), text, index));
  if (absent(bounds)) {
    return bounds;
  }
  double start = zx_number(zx_get(bounds, 0));
  *end = zx_number(zx_get(bounds, 1));
  Value part = zx_props("segment", zxv_units(text, start, *end - start), "index", start,
                        "input", text);
  if (zx_number(zx_get(format, 2)) == 1) {
    put(part, "isWordLike", zxv_boolean(zx_truth(zx_get(bounds, 2))));
  }
  return part;
}

static Value segment_containing(Value unused, Value call) {
  (void)unused;
  Value segments = zx_get(state_of(argument(call, 0), I_SEGMENTS, "containing"), 1);
  Value given = argument(call, 1);
  double index = absent(given) ? 0 : trunc(to_number(given, primitive_key)), end_at;
  return segment_at(segments, index == index ? index : 0, &end_at);
}

static Value segment_iterator(Value unused, Value call) {
  (void)unused;
  Value segments =
      zx_get(state_of(argument(call, 0), I_SEGMENTS, "[Symbol.iterator]"), 1);
  return instance(I_SEGMENT_ITERATOR,
                  zx_list(zx_get(segments, 0), zx_get(segments, 1), 0));
}

static Value segment_next(Value unused, Value call) {
  (void)unused;
  Value segments = zx_get(state_of(argument(call, 0), I_SEGMENT_ITERATOR, "next"), 1);
  double reached;
  Value part = segment_at(segments, zx_number(zx_get(segments, 2)), &reached);
  if (!absent(part)) {
    zx_set(segments, 2, reached);
  }
  return zx_props("value", part, "done", zxv_boolean(absent(part)));
}

static Value own_iterator(Value unused, Value call) {
  (void)unused;
  return argument(call, 0);
}

/* Intl.Locale. */

static Value locale_tag(Value self, const char *method) {
  return zx_get(state_of(self, I_LOCALE, method), 1);
}

/* CONTEXT is 0 for toString, 1 for minimize and 2 for maximize. */
static Value locale_method(Value context, Value call) {
  static const char *const names[] = {"toString", "minimize", "maximize"};
  int method = (int)zx_number(context);
  Value tag = locale_tag(argument(call, 0), names[method]);
  if (!method) {
    return tag;
  }
  Value likely = zxv_locale(DATA_LIKELY, zx_list(tag, method - 1));
  return instance(
      I_LOCALE, absent(likely) ? tag : preserve_keyword_types(likely, tag, zx_array()));
}

#include "locale_info.h"

static const struct {
  const char *name, *key;
  int part;
} locale_fields[] = {{"baseName", NULL, PART_BASE},
                     {"calendar", "ca", 0},
                     {"caseFirst", "kf", 0},
                     {"collation", "co", 0},
                     {"firstDayOfWeek", "fw", 0},
                     {"hourCycle", "hc", 0},
                     {"language", NULL, PART_LANGUAGE},
                     {"numberingSystem", "nu", 0},
                     {"numeric", "kn", 0},
                     {"region", NULL, PART_REGION},
                     {"script", NULL, PART_SCRIPT},
                     {"variants", NULL, PART_VARIANTS}};

static Value locale_field(Value context, Value call) {
  int at = (int)zx_number(context);
  Value tag = locale_tag(argument(call, 0), locale_fields[at].name);
  const char *key = locale_fields[at].key;
  if (locale_fields[at].part == PART_VARIANTS) {
    return tag_variants(tag);
  }
  Value value = key ? locale_keyword(tag, key)
                    : zxv_locale(DATA_PART, zx_list(tag, locale_fields[at].part));
  if (key && !strcmp(key, "kn")) {
    /* locale_keyword maps the canonical true type to a bare key. */
    return zxv_boolean(named(value, ""));
  }
  return value;
}

/* Functions of the Intl object. */

static Value canonical_list(Value unused, Value call) {
  (void)unused;
  return canonical_locales(argument(call, 1));
}

static Value supported_values(Value unused, Value call) {
  (void)unused;
  Value key = string_of(argument(call, 1));
  if (named(key, "unit")) {
    return zxv_split(zx(simple_units), zx(" "));
  }
  int kind = word_index(key, "calendar collation currency timeZone numberingSystem");
  if (kind < 0) {
    range_error(zxv_concat(zx("Invalid key : "), key));
  }
  Value values = zxv_locale(DATA_VALUES, zx_list(kind));
  if (kind != 0 && kind != 3) {
    return values;
  }
  Value out = zx_array();
  if (kind == 3) {
    /* The locale data lists the zones of regions only. */
    for (int hours = -14; hours <= 12; hours++) {
      char name[12];
      snprintf(name, sizeof name, "Etc/GMT%+d", hours);
      if (hours && zxv_index(values, zx(name), 0) < 0) {
        zxv_append(out, zx(name));
      }
    }
    if (zxv_index(values, zx("UTC"), 0) < 0) {
      zxv_append(out, zx("UTC"));
    }
  }
  for (int i = 0; i < zx_length(values); i++) {
    Value value = zx_get(values, i);
    if (kind || zx_equal(calendar_type(value), value)) {
      zxv_append(out, value);
    }
  }
  return kind ? zx_method(out, "sort") : out;
}

/* Installation. */

static void tag_object(Value target, Value key, const char *name) {
  zxv_define_property(target, key, zx_props("value", name, "configurable", 1));
}

static void accessor(Value target, const char *name, Value getter) {
  zxv_define_property(target, zx(name), zx_props("get", getter, "configurable", 1));
}

/* The engine needs the C function's own name at each binding. */
#define METHOD(target, name, length, body, context)                                    \
  define_method((target), name, length,                                                \
                zxv_bind_receiver(body, zx(context), zx(name), zx(length)))
#define GETTER(target, name, body, context)                                            \
  accessor(                                                                            \
      (target), name,                                                                  \
      zxv_bind_receiver(body, zx(context), zxv_concat(zx("get "), zx(name)), zx(0)))

static void class_members(Value proto, int kind) {
  if (kind != I_LOCALE) {
    METHOD(proto, "resolvedOptions", 0, resolved_options, kind);
  }
  switch (kind) {
  case I_COLLATOR:
    GETTER(proto, "compare", bound_getter, kind);
    break;
  case I_NUMBER:
  case I_DATE:
    GETTER(proto, "format", bound_getter, kind);
    METHOD(proto, "formatToParts", 1, format_to_parts, kind);
    METHOD(proto, "formatRange", 2, format_range, zx_list(kind, 0));
    METHOD(proto, "formatRangeToParts", 2, format_range, zx_list(kind, 1));
    break;
  case I_NAMES:
    METHOD(proto, "of", 1, name_of, 0);
    break;
  case I_DURATION:
    METHOD(proto, "format", 1, duration_text, 0);
    METHOD(proto, "formatToParts", 1, duration_text, 1);
    break;
  case I_LIST:
    METHOD(proto, "format", 1, list_text, 0);
    METHOD(proto, "formatToParts", 1, list_text, 1);
    break;
  case I_RELATIVE:
    METHOD(proto, "format", 2, relative_text, 0);
    METHOD(proto, "formatToParts", 2, relative_text, 1);
    break;
  case I_PLURAL:
    METHOD(proto, "select", 1, plural_select, 0);
    METHOD(proto, "selectRange", 2, plural_select, 1);
    break;
  case I_SEGMENTER:
    METHOD(proto, "segment", 1, segment_text, 0);
    break;
  default:
    METHOD(proto, "toString", 0, locale_method, 0);
    METHOD(proto, "minimize", 0, locale_method, 1);
    METHOD(proto, "maximize", 0, locale_method, 2);
    for (int i = 0; i < (int)(sizeof info_names / sizeof *info_names); i++) {
      METHOD(proto, info_names[i], 0, locale_info, i);
    }
    for (int i = 0; i < (int)(sizeof locale_fields / sizeof *locale_fields); i++) {
      GETTER(proto, locale_fields[i].name, locale_field, i);
    }
  }
}

static Value new_class(Value proto, int kind) {
  Value record = constructor_record(), none = zx_undefined();
  const char *name = class_names[kind] + strlen("Intl.");
  zxv_call2(engine_set_prototype, record,
            zxv_call1(engine_prototype, zxv_bind_method(canonical_list, none)));
  zxv_define_property(record, zx("length"),
                      zx_props("value",
                               kind == I_NAMES    ? 2
                               : kind == I_LOCALE ? 1
                                                  : 0,
                               "configurable", 1));
  zxv_define_property(record, zx("name"), zx_props("value", name, "configurable", 1));
  zxv_define_property(record, zx("prototype"), zx_props("value", proto, "writable", 0));
  if (kind != I_LOCALE) {
    int service = kind == I_COLLATOR ? COLLATION_LOCALES
                  : kind == I_PLURAL ? PLURAL_LOCALES
                                     : GENERAL_LOCALES;
    METHOD(record, "supportedLocalesOf", 1, supported_locales, service);
  }
  return constructor_new(record, zx(kind), class_call, class_construct);
}

static void property(Value target, const char *name, Value value) {
  zxv_define_property(target, zx(name),
                      zx_props("value", value, "writable", 1, "configurable", 1));
}

static Value getIntl(void) {
  return intl_object;
}

static void installIntl(void) {
  if (!absent(intl_object)) {
    return;
  }
  intl_object = zxv_locale(DATA_HOST, zx_array());
  if (!absent(intl_object)) {
    return;
  }
  engine_install();
  Value iterator = WELL_KNOWN("iterator"), tagKey = WELL_KNOWN("toStringTag");
  iterator_key = iterator;
  state_key = zx_object();
  locale_key = zx_call(zx_import("./temporal-state.c", "localeKey"));
  temporal_key = zx_call(zx_import("./temporal-state.c", "stateKey"));
  state_set = ENGINE_STATE_SET;
  state_get = ENGINE_STATE_GET;
  prototypes = zx_array();
  Value object = zx_object();
  tag_object(object, tagKey, "Intl");
  METHOD(object, "getCanonicalLocales", 1, canonical_list, 0);
  METHOD(object, "supportedValuesOf", 1, supported_values, 0);
  for (int kind = 0; kind < I_KINDS; kind++) {
    Value proto = zx_object();
    zxv_append(prototypes, proto);
    if (kind < I_CLASSES) {
      register_parent(class_names[kind], proto);
      tag_object(proto, tagKey, class_names[kind]);
      class_members(proto, kind);
      Value constructor = new_class(proto, kind);
      property(proto, "constructor", constructor);
      property(object, class_names[kind] + strlen("Intl."), constructor);
      continue;
    }
    Value open;
    if (kind == I_SEGMENTS) {
      METHOD(proto, "containing", 1, segment_containing, 0);
      open = zxv_bind_receiver(segment_iterator, zx(0), zx("[Symbol.iterator]"), zx(0));
    } else {
      tag_object(proto, tagKey, class_names[kind]);
      METHOD(proto, "next", 0, segment_next, 0);
      open = zxv_bind_receiver(own_iterator, zx(0), zx("[Symbol.iterator]"), zx(0));
    }
    zxv_define_property(proto, iterator,
                        zx_props("value", open, "writable", 1, "configurable", 1));
  }
  intl_object = object;
}

static void zx_module_init(void) {
  intl_object = zx_undefined();
  zxv_export("getIntl", zxv_callback(getIntl));
  zxv_export("installIntl", zxv_callback(installIntl));
}
