function descriptor() {
  return arguments;
}

function define(field, value) {
  const target = {};
  Object.prototype[field] = value;
  try {
    Object.defineProperty(target, "p", descriptor());
    return target;
  } finally {
    delete Object.prototype[field];
  }
}

if (define("value", 42).p !== 42) {
  throw new Error("inherited value");
}
const writable = define("writable", true);
writable.p = 7;
if (writable.p !== 7) {
  throw new Error("inherited writable");
}
if (define("get", () => 12).p !== 12) {
  throw new Error("inherited getter");
}
let written;
const setter = define("set", (value) => {
  written = value;
});
setter.p = 23;
if (written !== 23) {
  throw new Error("inherited setter");
}

// A genuinely mixed descriptor must still throw, even on first use of TypeError.
Object.prototype.value = 1;
let caught;
try {
  Object.defineProperty({}, "p", {
    get() {
      return 2;
    }
  });
} catch (error) {
  caught = error;
} finally {
  delete Object.prototype.value;
}
if (!(caught instanceof TypeError)) {
  throw new Error("mixed descriptor");
}
