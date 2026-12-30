// The page has the card's samples and kits as the board has them: the samples listed from the start, each fetched when a sound first plays it. GRAIN's presets are tuned
// to those samples, so with the built-in ones in their place a lead is out of tune.
//   python3 web/tools/make_data.py; node web/test/samples.cjs
const fs = require("fs"), path = require("path");
const www = path.join(__dirname, "..", "www"), data = path.join(www, "data");
const createDrumboy = require(path.join(www, "drumboy.js"));
const presets = JSON.parse(fs.readFileSync(path.join(__dirname, "../../content/engines/presets.json"))).presets.filter((p) => p.sample);
const TONAL = "Doum Organ", NOTE = 60, VEL = 100, BLOCK = 128, SECONDS = 1.5, WITHIN = 35, SHARE = 0.6;

(async () => {
  let bad = 0;
  const check = (ok, what) => { console.log((ok ? "ok " : "FAIL ") + what); if (!ok) bad++; };
  const M = await createDrumboy();
  const put = (b) => { const p = M._malloc(b.length || 1); M.HEAPU8.set(b, p); return p; };
  const give = (fn, b, ...before) => { const p = put(b), r = fn(...before, p, b.length); M._free(p); return r; };
  const missing = () => { const p = M._malloc(64), n = M._wb_missing_samples(p, 16), v = Array.from(new Int32Array(M.HEAPU8.buffer, p, n)); M._free(p); return v; };
  const file = (i) => fs.readFileSync(path.join(data, "samples", String(M._wb_sample_file(i)).padStart(3, "0") + ".bin"));
  const L = M._malloc(BLOCK * 4), R = M._malloc(BLOCK * 4);
  const render = (blocks) => {
    const out = [];
    for (let i = 0; i < blocks; ++i) { M._wb_render(L, R, BLOCK); out.push(...new Float32Array(M.HEAPU8.buffer, L, BLOCK)); }
    return out;
  };
  const top = (x) => x.reduce((a, v) => Math.max(a, Math.abs(v)), 0);

  M._wb_init();
  const index = fs.readFileSync(path.join(data, "samples", "index.bin"));
  check(give(M._wb_samples_index, index.subarray(0, index.length - 1)) === 0, "a list cut short is refused");
  const files = fs.readdirSync(path.join(data, "samples")).filter((f) => /^\d+\.bin$/.test(f)).length;
  check(give(M._wb_samples_index, index) === files, `the list opens and names all ${files} files`);
  const lib = fs.readFileSync(path.join(data, "prs.bin"));
  for (let o = 0; o < lib.length;) {
    const nl = lib[o++], name = put(Buffer.concat([lib.subarray(o, o + nl), Buffer.from([0])])); o += nl;
    const n = lib.readUInt16LE(o); o += 2;
    give(M._wb_preset_add, lib.subarray(o, o + n), name); M._free(name); o += n;
  }
  M._wb_presets_ready();
  check(missing().length === 0, "nothing to fetch for the project the page opens on");

  // a preview waits for its sample, and is then heard
  const tonal = presets.find((p) => p.name === TONAL);
  M._wb_device_preview(tonal.id);
  check(top(render(200)) < 1e-4, "a preview says nothing until its sample is here");
  check(missing().length === 1, "and asks for that one");
  check(give(M._wb_sample_add, file(missing()[0]), missing()[0]) === 1 && missing().length === 0, "which is taken");
  check(top(render(200)) > 1e-3, "then it is heard");
  render(1600);

  // every preset asks for its own file and no other; a file of the wrong length is refused, and not asked for again
  const wrong = [];
  let refused = false;
  const lone = presets.filter((p) => presets.filter((q) => q.sample === p.sample).length === 1).pop();   // (its sample is not here already)
  const folders = fs.readdirSync(path.join(__dirname, "../../content/packs")).map((p) => path.join(__dirname, "../../content/packs", p, "Sample"));
  for (const p of presets) {
    if (M._wb_load_preset(p.id) !== 1) { wrong.push(p.name); continue; }
    const want = missing();
    if (want.length > 1) wrong.push(p.name);
    if (!want.length) continue;   // (a preset before it plays the same sample)
    const wav = folders.map((f) => path.join(f, p.sample)).find((f) => fs.existsSync(f)), bytes = file(want[0]);
    if (!wav || !fs.readFileSync(wav).includes(bytes)) wrong.push(p.name);
    if (p === lone) refused = give(M._wb_sample_add, bytes.subarray(2), want[0]) === 0 && !missing().length;
    else give(M._wb_sample_add, bytes, want[0]);
  }
  check(!wrong.length, `each of the ${presets.length} presets asks for the sample it names ${wrong}`);
  check(refused, "a file that does not fit the list is refused, once");

  // in tune: most of what a held C sounds lies on C's and their octaves
  M._wb_load_preset(tonal.id);
  render(1000);
  M._wb_note_on(NOTE, VEL);
  const x = render(Math.round(SECONDS * 44100 / BLOCK));
  const power = (hz) => { let c = 0, s = 0; for (let i = 0; i < x.length; ++i) { const w = 0.5 - 0.5 * Math.cos(2 * Math.PI * i / x.length), a = 2 * Math.PI * hz * i / 44100; c += w * x[i] * Math.cos(a); s += w * x[i] * Math.sin(a); } return c * c + s * s; };
  let on = 0, all = 0;
  for (let cents = -2400; cents <= 2400; cents += 5) { const e = power(261.6256 * 2 ** (cents / 1200)); all += e; if (Math.abs(((cents + 3000) % 1200) - 600) <= WITHIN) on += e; }
  check(on / all > SHARE, `${TONAL} holds a C: ${Math.round(100 * on / all)}% of it within ${WITHIN} cents (${100 * SHARE}% wanted)`);

  // the card's kits: in KITS after the ones built in of their group, each landing with the samples it names
  const kits = JSON.parse(fs.readFileSync(path.join(__dirname, "../../content/kits/card.json"))).kits.sort((a, b) => (a.name < b.name ? -1 : 1));
  const packed = fs.readFileSync(path.join(data, "kits.bin"));
  let taken = 0;
  for (let o = 0; o < packed.length;) {
    const nl = packed[o++], name = packed.toString("latin1", o, o + nl); o += nl;
    const n = packed.readUInt16LE(o); o += 2;
    taken += give(name === "ALTS.TXT" ? M._wb_kit_alts : M._wb_kit_add, packed.subarray(o, o + n)); o += n;
  }
  check(taken === kits.length + 1, `the ${kits.length} kits and the alternates are taken`);
  const SOUNDS = 16, OK = 7, FIRST = 0, SCROLL = 4;   // app::Key, and the knobs
  const LAST_GROUP = "HANDS";   // KITS stand by group (app/Kit.h kKitGroups), the card's after the ones built in; only the player's own come later
  const press = (k) => { M._wb_key(k, 1); render(4); M._wb_key(k, 0); render(4); };
  press(SOUNDS);
  for (let i = 0; i < 3; ++i) M._wb_turn(FIRST, -1);   // past YOURS and ALTERNATES: KITS
  for (let i = 0; i < 64; ++i) M._wb_turn(SCROLL, 1);  // to KEEP AS KIT, the last row
  M._wb_turn(SCROLL, -1);
  press(OK);
  render(700);
  const last = kits.filter((k) => k.group === LAST_GROUP).pop(), own = last.sounds.map((s) => s.sample || (presets.find((p) => p.id === s.preset) || {}).sample).filter(Boolean);
  const wavs = own.map((s) => fs.readFileSync(folders.map((f) => path.join(f, s)).find((f) => fs.existsSync(f))));
  const asked = missing();
  check(asked.length > 0 && asked.every((i) => wavs.some((w) => w.includes(file(i)))), `${last.name} lands and asks for its own samples: ${asked.length} of ${new Set(own).size} were not here yet`);
  process.exit(bad ? 1 : 0);
})();
