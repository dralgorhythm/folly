// What tools/make_manual.sh runs: prints web/www/manual.html as the PDF, and web/www/cheat-sheet.html as two, on A4 and on US Letter. Node 22+, no packages.
//   node tools/make_manual.mjs URL      URL: `python3 web/serve.py PORT`, serving web/www
import { spawn, spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

const root = path.join(path.dirname(new URL(import.meta.url).pathname), "..");
const pdf = path.join(root, "web/www/downloads/folly-manual.pdf");
const base = process.argv[2].replace(/\/?$/, "/");
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
fs.mkdirSync(path.dirname(pdf), { recursive: true });

// ---- headless Chrome
const port = 9700 + Math.floor(Math.random() * 90);
const prof = fs.mkdtempSync(path.join(os.tmpdir(), "nemesis-manual-"));
const chrome = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", ["--headless=new", "--disable-gpu", "--no-sandbox", "--mute-audio", `--remote-debugging-port=${port}`, `--user-data-dir=${prof}`, "--window-size=1500,950", "--autoplay-policy=no-user-gesture-required", "about:blank"], { stdio: "ignore" });
const closeChrome = async () => { chrome.kill(); await sleep(400); fs.rmSync(prof, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 }); };
let ws, id = 0;
const pending = new Map();
const call = (method, params = {}) => new Promise((res, rej) => { const i = ++id; pending.set(i, { res, rej }); ws.send(JSON.stringify({ id: i, method, params })); });
async function ev(e) {
  const r = await call("Runtime.evaluate", { expression: e, awaitPromise: true, returnByValue: true });
  if (r.exceptionDetails) throw new Error("in the page: " + (r.exceptionDetails.exception?.description || r.exceptionDetails.text));
  return r.result.value;
}
async function goto(page, ready) {
  await call("Page.navigate", { url: new URL(page, base).href });
  for (let k = 0; k < 400 && !(await ev(`document.readyState === "complete" && location.pathname.endsWith(${JSON.stringify(page)}) && (${ready})`).catch(() => false)); ++k) await sleep(50);
}

// ---- the PDF
const printed = () => call("Page.printToPDF", { printBackground: true, preferCSSPageSize: true, displayHeaderFooter: false, generateTaggedPDF: true, generateDocumentOutline: true }).then((r) => Buffer.from(r.data, "base64"));
function destinations(file) {
  const t = spawnSync("pdfinfo", ["-dests", file], { encoding: "utf8", maxBuffer: 1 << 26 }).stdout;
  const pages = {};
  for (const m of t.matchAll(/^\s*(\d+)\s+\[.*\]\s+"(.+)"\s*$/gm)) pages[m[2]] = +m[1];
  return pages;
}
async function makePdf() {
  await goto("manual.html", "true");
  await ev(`document.fonts.ready.then(() => Promise.all([...document.images].map((i) => { i.loading = "eager"; return i.decode().catch(() => {}); })))`);
  await sleep(500);
  const tmp = pdf + ".tmp";
  let pages = {};
  for (let pass = 0; pass < 3; ++pass) {   // (a number that gets wider could move a page: the last pass has to change nothing)
    fs.writeFileSync(tmp, await printed());
    const now = destinations(tmp);
    if (JSON.stringify(now) === JSON.stringify(pages)) break;
    pages = now;
    await ev(`(${JSON.stringify(pages)}, (p) => document.querySelectorAll("[data-page-of]").forEach((e) => (e.textContent = p[e.dataset.pageOf] ?? "?")))(${JSON.stringify(pages)})`);
  }
  fs.renameSync(tmp, pdf);
  const missing = await ev(`[...document.querySelectorAll("[data-page-of]")].filter((e) => e.textContent === "?").map((e) => e.dataset.pageOf)`);
  if (missing.length) console.log("no page found for:", missing.join(" "));
  console.log(Object.keys(pages).length, "places found;", fs.statSync(pdf).size, "bytes");
}

async function makeSheet(name, w, h) {
  await goto("cheat-sheet.html", "true");
  await ev(`(() => { const s = document.createElement("style"); s.textContent = "@page{size:${w}mm ${h}mm}.cheat{--w:${w}mm;--h:${h}mm}"; document.head.append(s); return document.fonts.ready.then(() => 0); })()`);
  await sleep(300);
  const file = path.join(path.dirname(pdf), name);
  fs.writeFileSync(file, await printed());
  const pages = +spawnSync("pdfinfo", [file], { encoding: "utf8" }).stdout.match(/Pages:\s+(\d+)/)[1];
  // (what does not fit is cut off without a word)
  const over = await ev(`(() => { const px = document.querySelector(".side2").clientHeight, foot = document.querySelector(".cheat footer").offsetTop; return [...document.querySelectorAll(".cols>div")].some((d) => d.offsetTop + d.scrollHeight > foot) || document.querySelector(".side1").scrollHeight > px; })()`);
  if (pages !== 2 || over) throw new Error(`${name} wants one sheet, two sides: ${pages} pages${over ? ", and words past the end of a side" : ""}`);
  console.log(name, fs.statSync(file).size, "bytes");
}

(async () => {
  try {
    let targets;   // (a new machine's first Chrome can take over ten seconds to answer)
    for (let k = 0; k < 300; ++k) { try { targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json(); if (targets.find((t) => t.type === "page")) break; } catch {} await sleep(200); }
    ws = new WebSocket(targets.find((t) => t.type === "page").webSocketDebuggerUrl);
    await new Promise((r) => (ws.onopen = r));
    ws.onmessage = (m) => { const d = JSON.parse(m.data); if (d.id && pending.has(d.id)) { const p = pending.get(d.id); pending.delete(d.id); d.error ? p.rej(new Error(JSON.stringify(d.error))) : p.res(d.result); } };
    await call("Runtime.enable"); await call("Page.enable");
    await makePdf();
    await call("Emulation.setEmulatedMedia", { media: "print" });   // (so that what makeSheet measures is what prints)
    await makeSheet("folly-cheat-sheet.pdf", 297, 210);
    await makeSheet("folly-cheat-sheet-letter.pdf", 279.4, 215.9);
    await closeChrome();
    process.exit(0);
  } catch (e) { console.error(e); await closeChrome(); process.exit(1); }
})();
