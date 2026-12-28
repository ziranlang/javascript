function check(duration, expected) {
  if (duration.toString() !== expected) {
    throw new Error(`Expected ${expected}, got ${duration.toString()}`);
  }
}

const start = Temporal.PlainDate.from("2024-01-31");
const month = { smallestUnit: "month" };
check(start.until("2024-02-29", month), "P1M");
check(start.until("2024-02-28", month), "PT0S");
check(start.until("2024-02-29", { largestUnit: "month" }), "P29D");
check(start.until("2024-03-15", { ...month, roundingMode: "ceil" }), "P2M");
check(start.since("2024-03-15", { ...month, roundingMode: "ceil" }), "-P1M");
check(start.since("2024-03-15", { ...month, roundingMode: "floor" }), "-P2M");
check(
  start.until("2025-12-31", {
    ...month,
    largestUnit: "year",
    roundingIncrement: 5,
    roundingMode: "ceil"
  }),
  "P2Y"
);
check(
  start.until("2025-03-20", {
    largestUnit: "year",
    smallestUnit: "week",
    roundingMode: "halfExpand"
  }),
  "P1Y1M3W"
);
check(
  Temporal.PlainYearMonth.from("2020-06").until("2022-03", {
    smallestUnit: "year",
    roundingMode: "halfExpand"
  }),
  "P2Y"
);
const midnight = Temporal.PlainDateTime.from("2024-01-01T00:00");
const even = { ...month, roundingMode: "halfEven" };
check(midnight.until("2024-01-16T12:00", even), "PT0S");
check(midnight.until("2024-01-16T12:00:00.000000001", even), "P1M");
check(midnight.until("2024-02-15T12:00", even), "P2M");
const ny = Temporal.ZonedDateTime.from("2024-03-01T00:00-05:00[America/New_York]");
check(
  ny.until("2024-03-16T12:00-04:00[America/New_York]", {
    ...month,
    roundingMode: "halfExpand"
  }),
  "PT0S"
);
check(
  Temporal.Duration.from("P10D").round({
    relativeTo: start,
    smallestUnit: "week",
    roundingIncrement: 2
  }),
  "P2W"
);
check(
  Temporal.Duration.from("-P1Y11M24D").round({
    relativeTo: start,
    smallestUnit: "month",
    roundingMode: "expand"
  }),
  "-P2Y"
);
check(
  start.until("2024-02-01", { roundingIncrement: 1e9 + 0.5, roundingMode: "expand" }),
  "P1000000000D"
);
const spring = Temporal.ZonedDateTime.from("2024-03-10T00:00-05:00[America/New_York]");
check(
  spring.until("2024-03-10T12:00-04:00[America/New_York]", {
    smallestUnit: "day",
    roundingMode: "halfExpand"
  }),
  "PT0S"
);
check(
  Temporal.Duration.from("PT11H30M").round({ relativeTo: spring, smallestUnit: "day" }),
  "P1D"
);
check(
  spring.until("2024-03-10T23:45-04:00[America/New_York]", {
    largestUnit: "day",
    smallestUnit: "hour",
    roundingMode: "halfExpand"
  }),
  "P1D"
);
check(
  Temporal.Duration.from("P1MT10H").round({
    relativeTo: start,
    smallestUnit: "month",
    roundingMode: "expand"
  }),
  "P2M"
);
check(
  Temporal.Duration.from("P3DT12H").round({
    relativeTo: "1970-01-01T00:00Z[UTC]",
    smallestUnit: "hour",
    roundingIncrement: 8,
    roundingMode: "halfEven"
  }),
  "P3DT16H"
);
check(
  midnight.until("2025-12-31T23:59:59.999999999", {
    largestUnit: "year",
    smallestUnit: "microsecond",
    roundingMode: "expand"
  }),
  "P2Y"
);
for (const ambiguous of ["12-14", "2021-12", "0229", "202112[UTC]"]) {
  let rejected = false;
  try {
    Temporal.PlainTime.from(ambiguous);
  } catch (error) {
    rejected = error instanceof RangeError;
  }
  if (!rejected) {
    throw new Error(`Expected ambiguous time ${ambiguous} to be rejected`);
  }
  Temporal.PlainTime.from("T" + ambiguous);
}
if (Temporal.PlainTime.from("2021-13").hour !== 20) {
  throw new Error("Unambiguous time with offset");
}

// Count whole local days before splitting them into larger calendar units.
for (const [stamp, amount, largestUnit, smallestUnit, expected] of [
  ["1999-10-29T00:00[America/Vancouver]", "P1YT24H", "year", "nanosecond", "P1YT24H"],
  ["1999-10-29T00:00[America/Vancouver]", "P1YT25H", "year", "nanosecond", "P1Y1D"],
  ["1999-04-02T00:00[America/Vancouver]", "P1YT23H", "year", "nanosecond", "P1Y1D"],
  ["2001-10-30T00:00[America/Vancouver]", "-P1YT24H", "year", "nanosecond", "-P1YT24H"],
  ["2000-09-29T00:00[America/Vancouver]", "P1MT24H", "month", "nanosecond", "P1MT24H"],
  [
    "2000-11-30T00:00[America/Vancouver]",
    "-P1MT24H",
    "month",
    "nanosecond",
    "-P1MT24H"
  ],
  ["2000-10-22T00:00[America/Vancouver]", "P1WT24H", "week", "nanosecond", "P1WT24H"],
  ["2000-11-06T00:00[America/Vancouver]", "-P1WT24H", "week", "nanosecond", "-P1WT24H"],
  ["2000-01-31T00:00[America/Vancouver]", "P1M", "month", "day", "P29D"],
  ["2000-02-29T00:00[America/Vancouver]", "P1Y", "year", "day", "P11M30D"],
  ["2000-04-02T00:00[America/Vancouver]", "PT22H30M", "month", "hour", "P1D"],
  ["2000-10-29T00:00[America/Vancouver]", "PT24H30M", "year", "hour", "P1D"],
  [
    "2024-04-07T00:00[Australia/Lord_Howe]",
    "PT24H15M",
    "month",
    "nanosecond",
    "PT24H15M"
  ],
  ["2024-10-06T00:00[Australia/Lord_Howe]", "PT23H30M", "year", "nanosecond", "P1D"],
  [
    "2024-04-08T00:00[Australia/Lord_Howe]",
    "-PT24H15M",
    "week",
    "nanosecond",
    "-PT24H15M"
  ],
  ["2024-10-07T00:00[Australia/Lord_Howe]", "-PT23H30M", "week", "nanosecond", "-P1D"]
]) {
  const relativeTo = Temporal.ZonedDateTime.from(stamp);
  const duration = Temporal.Duration.from(amount);
  const options = { largestUnit, smallestUnit, roundingMode: "halfExpand" };
  const end = relativeTo.add(duration);
  check(duration.round({ ...options, relativeTo }), expected);
  check(relativeTo.until(end, options), expected);
  check(relativeTo.since(end, options).negated(), expected);
}

// The skipped 02:30 resolves to 03:30, but the earlier wall clock still
// prevents a whole month in the backwards difference.
const afterGap = Temporal.ZonedDateTime.from("2024-04-10T02:30[America/Vancouver]");
const optionsGap = { largestUnit: "month" };
for (const [minutes, expected] of [
  ["29", "P30DT23H1M"],
  ["30", "P30DT23H"],
  ["31", "P30DT22H59M"]
]) {
  const before = Temporal.ZonedDateTime.from(
    `2024-03-10T03:${minutes}[America/Vancouver]`
  );
  check(afterGap.since(before, optionsGap), expected);
  check(afterGap.until(before, optionsGap), `-${expected}`);
  check(before.until(afterGap, optionsGap), expected);
}
const fold = Temporal.ZonedDateTime.from("2024-11-03T01:30-08:00[America/Vancouver]");
const afterFold = Temporal.ZonedDateTime.from("2024-12-03T01:30[America/Vancouver]");
check(afterFold.since(fold, optionsGap), "P29DT24H");
check(fold.until(afterFold, optionsGap), "P1M");
