// The WASM side of the play-through gate (tests/play/PlayRun.h): the same runner compiled to WebAssembly plays every script of tests/play/scripts and
// must print, byte for byte, what the host's goldens hold (tests/play/golden/<name>.hits): the hit list and the screen hashes. A host/WASM divergence
// fails here; a change on both sides fails the host's play_test.
//   emcmake cmake -S tests/play -B build-play && cmake --build build-play --target play_run
//   node web/test/play.mjs [build-play/play_run.js]
// It runs in Node (the V8 engine Chrome runs the page's module in; site.mjs drives the page itself). Node 22+, no packages.
import { execFileSync } from "node:child_process";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "../..");
const runner = path.resolve(process.argv[2] || path.join(root, "build-play/play_run.js"));
if (!fs.existsSync(runner)) { console.log(`FAIL no ${runner}: build it with emcmake cmake -S tests/play -B build-play && cmake --build build-play --target play_run`); process.exit(1); }
const dir = path.join(root, "tests/play");
const scripts = fs.readdirSync(path.join(dir, "scripts")).filter((f) => f.endsWith(".play")).sort();
let fails = 0;
for (const f of scripts) {
  const name = f.slice(0, -5);
  const script = path.join(dir, "scripts", f);
  const out = execFileSync(process.execPath, [runner, script], { encoding: "utf8", maxBuffer: 64 << 20 });
  const have = out.slice(out.indexOf("\n") + 1);   // (past the "== path" line)
  const goldenPath = path.join(dir, "golden", name + ".hits");
  if (!fs.existsSync(goldenPath)) { console.log(`FAIL ${name}: no golden (the host's DBOY_UPDATE_GOLDEN=1 tests/build/play/play_test writes it)`); fails++; continue; }
  const want = fs.readFileSync(goldenPath, "utf8");
  if (have === want) continue;
  const a = want.split("\n"), b = have.split("\n");
  let i = 0;
  while (i < a.length && i < b.length && a[i] === b[i]) i++;
  console.log(`FAIL ${name}: WASM differs from the host's golden at line ${i + 1}\n  host: ${a[i] ?? "(end)"}\n  wasm: ${b[i] ?? "(end)"}`);
  fails++;
}
console.log(`${scripts.length} scripts played in WASM, ${fails} differ from the host`);
process.exit(fails ? 1 : 0);
