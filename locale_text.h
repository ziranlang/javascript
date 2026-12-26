/* Comparing text: the options of Intl.Collator. Include locale_options.h
 * first. A collator is [tag, resolved options, strength, digits, first case,
 * punctuation]. */
static Value collator(Value locales, Value options) {
  static const char *const owner = "Intl.Collator";
  Value requested = canonical_locales(locales);
  options = coerced_options(options);
  Value usage = choice_option(options, owner, "usage", "sort search", "sort");
  choice_option(options, owner, "localeMatcher", "lookup best fit", NULL);
  Resolved locale = resolve_service_locale(requested, COLLATION_LOCALES);
  Value collation = type_option(options, "collation");
  Value numeric = option_of(options, "numeric");
  if (!absent(numeric)) {
    numeric = zx(zx_truth(numeric) ? "true" : "false");
  }
  Value first = choice_option(options, owner, "caseFirst", "upper lower false", NULL);
  collation = resolve_key(&locale, "co", collation, NULL);
  if (!absent(collation) &&
      (listed(collation, "standard search") ||
       zxv_index(zxv_locale(DATA_VALUES, zx_list(1)), collation, 0) < 0)) {
    collation = zx_undefined();
  }
  numeric = resolve_key(&locale, "kn", numeric, NULL);
  first = resolve_key(&locale, "kf", first, "upper lower false");
  Value sensitivity =
      choice_option(options, owner, "sensitivity", "base accent case variant", NULL);
  Value skip = option_of(options, "ignorePunctuation");
  if (named(usage, "search")) {
    locale.keys = zx_list("co", "search");
  } else {
    locale.keys = absent(collation) ? zx_array() : zx_list("co", collation);
    locale.report = with_keys(locale.report, locale.keys);
  }

  int digits = !absent(numeric) && !named(numeric, "false");
  static const int strengths[] = {0, 1, 3, 2};
  int strength = absent(sensitivity)
                     ? 2
                     : strengths[word_index(sensitivity, "base accent case variant")];
  int punctuation = absent(skip)
                        ? named(zxv_locale(DATA_PART, zx_list(locale.base, 1)), "th")
                        : zx_truth(skip);
  Value record = zx_object();
  zx_set(record, "locale", locale.report);
  zx_set(record, "usage", usage);
  zx_set(record, "sensitivity", absent(sensitivity) ? zx("variant") : sensitivity);
  zx_set(record, "ignorePunctuation", zxv_boolean(punctuation));
  zx_set(record, "collation", absent(collation) ? zx("default") : collation);
  zx_set(record, "numeric", zxv_boolean(digits));
  zx_set(record, "caseFirst", absent(first) ? zx("false") : first);
  return zx_list(data_tag(&locale), record, strength, digits,
                 absent(first) ? -1 : word_index(first, "false upper lower"),
                 absent(skip) ? -1 : punctuation);
}

static Value compare_text(Value format, Value left, Value right) {
  Value operands = zx_list(zx_get(format, 0), left, right, zx_get(format, 2),
                           zx_get(format, 3), zx_get(format, 4), zx_get(format, 5));
  return zxv_locale(DATA_COMPARE, operands);
}
