function check(value) {
  if (!value) {
    throw new Error("unexpected RegExp.compile result");
  }
}

function rejects(kind, fn) {
  try {
    fn();
  } catch (error) {
    if (error instanceof kind) {
      return;
    }
    throw error;
  }
  throw new Error("unexpected compile success");
}

function literal() {
  return /x/g;
}

const a = literal();
const b = literal();
a.lastIndex = 2;
check(a.compile("y", "i") === a);
check(a.source === "y" && a.flags === "i" && a.lastIndex === 0 && a.test("Y"));
check(b.source === "x" && b.global && !b.test("Y"));
const other = /z/gi;
other.lastIndex = 1;
Object.defineProperty(other, "source", {
  get() {
    throw new Error("source");
  }
});
Object.defineProperty(other, "flags", {
  get() {
    throw new Error("flags");
  }
});
check(a.compile(other) === a && a.source === "z" && a.flags === "gi");
check(a.lastIndex === 0 && other.lastIndex === 1);
a.lastIndex = 3;
rejects(TypeError, () => a.compile(other, ""));
rejects(TypeError, () => a.compile.call({}, "x"));
rejects(SyntaxError, () => a.compile("["));
rejects(SyntaxError, () => a.compile("b", "ii"));
check(a.source === "z" && a.lastIndex === 3);
check(a.compile() === a && a.source === "(?:)" && a.flags === "" && a.lastIndex === 0);
check(a.compile.length === 2 && a.compile.name === "compile");
const locked = /old/g;
Object.defineProperty(locked, "lastIndex", { writable: false });
rejects(TypeError, () => locked.compile("new"));
check(locked.source === "new");
