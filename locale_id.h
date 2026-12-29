/* The structure of Unicode locale identifiers (UTS #35), which is stricter than that of
 * the tags the locale data reads.. */
enum { ID_ALPHA = 1, ID_DIGIT = 2 };

/* Whether the LENGTH characters at TEXT are of the KINDS above. */
static int id_chars(const char *text, int length, int kinds) {
  for (int i = 0; i < length; i++) {
    int digit = text[i] >= '0' && text[i] <= '9';
    int alpha = text[i] >= 'a' && text[i] <= 'z';
    if (!(digit && kinds & ID_DIGIT) && !(alpha && kinds & ID_ALPHA)) {
      return 0;
    }
  }
  return length > 0;
}

static int id_length(const char *text) {
  return (int)strcspn(text, "-");
}

static const char *id_next(const char *text) {
  text += id_length(text);
  return text + (*text == '-');
}

static int id_variant(const char *text) {
  int length = id_length(text);
  return id_chars(text, length, ID_ALPHA | ID_DIGIT) &&
         ((length >= 5 && length <= 8) || (length == 4 && id_chars(text, 1, ID_DIGIT)));
}

/* The rest of TEXT after its variants, or NULL when one appears twice. */
static const char *id_variants(const char *text) {
  const char *first = text;
  for (; id_variant(text); text = id_next(text)) {
    int length = id_length(text);
    for (const char *other = first; other < text; other = id_next(other)) {
      if (id_length(other) == length && !strncmp(other, text, length)) {
        return NULL;
      }
    }
  }
  return text;
}

/* The rest of TEXT after a language, script, region and variants, or NULL. */
static const char *id_language(const char *text, const char **variants) {
  int length = id_length(text);
  if (!id_chars(text, length, ID_ALPHA) || length < 2 || length == 4 || length > 8) {
    return NULL;
  }
  text = id_next(text);
  if (id_length(text) == 4 && id_chars(text, 4, ID_ALPHA)) {
    text = id_next(text);
  }
  length = id_length(text);
  if ((length == 2 && id_chars(text, 2, ID_ALPHA)) ||
      (length == 3 && id_chars(text, 3, ID_DIGIT))) {
    text = id_next(text);
  }
  *variants = text;
  return id_variants(text);
}

/* Skips subtags of LOW to 8 letters and digits; NULL without one. */
static const char *id_values(const char *text, int low) {
  const char *start = text;
  for (int length; (length = id_length(text)) >= low && length <= 8 &&
                   id_chars(text, length, ID_ALPHA | ID_DIGIT);) {
    text = id_next(text);
  }
  return text == start ? NULL : text;
}

/* Whether TEXT, in lower case, is a locale identifier. LANGUAGE_ONLY permits no
 * extensions. VARIANTS and REST receive where its variants start and end. */
static int locale_id(const char *text, int language_only, const char **variants,
                     const char **rest) {
  size_t size = strlen(text);
  if (!size || text[size - 1] == '-' || strstr(text, "--")) {
    return 0;
  }
  text = *rest = id_language(text, variants);
  unsigned long long seen = 0;
  while (text && *text) {
    if (language_only || id_length(text) != 1 ||
        !id_chars(text, 1, ID_ALPHA | ID_DIGIT)) {
      return 0;
    }
    int kind = *text;
    unsigned long long bit = 1ull << (kind >= 'a' ? kind - 'a' : kind - '0' + 26);
    if (seen & bit) {
      return 0;
    }
    seen |= bit;
    text = id_next(text);
    if (kind == 'x') {
      text = id_values(text, 1);
      return text && !*text;
    }
    if (kind == 't') {
      const char *ignored, *start = text;
      if (id_chars(text, id_length(text), ID_ALPHA)) {
        text = id_language(text, &ignored);
      }
      while (text && id_length(text) == 2 && id_chars(text, 1, ID_ALPHA) &&
             id_chars(text + 1, 1, ID_DIGIT)) {
        text = id_values(id_next(text), 3);
      }
      text = text == start ? NULL : text;
    } else if (kind == 'u') {
      const char *start = text, *attributes = id_values(text, 3);
      text = attributes ? attributes : text;
      while (id_length(text) == 2 && id_chars(text, 1, ID_ALPHA | ID_DIGIT) &&
             id_chars(text + 1, 1, ID_ALPHA)) {
        text = id_next(text);
        const char *values = id_values(text, 3);
        text = values ? values : text;
      }
      text = text == start ? NULL : text;
    } else {
      text = id_values(text, 2);
    }
  }
  return text != NULL;
}

enum { ID_LIMIT = 1024 };

/* VALUE in lower case as C text. Other characters than ASCII become '?'. */
static const char *id_text(Value value, char *text) {
  int length = zx_length(value);
  for (int i = 0; i < length && length < ID_LIMIT; i++) {
    int c = (int)zx_char_code(value, i);
    text[i] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c > 0 && c < 128 ? c : '?');
  }
  text[length < ID_LIMIT ? length : 0] = 0;
  return text;
}
