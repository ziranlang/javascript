# JavaScript JSON serialization at the depth boundary

Run from the SDK root. The test constructs every input directly. It compares
25 outputs and exceptions with Node, including cycles at levels 511 and 512.
For 17 cases Node successfully writes more than 512 containers on one path.
The test checks the adapter's own `RangeError` in those cases. The same
image produced identical results on Linux ZX and the web runtime under Node.
The two cycles at 512 were the only changes relative to `2ab8c40`.

```sh
./ziran build modules/javascript/tests/json-depth.js -o "$TMPDIR/depth.zx"
./ziran run "$TMPDIR/depth.zx" > "$TMPDIR/depth.out"
node modules/javascript/tests/json-depth.mjs < "$TMPDIR/depth.out"
./ziran build modules/javascript/benchmarks/stringify.ts -o "$TMPDIR/write.zx"
./ziran run "$TMPDIR/write.zx"
```

The benchmark constructs the values before timing. Each timed loop calls
`JSON.stringify` and accumulates output lengths. It does no parsing. Run the
baseline and changed images on the same Linux ZX runner in before, after,
after, before order. Each run warms up once and records five batches using
the monotonic millisecond clock. The table gives median microseconds per
write over ten batches per version. Full compact outputs compared equal.

| Input | Writes per batch | Before | After |
|---|---:|---:|---:|
| Small record | 4000 | 3.25 | 3.25 |
| 128 records with escapes and arrays | 32 | 343.75 | 343.75 |
| Small record with identity replacer | 1000 | 7 | 7 |
| 512 arrays around a number | 32 | 156.25 | 156.25 |

These short runs cannot resolve changes below a clock tick per batch. The
fix changes exception precedence and adds no allocation. It makes no speed
claim. No browser or web timings, error-path timings or heap measurements
were taken. The 512-container limit still differs from Node. The portable
reader separately counts pending nonempty containers.
