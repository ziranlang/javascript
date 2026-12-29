function check(value) {
  if (!value) {
    throw new Error("unexpected duration format");
  }
}

function rejects(kind, fn) {
  try {
    fn();
  } catch (error) {
    if (error.constructor === kind) {
      return;
    }
    throw error;
  }
  throw new Error("invalid duration accepted");
}

const digital = new Intl.DurationFormat("en", { style: "digital" });
const amount = { minutes: 4, seconds: 7, nanoseconds: 1 };
check(digital.format(amount) === "0:04:07.000000001");
check(digital.format({ seconds: -1, milliseconds: -12 }) === "-0:00:01.012");
const parts = digital.formatToParts(amount);
check(parts.map((part) => part.value).join("") === digital.format(amount));
check(parts[0].unit === "hour" && !("unit" in parts[1]) && parts[6].unit === "second");
const fmt = new Intl.DurationFormat("en", {
  style: "long",
  milliseconds: "numeric",
  fractionalDigits: 2
});
check(fmt.format({ seconds: 3, milliseconds: 999 }) === "3.99 seconds");
check(fmt.format({ hours: 1, minutes: 2 }) === "1 hour, 2 minutes");
check(fmt.format({ seconds: 0 }) === "");
const options = digital.resolvedOptions();
options.seconds = "long";
check(digital.resolvedOptions().seconds === "2-digit");
rejects(TypeError, () => digital.format({}));
rejects(TypeError, () => digital.format(null));
rejects(TypeError, () => Intl.DurationFormat("en"));
rejects(TypeError, () => digital.format.call({}, amount));
check(digital.format("PT1H") === "1:00:00");
check(digital.format("PT4M7.000000001S") === digital.format(amount));
rejects(RangeError, () => digital.format("bad string"));
rejects(RangeError, () => digital.format({ years: 4294967296 }));
rejects(RangeError, () => digital.format({ seconds: 9007199254740992 }));
rejects(RangeError, () => digital.format({ seconds: 1.1 }));
rejects(RangeError, () => digital.format({ days: 1, hours: -1 }));
rejects(
  RangeError,
  () => new Intl.DurationFormat("en", { hours: "numeric", minutes: "long" })
);
rejects(
  RangeError,
  () =>
    new Intl.DurationFormat("en", { style: "digital", millisecondsDisplay: "always" })
);
rejects(RangeError, () => new Intl.DurationFormat("en", { fractionalDigits: 10 }));
