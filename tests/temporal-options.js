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
