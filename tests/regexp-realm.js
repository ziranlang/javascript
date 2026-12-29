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
  throw new Error("RegExp.compile accepted an incompatible receiver");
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
}
