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
