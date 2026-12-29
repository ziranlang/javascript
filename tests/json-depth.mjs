import { execFileSync } from "node:child_process";
import { readFileSync } from "node:fs";
import assert from "node:assert/strict";

const reference = execFileSync(
  process.execPath,
  [new URL("./json-depth.js", import.meta.url).pathname],
  { encoding: "utf8" }
)
  .trimEnd()
  .split("\n");
const actual = readFileSync(0, "utf8").trimEnd().split("\n");
assert.equal(actual.length, reference.length);
let limited = 0;
for (const [index, row] of reference.entries()) {
  const name = row.split(" ")[0];
  const beyond = /513-|512-empty|-replaced$|^pretty$/.test(name);
  if (beyond) {
    assert.ok(
      (name === "pretty" && Number(row.split(" ")[1]) > 260000) ||
        row.startsWith(name + " [") ||
        row.startsWith(name + " {"),
      name
    );
    limited++;
  }
  const expected = beyond ? name + " RangeError" : row;
  assert.ok(
    actual[index] === expected,
    `${name}: got ${actual[index].slice(0, 60)}, expected ${expected.slice(0, 60)}`
  );
}
console.log(
  reference.length - limited,
  "Node matches and",
  limited,
  "local container limits verified"
);
