// Functions with a receiver, rest parameters or `arguments`, called often enough
// to run in their repeated form. The output equals Node's.
const seen = [];
const note = (...values) => seen.push(values.map(String).join(","));

const object = {
  base: 10,
  add(a, b) {
    return this.base + a + (b === undefined ? 100 : b);
  },
  rest(first, ...others) {
    return `${this.base}:${first}:${others.length}:${others.join("+")}`;
  },
  all() {
    return `${this.base}:${arguments.length}:${[...arguments].join("+")}`;
  },
  fail(at) {
    if (at % 7 === 3) {
      throw new TypeError(`at ${at} of ${this.base}`);
    }
    return at;
  },
  deep(n) {
    return n ? this.deep(n - 1) + 1 : this.base;
  },
  many(a, b, c, d, e, f, g, h, i, j) {
    return this.base + a + b + c + d + e + f + g + h + i + j;
  },
  swap(a, b) {
    [a, b] = [b, a];
    return () => `${this.base}${a}${b}`;
  },
  *count(n) {
    for (let i = 0; i < n; i++) {
      yield this.base + i;
    }
  },
  async later(n) {
    await null;
    return this.base + n;
  }
};

function receiver() {
  "use strict";
  return this === undefined ? "none" : typeof this;
}

function rest(...values) {
  return values.length ? values.reduce((a, b) => a + b, 0) : -1;
}

function sum() {
  let total = 0;
  for (const value of arguments) {
    total += value;
  }
  return total;
}

class Point {
  constructor(x, ...more) {
    this.x = x;
    this.more = more;
  }
  get size() {
    return this.x + this.more.length;
  }
  moved(by = 1) {
    return new Point(this.x + by, ...this.more);
  }
}

function caught(i) {
  try {
    return object.fail(i);
  } catch (error) {
    return `${error.name} ${error.message}`;
  }
}

let total = 0;
for (let i = 0; i < 300; i++) {
  const values = [
    object.add(i),
    object.add(i, 2),
    object.add(i, 2, 3),
    object.rest(),
    object.rest(i),
    object.rest(i, 1, 2),
    object.rest(i, 1, 2, 3, 4, 5, 6, 7, 8, 9),
    object.all(),
    object.all(i, "x"),
    object.many(1, 2, 3, 4, 5, 6, 7, 8, 9, i),
    object.swap(i, "s")(),
    object.deep(i % 5),
    caught(i),
    receiver(),
    receiver.call(5),
    rest(),
    rest(i, 1, 2),
    sum(i, 1, 2),
    new Point(i, 1, 2).moved().size,
    [...object.count(i % 3)].join("/")
  ];
  total += String(values).length;
  if (i % 60 === 3) {
    note(...values);
  }
}
note(total);

// Each name of `typeof` against each kind of value.
const kinds = [
  undefined,
  null,
  0,
  NaN,
  1n,
  "",
  "text",
  true,
  Symbol("s"),
  {},
  [],
  () => 1,
  Point,
  object.add,
  new Date(0),
  /x/,
  new Map(),
  new Uint8Array(1),
  new Number(1),
  Object("s"),
  Math.max,
  new Proxy(() => 1, {})
];
for (let i = 0; i < 40; i++) {
  const names = kinds.map((value) =>
    [
      typeof value === "number" && "number",
      typeof value === "boolean" && "boolean",
      typeof value === "string" && "string",
      typeof value === "function" && "function",
      typeof value != "function" ? "other" : "callable",
      typeof value == "object" && "object",
      typeof value === "undefined" && "undefined",
      typeof value === "bigint" && "bigint",
      typeof value === "symbol" && "symbol"
    ]
      .filter(Boolean)
      .join(" ")
  );
  if (i % 39 === 0) {
    note(...names);
  }
}
note(typeof missing === "function", typeof missing !== "number");

// A thrown error leaves the caller as it was, at any depth.
let depth = 0;
const nested = {
  go(n) {
    depth++;
    if (!n) {
      throw new RangeError("bottom");
    }
    return this.go(n - 1);
  }
};
for (let i = 0; i < 50; i++) {
  try {
    nested.go(i);
  } catch (error) {
    total += error.message.length;
  }
}
note(depth, total);

const waits = [];
for (let i = 0; i < 50; i++) {
  waits.push(object.later(i));
}
Promise.all(waits).then((values) => {
  note(values.reduce((a, b) => a + b, 0));
  console.log(seen.join("\n"));
});
