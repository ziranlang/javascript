function check(actual, expected) {
  if (String(actual) !== String(expected)) {
    throw new Error(`Expected ${expected}, got ${actual}`);
  }
}

function fields(date) {
  return [date.year, date.monthCode, date.day, date.era, date.eraYear].join(" ");
}

const day = Temporal.PlainDate.from("2024-04-08");
for (const [calendar, expected] of [
  ["coptic", "1740 M07 30 am 1740"],
  ["ethiopic", "2016 M07 30 am 2016"],
  ["ethioaa", "7516 M07 30 aa 7516"],
  ["indian", "1946 M01 19 shaka 1946"],
  ["persian", "1403 M01 20 ap 1403"],
  ["hebrew", "5784 M06 29 am 5784"],
  ["islamic-civil", "1445 M09 29 ah 1445"],
  ["islamic-tbla", "1445 M09 30 ah 1445"],
  ["islamic-umalqura", "1445 M09 29 ah 1445"],
  ["chinese", "2024 M02 30  "],
  ["dangi", "2024 M02 30  "]
]) {
  const date = day.withCalendar(calendar);
  check(fields(date), expected);
  const { year, monthCode } = date;
  const again = Temporal.PlainDate.from({ calendar, year, monthCode, day: date.day });
  check(again.equals(date), true);
}

// The Hong Kong Observatory lists a second sixth month in 1987.
const leap = Temporal.PlainDate.from({
  calendar: "chinese",
  year: 1987,
  monthCode: "M06L",
  day: 1
});
check(leap.withCalendar("iso8601"), "1987-07-26");
check(leap.month, 7);
check(leap.monthsInYear, 13);
check(leap.add({ years: 1 }).monthCode, "M06");
check(leap.toPlainMonthDay(), "1960-07-24[u-ca=chinese]");

const adar = Temporal.PlainDate.from("2024-02-10[u-ca=hebrew]");
check(adar.monthCode, "M05L");
check(fields(adar.add({ years: 1 })), "5785 M06 1 am 5785");
check(adar.until(adar.add({ months: 13 }), { largestUnit: "years" }), "P1Y");
let rejected = false;
try {
  adar.add({ years: 1 }, { overflow: "reject" });
} catch (error) {
  rejected = error instanceof RangeError;
}
check(rejected, true);

check(day.withCalendar("T11:30[u-ca=persian]").calendarId, "persian");
const month = { unit: "months" };
const vancouver = Temporal.ZonedDateTime.from("2000-02-18T02:00[America/Vancouver]");
const half = Temporal.Duration.from({ months: 1, days: 15, hours: 11, minutes: 30 });
check(half.total({ ...month, relativeTo: vancouver }), 1.5);
check(
  Temporal.ZonedDateTime.from("1919-03-31[America/Toronto]").toPlainTime(),
  "00:30:00"
);
