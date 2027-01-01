// Takes stay in this browser until the studio confirms them with a 201.
export const Store = {
  opening: null,
  open() {
    if (!this.opening) this.opening = new Promise((ok, bad) => {
      const q = indexedDB.open("sounds-studio", 1);
      q.onupgradeneeded = () => {
        q.result.createObjectStore("recs", { keyPath: "id" });
        q.result.createObjectStore("parts", { keyPath: ["rec", "seq"] });
      };
      q.onsuccess = () => ok(q.result);
      q.onerror = () => bad(q.error);
    });
    return this.opening;
  },
  async run(mode, work) {
    const disk = await this.open();
    return new Promise((ok, bad) => {
      const tx = disk.transaction(["recs", "parts"], mode), req = work(tx.objectStore("recs"), tx.objectStore("parts"));
      tx.oncomplete = () => ok(req ? req.result : undefined);
      tx.onerror = tx.onabort = () => bad(tx.error);
    });
  },
  all: (id) => IDBKeyRange.bound([id, 0], [id, 1e9]),
  part: (meta, seq, bytes) => Store.run("readwrite", (recs, parts) => {
    parts.put({ rec: meta.id, seq, bytes });
    recs.put(meta);
  }),
  async parts({ id, frames }) {
    const rows = await Store.run("readonly", (recs, parts) => parts.getAll(Store.all(id)));
    // Older drafts can have gaps, or metadata committed without the final PCM chunk.
    let size = 0;
    for (const [index, { seq, bytes }] of rows.entries()) {
      if (seq !== index || !bytes.byteLength || bytes.byteLength % 3) return null;
      size += bytes.byteLength;
    }
    return size === frames * 3 ? rows.map((row) => row.bytes) : null;
  },
  drop: (id) => Store.run("readwrite", (recs, parts) => { recs.delete(id); parts.delete(Store.all(id)); }).catch(() => {})
};
