// The page's module plays a card-bank preset as the board does: the files make_data.py wrote, one preset (tests/app/bank_preset.cpp's, step for
// step), one note, against the golden the host holds itself to. Also: only the banks the preset names are asked for.
//   python3 web/tools/make_data.py; node web/test/banks.cjs
const fs = require("fs"), path = require("path");
const www = path.join(__dirname, "..", "www"), data = path.join(www, "data");
const createDrumboy = require(path.join(www, "drumboy_hr.js"));   // the effects at half rate: the board's build, and the page's default
const PRESET = 570, NOTE = 52, VEL = 100, SETTLE = 69, CALLS = 120, BLOCK = 128, FLOOR_DB = 60;

(async () => {
  const gb = fs.readFileSync(path.join(__dirname, "../../tests/app/golden/bank_preset.i16"));
  const gold = new Int16Array(gb.buffer.slice(gb.byteOffset, gb.byteOffset + gb.length));
  let bad = 0;
  const check = (ok, what) => { console.log((ok ? "ok " : "FAIL ") + what); if (!ok) bad++; };
  const M = await createDrumboy();
  const put = (b) => { const p = M._malloc(b.length); M.HEAPU8.set(b, p); return p; };
  const give = (fn, b, ...before) => { const p = put(b), r = fn(...before, p, b.length); M._free(p); return r; };
  M._wb_init();
  const missing = () => { const p = M._malloc(4 * M._wb_banks_most()), n = M._wb_missing_banks(p), v = Array.from(new Int32Array(M.HEAPU8.buffer, p, n)); M._free(p); return v; };
  const lib = fs.readFileSync(path.join(data, "prs.bin"));
  for (let o = 0; o < lib.length;) {
    const nl = lib[o++], name = put(Buffer.concat([lib.subarray(o, o + nl), Buffer.from([0])])); o += nl;
    const n = lib.readUInt16LE(o); o += 2;
    give(M._wb_preset_add, lib.subarray(o, o + n), name); M._free(name); o += n;
  }
  M._wb_presets_ready();
  check(give(M._wb_banks_index, fs.readFileSync(path.join(data, "banks", "index.bin"))) > 0, "the bank index opens");
  check(missing().length === 0, "nothing to fetch for the project the page opens on");
  check(M._wb_load_preset(PRESET) === 1, "the preset loads");
  const got = [];
  for (const b of missing()) {
    got.push(b);
    if (!give(M._wb_bank_add, fs.readFileSync(path.join(data, "banks", String(b).padStart(3, "0") + ".bin")), b)) { check(false, "bank " + b + " is taken"); break; }
  }
  const p = M._malloc(8); M._wb_preset_banks(PRESET, p);
  const named = Array.from(new Int32Array(M.HEAPU8.buffer, p, 2));
  check(got.length === 2 && got.every((b) => named.includes(b)), `only the preset's banks are asked for: ${got} of ${named}`);
  const L = M._malloc(BLOCK * 4), R = M._malloc(BLOCK * 4);
  for (let i = 0; i < SETTLE; ++i) M._wb_render(L, R, BLOCK);
  M._wb_note_on(NOTE, VEL);
  let s = 0, e = 0;
  for (let i = 0; i < CALLS; ++i) {
    M._wb_render(L, R, BLOCK);
    const x = new Float32Array(M.HEAPU8.buffer, L, BLOCK);
    for (let k = 0; k < BLOCK; ++k) { const g = gold[i * BLOCK + k], d = g - Math.max(-1, Math.min(1, x[k])) * 32767; s += g * g; e += d * d; }
  }
  const db = 10 * Math.log10((s + 1e-9) / (e + 1e-9));
  check(db >= FLOOR_DB, `${db.toFixed(1)} dB against the host with the card's pack (${FLOOR_DB} wanted)`);
  process.exit(bad ? 1 : 0);
})();
