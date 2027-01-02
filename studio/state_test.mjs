// Verify EMPTY_CATALOG keys and full 20/20 NATURAL parity with ModPreset in pkg/sounds/voice/.
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

Object.defineProperty(globalThis, "navigator", {
  value: { userAgent: "node", platform: "linux", maxTouchPoints: 0 },
  configurable: true,
});
globalThis.window = { matchMedia: () => ({ matches: false }) };

const { EMPTY_CATALOG, NATURAL } = await import("./web/js/state.js");

const here = path.dirname(fileURLToPath(import.meta.url));
const vfxPath = path.resolve(here, "../pkg/sounds/voice/vocal_fx_layers.blood");
const src = fs.readFileSync(vfxPath, "utf8");
const start = src.indexOf("pub fn ModPreset.name(");
const end = src.indexOf("\n}", start);
assert.ok(start >= 0 && end > start, "ModPreset.name block found");
const ids = [...src.slice(start, end).matchAll(/=>\s*"([a-z0-9_]+)"/g)].map((m) => m[1]);

assert.equal(ids.length, 20, "expected 20 ModPreset IDs in vocal_fx_layers.blood");
assert.deepEqual(Object.keys(NATURAL).sort(), [...ids].sort(), "NATURAL must match all 20 ModPresets");

for (const id of ids) {
  const n = NATURAL[id];
  assert.ok(n.by === "strength" || n.by === "shift", `${id}: valid by`);
  assert.ok(Number.isFinite(n.amount) && n.amount >= 0 && n.amount <= 1, `${id}: valid amount`);
  assert.ok(Number.isFinite(n.strength) && n.strength >= 0 && n.strength <= 1, `${id}: valid strength`);
  assert.ok(Number.isFinite(n.semitones) && Number.isFinite(n.formant), `${id}: finite shifts`);
}

for (const id of ["deeper", "brighter", "octave_down"]) {
  assert.equal(NATURAL[id].by, "shift", `${id} uses shift`);
}
for (const id of [
  "choir_stack", "formant_dark", "formant_bright", "cassette_demo", "octave_shimmer",
  "intimate_air", "velvet_double", "cathedral_vox", "tape_crooner", "ghost_harmony",
]) {
  assert.equal(NATURAL[id].by, "strength", `${id} uses strength blend`);
  assert.equal(NATURAL[id].strength, 1, `${id} defaults to 1.0 strength`);
  assert.equal(NATURAL[id].amount, 1, `${id} defaults to 1.0 amount`);
}

for (const k of [
  "moods", "drum_kits", "clean_presets", "mod_presets", "drum_pieces", "instruments",
  "fx_racks", "measured_irs", "voice_personas", "voice_packs",
]) {
  assert.ok(Array.isArray(EMPTY_CATALOG[k]) && EMPTY_CATALOG[k].length === 0, `EMPTY_CATALOG.${k}`);
}

console.log("state_test: ok (20/20 ModPreset NATURAL entries)");
