// Construct values directly so parsing cannot affect stringify coverage.
function wrap(leaf, count, object) {
  let value = leaf;
  for (let i = 0; i < count; i++) {
    value = object ? { a: value } : [value];
  }
  return value;
}

function check(label, value, replacer, gap) {
  try {
    const text = JSON.stringify(value, replacer, gap);
    console.log(label + " " + (gap ? text.length : text));
  } catch (error) {
    console.log(label + " " + error.name);
  }
}

for (const object of [false, true]) {
  const prefix = object ? "object" : "array";
  for (const n of [511, 512, 513]) {
    const name = prefix + n;
    check(name + "-scalar", wrap(7, n, object));
    check(name + "-null", wrap(null, n, object));
    check(name + "-text", wrap('a\n"', n, object));
    check(name + "-emptyList", wrap([], n, object));
    check(name + "-emptyRecord", wrap({}, n, object));
  }
  check(
    prefix + "-converted",
    wrap(
      {
        toJSON() {
          return 7;
        }
      },
      512,
      object
    )
  );
  check(prefix + "-replaced", wrap(7, 512, object), (key, value) =>
    value === 7 ? [] : value
  );
  check(prefix + "-identity", wrap(7, 512, object), (key, value) => value);
  for (const n of [511, 512]) {
    const root = object ? {} : [];
    root[object ? "a" : 0] = wrap(root, n - 1, object);
    check(prefix + n + "-cycle", root);
  }
}
const shared = {};
check("shared", wrap([shared, shared], 510, false));
check("pretty", wrap([], 512, true), undefined, 1);
