// A bare non-boolean keyword has an empty value. Literal "yes" is distinct.
function check(value) {
  if (!value) {
    throw new Error("Unicode keyword lost");
  }
}

check(new Intl.Locale("en-u-fw").firstDayOfWeek === "");
check(new Intl.Locale("en-u-fw-true").firstDayOfWeek === "");
check(new Intl.Locale("en-u-co-nu").getNumberingSystems()[0] === "");
check(new Intl.Locale("en-u-co-nu").getCollations()[0] === "");
check(new Intl.Locale("en-u-fw-YES").firstDayOfWeek === "yes");
check(new Intl.Locale("en-u-fw-yes", { firstDayOfWeek: true }).firstDayOfWeek === "");
check(
  new Intl.Locale("en-u-fw-wed", { firstDayOfWeek: "yes" }).toString() === "en-u-fw-yes"
);
check(new Intl.Locale("en-u-fw-yes-x-fw-tue").maximize().firstDayOfWeek === "yes");
check(new Intl.Locale("en-x-u-fw-tue").firstDayOfWeek === undefined);
check(new Intl.Locale("en-u-kn").numeric);
// A second two-letter key ends the bare numeric key.
check(new Intl.Locale("en-u-kn-no").numeric);
// An unknown direction is omitted from the record entirely.
check(!Object.hasOwn(new Intl.Locale("en-Qaaq").getTextInfo(), "direction"));
check(!Object.hasOwn(new Intl.Locale("ar-Zyyy").getTextInfo(), "direction"));
