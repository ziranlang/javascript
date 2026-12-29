/* Reading locale tags and option records as ECMA-402 does, over the engine's
 * locale data. Include common.h, number.h and engine.h first. */
enum {
  DATA_HOST,
  DATA_TAG,
  DATA_PART,
  DATA_LIKELY,
  DATA_AVAILABLE,
  DATA_DEFAULTS,
  DATA_VALUES,
  DATA_CURRENCY_DIGITS,
  DATA_ZONE,
  DATA_NUMBER,
  DATA_PATTERN,
  DATA_STYLE_PATTERN,
  DATA_SKELETON,
  DATA_DATE,
  DATA_DATES,
  DATA_LIST,
  DATA_RELATIVE,
  DATA_PLURAL,
  DATA_PLURAL_FORMS,
  DATA_NAME,
  DATA_COMPARE,
  DATA_BOUNDARY,
  DATA_NORMALIZE
};

enum { PART_BASE, PART_LANGUAGE, PART_SCRIPT, PART_REGION };

static int absent(Value value) {
  return zxv_value_type(value) == ZXV_UNDEFINED;
}

static int named(Value value, const char *name) {
  return zxv_is_string(value) && zx_equal(value, name);
}

static void range_error(Value message) {
  zxv_throw(zxv_range_error(message));
}

static Value join3(const char *before, Value middle, const char *after) {
  return zxv_concat(zxv_concat(zx(before), middle), zx(after));
}

static Value string_of(Value value) {
  return to_text(value);
}

/* Whether TEXT is one of the words in WORDS, which are separated by spaces. */
static int listed(Value text, const char *words) {
  char word[32];
  while (*words) {
    size_t length = strcspn(words, " ");
    memcpy(word, words, length);
    word[length] = 0;
    if (zx_equal(text, word)) {
      return 1;
    }
    words += length + (words[length] == ' ');
  }
  return 0;
}

/* The position of TEXT in WORDS, or -1. */
static int word_index(Value text, const char *words) {
  char word[32];
  for (int i = 0; *words; i++) {
    size_t length = strcspn(words, " ");
    memcpy(word, words, length);
    word[length] = 0;
    if (named(text, word)) {
      return i;
    }
    words += length + (words[length] == ' ');
  }
  return -1;
}

static Value option_of(Value options, const char *key) {
  return absent(options) ? options : zx_get(options, key);
}

/* A string option: one of WORDS, or FALLBACK (undefined without one). */
static Value choice_option(Value options, const char *owner, const char *key,
                           const char *words, const char *fallback) {
  Value value = option_of(options, key);
  if (absent(value)) {
    return fallback ? zx(fallback) : value;
  }
  value = string_of(value);
  if (!listed(value, words)) {
    Value message = join3("Value ", value, " out of range for ");
    range_error(zxv_concat(
        join3("", zxv_concat(message, zx(owner)), " options property "), zx(key)));
  }
  return value;
}

/* A number from LOW to HIGH, or FALLBACK when it is undefined. */
static double number_in(Value value, const char *key, double low, double high,
                        double fallback) {
  if (absent(value)) {
    return fallback;
  }
  double number = to_number(value, primitive_key);
  if (!(number >= low && number <= high)) {
    range_error(zxv_concat(zx(key), zx(" value is out of range.")));
  }
  return floor(number);
}

/* The options argument of the constructors that take any object. */
static Value coerced_options(Value options) {
  if (zxv_same(options, zx_null())) {
    type_error("Cannot convert undefined or null to object");
  }
  return object(options) ? options : zx_undefined();
}

static Value object_options(Value options) {
  if (!absent(options) && !object(options)) {
    type_error("Incorrect options information provided");
  }
  return options;
}

static void locale_error(void) {
  range_error(zx("Incorrect locale information provided"));
}

/* ICU's legacy locale IDs encode a bare Unicode key as "yes". Only a
 * boolean key aliases that literal to true. Read the actual BCP 47 type,
 * stopping at the next key, singleton or private-use sequence. */
static Value unicode_keyword(Value tag, Value key) {
  Value fields = zxv_split(tag, zx("-"));
  int unicode = 0, count = zx_length(fields);
  for (int i = 1; i < count; i++) {
    Value field = zx_get(fields, i);
    if (zx_length(field) == 1) {
      if (named(field, "x")) {
        break;
      }
      unicode = named(field, "u");
    } else if (unicode && zx_equal(field, key)) {
      Value result = zx("");
      for (int j = i + 1; j < count && zx_length(zx_get(fields, j)) > 2; j++) {
        result =
            j == i + 1 ? zx_get(fields, j) : zx_join(result, "-", zx_get(fields, j));
      }
      return result;
    }
  }
  return zx_undefined();
}

static Value preserve_keyword_types(Value tag, Value input, Value options) {
  if (zxv_find(tag, zx("-u-"), 0) < 0) {
    return tag;
  }
  Value fields = zxv_split(tag, zx("-"));
  int unicode = 0, count = zx_length(fields);
  for (int i = 1; i < count; i++) {
    Value field = zx_get(fields, i);
    if (zx_length(field) == 1) {
      if (named(field, "x")) {
        break;
      }
      unicode = named(field, "u");
    } else if (unicode && listed(field, "ca co fw nu") &&
               (i + 1 == count || zx_length(zx_get(fields, i + 1)) <= 2)) {
      Value requested = unicode_keyword(input, field);
      for (int j = 0; j < zx_length(options); j += 2) {
        if (zx_equal(zx_get(options, j), field)) {
          requested = zx_get(options, j + 1);
          break;
        }
      }
      if (named(requested, "yes")) {
        zx_set(fields, i, zxv_concat(field, zx("-yes")));
      }
    }
  }
  return zxv_join_items(fields, zx("-"));
}

static Value canonical_tag(Value value) {
  if (!zxv_is_string(value) && !object(value)) {
    type_error("Incorrect locale information provided");
  }
  Value text = string_of(value), tag = zxv_locale(DATA_TAG, zx_list(text));
  if (absent(tag) || !zx_length(text)) {
    locale_error();
  }
  if (zxv_find(tag, zx("-u-"), 0) < 0) {
    return tag;
  }
  return preserve_keyword_types(tag, zx_method(text, "toLowerCase"), zx_array());
}

/* CanonicalizeLocaleList. An Intl.Locale converts to its tag. */
static Value canonical_locales(Value locales) {
  Value list = zx_array();
  if (absent(locales)) {
    return list;
  }
  if (zxv_same(locales, zx_null())) {
    type_error("Cannot convert undefined or null to object");
  }
  int single = zxv_is_string(locales) ||
               (object(locales) && zxv_value_type(locales) != ZXV_ARRAY &&
                absent(zx_get(locales, "length")));
  if (!single && !object(locales)) {
    return list;
  }
  double count = single ? 1 : to_length(zx_get(locales, "length"));
  for (double i = 0; i < count; i++) {
    Value item = single ? locales : zx_get(locales, i);
    if (!single && absent(item) &&
        !zx_truth(zxv_call2(engine_has, locales, zx_text(zx(i))))) {
      continue;
    }
    Value tag = canonical_tag(item);
    if (zxv_index(list, tag, 0) < 0) {
      zxv_append(list, tag);
    }
  }
  return list;
}

/* A locale as the constructors resolve it: the tag to format with, which holds
 * every option that is part of the locale, and the tag to report. */
typedef struct {
  Value asked, base, report, keys;
} Resolved;

enum { GENERAL_LOCALES, COLLATION_LOCALES, PLURAL_LOCALES };

static Resolved resolve_service_locale(Value locales, int service) {
  Resolved result = {zx_undefined(), zx_undefined(), zx_undefined(), zx_array()};
  double count = zx_length(locales);
  for (double i = 0; i < count && absent(result.base); i++) {
    result.asked = zx_get(locales, i);
    result.base = zxv_locale(DATA_AVAILABLE, zx_list(result.asked, service));
  }
  if (absent(result.base)) {
    /* Without locale data the next question for it says so. */
    Value defaults = zxv_locale(DATA_DEFAULTS, zx_array());
    result.base = absent(defaults) ? zx("en") : zx_get(defaults, 0);
    result.asked = result.base;
  }
  result.report = result.base;
  return result;
}

static Resolved resolve_locale(Value locales) {
  return resolve_service_locale(locales, GENERAL_LOCALES);
}

static Value with_keys(Value tag, Value keys) {
  Value none = zx_undefined();
  return zx_length(keys) ? zxv_locale(DATA_TAG, zx_list(tag, none, none, none, keys))
                         : tag;
}

/* One extension key of the locale. OPTION, when given and different, replaces
 * the requested tag's own type, which then is not reported. */
static Value resolve_key(Resolved *locale, const char *key, Value option,
                         const char *words) {
  Value own = zxv_locale(DATA_PART, zx_list(locale->asked, key));
  if (!absent(own) && words && !listed(own, words)) {
    own = zx_undefined();
  }
  Value value = absent(option) ? own : option;
  if (!absent(own) && zx_equal(own, value)) {
    locale->report = with_keys(locale->report, zx_list(key, own));
  }
  if (!absent(value)) {
    zxv_append(locale->keys, zx(key));
    zxv_append(locale->keys, value);
  }
  return value;
}

/* The tag that locale data is read with. */
static Value data_tag(const Resolved *locale) {
  return with_keys(locale->base, locale->keys);
}

/* An option holding a type of a locale key: runs of 3 to 8 letters and digits. */
static Value type_option(Value options, const char *key) {
  Value value = option_of(options, key);
  if (absent(value)) {
    return value;
  }
  value = string_of(value);
  if (!strcmp(key, "firstDayOfWeek") && zx_length(value) == 1) {
    int day = (int)zx_char_code(value, 0) - '0';
    static const char *const names[] = {"sun", "mon", "tue", "wed",
                                        "thu", "fri", "sat"};
    if (day >= 0 && day <= 7) {
      return zx(names[day % 7]);
    }
  }
  int length = zx_length(value), run = 0, valid = length > 0;
  for (int i = 0; i <= length && valid; i++) {
    int c = i < length ? (int)zx_char_code(value, i) : '-';
    if (c == '-') {
      valid = run >= 3 && run <= 8;
      run = 0;
    } else {
      valid = (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z');
      run++;
    }
  }
  if (!valid) {
    range_error(zxv_concat(join3("Invalid ", zx(key), " : "), value));
  }
  return zx_method(value, "toLowerCase");
}

/* Digits the locale data knows. An unknown system is as if not given. */
static Value digits_option(Value options) {
  Value value = type_option(options, "numberingSystem");
  if (!absent(value) && zxv_index(zxv_locale(DATA_VALUES, zx_list(4)), value, 0) < 0) {
    return zx_undefined();
  }
  return value;
}

static void put(Value record, const char *key, Value value) {
  if (!absent(value)) {
    zx_set(record, key, value);
  }
}

/* Formatted text is [text, [end, field, side, ...]]. */
static Value plain_text(Value formatted) {
  if (absent(formatted)) {
    range_error(zx("the locale data cannot format this value"));
  }
  return zx_get(formatted, 0);
}
