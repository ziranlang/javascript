function rejectsBigInt(operation) {
  try {
    operation();
  } catch (error) {
    if (error instanceof TypeError) {
      return;
    }
    throw error;
  }
  throw new Error("accepted BigInt index or length");
}

for (const position of [
  Object(1n),
  {
    [Symbol.toPrimitive](hint) {
      if (hint !== "number") {
        throw new Error("wrong conversion hint");
      }
      return 1n;
    }
  }
]) {
  rejectsBigInt(() => [1].at(position));
  rejectsBigInt(() => [1].includes(1, position));
  rejectsBigInt(() => [1].indexOf(1, position));
  rejectsBigInt(() => [1].lastIndexOf(1, position));
  rejectsBigInt(() => [].find.call({ length: position }, () => true));
  if ([].includes(1, position)) {
    throw new Error("empty search");
  }
}
let calls = 0;
const index = {
  valueOf() {
    calls++;
    return "-1.5";
  }
};
if ([1, 2].at(index) !== 2 || calls !== 1) {
  throw new Error("index conversion");
}
