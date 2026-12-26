/* DateTime configuration lives on each immutable result. Locale-sensitive
 * methods use the same Intl and zone providers as the JavaScript frontend. */
static Value dt_possible(Value d, int utc) {
  double t = millis(d);
  if (utc || !isfinite(t)) {
    return zx_list(wrap(d, utc));
  }
  double wall = t + offset_minutes(d, 0) * 60000;
  Value out = zx_array();
  double last = NAN;
  for (int sign = -1; sign <= 1; sign += 2) {
    double offset = offset_minutes(date_of(zx(t + sign * 86400000)), 0);
    Value other = date_of(zx(wall - offset * 60000));
    if (last != offset && offset_minutes(other, 0) == offset) {
      zxv_append(out, wrap(other, 0));
      last = offset;
    }
  }
  return zx_length(out) ? out : zx_list(wrap(d, utc));
}

static Value dt_relative(Value d, int utc, Value locale, Value opts, int calendar) {
  Value base = option(opts, "base", zx_undefined());
  Value prior = missing(base) ? dt_now() : date_of(zx_method(base, "valueOf"));
  Value requested = option(opts, "unit", zx_undefined());
  int field = unit(requested);
  double delta = 0;
  for (int i = YEAR; i <= (calendar ? DAY : SECOND); i++) {
    if (field >= 0 && i != field) {
      continue;
    }
    Value x = date_of(d), y = date_of(prior);
    if (calendar) {
      edge(x, i, 0, utc);
      edge(y, i, 0, utc);
    }
    delta = trunc(elapsed_units(x, y, i, utc));
    if (field == i || delta != 0 || i == (calendar ? DAY : SECOND)) {
      field = i;
      break;
    }
  }
  if (field < 0 || field > SECOND) {
    return zx_null();
  }
  Value cls = zx_get(lux_intl, "RelativeTimeFormat");
  Value style = option(opts, "style", zx("long"));
  Value fmt =
      zxv_call3(ENGINE_CONSTRUCT, cls,
                zx_list(locale, zx_props("numeric", calendar ? "auto" : "always",
                                         "style", style)),
                cls);
  return zx_method(fmt, "format", delta, units[field]);
}

static Value dt_local_method(Value context, Value args) {
  Value self = zx_get(args, 0), arg = zx_get(args, 1), opts = zx_get(args, 2);
  Value d = date_of(zx_method(self, "valueOf"));
  int utc = marked(self, "isOffsetFixed");
  Value locale = option(opts, "locale", zx_get(self, "locale"));
  if (zx_equal(context, "getPossibleOffsets")) {
    return dt_possible(d, utc);
  }
  if (zx_equal(context, "diffNow")) {
    return zx_method(self, "diff", wrap(dt_now(), utc), arg);
  }
  if (zx_equal(context, "setLocale") || zx_equal(context, "reconfigure")) {
    Value out = wrap(d, utc);
    Value config = zx_equal(context, "setLocale") ? zx_props("locale", arg) : arg;
    configure(
        out,
        zx_props("locale", option(config, "locale", locale), "numberingSystem",
                 option(config, "numberingSystem", zx_get(self, "numberingSystem")),
                 "outputCalendar",
                 option(config, "outputCalendar", zx_get(self, "outputCalendar"))));
    return out;
  }
  if (zx_equal(context, "toRelative") || zx_equal(context, "toRelativeCalendar")) {
    return dt_relative(d, utc, option(arg, "locale", locale), arg,
                       zx_equal(context, "toRelativeCalendar"));
  }
  Value config = zx_object();
  zxv_set_prototype(config, missing(arg) ? preset(F_DATE) : arg);
  Value nums = zx_get(self, "numberingSystem"), cal = zx_get(self, "outputCalendar");
  if (zx_truth(nums)) {
    zx_set(config, "numberingSystem", nums);
  }
  if (zx_truth(cal)) {
    zx_set(config, "calendar", cal);
  }
  Value formatter = dt_formatter(locale, config, utc);
  if (zx_equal(context, "resolvedLocaleOptions")) {
    Value r = zx_method(formatter, "resolvedOptions");
    return zx_props("locale", zx_get(r, "locale"), "numberingSystem",
                    zx_get(r, "numberingSystem"), "outputCalendar",
                    zx_get(r, "calendar"));
  }
  if (zx_equal(context, "toLocaleParts")) {
    return zx_method(formatter, "formatToParts", millis(d));
  }
  return zx_method(formatter, "format", millis(d));
}

static void configure(Value target, Value opts) {
  Value locale = lz_locale(opts);
  int utc = marked(target, "isOffsetFixed");
  Value zone = lux_zone(utc);
  double t = zx_number(zx_method(target, "valueOf"));
  zx_set(target, "zone", zone);
  zx_set(target, "zoneName", zx_get(zone, "name"));
  zx_set(target, "locale", locale);
  zx_set(target, "numberingSystem",
         lz_option(opts, "numberingSystem", "defaultNumberingSystem"));
  zx_set(target, "outputCalendar",
         lz_option(opts, "outputCalendar", "defaultOutputCalendar"));
  if (isfinite(t)) {
    zx_set(
        target, "offsetNameLong",
        zx_method(zone, "offsetName", t, zx_props("format", "long", "locale", locale)));
    zx_set(target, "offsetNameShort",
           zx_method(zone, "offsetName", t,
                     zx_props("format", "short", "locale", locale)));
  }
  static const char *const names[] = {
      "setLocale",          "reconfigure",           "toLocaleParts",
      "toLocaleString",     "resolvedLocaleOptions", "toRelative",
      "toRelativeCalendar", "getPossibleOffsets",    "diffNow"};
  for (int i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
    Value name = zx(names[i]);
    zx_set(target, name, zxv_bind_receiver(dt_local_method, name, name, zx(1)));
  }
}
