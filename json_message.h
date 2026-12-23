/* What is wrong with a JSON text, in the words of V8, which programs show and read. The
 * text is read again for this, up to the first mistake. */
typedef struct {
  Value text;
  int at, length;
} JsonScan;

static int json_unit(const JsonScan *scan) {
  return scan->at < scan->length ? zx_char_code(scan->text, scan->at) : -1;
}

static void json_space(JsonScan *scan) {
  for (int c; (c = json_unit(scan)) == ' ' || c == '\n' || c == '\r' || c == '\t';) {
    scan->at++;
  }
}

static Value json_place(const JsonScan *scan, const char *message) {
  int line = 1, column = 1;
  for (int i = 0; i < scan->at; i++) {
    int c = zx_char_code(scan->text, i);
    if (c == '\r' && i + 1 < scan->at && zx_char_code(scan->text, i + 1) == '\n') {
      continue;
    }
    column = c == '\n' || c == '\r' ? 1 : column + 1;
    line += c == '\n' || c == '\r';
  }
  return zx_join(
      message, " in JSON at position ", number_text(scan->at),
      zx_join(" (line ", number_text(line), " column ", number_text(column), ")"));
}

/* The token that can't stand here, with ten characters on each side of it. */
static Value json_unexpected(const JsonScan *scan) {
  int c = json_unit(scan), at = scan->at, length = scan->length;
  if (c < 0) {
    return zx("Unexpected end of JSON input");
  }
  if (c == '-' || (c >= '0' && c <= '9')) {
    return json_place(scan, "Unexpected number");
  }
  if (c == '"') {
    return json_place(scan, "Unexpected string");
  }
  static const char *const values[] = {"undefined", "NaN", "Infinity",
                                       "[object Object]"};
  for (int i = 0; i < 4; i++) {
    if (zx_equal(scan->text, values[i])) {
      return zx_join("\"", scan->text, "\" is not valid JSON");
    }
  }
  int all = length <= 20, first = all || at < 10 ? 0 : at - 10;
  int end = all || at >= length - 10 ? length : at + 10;
  return zx_join(
      "Unexpected token '", zxv_units(scan->text, at, 1),
      zx_join("', ", first ? "...\"" : "\"", zxv_units(scan->text, first, end - first),
              end < length ? "\"... is not valid JSON" : "\" is not valid JSON"));
}

/* These read one part and give undefined, or say what is wrong with it. */
static Value json_string(JsonScan *scan) {
  scan->at++;
  for (int c; (c = json_unit(scan)) != '"'; scan->at++) {
    if (c < 0) {
      return json_place(scan, "Unterminated string");
    }
    if (c < ' ') {
      return json_place(scan, "Bad control character in string literal");
    }
    if (c != '\\') {
      continue;
    }
    scan->at++;
    c = json_unit(scan);
    if (c < 0) {
      return json_unexpected(scan);
    }
    if (c == 'u') {
      for (int i = 0; i < 4; i++) {
        scan->at++;
        c = json_unit(scan);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
              (c >= 'A' && c <= 'F'))) {
          return json_place(scan, "Bad Unicode escape");
        }
      }
    } else if (!(c == '"' || c == '\\' || c == '/' || c == 'b' || c == 'f' ||
                 c == 'n' || c == 'r' || c == 't')) {
      return json_place(scan, "Bad escaped character");
    }
  }
  scan->at++;
  return zx_undefined();
}

static int json_digits(JsonScan *scan) {
  int start = scan->at;
  for (int c; (c = json_unit(scan)) >= '0' && c <= '9';) {
    scan->at++;
  }
  return scan->at > start;
}

static Value json_number(JsonScan *scan) {
  scan->at += json_unit(scan) == '-';
  int zero = json_unit(scan) == '0', start = scan->at;
  if (!json_digits(scan)) {
    return json_place(scan, "No number after minus sign");
  }
  if (zero && scan->at > start + 1) {
    scan->at = start + 1;
    return json_place(scan, "Unexpected number");
  }
  if (json_unit(scan) == '.') {
    scan->at++;
    if (!json_digits(scan)) {
      return json_place(scan, "Unterminated fractional number");
    }
  }
  if (json_unit(scan) == 'e' || json_unit(scan) == 'E') {
    scan->at++;
    scan->at += json_unit(scan) == '+' || json_unit(scan) == '-';
    if (!json_digits(scan)) {
      return json_place(scan, "Exponent part is missing a number");
    }
  }
  return zx_undefined();
}

static Value json_scalar(JsonScan *scan) {
  int c = json_unit(scan);
  if (c == '"') {
    return json_string(scan);
  }
  if (c == '-' || (c >= '0' && c <= '9')) {
    return json_number(scan);
  }
  const char *word = c == 't' ? "true" : c == 'f' ? "false" : c == 'n' ? "null" : "";
  if (!*word) {
    return json_unexpected(scan);
  }
  for (; *word; word++, scan->at++) {
    if (json_unit(scan) != *word) {
      return json_unexpected(scan);
    }
  }
  return zx_undefined();
}

/* A property name and its colon. */
static Value json_name(JsonScan *scan, const char *expected) {
  json_space(scan);
  if (json_unit(scan) != '"') {
    return json_place(scan, expected);
  }
  Value wrong = json_string(scan);
  if (!zxv_same(wrong, zx_undefined())) {
    return wrong;
  }
  json_space(scan);
  if (json_unit(scan) != ':') {
    return json_place(scan, "Expected ':' after property name");
  }
  scan->at++;
  return zx_undefined();
}

static Value json_message(Value text) {
  JsonScan scan = {text, 0, zx_length(text)};
  /* The open brackets, the innermost one last. */
  Value open = zx_array(), wrong;
  for (;;) {
    json_space(&scan);
    int c = json_unit(&scan);
    if (c == '[' || c == '{') {
      scan.at++;
      json_space(&scan);
      if (json_unit(&scan) != (c == '[' ? ']' : '}')) {
        zxv_append(open, zx((double)c));
        wrong = c == '{' ? json_name(&scan, "Expected property name or '}'")
                         : zx_undefined();
        if (!zxv_same(wrong, zx_undefined())) {
          return wrong;
        }
        continue;
      }
      scan.at++;
    } else {
      wrong = json_scalar(&scan);
      if (!zxv_same(wrong, zx_undefined())) {
        return wrong;
      }
    }
    /* After a value come a comma, the ends of brackets or the end. */
    for (;;) {
      json_space(&scan);
      c = json_unit(&scan);
      int depth = zx_length(open);
      if (!depth) {
        if (c < 0) {
          return zx("invalid JSON");
        }
        Value place = json_place(&scan, "Unexpected non-whitespace character after");
        return zxv_replace_first(place, zx("after in JSON"), zx("after JSON"));
      }
      int array = zx_number(zx_get(open, depth - 1)) == '[';
      if (c == ',') {
        scan.at++;
        wrong = array ? zx_undefined()
                      : json_name(&scan, "Expected double-quoted property name");
        if (!zxv_same(wrong, zx_undefined())) {
          return wrong;
        }
        break;
      }
      if (c != (array ? ']' : '}')) {
        return json_place(&scan, array ? "Expected ',' or ']' after array element"
                                       : "Expected ',' or '}' after property value");
      }
      scan.at++;
      zx_set(open, "length", depth - 1);
    }
  }
}
