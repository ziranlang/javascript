function equal(actual, expected) {
  if (actual !== expected) {
    throw new Error(`Expected ${expected}, got ${actual}`);
  }
}

function rejectsRange(fn) {
  try {
    fn();
  } catch (error) {
    if (error instanceof RangeError) {
      return;
    }
    throw error;
  }
  throw new Error("Expected RangeError");
}

const seen = [];

function observed(name, value) {
  return {
    toString() {
      seen.push(name);
      return value;
    }
  };
}

const instant = new Temporal.ZonedDateTime(0n, "UTC");
equal(
  instant.toString({
    calendarName: observed("calendar", "never"),
    fractionalSecondDigits: observed("digits", "auto"),
    offset: observed("offset", "never"),
    roundingMode: observed("round", "trunc"),
    smallestUnit: observed("unit", "second"),
    timeZoneName: observed("zone", "never")
  }),
  "1970-01-01T00:00:00"
);
equal(seen.join(","), "calendar,digits,offset,round,unit,zone");
equal(Temporal.Duration.from("PT1H").total({ unit: observed("total", "minute") }), 60);
rejectsRange(() => instant.toString({ smallestUnit: null }));
rejectsRange(() => new Temporal.PlainDate(2024, 2));
rejectsRange(
  () =>
    new Temporal.Duration(Infinity, {
      valueOf() {
        throw new Error("converted past Infinity");
      }
    })
);
rejectsRange(
  () =>
    new Temporal.PlainMonthDay(2, 29, "invalid", {
      valueOf() {
        throw new Error("read year before calendar");
      }
    })
);
rejectsRange(() => new Temporal.PlainYearMonth(-271821, 4).add({ months: 1 }));
equal(
  Temporal.PlainMonthDay.from({ year: 1000000000000005, month: 2, day: 29 }).day,
  28
);
equal(Temporal.PlainMonthDay.from({ year: -1000000, month: 2, day: 29 }).day, 29);
equal(Temporal.PlainMonthDay.from("-999999-10-01").toString(), "10-01");
rejectsRange(() => Temporal.PlainMonthDay.from("-999999-02-29"));
rejectsRange(() => Temporal.PlainMonthDay.from("11-18[u-ca=gregory]"));
rejectsRange(() => Temporal.PlainMonthDay.from("-999999-01-01[u-ca=gregory]"));

// Constructors and annotations take ISO dates. Property bags take the
// calendar's arithmetic year, including at year zero and on leap days.
const leap = new Temporal.PlainDate(2020, 2, 29, "BuDdHiSt");
equal(leap.year, 2563);
equal(leap.weekOfYear, undefined);
equal(leap.yearOfWeek, undefined);
equal(leap.withCalendar("iso8601").weekOfYear, 9);
equal(leap.era, "be");
equal(leap.with({ year: 2564 }).toString(), "2021-02-28[u-ca=buddhist]");
equal(leap.toPlainMonthDay().toPlainDate({ year: 2563 }).equals(leap), true);
equal(leap.withCalendar("roc").year, 109);
equal(leap.withCalendar("roc").equals(leap), false);
const before = Temporal.PlainDate.from("1911-12-31[u-ca=roc]");
equal(before.year, 0);
equal(before.era, "broc");
equal(before.eraYear, 1);
equal(before.add({ days: 1 }).era, "roc");
const transition = Temporal.PlainDate.from({
  calendar: "japanese",
  era: "reiwa",
  eraYear: 1,
  month: 4,
  day: 30
});
equal(transition.era, "heisei");
equal(transition.eraYear, 31);
equal(transition.add({ days: 1 }).era, "reiwa");
equal(new Temporal.PlainDate(1873, 1, 1, "japanese").eraYear, 6);
rejectsRange(() => transition.with({ era: "roc", eraYear: 1 }));
rejectsRange(() => before.with({ year: 0, era: "roc", eraYear: 1 }));
rejectsRange(() => leap.with({ year: 2564 }, { overflow: "reject" }));
rejectsRange(() => before.until(transition));
