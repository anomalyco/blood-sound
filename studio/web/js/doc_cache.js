/* Bounded, project-scoped cache helpers for parsed JSON sidecar documents. */

export const MAX_DOCS = 256;

const asList = (v) => (Array.isArray(v) ? v : []);

// Marks an entry dead so any in-flight fetch for it is ignored on completion.
function dropEntry(cache, url, entry) {
  if (entry) entry.mark = null;
  cache.delete(url);
}

// Moves an existing entry to the most-recently-used end of the Map.
export function touchDoc(cache, url, entry) {
  cache.delete(url);
  cache.set(url, entry);
}

// Evicts least-recently-used entries until cache.size <= maxEntries.
export function trimDocs(cache, maxEntries = MAX_DOCS) {
  const cap = Math.max(0, maxEntries | 0);
  while (cache.size > cap) {
    const oldest = cache.keys().next().value;
    dropEntry(cache, oldest, cache.get(oldest));
  }
}

// Clears the entire cache and invalidates all in-flight fetches.
export function clearDocs(cache) {
  for (const entry of cache.values()) {
    if (entry) entry.mark = null;
  }
  cache.clear();
}

// Collects every sidecar document URL currently referenced by a project.
export function projectDocUrls(project, toUrl) {
  const live = new Set();
  if (!project || typeof toUrl !== "function") return live;
  const keep = (rel) => {
    if (typeof rel !== "string" || !rel) return;
    const url = toUrl(rel);
    if (url) live.add(url);
  };
  for (const t of asList(project.takes)) {
    if (!t) continue;
    keep(t.analysis);
    keep(t.peaks);
    keep(t.prosody);
  }
  for (const idea of asList(project.ideas)) {
    if (!idea) continue;
    for (const tr of asList(idea.tracks)) {
      if (!tr) continue;
      keep(tr.peaks);
      keep(tr.notes);
    }
  }
  return live;
}

// Evicts superseded or deleted project sidecar URLs (e.g. retired prosody/analysis
// revisions after repeated edits in one song) and enforces the maxEntries cap.
export function pruneDocs(cache, project, toUrl, maxEntries = MAX_DOCS) {
  const live = projectDocUrls(project, toUrl);
  let evicted = 0;
  for (const [url, entry] of [...cache.entries()]) {
    if (!live.has(url)) {
      dropEntry(cache, url, entry);
      evicted++;
    }
  }
  const before = cache.size;
  trimDocs(cache, maxEntries);
  return evicted + (before - cache.size);
}

// Builds a stale-safe, LRU-bounded loader backed by `cache`.
// Returns what is known now: undefined while loading, null when missing or failed.
export function createDocLoader(cache, {
  fetchDoc,
  onCommit,
  maxEntries = MAX_DOCS,
  retryMs = 8000,
  now = Date.now,
}) {
  return function doc(url, stamp) {
    if (!url) return null;
    let e = cache.get(url);
    if (e && e.stamp === stamp && !(e.retry && now() > e.retry)) {
      touchDoc(cache, url, e);
      return e.value;
    }
    if (!e) {
      e = { value: undefined };
      cache.set(url, e);
      trimDocs(cache, maxEntries);
    } else {
      touchDoc(cache, url, e);
    }
    e.stamp = stamp;
    e.retry = 0;
    const mark = (e.mark = {});
    Promise.resolve().then(() => fetchDoc(url)).catch(() => {
      if (e.mark === mark) e.retry = now() + retryMs;
      return e.value === undefined ? null : e.value;
    }).then((value) => {
      if (e.mark !== mark || cache.get(url) !== e) return;
      e.value = value;
      if (onCommit) onCommit(url, value);
    });
    return e.value;
  };
}
