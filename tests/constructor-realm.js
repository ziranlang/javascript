import { createRealm } from "ziran";

export function main() {
  const other = createRealm();
  const Target = new other.Function();
  const expected = other.Date.prototype;
  other.Date = null;
  Target.prototype = 1;
  if (Object.getPrototypeOf(Reflect.construct(Date, [], Target)) !== expected) {
    throw new Error("foreign intrinsic lost after global replacement");
  }
  const explicit = {};
  Target.prototype = explicit;
  if (Object.getPrototypeOf(Reflect.construct(Date, [], Target)) !== explicit) {
    throw new Error("explicit prototype ignored");
  }
  const items = [1, 2];
  items[Symbol.iterator] = undefined;
  const result = Int32Array.from(items, (value, index) => {
    if (index === 0) {
      items[1] = 3;
    }
    return value;
  });
  if (result[1] !== 3) {
    throw new Error("array-like source read too early");
  }
}
