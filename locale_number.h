/* Number formatting: the options of Intl.NumberFormat as a skeleton for the
 * locale data, and plain decimal text for common locales without it. Include
 * locale_options.h first. */

typedef struct {
  int integer, minimum, maximum, significant_minimum, significant_maximum;
  int fraction, significant; /* Which of the two limits apply. */
  int increment;
  Value mode, priority, zeros;
} Digits;

static const char *const rounding_modes =
    "ceil floor expand trunc halfCeil halfFloor halfExpand halfTrunc halfEven";

/* SetNumberFormatDigitOptions. */
static Digits digit_options(Value options, const char *owner, int minimum, int maximum,
                            int compact) {
  Digits d = {0};
  d.integer = (int)number_in(option_of(options, "minimumIntegerDigits"),
                             "minimumIntegerDigits", 1, 21, 1);
  Value low = option_of(options, "minimumFractionDigits");
  Value high = option_of(options, "maximumFractionDigits");
  Value least = option_of(options, "minimumSignificantDigits");
  Value most = option_of(options, "maximumSignificantDigits");
  static const int increments[] = {1,   2,   5,   10,   20,   25,   50,  100,
                                   200, 250, 500, 1000, 2000, 2500, 5000};
  d.increment = (int)number_in(option_of(options, "roundingIncrement"),
                               "roundingIncrement", 1, 5000, 1);
  int known = 0;
  for (int i = 0; i < (int)(sizeof increments / sizeof *increments); i++) {
    known |= increments[i] == d.increment;
  }
  if (!known) {
    range_error(zx("roundingIncrement value is out of range."));
  }
  d.mode = choice_option(options, owner, "roundingMode", rounding_modes, "halfExpand");
  d.priority = choice_option(options, owner, "roundingPriority",
                             "auto morePrecision lessPrecision", "auto");
  d.zeros = choice_option(options, owner, "trailingZeroDisplay", "auto stripIfInteger",
                          "auto");
  if (d.increment != 1) {
    maximum = minimum;
  }
  int has_significant = !absent(least) || !absent(most);
  int has_fraction = !absent(low) || !absent(high),
      automatic = named(d.priority, "auto");
  d.significant = !automatic || has_significant;
  d.fraction = !automatic || !(d.significant || (!has_fraction && compact));
  if (d.significant) {
    d.significant_minimum = (int)number_in(least, "minimumSignificantDigits", 1, 21, 1);
    d.significant_maximum =
        (int)number_in(most, "maximumSignificantDigits", d.significant_minimum, 21, 21);
  }
  if (d.fraction) {
    double from = number_in(low, "minimumFractionDigits", 0, 100, -1);
    double to = number_in(high, "maximumFractionDigits", 0, 100, -1);
    if (from < 0 && to < 0) {
      from = minimum;
      to = maximum;
    } else if (from < 0) {
      from = fmin(minimum, to);
    } else if (to < 0) {
      to = fmax(maximum, from);
    } else if (from > to) {
      range_error(zx("maximumFractionDigits value is out of range."));
    }
    d.minimum = (int)from;
    d.maximum = (int)to;
  }
  if (!d.significant && !d.fraction) {
    /* The default of compact notation: whole numbers, or two digits. */
    d.significant = d.fraction = 1;
    d.significant_minimum = 1;
    d.significant_maximum = 2;
    d.priority = zx("morePrecision");
  }
  if (d.increment != 1) {
    if (d.significant) {
      type_error("roundingIncrement value is invalid.");
    }
    if (d.minimum != d.maximum) {
      range_error(zx("roundingIncrement value is out of range."));
    }
  }
  return d;
}

static void put_digit_limits(Value record, const Digits *d) {
  zx_set(record, "minimumIntegerDigits", d->integer);
  if (d->fraction) {
    zx_set(record, "minimumFractionDigits", d->minimum);
    zx_set(record, "maximumFractionDigits", d->maximum);
  }
  if (d->significant) {
    zx_set(record, "minimumSignificantDigits", d->significant_minimum);
    zx_set(record, "maximumSignificantDigits", d->significant_maximum);
  }
}

static void put_rounding(Value record, const Digits *d) {
  zx_set(record, "roundingIncrement", d->increment);
  zx_set(record, "roundingMode", d->mode);
  zx_set(record, "roundingPriority", d->priority);
  zx_set(record, "trailingZeroDisplay", d->zeros);
}

/* Skeletons are short words, up to 21 + 100 digit marks and one unit name. */
enum { SKELETON = 640 };

static void repeat(char *out, char mark, int count) {
  size_t at = strlen(out);
  for (int i = 0; i < count; i++) {
    out[at++] = mark;
  }
  out[at] = 0;
}

static void digit_skeleton(const Digits *d, char *out) {
  static const char *const modes[] = {"ceiling", "floor",        "up",
                                      "down",    "half-ceiling", "half-floor",
                                      "half-up", "half-down",    "half-even"};
  strcat(out, " rounding-mode-");
  strcat(out, modes[word_index(d->mode, rounding_modes)]);
  if (d->increment != 1) {
    char digits[8];
    snprintf(digits, sizeof digits, "%d", d->increment);
    int count = (int)strlen(digits), whole = count - d->maximum;
    strcat(out, " precision-increment/");
    if (whole <= 0) {
      strcat(out, "0.");
      repeat(out, '0', -whole);
      strcat(out, digits);
    } else {
      for (int i = 0; i < count; i++) {
        if (i == whole) {
          repeat(out, '.', 1);
        }
        repeat(out, digits[i], 1);
      }
    }
  } else {
    strcat(out, " ");
    if (d->fraction) {
      if (d->maximum) {
        repeat(out, '.', 1);
        repeat(out, '0', d->minimum);
        repeat(out, '#', d->maximum - d->minimum);
      } else {
        strcat(out, "precision-integer");
      }
    }
    if (d->significant) {
      if (d->fraction) {
        repeat(out, '/', 1);
      }
      repeat(out, '@', d->significant_minimum);
      repeat(out, '#', d->significant_maximum - d->significant_minimum);
      if (d->fraction) {
        repeat(out, named(d->priority, "morePrecision") ? 'r' : 's', 1);
      }
    }
  }
  if (named(d->zeros, "stripIfInteger")) {
    strcat(out, "/w");
  }
  if (d->integer > 1) {
    strcat(out, " integer-width/*");
    repeat(out, '0', d->integer);
  }
}

static void append_word(char *out, const char *before, Value word) {
  size_t at = strlen(out);
  char *text = zxv_utf8(word);
  snprintf(out + at, SKELETON - at, "%s%s", before, text);
  free(text);
}

/* The units of ECMA-402, each alone or as "one-per-other". */
static const char *const simple_units =
    "acre bit byte celsius centimeter day degree fahrenheit fluid-ounce foot gallon "
    "gigabit gigabyte gram hectare hour inch kilobit kilobyte kilogram kilometer liter "
    "megabit megabyte meter microsecond mile mile-scandinavian milliliter millimeter "
    "millisecond minute month nanosecond ounce percent petabyte pound second stone "
    "terabit terabyte week yard year";

static int valid_unit(Value unit) {
  double at = zxv_find(unit, zx("-per-"), 0);
  return at < 0 ? listed(unit, simple_units)
                : listed(zxv_units(unit, 0, at), simple_units) &&
                      listed(zxv_units_after(unit, at + 5), simple_units);
}

static int valid_currency(Value code) {
  int valid = zx_length(code) == 3;
  for (int i = 0; valid && i < 3; i++) {
    int c = (int)zx_char_code(code, i) | 32;
    valid = c >= 'a' && c <= 'z';
  }
  return valid;
}

/* A formatter is [tag, resolved options, skeleton, style is unit]. */
static Value number_format(Value locales, Value options) {
  static const char *const owner = "Intl.NumberFormat";
  char out[SKELETON] = "";
  Resolved locale = resolve_locale(canonical_locales(locales));
  options = coerced_options(options);
  choice_option(options, owner, "localeMatcher", "lookup best fit", NULL);
  Value digits = resolve_key(&locale, "nu", digits_option(options), NULL);
  Value record = zx_object();
  Value tag = data_tag(&locale);
  zx_set(record, "locale", locale.report);
  if (absent(digits)) {
    digits = zx_get(zxv_locale(DATA_DEFAULTS, zx_list(tag)), 1);
  }
  zx_set(record, "numberingSystem", digits);

  Value style = choice_option(options, owner, "style", "decimal percent currency unit",
                              "decimal");
  Value code = option_of(options, "currency");
  int percent = named(style, "percent"), money = named(style, "currency");
  int measured = named(style, "unit");
  if (!absent(code)) {
    code = string_of(code);
    if (!valid_currency(code)) {
      range_error(zxv_concat(zx("Invalid currency code : "), code));
    }
    code = zx_method(code, "toUpperCase");
  } else if (money) {
    type_error("Currency code is required with currency style.");
  }
  Value display = choice_option(options, owner, "currencyDisplay",
                                "code symbol narrowSymbol name", "symbol");
  Value sign =
      choice_option(options, owner, "currencySign", "standard accounting", "standard");
  Value unit = option_of(options, "unit");
  if (!absent(unit)) {
    unit = string_of(unit);
    if (!valid_unit(unit)) {
      range_error(join3("Invalid unit argument for Intl.NumberFormat() '", unit, "'"));
    }
  } else if (measured) {
    type_error("Required option \"unit\" must not be undefined");
  }
  Value width =
      choice_option(options, owner, "unitDisplay", "short narrow long", "short");
  Value notation = choice_option(options, owner, "notation",
                                 "standard scientific engineering compact", "standard");
  int compact = named(notation, "compact"), minimum = 0, maximum = percent ? 0 : 3;
  if (money && named(notation, "standard")) {
    minimum = maximum = (int)zx_number(zxv_locale(DATA_CURRENCY_DIGITS, zx_list(code)));
  }
  Digits d = digit_options(options, owner, minimum, maximum, compact);
  Value length = choice_option(options, owner, "compactDisplay", "short long", "short");
  Value grouping = option_of(options, "useGrouping");
  const char *common = compact ? "min2" : "auto";
  if (absent(grouping)) {
    grouping = zx(common);
  } else if (zxv_value_type(grouping) == ZXV_BOOLEAN && zx_truth(grouping)) {
    grouping = zx("always");
  } else if (!zx_truth(grouping)) {
    grouping = zxv_boolean(0);
  } else {
    grouping = string_of(grouping);
    if (listed(grouping, "true false")) {
      grouping = zx(common);
    } else if (!listed(grouping, "min2 auto always")) {
      range_error(join3("Value ", grouping,
                        " out of range for Intl.NumberFormat options property "
                        "useGrouping"));
    }
  }
  static const char *const sign_words = "auto always never exceptZero negative";
  Value shown = choice_option(options, owner, "signDisplay", sign_words, "auto");

  if (percent) {
    strcat(out, "percent scale/100");
  } else if (money) {
    append_word(out, "currency/", code);
    strcat(out, named(display, "code")           ? " unit-width-iso-code"
                : named(display, "name")         ? " unit-width-full-name"
                : named(display, "narrowSymbol") ? " unit-width-narrow"
                                                 : " unit-width-short");
  } else if (measured) {
    append_word(out, "unit/", unit);
    strcat(out, named(width, "long")     ? " unit-width-full-name"
                : named(width, "narrow") ? " unit-width-narrow"
                                         : " unit-width-short");
  }
  if (compact) {
    strcat(out, named(length, "long") ? " compact-long" : " compact-short");
  } else if (!named(notation, "standard")) {
    append_word(out, " ", notation);
  }
  if (!zxv_is_string(grouping)) {
    strcat(out, " group-off");
  } else if (!named(grouping, "auto")) {
    strcat(out, named(grouping, "min2") ? " group-min2" : " group-on-aligned");
  }
  static const char *const signs[2][5] = {
      {"auto", "always", "never", "except-zero", "negative"},
      {"accounting", "accounting-always", "never", "accounting-except-zero",
       "accounting-negative"}};
  int accounting = money && named(sign, "accounting");
  strcat(out, " sign-");
  strcat(out, signs[accounting][word_index(shown, sign_words)]);
  digit_skeleton(&d, out);

  zx_set(record, "style", style);
  if (money) {
    zx_set(record, "currency", code);
    zx_set(record, "currencyDisplay", display);
    zx_set(record, "currencySign", sign);
  }
  if (measured) {
    zx_set(record, "unit", unit);
    zx_set(record, "unitDisplay", width);
  }
  put_digit_limits(record, &d);
  zx_set(record, "useGrouping", grouping);
  zx_set(record, "notation", notation);
  if (compact) {
    zx_set(record, "compactDisplay", length);
  }
  zx_set(record, "signDisplay", shown);
  put_rounding(record, &d);
  return zx_list(tag, record, out, measured);
}

static int is_bigint(Value value) {
  return zxv_value_type(value) == ZXV_USERDATA &&
         zx_equal(zxv_userdata_class(value), "BigInt");
}

/* A number with more than 15 digits in a string keeps them all. */
static int long_decimal(Value text) {
  int digits = 0, point = 0, length = zx_length(text);
  for (int i = 0; i < length; i++) {
    int c = (int)zx_char_code(text, i);
    if (c == '.') {
      if (point++) {
        return 0;
      }
    } else if (c >= '0' && c <= '9') {
      digits++;
    } else if (i || (c != '-' && c != '+')) {
      return 0;
    }
  }
  return digits > 15;
}

/* ToIntlMathematicalValue: a Number, or decimal digits in a string. */
static Value mathematical_value(Value value) {
  if (object(value)) {
    value = to_primitive(value, primitive_key, HINT_NUMBER);
  }
  if (is_bigint(value)) {
    return zxv_digits(value, 10);
  }
  if (zxv_is_string(value) && long_decimal(value)) {
    return value;
  }
  return zx(zxv_is_number(value) ? zx_number(value) : to_number(value, primitive_key));
}

/* The text of VALUE, or of the range to LAST when that is given. */
static Value format_number(Value format, Value value, Value last) {
  Value operands = zx_list(zx_get(format, 0), zx_get(format, 2), value);
  if (!absent(last)) {
    zxv_append(operands, last);
  }
  return zxv_locale(DATA_NUMBER, operands);
}

/* Decimal text without locale data, for the locales with Latin digits that
 * most programs name. Work on the shortest decimal spelling, so that 1.005
 * rounds to 1.01 at two places. */
typedef struct {
  const char *group, *decimal;
  int smallest, secondary, minimum, maximum, grouping;
} Decimal;

static int decimal_rules(Value locales, Decimal *out) {
  *out = (Decimal){",", ".", 4, 3, 0, 3, 1};
  Value locale = locales;
  if (zxv_value_type(locale) == ZXV_ARRAY) {
    locale = zx_get(locale, 0);
  }
  int host = absent(locale);
  if (host) {
    locale = zxv_host_locale();
  }
  if (object(locale)) {
    locale = string_of(locale);
  }
  if (!zxv_is_string(locale) || zx_length(locale) > 15) {
    return 0;
  }
  char tag[16];
  int length = zx_length(locale), at = 0;
  for (; at < length; at++) {
    int c = (int)zx_char_code(locale, at);
    if (host && (c == '.' || c == '@')) {
      break;
    }
    if (c < 1 || c > 127 || (c == '_' && !host)) {
      return 0;
    }
    tag[at] = (char)(c == '_' ? '-' : c >= 'A' && c <= 'Z' ? c + 32 : c);
  }
  tag[at] = 0;
  Value name = zx(tag);
  if (listed(name, "hi hi-in en-in")) {
    out->secondary = 2;
  } else if (listed(name, "de de-de pt pt-br es-py it it-it es es-es")) {
    out->decimal = ",";
    out->group = ".";
    if (listed(name, "es es-es it it-it")) {
      out->smallest = 5;
    }
  } else if (listed(name, "fr fr-fr")) {
    out->decimal = ",";
    out->group = "\xe2\x80\xaf";
  } else if (!listed(name, "en en-us en-gb en-ca ja ja-jp zh zh-cn es-mx") &&
             !(host && (!*tag || !strcmp(tag, "c") || !strcmp(tag, "posix")))) {
    return 0;
  }
  return 1;
}

/* A program formats most numbers for one locale, so keep the last answer. */
static int decimal_locale(Value locales, Decimal *out) {
  static Value last;
  static Decimal rules;
  static int known, valid;
  if (!absent(locales) && !zxv_is_string(locales)) {
    return decimal_rules(locales, out);
  }
  if (!known || !zxv_same(last, locales)) {
    valid = decimal_rules(locales, &rules);
    last = locales;
    known = 1;
  }
  *out = rules;
  return valid;
}

/* Options that need only the digits. The options are read again by the general
 * formatter when this gives 0, so a getter or a class instance goes there. */
static int decimal_options(Value options, Decimal *out) {
  if (absent(options)) {
    return 1;
  }
  if (zxv_value_type(options) != ZXV_OBJECT) {
    return 0;
  }
  Value names = zxv_call1(engine_keys, options);
  int count = zx_length(names), minimum = -1, maximum = -1;
  for (int i = 0; i < count; i++) {
    Value name = zx_get(names, i);
    Value field =
        zxv_is_string(name) ? zxv_call2(engine_own, options, name) : zx_undefined();
    Value value = object(field) ? zxv_get(field, zx("value")) : field;
    if (named(name, "useGrouping") && zxv_value_type(value) == ZXV_BOOLEAN &&
        !zx_truth(value)) {
      out->grouping = 0;
    } else if (named(name, "style") && named(value, "decimal")) {
      continue;
    } else if ((named(name, "minimumFractionDigits") ||
                named(name, "maximumFractionDigits")) &&
               zxv_is_number(value) && zx_number(value) >= 0 &&
               zx_number(value) <= 100) {
      *(named(name, "minimumFractionDigits") ? &minimum : &maximum) =
          (int)zx_number(value);
    } else {
      return 0;
    }
  }
  if (minimum >= 0 && maximum >= 0 && minimum > maximum) {
    return 0;
  }
  out->maximum = maximum >= 0 ? maximum : minimum > 3 ? minimum : 3;
  out->minimum = minimum >= 0 ? minimum : 0;
  return 1;
}

static size_t put_text(char *out, size_t used, const char *text) {
  size_t length = strlen(text);
  memcpy(out + used, text, length);
  return used + length;
}

static Value decimal_number(double number, const Decimal *format) {
  if (isnan(number)) {
    return zx("NaN");
  }
  if (isinf(number)) {
    return zx(number < 0 ? "-∞" : "∞");
  }

  /* 309 integer digits, one carry digit, and up to 100 fraction digits. */
  enum { POINT = 310 };

  char shortest[18], digits[POINT + 101] = {0}, text[1024];
  int point = 0;
  int count = number ? ziran_shortest_digits(fabs(number), shortest, &point) : 0;
  for (int i = 0; i < count && POINT - point + i < (int)sizeof digits; i++) {
    digits[POINT - point + i] = (char)(shortest[i] - '0');
  }
  int end = POINT + format->maximum;
  if (digits[end] >= 5) {
    for (int k = end - 1; k >= 0 && ++digits[k] == 10; k--) {
      digits[k] = 0;
    }
  }
  while (end > POINT + format->minimum && !digits[end - 1]) {
    end--;
  }
  /* Rounding can carry into one more digit than the number has. */
  int first = point > 0 ? POINT - point - 1 : POINT - 1;
  while (first < POINT - 1 && !digits[first]) {
    first++;
  }
  size_t used = 0;
  if (signbit(number)) {
    text[used++] = '-';
  }
  for (int k = first; k < end; k++) {
    int left = POINT - k;
    if (!left) {
      used = put_text(text, used, format->decimal);
    } else if (format->grouping && k != first && left >= 3 &&
               POINT - first >= format->smallest &&
               (left - 3) % format->secondary == 0) {
      used = put_text(text, used, format->group);
    }
    text[used++] = (char)('0' + digits[k]);
  }
  return zxv_string_from_utf8(text, used);
}

static Value decimal_bigint(Value value, const Decimal *format) {
  char *whole = zxv_utf8(zxv_digits(value, 10));
  int sign = *whole == '-';
  const char *digits = whole + sign;
  size_t count = strlen(digits);
  char *text = malloc(count * 4 + 108);
  if (!text) {
    range_error(zx("the formatted integer is too long"));
  }
  size_t used = 0;
  if (sign) {
    text[used++] = '-';
  }
  for (size_t i = 0; i < count; i++) {
    size_t left = count - i;
    if (format->grouping && i && count >= (size_t)format->smallest && left >= 3 &&
        (left - 3) % (size_t)format->secondary == 0) {
      used = put_text(text, used, format->group);
    }
    text[used++] = digits[i];
  }
  if (format->minimum) {
    used = put_text(text, used, format->decimal);
    memset(text + used, '0', (size_t)format->minimum);
    used += (size_t)format->minimum;
  }
  Value result = zxv_string_from_utf8(text, used);
  free(text);
  free(whole);
  return result;
}

/* toLocaleString of a Number or a BigInt. */
static Value number_text_for(Value value, Value locales, Value options) {
  Decimal format;
  if (decimal_locale(locales, &format) && decimal_options(options, &format)) {
    return is_bigint(value) ? decimal_bigint(value, &format)
                            : decimal_number(zx_number(value), &format);
  }
  return plain_text(format_number(number_format(locales, options),
                                  mathematical_value(value), zx_undefined()));
}
