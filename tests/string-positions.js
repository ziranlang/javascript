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
