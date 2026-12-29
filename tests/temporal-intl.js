function check(actual, expected) {
  if (actual !== expected) {
    throw new Error(`Expected ${expected}, got ${actual}`);
  }
}

function throws(kind, action) {
  try {
    action();
  } catch (error) {
    check(error instanceof kind, true);
    return;
  }
  throw new Error("Expected an error");
}

const format = new Intl.DateTimeFormat("en-US", { timeZone: "America/New_York" });
const date = Temporal.PlainDate.from("2024-04-08");
check(format.format(date), "4/8/2024");
check(format.format(Temporal.PlainTime.from("13:45")), "1:45:00 PM");
check(format.format(date.toPlainDateTime("13:45")), "4/8/2024, 1:45:00 PM");
check(
  format.format(Temporal.Instant.from("2024-04-08T00:00Z")),
  "4/7/2024, 8:00:00 PM"
);
const parts = format.formatToParts(date.withCalendar("gregory").toPlainMonthDay());
check(parts.map(({ type }) => type).join(), "month,literal,day");
check(
  format.formatRange(date, date.add({ days: 2 })),
  "4/8/2024\u2009–\u20094/10/2024"
);
throws(TypeError, () => format.formatRange(date, new Date(0)));
throws(TypeError, () => format.format(date.toZonedDateTime("UTC")));
throws(RangeError, () => format.format(date.withCalendar("hebrew")));

const hour = new Intl.DateTimeFormat("en-US", { hour: "numeric" });
check(hour.format(Temporal.PlainTime.from("13:45")), "1 PM");
throws(TypeError, () => hour.format(date));
const long = new Intl.DateTimeFormat("en-US", { dateStyle: "long", timeStyle: "long" });
check(long.format(date), "April 8, 2024");
check(date.toLocaleString("en-US", { month: "long" }), "April");
