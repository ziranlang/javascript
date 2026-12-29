// Preserve the optimized literal case here. Prototype reflection in the other
// compile tests already disables it for every literal in the program.
const pattern = /x/g;
pattern.lastIndex = 2;
pattern.compile("y", "i");
if (!pattern.test("Y") || pattern.test("x") || pattern.lastIndex !== 0) {
  throw new Error("test used the original matcher");
}
if (
  pattern.exec("Y")[0] !== "Y" ||
  "xY".search(pattern) !== 1 ||
  "y".match(pattern)[0] !== "y"
) {
  throw new Error("search used the original matcher");
}
