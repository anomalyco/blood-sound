// Exercise the same read and write callbacks that run inside IndexedDB transactions.
import assert from "node:assert/strict";
import { Store } from "./web/js/record_store.js";

const meta = { id: "take", frames: 6 };
const rows = [];
const writes = [];
Store.all = (id) => id;
Store.run = async (mode, work) => {
  if (mode === "readonly") return work(null, { getAll: () => rows });
  const tx = {};
  work({ put: (m) => { tx.meta = m; } }, { put: (p) => { tx.part = p; } });
  writes.push(tx);
};

const chunks = [new Uint8Array(6), new Uint8Array(6), new Uint8Array(6)];
for (const [seq, bytes] of chunks.entries()) {
  const m = { id: meta.id, frames: 2 * (seq + 1) };
  await Store.part(m, seq, bytes);
  assert.deepEqual(writes[seq], { meta: m, part: { rec: m.id, seq, bytes } });
}

assert.equal(await Store.parts(meta), null);
rows.push(writes[0].part, writes[2].part);
assert.equal(await Store.parts(meta), null);
assert.equal(await Store.parts({ ...meta, frames: 4 }), null, "matching length cannot hide a gap");
rows.splice(1, 0, writes[1].part);
assert.deepEqual(await Store.parts(meta), chunks);
assert.equal(await Store.parts({ ...meta, frames: 0 }), null, "stale metadata must not discard audio");
rows.pop();
assert.equal(await Store.parts(meta), null, "missing final chunk");
rows.push({ seq: 2, bytes: new Uint8Array(3) });
assert.equal((await Store.parts({ ...meta, frames: 5 })).length, 3);
console.log("record_store_test: ok");
