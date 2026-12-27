const namespace = Temporal;
const root = globalThis;
const descriptor = Object.getOwnPropertyDescriptor(root, "Temporal");
if (
  descriptor.value !== namespace ||
  !descriptor.writable ||
  descriptor.enumerable ||
  !descriptor.configurable
) {
  throw new Error("Unexpected Temporal descriptor");
}
root.Temporal = 42;
if (Temporal !== 42 || globalThis.Temporal !== 42) {
  throw new Error("Temporal replacement");
}
if (!delete root.Temporal || Object.hasOwn(globalThis, "Temporal")) {
  throw new Error("Temporal deletion");
}
Object.defineProperty(root, "Temporal", descriptor);
if (Temporal !== namespace) {
  throw new Error("Temporal restoration");
}
