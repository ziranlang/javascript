function rejectsBigInt(position) {
  try {
    "abc".indexOf("b", position);
  } catch (error) {
    if (error instanceof TypeError) return;
    throw error;
  }
  throw new Error("BigInt position accepted");
}
rejectsBigInt(1n);
rejectsBigInt(Object(1n));
rejectsBigInt({ [Symbol.toPrimitive](hint) {
  if (hint !== "number") throw new Error("wrong conversion hint");
  return 1n;
} });
if ("abc".indexOf("b", "1", 2n) !== 1) throw new Error("extra argument");
if ("abc".slice("1", "2") !== "b") throw new Error("range conversion");

const unused = { toString() { throw new Error("unnecessary filler conversion"); } };
if ("abc".padStart("3", unused) !== "abc" ||
    "abc".padEnd(3.9, unused) !== "abc" ||
    "abc".padEnd(NaN, unused) !== "abc" ||
    "😀".padStart(2, unused) !== "😀") throw new Error("unchanged padding");
if ("abc".padEnd("5", { toString() { return "xy"; } }) !== "abcxy") {
  throw new Error("necessary filler conversion");
}
const symbolic = { [Symbol.toPrimitive](hint) {
  if (hint !== "string") throw new Error("wrong text hint");
  return Symbol();
} };
let caught = 0;
try { "abc".includes(symbolic); } catch (error) {
  if (error instanceof TypeError) caught++;
}
try { "abc".padEnd(5, symbolic); } catch (error) {
  if (error instanceof TypeError) caught++;
}
if (caught !== 2) throw new Error("symbolic text accepted");
