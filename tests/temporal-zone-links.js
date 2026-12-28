// A Link keeps its supplied display name but shares its target's transitions.
for (const [name, target] of [
  ["Asia/Calcutta", "Asia/Kolkata"],
  ["Asia/Katmandu", "Asia/Kathmandu"],
  ["US/Eastern", "America/New_York"],
  ["Europe/Kiev", "Europe/Kyiv"]
]) {
  for (const stamp of ["2024-01-10T03:00Z", "2024-07-10T03:00Z"]) {
    const value = Temporal.Instant.from(stamp).toZonedDateTimeISO(name);
    const other = value.withTimeZone(target);
    if (
      value.timeZoneId !== name ||
      other.timeZoneId !== target ||
      value.offset !== other.offset ||
      !value.equals(other)
    ) {
      throw new Error(`Incorrect zone link ${name} at ${stamp}`);
    }
  }
}
for (const name of [
  "Invalid/Zone",
  "Asia/CalcuttaX",
  "../etc/passwd",
  "/usr/share/zoneinfo/UTC",
  "Europe//Kiev",
  "Asia/..",
  "Asia/Katmandu\u0000"
]) {
  try {
    new Temporal.ZonedDateTime(0n, name);
  } catch (error) {
    if (error instanceof RangeError) {
      continue;
    }
    throw error;
  }
  throw new Error(`Invalid zone accepted: ${name}`);
}
