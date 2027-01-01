// Zero-dependency regression test for studio/web/js/doc_cache.js (runs in Node and Bun).
import assert from "node:assert/strict";
import {
  MAX_DOCS,
  clearDocs,
  createDocLoader,
  projectDocUrls,
  pruneDocs,
  touchDoc,
  trimDocs,
} from "./web/js/doc_cache.js";

function deferred() {
  let resolve;
  let reject;
  const promise = new Promise((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

const flush = () => new Promise((resolve) => setImmediate(resolve));

function makeLoader(cache, maxEntries = MAX_DOCS, opts = {}) {
  let commits = 0;
  const queue = [];
  const doc = createDocLoader(cache, {
    maxEntries,
    now: opts.now,
    retryMs: opts.retryMs,
    fetchDoc: () => {
      const next = queue.shift();
      assert.ok(next, "unexpected fetchDoc call");
      return next;
    },
    onCommit: () => {
      commits++;
    },
  });
  function load(url, stamp, fetchPromise) {
    if (fetchPromise) queue.push(fetchPromise);
    const value = doc(url, stamp);
    return { entry: cache.get(url), value };
  }
  return { load, getCommits: () => commits, pendingFetches: () => queue.length };
}

const toUrl = (rel) => `/media/p1/${rel}`;

// 1. pruneDocs evicts retired take and track URLs and nulls their marks.
{
  const cache = new Map();
  const livePaths = [
    "takes/t1.analysis.v2.json",
    "takes/t1.peaks.json",
    "takes/t1.prosody.v2.json",
    "ideas/i1/tr1.peaks.json",
    "ideas/i1/tr1.notes.json",
  ];
  const retiredPaths = [
    "takes/t1.analysis.v1.json",
    "takes/t1.prosody.v1.json",
    "takes/deleted.peaks.json",
    "ideas/i1/old.peaks.json",
    "ideas/i1/old.notes.json",
  ];
  const entries = new Map();
  for (const rel of [...livePaths, ...retiredPaths]) {
    const entry = { value: { rel }, mark: {} };
    entries.set(rel, entry);
    cache.set(toUrl(rel), entry);
  }
  const project = {
    takes: [
      {
        analysis: "takes/t1.analysis.v2.json",
        peaks: "takes/t1.peaks.json",
        prosody: "takes/t1.prosody.v2.json",
      },
      null,
    ],
    ideas: [
      {
        tracks: [
          { peaks: "ideas/i1/tr1.peaks.json", notes: "ideas/i1/tr1.notes.json" },
          { peaks: "", notes: null },
        ],
      },
    ],
  };
  assert.equal(projectDocUrls(project, toUrl).size, livePaths.length);
  const evicted = pruneDocs(cache, project, toUrl, MAX_DOCS);
  assert.equal(evicted, retiredPaths.length);
  assert.equal(cache.size, livePaths.length);
  for (const rel of livePaths) {
    assert.equal(cache.get(toUrl(rel)), entries.get(rel));
    assert.notEqual(entries.get(rel).mark, null);
  }
  for (const rel of retiredPaths) {
    assert.equal(cache.has(toUrl(rel)), false);
    assert.equal(entries.get(rel).mark, null);
  }
}

// 2. 256-entry LRU eviction, touchDoc promotion, pruneDocs cap, and clearDocs.
{
  assert.equal(MAX_DOCS, 256);
  const cache = new Map();
  const first = { value: 0, mark: {} };
  const second = { value: 1, mark: {} };
  cache.set("/d/0", first);
  cache.set("/d/1", second);
  for (let i = 2; i < MAX_DOCS; i++) {
    cache.set(`/d/${i}`, { value: i, mark: {} });
  }
  trimDocs(cache);
  assert.equal(cache.size, MAX_DOCS);

  // Touch /d/0 so /d/1 becomes the least-recently-used entry.
  touchDoc(cache, "/d/0", first);
  cache.set("/d/256", { value: 256, mark: {} });
  trimDocs(cache);
  assert.equal(cache.size, MAX_DOCS);
  assert.equal(cache.has("/d/0"), true);
  assert.notEqual(first.mark, null);
  assert.equal(cache.has("/d/1"), false);
  assert.equal(second.mark, null);
  assert.equal(cache.has("/d/256"), true);

  // pruneDocs enforces maxEntries even when every entry is still referenced.
  const allLive = { takes: [...cache.keys()].map((u) => ({ peaks: u })) };
  const dropped = pruneDocs(cache, allLive, (rel) => rel, 250);
  assert.equal(dropped, 6);
  assert.equal(cache.size, 250);
  assert.equal(cache.has("/d/2"), false);
  assert.equal(cache.has("/d/0"), true);

  clearDocs(cache);
  assert.equal(cache.size, 0);
  assert.equal(first.mark, null);
}

// 3. Stale in-flight fetch completion after pruneDocs, LRU trimDocs, and clearDocs.
{
  const cache = new Map();
  const loader = makeLoader(cache, 2);

  // 3a. Evicted by pruneDocs.
  const dPrune = deferred();
  const rPrune = loader.load(toUrl("takes/old.json"), "s1", dPrune.promise);
  pruneDocs(cache, { takes: [], ideas: [] }, toUrl, 2);
  assert.equal(rPrune.entry.mark, null);
  dPrune.resolve({ stale: true });
  await flush();
  assert.equal(rPrune.entry.value, undefined);
  assert.equal(cache.has(toUrl("takes/old.json")), false);

  // 3b. Evicted by LRU trimDocs.
  const dLru = deferred();
  const rLru = loader.load("/u/a", "s1", dLru.promise);
  const dB = deferred();
  const dC = deferred();
  loader.load("/u/b", "s1", dB.promise);
  loader.load("/u/c", "s1", dC.promise);
  assert.equal(cache.has("/u/a"), false);
  assert.equal(rLru.entry.mark, null);
  dLru.resolve({ stale: "a" });
  await flush();
  assert.equal(rLru.entry.value, undefined);

  // 3c. Evicted by clearDocs.
  clearDocs(cache);
  dB.resolve({ stale: "b" });
  dC.resolve({ stale: "c" });
  await flush();
  assert.equal(cache.size, 0);
  assert.equal(loader.getCommits(), 0);
  assert.equal(loader.pendingFetches(), 0);
}

// 4. Same-URL reinsertion after eviction and same-URL stamp refresh.
{
  const cache = new Map();
  const loader = makeLoader(cache, MAX_DOCS);
  const url = toUrl("takes/t1.prosody.json");

  const d1 = deferred();
  const r1 = loader.load(url, "v1", d1.promise);
  pruneDocs(cache, { takes: [], ideas: [] }, toUrl, MAX_DOCS);

  // Reinsert the same URL before the first fetch resolves.
  const d2 = deferred();
  const r2 = loader.load(url, "v2", d2.promise);
  assert.notEqual(r1.entry, r2.entry);

  d1.resolve({ rev: 1 });
  await flush();
  assert.equal(cache.get(url), r2.entry);
  assert.equal(r2.entry.value, undefined);
  assert.equal(loader.getCommits(), 0);

  d2.resolve({ rev: 2 });
  await flush();
  assert.deepEqual(cache.get(url).value, { rev: 2 });
  assert.equal(loader.getCommits(), 1);

  // Same-URL stamp refresh while an earlier refresh is still in flight.
  const d3 = deferred();
  const r3 = loader.load(url, "v3", d3.promise);
  const d4 = deferred();
  const r4 = loader.load(url, "v4", d4.promise);
  assert.equal(r3.entry, r4.entry);
  d3.resolve({ rev: 3 });
  await flush();
  assert.deepEqual(cache.get(url).value, { rev: 2 });
  assert.equal(loader.getCommits(), 1);
  d4.resolve({ rev: 4 });
  await flush();
  assert.deepEqual(cache.get(url).value, { rev: 4 });
  assert.equal(loader.getCommits(), 2);
  assert.equal(loader.pendingFetches(), 0);
}

// 5. Failed fetch records retry backoff and refetches once the window passes.
{
  let clock = 1000;
  const cache = new Map();
  const loader = makeLoader(cache, MAX_DOCS, { now: () => clock, retryMs: 8000 });
  const url = toUrl("takes/t2.peaks.json");

  assert.equal(loader.load("", "v1").value, null);
  const dFail = deferred();
  assert.equal(loader.load(url, "v1", dFail.promise).value, undefined);
  dFail.reject(new Error("boom"));
  await flush();
  assert.equal(cache.get(url).value, null);
  assert.equal(cache.get(url).retry, 9000);

  // Within backoff window: returns cached null without starting a new fetch.
  clock = 5000;
  assert.equal(loader.load(url, "v1").value, null);

  // Past backoff window: retries and commits the recovered value.
  clock = 9001;
  const dOk = deferred();
  assert.equal(loader.load(url, "v1", dOk.promise).value, null);
  dOk.resolve({ ok: true });
  await flush();
  assert.deepEqual(cache.get(url).value, { ok: true });
  assert.equal(cache.get(url).retry, 0);
}

console.log("doc_cache_test: ok");
