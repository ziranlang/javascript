const descriptor = Object.getOwnPropertyDescriptor(Error.prototype, "stack");
const error = new Error("trace");
if (typeof descriptor.get.call(error) !== "string") {
  throw Error("missing trace");
}
const child = Object.create(Error.prototype);
descriptor.set.call(child, "first");
descriptor.set.call(child, "second");
if (child.stack !== "second" || !Object.hasOwn(child, "stack")) {
  throw Error("lost write");
}

function refuses(target, value) {
  try {
    descriptor.set.call(target, value);
  } catch (error) {
    if (error instanceof TypeError) {
      return;
    }
    throw error;
  }
  throw Error("unexpected write");
}

refuses(Object.freeze(child), "changed");
refuses(Object.freeze({}), "new");
refuses(Error.prototype, "new");
refuses({}, 42);
console.log("PASS error stack");
