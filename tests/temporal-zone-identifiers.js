// Preserve the spelling of the matched Zone or Link, even on cache hits.
for (const id of [
  "US/Pacific",
  "Asia/Calcutta",
  "America/Argentina/Buenos_Aires",
  "America/Coyhaique",
  "Etc/GMT+1",
  "UTC"
]) {
  for (const spelling of [id.toUpperCase(), id.toLowerCase(), id]) {
    if (new Temporal.ZonedDateTime(0n, spelling).timeZoneId !== id) {
      throw new Error(`Wrong spelling for ${spelling}`);
    }
  }
}
if (new Temporal.ZonedDateTime(0n, "eTc/gMt+1").timeZoneId !== "Etc/GMT+1") {
  throw new Error("Mixed-case zone");
}
// A shared TZif file does not imply a shared primary identifier.
for (const [a, b, same] of [
  ["US/Pacific", "America/Los_Angeles", true],
  ["Europe/Bratislava", "Europe/Prague", false],
  ["Atlantic/Jan_Mayen", "Europe/Oslo", false],
  ["Atlantic/Jan_Mayen", "Arctic/Longyearbyen", true],
  ["Etc/GMT", "UTC", true],
  ["Etc/UTC", "+00:00", false],
  ["+00:00", "-00:00", true]
]) {
  const value = new Temporal.ZonedDateTime(0n, a);
  const other = value.withTimeZone(b);
  if (value.equals(other) !== same || other.equals(value) !== same) {
    throw new Error(`Zone equality for ${a} and ${b}`);
  }
}
for (const id of ["Factory", "localtime", "posixrules", "Etc/Unknown", "Etc/GMT+01"]) {
  try {
    new Temporal.ZonedDateTime(0n, id);
  } catch (error) {
    if (error instanceof RangeError) {
      continue;
    }
    throw error;
  }
  throw new Error(`Accepted ${id}`);
}
