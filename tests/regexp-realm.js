import { createRealm } from "ziran";

function rejects(ErrorType, operation) {
  try {
    operation();
  } catch (error) {
    if (error.constructor === ErrorType) {
      return;
    }
    throw error;
  }
  throw new Error("RegExp accepted an incompatible receiver");
}

export function main() {
  const other = createRealm();
  const local = /local/;
  const foreign = new other.RegExp("foreign");
  const compile = RegExp.prototype.compile;
  const remote = other.RegExp.prototype.compile;
  rejects(TypeError, () => compile.call(foreign));
  rejects(other.TypeError, () => remote.call(local));
  const child = new (class extends RegExp {})("child");
  Object.setPrototypeOf(child, RegExp.prototype);
  rejects(TypeError, () => compile.call(child));
  Object.setPrototypeOf(local, null);
  if (compile.call(local, foreign) !== local || remote.call(foreign, "a") !== foreign) {
    throw new Error("failed to preserve the original RegExp owner");
  }
  rejects(other.TypeError, () => remote.call(local));

  /(x)/.exec("xyz");
  remote.call(foreign, "(ab)");
  foreign.exec("zab");
  if (RegExp.$1 !== "x" || other.RegExp.$1 !== "ab") {
    throw new Error("RegExp match state crossed realms");
  }
  const getter = Object.getOwnPropertyDescriptor(other.RegExp, "$1").get;
  rejects(other.TypeError, () => getter.call(RegExp));
  rejects(TypeError, () => Reflect.set(RegExp, "input", "", other.RegExp));
  child.exec("child");
  rejects(TypeError, () => RegExp.lastMatch);
  /ok/.exec("ok");
  if (RegExp.lastMatch !== "ok") {
    throw new Error("match state did not recover");
  }
}
