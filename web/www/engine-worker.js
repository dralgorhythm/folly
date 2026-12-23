// The instrument in a Web Worker: runs the WebAssembly module, keeps a ring buffer (shared with the audio worklet) filled ahead of the sound card,
// fetches the preset library and the wavetable banks it needs, and answers the page's messages.
const MODULE = self.location.search.includes("hr=1") ? "drumboy_hr" : "drumboy";   // ?hr=1: the effects at half the sample rate
importScripts(MODULE + ".js");
importScripts("keep.js");         // Keep: what the player makes, in the browser's storage
importScripts("web-state.js");   // STATE: how many values wb_state gives (made from web/src/WebState.def)

const BLOCK = 128, AHEAD = 1536;   // frames per render call; how far ahead of the sound card the ring is kept
let M = null, hdr = null, ringL = null, ringR = null, cap = 0;
let pL = 0, pR = 0;
const haveBank = new Set();
const loading = new Map();         // bank -> promise
let pumping = false;

const mem = () => M.HEAPU8.buffer;   // (the heap can move when it grows: views are taken fresh)

const badBank = new Set();   // a bank that could not be fetched: asked for once, not on every frame
let bankIndex = null;        // promise: the list of PRISM's card banks (a few KB) is with the module; the banks come one by one, when a sound names them

async function fetchBytes(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error(url + ": " + r.status);
  return new Uint8Array(await r.arrayBuffer());
}

// bytes into the module for the length of one call
function withBytes(bytes, fn) {
  const ptr = M._malloc(bytes.length);
  M.HEAPU8.set(bytes, ptr);
  try { return fn(ptr, bytes.length); } finally { M._free(ptr); }
}

function loadBankIndex() {
  return bankIndex ??= fetchBytes("data/banks/index.bin").then((b) => { if (!withBytes(b, M._wb_banks_index)) throw new Error("the bank index does not read"); });
}

async function fetchBank(b) {
  if (haveBank.has(b)) return;
  if (loading.has(b)) return loading.get(b);
  const p = (async () => {
    const bytes = await fetchBytes("data/banks/" + String(b).padStart(3, "0") + ".bin");
    if (!withBytes(bytes, (ptr, n) => M._wb_bank_add(b, ptr, n))) throw new Error("bank " + b + " does not read");
    haveBank.add(b);
  })();
  loading.set(b, p);
  try { await p; } finally { loading.delete(b); }
}

// The card's samples, as the banks: the list (a few KB) is with the module before a preset is loaded, a sample comes when a sound or a preview names it
const SAMPLES_AT_ONCE = 8;
const samplesComing = new Set();
async function loadSampleIndex(coming) {
  if (!withBytes(await coming, M._wb_samples_index)) throw new Error("the list does not read");
}
const noSample = (e) => postMessage({ ev: "error", msg: "sample: " + e });
async function fetchSample(i) {
  samplesComing.add(i);
  let bytes = new Uint8Array(0);   // (none: the module marks it and does not ask again)
  try { bytes = await fetchBytes("data/samples/" + String(M._wb_sample_file(i)).padStart(3, "0") + ".bin"); } catch (e) { noSample(e); }
  if (!withBytes(bytes, (ptr, n) => M._wb_sample_add(i, ptr, n)) && bytes.length) noSample("number " + i + " does not read");
  samplesComing.delete(i);
}

const noBank = (e) => postMessage({ ev: "error", msg: "wavetable bank: " + e + " (a built-in wave plays)" });

function ints(n, fill) {   // what fill(ptr) wrote of n ints, as many as it returns (all when it returns nothing)
  const p = M._malloc(n * 4), k = fill(p);
  const v = Array.from(new Int32Array(mem(), p, k ?? n));
  M._free(p);
  return v;
}

const presetBanks = (id) => ints(2, (p) => { M._wb_preset_banks(id, p); }).filter((b) => b >= 0);

const fetchSamples = () => Promise.all(ints(SAMPLES_AT_ONCE, (p) => M._wb_missing_samples(p, SAMPLES_AT_ONCE)).filter((i) => !samplesComing.has(i)).map(fetchSample));

// The banks and samples the project or a preview plays that are not here yet
function fetchMissing() {
  fetchSamples();
  for (const b of ints(M._wb_banks_most(), M._wb_missing_banks)) if (!badBank.has(b)) fetchBank(b).catch((e) => { if (!badBank.has(b)) noBank(e); badBank.add(b); });
}

function cstr(s) {
  const bytes = new TextEncoder().encode(s + "\0");
  const p = M._malloc(bytes.length);
  M.HEAPU8.set(bytes, p);
  return p;
}

// The module, compiled as it comes, and how much has come, so the page can say so: on a slow line this is most of the wait. `total` is 0 when the server
// packs the file (it says only the packed size).
async function fetchModule(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error(url + ": " + r.status);
  const total = r.headers.get("content-encoding") ? 0 : +r.headers.get("content-length") || 0;
  let got = 0;
  const counted = r.body.pipeThrough(new TransformStream({ transform(part, out) { got += part.length; postMessage({ ev: "loading", got, total }); out.enqueue(part); } }));
  return WebAssembly.compileStreaming(new Response(counted, { headers: { "content-type": "application/wasm" } }));
}

// each file of a pack (web/tools/make_data.py): u8 name length, name, u16 size, bytes
function* filesOf(buf) {
  for (let o = 0; o < buf.length;) {
    const nl = buf[o++], name = new TextDecoder().decode(buf.subarray(o, o + nl)); o += nl;
    const size = buf[o] | (buf[o + 1] << 8); o += 2;
    yield [name, buf.subarray(o, o + size)]; o += size;
  }
}

function loadKits(buf) {
  for (const [name, bytes] of filesOf(buf)) if (!withBytes(bytes, name === "ALTS.TXT" ? M._wb_kit_alts : M._wb_kit_add)) throw new Error(name + " does not read");
}

function named(name, bytes, fn) {   // a file into the module: its name and its bytes
  const np = cstr(name);
  try { return withBytes(bytes, (ptr, n) => fn(np, ptr, n)); } finally { M._free(np); }
}

// ---- what the player keeps (keep.js)
const giveKept = (name, bytes) => { if (!named(name, bytes, M._wb_keep_give)) console.warn(name + " does not read here; it stays in the storage"); };
let opened = false;   // the last time's files are in: what changes from here on is the player's
let touched = 0;      // when a hand last moved something that is not kept yet
const HANDS = new Set(["key", "layer", "turn", "knob", "trackerNote", "master"]), REST_MS = 700;
// The firmware keeps the song at a stop, as a card needs. A tab can go at any moment, and a page that is closing gets no time to write: so the song is also
// kept whenever the hands have rested, playing or not.
function lookForWork() {
  if (touched && performance.now() - touched > REST_MS) { touched = 0; M._wb_keep_now(); }
  return keep();
}
async function keep() {
  if (!opened) return;
  for (let p; (p = M._wb_kept_next());) Keep.put(M.UTF8ToString(p), new Uint8Array(mem(), M._wb_kept_data(), M._wb_kept_size()).slice());
  try { if (await Keep.flush()) postMessage({ ev: "kept", state: "kept" }); } catch (e) { postMessage({ ev: "kept", state: "full" }); }
}
function openKept(state) {
  Keep.giveRest(giveKept);
  if (!M._wb_keep_open()) Keep.setAside();
  opened = true;
  setInterval(lookForWork, 250);
  postMessage({ ev: "kept", state: state || "ready" });
}

function loadLibrary(buf) {
  for (const [name, bytes] of filesOf(buf)) named(name, bytes, M._wb_preset_add);
  Keep.giveFirst(giveKept);
  M._wb_presets_ready();
  const list = [];
  for (let k = 0, n = M._wb_preset_count(); k < n; ++k) {
    const id = M._wb_preset_id(k);
    list.push({ id, name: M.UTF8ToString(M._wb_preset_name(id)), cat: M.UTF8ToString(M._wb_role_name(M._wb_preset_role(id))), engine: M.UTF8ToString(M._wb_preset_engine(id)), voices: M._wb_preset_voices(id), banks: presetBanks(id) });
  }
  return list;
}

// A preset onto part A, its banks first, and its sample before the page may play it. One that cannot be had is said, and the preset plays a built-in wave, as on a board whose card lacks the pack.
async function loadPreset(m) {
  const want = presetBanks(m.id), t0 = performance.now();
  let banks = want;
  if (want.length) {
    const got = await loadBankIndex().then(() => Promise.allSettled(want.map(fetchBank)), (reason) => want.map(() => ({ status: "rejected", reason })));
    banks = want.filter((_, i) => got[i].status === "fulfilled");
    const bad = got.find((r) => r.status === "rejected");
    if (bad) noBank(bad.reason);
  }
  const ok = M._wb_load_preset(m.id);
  const samples = (await fetchSamples()).length;
  postMessage({ ev: "loaded", id: m.id, ok, banks, samples, ms: Math.round(performance.now() - t0), seq: m.seq });
}

function pump() {
  if (!M || !hdr) return;
  let w = Atomics.load(hdr, 1);
  const r = Atomics.load(hdr, 0);
  let guard = 0;
  while (((w - r) | 0) < AHEAD && guard++ < 64) {   // (the positions wrap at 2^31, after 13 hours: the ring's size is a power of two, so that does no harm)
    M._wb_render(pL, pR, BLOCK);
    const l = new Float32Array(mem(), pL, BLOCK), rr = new Float32Array(mem(), pR, BLOCK);
    const at = w & (cap - 1);
    ringL.set(l, at);
    ringR.set(rr, at);
    w = (w + BLOCK) | 0;
    Atomics.store(hdr, 1, w);
    if (M._wb_exporting()) break;   // (a slice of a render has gone by: STOP and the screen get a turn)
  }
  setTimeout(pump, 2);
}

onmessage = async (e) => {
  const m = e.data;
  if (!M && m.cmd !== "init") return;   // (a new worker: the page's meters ask before it has started)
  if (HANDS.has(m.cmd)) touched = performance.now();
  try {
    switch (m.cmd) {
      case "init": {
        const library = fetchBytes("data/prs.bin");   // (asked for with the module, not after it)
        library.catch(() => {});                      // (loadLibrary says what went wrong)
        const samples = fetchBytes("data/samples/index.bin");
        samples.catch(() => {});
        const kits = fetchBytes("data/kits.bin");
        kits.catch(() => {});
        const kept = m.keep ? Keep.open() : null;
        const code = await fetchModule(MODULE + ".wasm");
        M = await createDrumboy({ instantiateWasm(imports, done) { WebAssembly.instantiate(code, imports).then((i) => done(i, code)); return {}; } });
        M._wb_init();
        cap = m.cap;
        hdr = new Int32Array(m.sab, 0, 4);
        ringL = new Float32Array(m.sab, 16, cap);
        ringR = new Float32Array(m.sab, 16 + cap * 4, cap);
        pL = M._malloc(BLOCK * 4); pR = M._malloc(BLOCK * 4);
        loadBankIndex().catch(noBank);   // (not waited for: the page opens without it)
        await loadSampleIndex(samples).catch((e) => noSample(e + " (the built-in samples play)"));   // (waited for: a preset finds its sample by name)
        const keptState = await kept;   // (null: the bench keeps nothing)
        const list = loadLibrary(await library);
        await kits.then(loadKits).catch((e) => postMessage({ ev: "error", msg: "kits: " + e }));
        if (m.keep) openKept(keptState);
        postMessage({ ev: "ready", list });
        pump();
        break;
      }
      case "load": await loadPreset(m); break;
      case "noteOn": M._wb_note_on(m.note, m.vel); break;
      case "noteOff": M._wb_note_off(m.note); break;
      case "allOff": M._wb_all_off(); break;
      case "fxModel": M._wb_fx_model(m.slot, m.model); break;
      case "preview": M._wb_device_preview(m.id); fetchMissing(); break;
      case "master": M._wb_master(m.v); break;
      case "key": M._wb_key(m.k, m.down ? 1 : 0); break;
      case "layer": M._wb_layer(m.i, m.down ? 1 : 0); break;
      case "turn": M._wb_turn(m.enc, m.d); break;
      case "knob": M._wb_knob_to(m.enc, m.to); break;
      case "trackerNote": M._wb_tracker_note(m.offset); break;
      case "keepNow": if (opened) { M._wb_keep_now(); await keep(); } break;
      case "copyOut": M._wb_keep_now(); await keep(); postMessage({ ev: "copy", blob: await Keep.copyOut() }); break;
      case "copyIn":
        try { await Keep.copyIn(m.bytes); postMessage({ ev: "copied" }); } catch (e) { postMessage({ ev: "copied", why: e.message }); }
        break;
      case "stats": postMessage({ ev: "stats", peakL: M._wb_peak(0), peakR: M._wb_peak(1), voices: M._wb_voices() }); M._wb_clear_peaks(); break;
      case "frame": {
        if (M._wb_export_count() > 0) {
          const files = [];
          for (let i = 0, n = M._wb_export_count(); i < n; ++i) files.push({ name: M.UTF8ToString(M._wb_export_name(i)), bytes: new Uint8Array(mem(), M._wb_export_data(i), M._wb_export_size(i)).slice() });
          M._wb_export_clear();
          postMessage({ ev: "export", files }, files.map((f) => f.bytes.buffer));
        }
        const p = M._malloc(960 * 540 * 4);
        M._wb_frame(p);
        const px = new Uint8ClampedArray(mem(), p, 960 * 540 * 4).slice();
        M._free(p);
        const st = M._malloc(STATE * 4);
        M._wb_state(st);
        const state = Array.from(new Int32Array(mem(), st, STATE));
        M._free(st);
        const kb = M._malloc(32);
        M._wb_knob_places(kb);
        const knobs = Array.from(new Float32Array(mem(), kb, 8));
        M._free(kb);
        fetchMissing();
        postMessage({ ev: "frame", px: px.buffer, rev: M._wb_revision(), leds: M._wb_layer_leds(Date.now() >>> 0), knobs, state, song: M.UTF8ToString(M._wb_song_name()) }, [px.buffer]);
        break;
      }
    }
  } catch (err) {
    postMessage({ ev: "error", msg: String(err && err.stack || err) });
  }
};
