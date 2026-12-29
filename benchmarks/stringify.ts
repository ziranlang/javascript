import { monotonicMilliseconds } from "../../time/clock.c";

function measure(label: string, value: any, count: number, callback: boolean) {
  const identity = (key: string, item: any) => item;
  for (let trial = -1; trial < 5; trial++) {
    let size = 0;
    const start = monotonicMilliseconds();
    for (let i = 0; i < count; i++) {
      const text = callback ? JSON.stringify(value, identity) : JSON.stringify(value);
      size += text.length;
    }
    const elapsed = monotonicMilliseconds() - start;
    if (size !== count * JSON.stringify(value).length) {
      throw "length";
    }
    if (trial >= 0) {
      console.log(label, (elapsed * 1000000) / count);
    }
  }
  console.log(JSON.stringify(value));
}

const record = { id: 42, name: "North", active: true, tags: ["A", "B"] };
const rows = [];
for (let i = 0; i < 128; i++) {
  rows.push({ id: i, name: 'a\n"b', items: [true, null, i] });
}
let deep: any = 7;
for (let i = 0; i < 512; i++) {
  deep = [deep];
}
measure("small", record, 4000, false);
measure("rows", rows, 32, false);
measure("replacer", record, 1000, true);
measure("depth", deep, 32, false);
