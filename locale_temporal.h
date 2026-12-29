/* Intl formats of Temporal values. A format keeps the options it was made with,
 * and each kind of value shows only the fields it has. */
static const char *temporal_marks(int kind) {
  return kind == T_DATE         ? "GEcyMLd"
         : kind == T_YEAR_MONTH ? "GyML"
         : kind == T_MONTH_DAY  ? "MLd"
         : kind == T_TIME       ? "BbhHKkmsS"
                                : "GEcyMLdBbhHKkmsS";
}

static void keep_marks(char *out, Value skeleton, const char *marks) {
  int length = zx_length(skeleton), used = 0;
  for (int i = 0; i < length && used < 90; i++) {
    int c = (int)zx_char_code(skeleton, i);
    if (strchr(marks, c)) {
      out[used++] = (char)c;
    }
  }
  out[used] = 0;
}

static Value temporal_format(Value format, int kind) {
  Value source = zx_get(format, 6), tag = zx_get(format, 0);
  int date = (int)zx_number(zx_get(source, 1)),
      time = (int)zx_number(zx_get(source, 2));
  int letter = (int)zx_number(zx_get(source, 3)), styled = date >= 0 || time >= 0;
  int partial = kind == T_YEAR_MONTH || kind == T_MONTH_DAY;
  const char *marks = temporal_marks(kind);
  char skeleton[96] = "";
  Value pattern = zx_undefined();
  if (kind == T_INSTANT && styled) {
    return format;
  }
  if (styled) {
    date = kind == T_TIME ? -1 : date;
    time = kind == T_DATE || partial ? -1 : time;
    if (date < 0 && time < 0) {
      type_error("the format shows none of the fields of this Temporal value");
    }
    /* A medium time is a longer one without the zone. */
    time = time == 0 || time == 1 ? 2 : time;
    pattern = style_pattern(tag, date, time, letter);
    if (partial) {
      keep_marks(skeleton, zxv_locale(DATA_SKELETON, zx_list(pattern)), marks);
      pattern = zxv_locale(DATA_PATTERN, zx_list(tag, skeleton));
    }
  } else {
    char given[96];
    keep_marks(given, zx_get(source, 0), "EcyMLdBbhHKkmsS");
    if (kind == T_INSTANT && *given) {
      return format;
    }
    keep_marks(skeleton, zx_get(source, 0),
               kind == T_INSTANT ? "GEcyMLdBbhHKkmsSzOv" : marks);
    if (!skeleton[strspn(skeleton, "GzOv")]) {
      if (*given) {
        type_error("the format shows none of the fields of this Temporal value");
      }
      char clock[4] = {(char)letter, 'm', 's', 0};
      strcat(skeleton, kind == T_YEAR_MONTH  ? "yM"
                       : kind == T_MONTH_DAY ? "Md"
                       : kind == T_TIME      ? ""
                                             : "yMd");
      strcat(skeleton, kind == T_DATE || partial ? "" : clock);
    }
    pattern = zxv_locale(DATA_PATTERN, zx_list(tag, skeleton));
  }
  if (absent(pattern)) {
    range_error(zx("the locale data has no such date pattern"));
  }
  pattern = with_hour_letter(pattern, letter);
  return zx_list(tag, zx_get(format, 1), pattern,
                 kind == T_INSTANT ? zx_get(format, 3) : zx("UTC"),
                 zxv_locale(DATA_SKELETON, zx_list(pattern)), zx_get(format, 5),
                 source);
}

static void temporal_same_calendar(Value format, int kind, int calendar) {
  if ((calendar || kind == T_YEAR_MONTH || kind == T_MONTH_DAY) &&
      !named(zx_get(zx_get(format, 1), "calendar"), calendar_names[calendar])) {
    range_error(zx("mismatched calendars"));
  }
}
