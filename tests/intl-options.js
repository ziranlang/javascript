// The options and tags of Intl as ECMA-402 reads them.
function equal(actual, expected) {
  if (actual !== expected) {
    throw new Error(`expected ${expected}, got ${actual}`);
  }
}

function rangeError(run) {
  let name = "none";
  try {
    run();
  } catch (error) {
    name = error.name;
  }
  equal(name, "RangeError");
}

const resolved = (locale, options) =>
  new Intl.DateTimeFormat(locale, options).resolvedOptions();

equal(resolved("en", { localeMatcher: "best fit" }).locale, "en");
rangeError(() => resolved("en", { localeMatcher: "best" }));
equal(resolved("en", { calendar: "islamicc" }).calendar, "islamic-civil");
equal(resolved("en-u-ca-invalid").locale, "en");
equal(resolved("ja", { hour: "numeric", hour12: true }).hourCycle, "h11");
equal(resolved("en-u-hc-h23", { hour: "numeric", hour12: true }).locale, "en");

// Zones keep the name that the program gives them.
equal(resolved("en", { timeZone: "asia/calcutta" }).timeZone, "Asia/Calcutta");
equal(resolved("en", { timeZone: "Etc/GMT" }).timeZone, "Etc/GMT");
for (const timeZone of ["PST", "+13234", "+1:234"]) {
  rangeError(() => resolved("en", { timeZone }));
}
equal(Intl.supportedValuesOf("timeZone").includes("Etc/GMT+1"), true);
equal(Intl.supportedValuesOf("calendar").includes("islamic"), false);

for (const tag of [
  "no-nyn",
  "x-foo",
  "en-u",
  "de-1996-1996",
  "de-t-en-emodeng-emodeng"
]) {
  rangeError(() => Intl.getCanonicalLocales(tag));
}
equal(new Intl.Locale("de-1996-u-nu-latn").variants, "1996");
equal(String(new Intl.Locale("en-fonipa", { variants: "spanglis" })), "en-spanglis");
rangeError(() => new Intl.Locale("en", { region: "US-x" }));
equal(String(Intl.getCanonicalLocales([new Intl.Locale("de-AT")])), "de-AT");

const plural = new Intl.PluralRules("fr", { notation: "compact" });
equal(plural.select(1500000), "many");
equal(plural.resolvedOptions().compactDisplay, "short");

const digital = new Intl.DurationFormat("en", { style: "digital" });
equal(digital.format({ hours: 1234, minutes: 5, seconds: 6 }), "1234:05:06");

// A program's own setters on Object.prototype do not run.
Object.defineProperty(Object.prototype, "locale", {
  configurable: true,
  set() {
    throw new Error("an inherited setter ran");
  }
});
equal(new Intl.NumberFormat("de").resolvedOptions().locale, "de");
delete Object.prototype.locale;
