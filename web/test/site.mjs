// The pages in headless Chrome with real pointer events (Node 22+, no packages). Needs
// `python3 web/serve.py PORT` running, with the web build in web/www.
//   node web/test/site.mjs [URL] [--shots DIR] [--only NAMES] [--but NAMES]      exit status 1 when a check fails
import { spawn } from "node:child_process";
import fs from "node:fs";
import zlib from "node:zlib";
import os from "node:os";
import path from "node:path";
import { closeChrome } from "./close_chrome.mjs";
import { hands } from "./hands.mjs";
const args = process.argv.slice(2);
const base = (args[0] && !args[0].startsWith("--") ? args[0] : "http://localhost:8765/").replace(/\/?$/, "/");
const shots = args.includes("--shots") ? args[args.indexOf("--shots") + 1] : null;
const named = (flag) => args.includes(flag) ? args[args.indexOf(flag) + 1].split(",") : null;
const only = named("--only"), but = named("--but");   // pages: --only lesson,lessons
const root = path.join(path.dirname(new URL(import.meta.url).pathname), "..", "..");
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let checks = 0, fails = 0;
const ok = (c, m) => { ++checks; if (!c) { ++fails; console.log("FAIL", m); } };

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), "nemesis-site-"));
let port, chrome;
function start() {
  port = 9800 + Math.floor(Math.random() * 150);
  chrome = spawn(process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", ["--headless=new", "--disable-gpu", "--no-sandbox", `--remote-debugging-port=${port}`, `--user-data-dir=${tmp}/prof${port}`, "--autoplay-policy=no-user-gesture-required", "--mute-audio", "--window-size=1400,950", "about:blank"], { stdio: "ignore" });
}
let ws, id = 0, crashed = false;
const pending = new Map(), problems = [], dialogs = [];
let leavePage = true;
// CI builds the site without the release files (the manual's PDF: tools/make_manual.sh makes it); every other check still runs
const noDownloads = !!process.env.NEMESIS_NO_DOWNLOADS;   // what a page's "leave this page?" question is answered
const call = (method, params = {}) => new Promise((res, rej) => {
  if (crashed) throw new Error("Chrome's tab crashed");
  const i = ++id, late = setTimeout(() => { pending.delete(i); rej(new Error("Chrome did not answer in 60 s: " + method + " " + JSON.stringify(params).slice(0, 300))); }, 60000);
  pending.set(i, { res: (v) => { clearTimeout(late); res(v); }, rej: (e) => { clearTimeout(late); rej(e); } });
  ws.send(JSON.stringify({ id: i, method, params }));
});
async function ev(e) {
  const r = await call("Runtime.evaluate", { expression: e, awaitPromise: true, returnByValue: true });
  if (r.exceptionDetails) throw new Error("in the page: " + (r.exceptionDetails.exception?.description || r.exceptionDetails.text) + "\n  " + e);
  return r.result.value;
}
// an answer can be lost while one page takes the place of another: each question has 3 s, and a lost one is named and asked again (three times at most)
const until = async (e, ms = 8000, what = e) => {
  const t0 = Date.now();
  for (let lost = 0; ;) {
    let late;
    const r = await Promise.race([ev(e), new Promise((r) => { late = setTimeout(r, 3000, "late"); })]).finally(() => clearTimeout(late));
    if (r === "late") console.log("no answer in 3 s to: " + what);
    else if (r) return true;
    if (r === "late" ? ++lost === 3 : Date.now() - t0 > ms) { ok(false, "timed out waiting for: " + what); return false; }
    await sleep(40);
  }
};
// `kept`: with what the page kept there the last time; else as a first visit (web/www/keep.js)
async function goto(page, kept = false, firstVisit = false) {
  if (!kept && page === "online.html") {
    await call("Page.navigate", { url: "about:blank" });   // (the page that is left keeps its song as it goes)
    await until("location.href === 'about:blank'");
    await call("Storage.clearDataForOrigin", { origin: new URL(base).origin, storageTypes: "indexeddb" });
  }
  if (page === "online.html") { const seen = await call("Page.addScriptToEvaluateOnNewDocument", { source: `if (window === top) try { ${firstVisit ? "localStorage.removeItem" : "localStorage.setItem"}("folly-lesson-play-it", 1) } catch {}` }); if (goto.was) await call("Page.removeScriptToEvaluateOnNewDocument", { identifier: goto.was }); goto.was = seen.identifier; }   // (who has been here has had the lesson)
  problems.length = 0; await ev("window.__leaving = 1"); await call("Page.navigate", { url: new URL(page, base).href }); await until("!window.__leaving && document.readyState === 'complete'"); }   // (the mark goes with the old page: its readyState says nothing about the new one)
// after a click that leaves the page: the new page is the one asked for and has loaded (its menu comes from site.js, at the end of the body: on a slow
// host the address changes well before it is there, #62)
const landed = (page) => until(`location.pathname.endsWith(${JSON.stringify(page || "/")}) && document.readyState === "complete"`, 8000, "landing on " + (page || "the start page"));
async function viewport(w, h, mobile = false) { await call("Emulation.setDeviceMetricsOverride", { width: w, height: h, deviceScaleFactor: mobile ? 2 : 1, mobile }); }
async function shot(name) { if (!shots) return; await sleep(200); const r = await call("Page.captureScreenshot", { format: "png" }); fs.mkdirSync(shots, { recursive: true }); fs.writeFileSync(path.join(shots, name + ".png"), Buffer.from(r.data, "base64")); }
async function centre(sel) {
  const r = await ev(`(() => { const e = typeof ${JSON.stringify(sel)} === "string" ? document.querySelector(${JSON.stringify(sel)}) : null; if (!e) return null; e.scrollIntoView({ block: "center", inline: "center", behavior: "instant" }); const b = e.getBoundingClientRect(); return [b.x + b.width / 2, b.y + b.height / 2, e.disabled === true]; })()`);
  if (!r) throw new Error("no element " + sel);
  return r;
}
// a press and a release of the left button at an element's middle, as a person would: it goes through hit testing
async function click(sel, holdMs = 30) {
  let at = await centre(sel);
  for (let k = 0; k < 100 && at[2]; ++k) { await sleep(30); at = await centre(sel); }
  const [x, y, off] = at;
  if (off) ok(false, "clicking a disabled button: " + sel);
  await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y });
  await call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1, pointerType: "mouse" });
  await sleep(holdMs);
  await call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", clickCount: 1, pointerType: "mouse" });
  await sleep(30);
}
async function wheel(sel, dy, times = 1) {
  const [x, y] = await centre(sel);
  await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y });
  for (let i = 0; i < times; ++i) { await call("Input.dispatchMouseEvent", { type: "mouseWheel", x, y, deltaX: 0, deltaY: dy }); await sleep(15); }
}
const text = (sel) => ev(`document.querySelector(${JSON.stringify(sel)}).textContent`);
async function drag(sel, dy) {
  const [x, y] = await centre(sel);
  await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y });
  await call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1, pointerType: "mouse" });
  for (let i = 1; i <= 8; ++i) { await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y: y + dy * i / 8, buttons: 1, button: "left" }); await sleep(20); }
  await call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y: y + dy, button: "left", clickCount: 1, pointerType: "mouse" });
  await sleep(250);
}
const knobAngle = (name) => ev(`parseFloat(document.querySelector('[data-key="${name}"] .cap').style.transform.slice(7))`);
async function knobStops() {
  const bpmNow = () => ev(`window.__st[${BPM}]`);
  await drag('[data-key="T1"]', -320);
  ok(await bpmNow() === 240, "a knob dragged far past its top is at the firmware's top: " + await bpmNow());
  ok(Math.abs(await knobAngle("T1") - 135) < 0.01, "and its pointer at the top stop: " + await knobAngle("T1"));
  await wheel('[data-key="T1"]', -40, 6);
  await sleep(200);
  ok(Math.abs(await knobAngle("T1") - 135) < 0.01, "the wheel does not take it past the stop");
  await drag('[data-key="T1"]', 320);
  ok(await bpmNow() === 40 && Math.abs(await knobAngle("T1") + 135) < 0.01, "dragged down, the bottom stop: " + await bpmNow());
  await drag('[data-key="T1"]', -160);
  ok(await bpmNow() === 240, "one short drag covers all of it, 200 steps: " + await bpmNow());
  await drag('[data-key="T1"]', 110);
  // the arrow keys, on a knob that was clicked, go one step
  const before = await bpmNow();
  await click('[data-key="T1"]');
  await call("Input.dispatchKeyEvent", { type: "keyDown", key: "ArrowUp", code: "ArrowUp", windowsVirtualKeyCode: 38 });
  await call("Input.dispatchKeyEvent", { type: "keyUp", key: "ArrowUp", code: "ArrowUp", windowsVirtualKeyCode: 38 });
  await until(`window.__st[${BPM}] !== ${before}`, 3000, "an arrow key to move a clicked knob");
  ok(await bpmNow() === before + 1, "an arrow key moves a clicked knob one step: " + before + " to " + await bpmNow());
  await wheel('[data-key="T1"]', -120);
  await until(`window.__st[${BPM}] !== ${before + 1}`, 3000, "a notch of a mouse's wheel to move a knob");
  ok(await bpmNow() === before + 2, "one notch of a mouse's wheel is one step: " + (before + 1) + " to " + await bpmNow());
  // a key takes the arrow keys back: they are the panel's UP and DOWN again
  await click('[data-key="STOP"]');
  const lane = await ev(`window.__st[${WS.lane}]`);
  await call("Input.dispatchKeyEvent", { type: "keyDown", key: "ArrowDown", code: "ArrowDown", windowsVirtualKeyCode: 40 });
  await call("Input.dispatchKeyEvent", { type: "keyUp", key: "ArrowDown", code: "ArrowDown", windowsVirtualKeyCode: 40 });
  await until(`window.__st[${WS.lane}] !== ${lane}`, 3000, "the arrow keys to be the panel's again after a key was pressed");
}
// a list of a few values: a drag goes to the nearest of them, and does not flip between two as the pointer moves
async function knobLists() {
  const mode = () => ev(`window.__st[${WS.knob[0]}]`);
  await click('[data-key="LAYER 5"]');   // DEMO's sampler lane
  await click('[data-key="EXCITE"]');
  await click('[data-key="RIGHT"]');
  await until(`window.__st[${WS.page}] === 12`, 3000, "the SLICE face");
  await drag('[data-key="T1"]', -20);
  ok(await mode() === 0, "a short drag on a list of three stays: " + await mode());
  await drag('[data-key="T1"]', -60);
  ok(await mode() === 1, "60 pixels of 160 is nearest the middle of three: " + await mode());
  await drag('[data-key="T1"]', -60);
  ok(await mode() === 2, "and on to the top: " + await mode());
  await drag('[data-key="T1"]', -60);
  ok(await mode() === 2, "and it stays at the stop: " + await mode());
  await drag('[data-key="T1"]', 160);
  ok(await mode() === 0, "a whole range back: " + await mode());
  // on the way, pixel by pixel: it only ever rises, and exactly half way between two values it holds still
  const [x, y] = await centre('[data-key="T1"]');
  await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y });
  await call("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", buttons: 1, clickCount: 1, pointerType: "mouse" });
  const seen = [];
  for (let d = 1; d <= 40; ++d) { await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y: y - d, buttons: 1, button: "left" }); await sleep(30); seen.push(await mode()); }
  ok(seen.every((v) => v === 0), "up to half way the value holds: " + seen.join(""));
  const atHalf = [];
  for (let d = 1; d <= 6; ++d) { await call("Input.dispatchMouseEvent", { type: "mouseMoved", x: x + d, y: y - 40, buttons: 1, button: "left" }); await sleep(40); atHalf.push(await mode()); }
  ok(new Set(atHalf).size === 1, "and exactly half way it does not flip: " + atHalf.join(""));
  await call("Input.dispatchMouseEvent", { type: "mouseReleased", x, y: y - 40, button: "left", clickCount: 1, pointerType: "mouse" });
  await sleep(150);
  await drag('[data-key="T1"]', 160);
  await click('[data-key="HOME"]');
}
// what every page must be: no errors, nothing from outside, the faces loaded, nothing wider than the screen
async function common(name) {
  ok(problems.length === 0, name + ": the console is clean: " + problems.join(" | "));
  const outside = await ev(`performance.getEntriesByType("resource").map((r) => r.name).concat([...document.querySelectorAll("[src],[href]:not(a)")].map((e) => e.src || (e.href?.baseVal ? new URL(e.href.baseVal, location.href).href : e.href))).filter((u) => u && !u.startsWith(location.origin) && !u.startsWith("blob:") && !u.startsWith("data:"))`);
  ok(outside.length === 0, name + ": nothing is loaded from outside: " + outside.join(" "));
  ok(await ev(`document.fonts.ready.then(() => document.fonts.check("18px Rosario") && document.fonts.check("18px Mansalva"))`), name + ": the fonts are loaded");
  if (name !== "install" && name !== "manual" && name !== "credits") ok(!/cathode/i.test(await ev("document.body.innerText + document.title")), name + ": says Folly, not the old name");   // (the install page and the manual have to name the folder, the credits the engine it came from)
  ok(await ev(`parseFloat(getComputedStyle(document.body).fontSize) >= 18 && parseFloat(getComputedStyle(document.body).lineHeight) >= 26`), name + ": the text is at its readable size");
  ok(await ev("[...document.querySelectorAll('#bar nav a')].length") === 5, name + ": the menu has the five pages");
}
const wide = (name) => ev("document.documentElement.scrollWidth - innerWidth").then((d) => ok(d <= 0, name + ": fits the screen, " + d + " px too wide"));

// The start page is a field guide made from the firmware's own lists (web/tools/make_start_page.mjs). Its films are made for a release and not kept in
// git: without them it shows the manual's pictures and the steps in words, and that has to be a whole page too.
async function startPage() {
  await viewport(1400, 900);
  await goto("index.html");
  await common("start");
  // what a first visit loads (the host packs the page; the films' pictures wait until they are near)
  const size = zlib.gzipSync(fs.readFileSync(path.join(root, "web/www/index.html"))).length;
  ok(size < 140e3, `start: the page is light, ${Math.round(size / 1e3)} KB packed`);
  const early = await ev(`performance.getEntriesByType("resource").map((r) => r.name).filter((n) => n.includes("/film/"))`);
  ok(early.length <= 2 && early.every((n) => n.endsWith(".avif")), "start: a film and its picture wait until they are near: " + early.join(" "));
  const lost = await ev(`[...document.querySelectorAll('a[href^="#"]')].map((a) => a.getAttribute("href")).filter((h) => !document.getElementById(h.slice(1)))`);
  ok(lost.length === 0, "start: every link in the page has a target: " + lost.join(" "));
  const ids = await ev(`[...document.querySelectorAll("[id]")].map((e) => e.id)`);
  ok(new Set(ids).size === ids.length, "start: no id is used twice");
  const body = await ev("document.body.innerText");
  for (const w of ["ten lanes", "worlds", "starters", "stems", "manual", "tried on one device", "no warranty", "firmware by Randomwaves and on Nemesis by Ulf Sandfrost", "open source"]) ok(body.toLowerCase().includes(w.toLowerCase()), "start: mentions " + w);
  ok(!/(cannot|can't|never|won't) (be )?(corrupt|damage|lose)/i.test(body), "start: makes no promise about cards");
  const facts = JSON.parse(fs.readFileSync(path.join(root, "web/manual/facts.json"), "utf8"));
  ok(await count("#worlds .leaf:not(.open)") === facts.worlds.filter((w) => w.knobs.every(Boolean)).length, "start: every world has its page");
  const broken = await ev(`Promise.all([...document.querySelectorAll("img"), ...[...document.querySelectorAll("video[data-poster]")].map((v) => Object.assign(new Image(), { src: v.dataset.poster }))].map((i) => { i.loading = "eager"; return i.decode().then(() => null, () => i.src); })).then((r) => r.filter(Boolean))`);
  ok(broken.length === 0, "start: every picture loads: " + broken.join(" "));
  ok(await ev(`[...document.querySelectorAll("video")].every((v) => (v.paused || v.muted) && !v.autoplay)`), "start: nothing sounds until it is asked to");
  await shot("start_laptop");
  if (await count("button.pic video") === 0) console.log("not checked: the start page's films (web/tools/film.py makes them)");
  else await films();
  await click('#bar nav a[href="online.html"]');
  await landed("online.html");
  await until("typeof Nemesis !== 'undefined' && Nemesis.ready", 20000, "the engine");   // Chrome can crash when its worker is stopped in mid-start
  await click('#bar nav a[href="./"]');
  await landed("");
  await goto("index.html#keys");
  ok(await ev("location.pathname.endsWith('/') && location.hash") === "#keys", "start: index.html becomes the page's one address: " + await ev("location.href"));
  await viewport(1366, 768); await goto("index.html"); await wide("start, laptop");
  for (const w of [360, 390]) { await viewport(w, 800, true); await goto("index.html"); await wide(`start, phone ${w}`); }
  await shot("start_phone");
  await click("#sidebar-bar button");
  await until(`document.querySelector("#side").matches(":popover-open")`, 3000, "the contents to open on a phone");
  await click('#side a[href="#lessons"]');
  await until(`Math.abs(document.querySelector("#lessons").getBoundingClientRect().top) < 80 && !document.querySelector("#side").matches(":popover-open")`, 6000, "the contents to go to the lessons and close");
  await until(`document.querySelector("#sidebar-bar i").textContent === document.querySelector("#lessons h2").textContent`, 3000, "the bar to name the section on screen");
  await viewport(1400, 900);
}
// one thing plays at a time, whichever it is
async function films() {
  const playing = `[...document.querySelectorAll("video")].filter((v) => !v.paused && !v.muted).length`;
  await click(".leaf button.pic");
  await until(`${playing} === 1`, 5000, "a world's film to play");
  await click("#songs button.pic");
  await until(`!document.querySelector("#songs video").paused && ${playing} === 1`, 5000, "a Starter to play and the world to stop");
  await click("button.tile");
  await until(`${playing} === 0 && !!document.querySelector("button.tile.on")`, 5000, "an engine to sound and the Starter to stop");
  await click("button.tile.on");
  await until(`!document.querySelector("button.tile.on")`, 3000, "a second tap to stop it");
  const colour = `document.querySelector("video.moves")`;
  ok(await ev(`${colour}.paused`), "start: a screen out of sight stands still");
  await ev(`${colour}.scrollIntoView({ block: "center", behavior: "instant" })`);
  await until(`!${colour}.paused && ${colour}.muted && ${playing} === 0`, 5000, "Colour's screen to move, without its sound");
  ok(/-quiet\.mp4$/.test(await ev(`${colour}.currentSrc`)), "start: it moves from the small film: " + await ev(`${colour}.currentSrc`));
  await click("button.hear");
  await until(`${playing} === 1 && !${colour}.muted && document.querySelector("button.hear").getAttribute("aria-pressed") === "true"`, 5000, "Hear it to play Colour's sound");
  ok(!/-quiet/.test(await ev(`${colour}.currentSrc`)), "start: and that one has its sound");
  await click("button.hear");
  await until(`${colour}.paused`, 3000, "a second tap to stop it moving too");
}

// the site's styles must leave the plate as style.css draws it, and the panel must fit its column
async function plateIntact(name) {
  ok(await ev(`getComputedStyle(document.querySelector("#plate .bar.l")).position === "absolute" && getComputedStyle(document.querySelector("#plate .bar.l")).backgroundColor === "rgba(0, 0, 0, 0)"`), name + ": the plate's level bars are as style.css draws them");
  ok(await ev(`(() => { const w = document.querySelector("#panelWrap"); return w.scrollWidth <= w.clientWidth; })()`), name + ": the panel fits, with nothing to scroll sideways");
}
async function frames() { await until("typeof Nemesis !== 'undefined' && Nemesis.ready && !!Nemesis.worker", 20000, "the engine"); await ev(`(window.__st = null, Nemesis.worker.addEventListener("message", (e) => { if (e.data.ev === "frame") (window.__st = e.data.state, window.__knobs = e.data.knobs); }), 1)`); await until("window.__st !== null", 8000, "the first frame"); }
// where each wb_state value sits, by its name in web/src/WebState.def (web-state.js's reader run over the indices), so no number here goes stale
const WS = new Function(fs.readFileSync(path.join(root, "web/www/web-state.js"), "utf8") + "; return readState([...Array(STATE).keys()]);")();
const PLAYING = WS.playing, BPM = WS.bpm;
async function onlinePage() {
  await viewport(1400, 950);
  await goto("online.html");
  await common("online");
  const first = ["drumboy.wasm", "data/prs.bin", "data/kits.bin", "data/banks/index.bin", "data/samples/index.bin"].reduce((n, f) => n + zlib.gzipSync(fs.readFileSync(path.join(root, "web/www", f))).length, 0);
  ok(first < 1.3e6, `online: the engine and its lists are light, ${(first / 1e6).toFixed(2)} MB as the host packs them`);
  ok(await count("#demo, #sky") === 0 && await ev(`getComputedStyle(document.querySelector("body")).animationName`) === "none", "online: nothing moves behind the panel");
  await frames();
  await shot("online_laptop");
  ok(await ev(`[...document.querySelectorAll("#plate .key")].length`) === 42, "online: the panel has its keys");
  await until(`document.querySelector("#song").textContent === "Demo"`, 3000, "a first visit to open on DEMO, as the hardware does");
  await plateIntact("online");
  const off = await ev(`window.__st[${PLAYING}]`);
  ok(off === 0, "online: it boots stopped");
  await click('[data-key="PLAY"]');
  await until(`window.__st[${PLAYING}] === 1`, 3000, "PLAY to reach the firmware");
  await until("Nemesis.started", 6000, "the first key to start the sound");
  await click('[data-key="STOP"]');
  await until(`window.__st[${PLAYING}] === 0`, 3000, "STOP to reach the firmware");
  const bpm = await ev(`window.__st[${BPM}]`);
  await wheel('[data-key="T1"]', -40, 4);
  await until(`window.__st[${BPM}] > ${bpm}`, 3000, "a knob on the panel to turn the tempo");
  // a knob has stops: dragged far past the end its pointer stays there, the wheel goes no further, and a short drag covers the whole range
  await knobStops();
  await knobLists();
  await panelWiring();
  await stepKeys();
  ok(await ev(`(() => { const c = document.querySelector("#screen").getContext("2d").getImageData(0, 0, 960, 540).data; const seen = new Set(); for (let i = 0; i < c.length; i += 4000) seen.add(c[i]); return seen.size > 3; })()`), "online: the firmware's screen is drawn");
  ok(problems.length === 0, "online: still clean after playing: " + problems.join(" | "));
  await click("#more");
  ok(await ev(`document.querySelector("#menu").matches(":popover-open") && document.querySelector("#panelKeysHelp").getBoundingClientRect().height > 100`), "online: the menu opens, with the computer's keys in it");
  await key("Escape", "Escape", 27);
  ok(await ev(`!document.querySelector("#menu").matches(":popover-open")`), "online: and Escape closes it");
  for (const [w, h] of [[390, 844], [393, 727], [360, 640], [375, 560], [844, 390], [844, 340], [667, 330]]) await folded(w, h);   // a phone upright, with the browser's bars and a small one; then on its side
  for (const [w, h, least] of [[800, 600, 30], [1280, 720, 44]]) {   // a small window, a laptop
    await viewport(w, h); await goto("online.html");
    const name = `online, ${w}x${h}`;
    await wide(name);
    ok(await ev(`(() => { const p = document.querySelector("#plate").getBoundingClientRect(); return p.top >= 0 && p.left >= 0 && p.bottom <= innerHeight && p.right <= innerWidth; })()`), name + ": the whole panel is in the window");
    const size = await ev(`document.querySelector('[data-key="PLAY"]').getBoundingClientRect().width`);
    ok(size >= least, name + ": a key is wide enough for a finger: " + size);
  }
  await viewport(1400, 950);
  await arrival();
}

// The panel folded for a phone (web/www/play.css): everything is in the window and big enough, nothing lies on anything else, the ten lanes are one row, and
// with "All keys" out every key of the instrument is there. A key added to the panel and forgotten in play.css fails here.
async function folded(w, h, along = false) {
  const name = `online, phone ${w}x${h}${along ? ", with the lesson" : ""}`;
  await viewport(w, h, true); await goto("online.html", false, along); await wide(name);
  if (h > w) ok(await ev(`(() => { const a = [...document.querySelectorAll("#bar nav a")].map((e) => e.getBoundingClientRect()); return a.length === 5 && a.every((r) => r.width && r.height >= 44 && r.left >= 0 && r.right <= innerWidth); })()`), name + ": the five pages are in view, not in the menu");
  const look = () => ev(`[...document.querySelectorAll("#plate .key, #plate .enc, #plate .bezel, #allKeys, #more, #along")].map((e) => { const r = e.getBoundingClientRect(); return { n: e.dataset.key || e.id || "screen", x: r.x, y: r.y, w: r.width, h: r.height, enc: e.classList.contains("enc"), lane: e.classList.contains("step") }; }).filter((r) => r.w)`);
  const sound = (all, what, least) => {
    const out = all.filter((r) => r.x < -0.5 || r.y < -0.5 || r.x + r.w > w + 0.5 || r.y + r.h > h + 0.5).map((r) => r.n);
    ok(out.length === 0, `${name}, ${what}: all of it is in the window: ${out.join(" ")}`);
    const over = [];
    all.forEach((a, i) => all.slice(i + 1).forEach((b) => { if (a.x + a.w - b.x > 1 && b.x + b.w - a.x > 1 && a.y + a.h - b.y > 1 && b.y + b.h - a.y > 1) over.push(a.n + " and " + b.n); }));
    ok(over.length === 0, `${name}, ${what}: nothing lies on anything else: ${over.join(", ")}`);
    const small = all.filter((r) => r.n !== "screen" && Math.min(r.w, r.h) < (r.lane ? 30 : least)).map((r) => `${r.n} ${r.w.toFixed()}x${r.h.toFixed()}`);
    ok(small.length === 0, `${name}, ${what}: a thumb finds every key: ${small.join(", ")}`);
    const lanes = all.filter((r) => r.lane);
    ok(lanes.length === 10 && lanes.every((r) => r.y === lanes[0].y), `${name}, ${what}: the ten lanes are one row`);
  };
  if (along) await until(`document.querySelector("#alongAt").textContent`, 8000, "the lesson's words");   // (the page is loaded before they are)
  if (along) {   // (no step's words are longer than the room the strip has, or the panel would jump under the thumb)
    const tall = await ev(`(async () => { const p = document.querySelector("#alongSays"), was = p.innerHTML, h = [p.parentNode.offsetHeight]; for (const s of (await (await fetch("lessons.json")).json()).flatMap((l) => l.steps)) { p.textContent = s.say.replace(/\\{key \\d+\\}/g, "[k] World").replace(/[{}]/g, ""); h.push(p.parentNode.offsetHeight, p.parentNode.scrollHeight); } p.innerHTML = was; return h; })()`);
    ok(tall.every((x) => x === tall[0]), `${name}: every step's words have room: ${tall.join(" ")}`);
  }
  const played = await look();
  const least = along ? 32 : 36;   // (the words take a row's worth of the room)
  sound(played, "folded", least);
  ok(played.filter((r) => r.enc).length === 8, name + ": the eight knobs are out");
  await click("#allKeys");
  const all = await look();
  sound(all, "all keys", least);
  const lost = (await ev("Object.keys(plateKeys)")).filter((n) => !all.some((r) => r.n === n));
  ok(lost.length === 0, name + ": every key and knob is there with all keys out: " + lost.join(" "));
  await click('[data-key="WORLD"]');
  ok(await ev(`!document.querySelector("#plate").classList.contains("open")`), name + ": choosing a page folds the keys again");
}

// The first minute, played along with (web/www/app-lesson.js): each step waits for what it asks, lights it, and goes on after it
async function lessonPage() {
  const said = () => text("#alongSays"), at = (n) => until(`document.querySelector("#alongAt").textContent === "${n} of 6"`, 20000, `step ${n} of the lesson`);
  const lit = (...keys) => until(`[...document.querySelectorAll("#plate .wanted")].map((e) => e.dataset.key || e.id).join() === ${JSON.stringify(keys.join())}`, 3000, keys.join() + " to be lit");
  const open = `document.body.classList.contains("along") && document.querySelector("#along").getBoundingClientRect().height > 20`;
  for (const [w, h] of [[393, 727], [360, 640], [844, 390], [667, 330]]) await folded(w, h, true);
  // the words come late, as they do to a slow phone: their room is kept from the first picture of the panel, so nothing moves when they are there
  const slow = await call("Page.addScriptToEvaluateOnNewDocument", { source: `{ const get = fetch; window.fetch = async (u, ...o) => { if (/lessons\.json/.test(u)) await new Promise((r) => setTimeout(r, 700)); return get(u, ...o); };
    window.__at = new Set(); const look = () => { const b = document.querySelector("#plate .bezel")?.getBoundingClientRect(); if (b?.height) __at.add([b.x, b.y, b.width].map(Math.round).join()); requestAnimationFrame(look); }; look(); }` });
  for (const [w, h] of [[393, 727], [360, 640], [844, 390], [768, 1024], [1280, 720]]) {
    await viewport(w, h, w < 1000); await goto("online.html", false, true);
    await until(`document.querySelector("#alongAt").textContent`, 8000, "the late lesson's words"); await sleep(200);
    ok(await ev("__at.size") === 1, `lesson, ${w}x${h}: the panel stands still when the words come late: ` + await ev(`[...__at].join(" | ")`));
  }
  await call("Page.removeScriptToEvaluateOnNewDocument", { identifier: slow.identifier });
  for (const [w, h, phone] of [[393, 727, true], [1280, 720, false]]) {
    const name = `lesson, ${w}x${h}`, pic = (n) => shot(`lesson_${w}_${n}`);
    await viewport(w, h, phone); await goto("online.html", false, true); await frames();
    ok(await ev(open), name + ": a first visit has it");
    ok(await ev(`(() => { const p = document.querySelector("#plate").getBoundingClientRect(); return p.bottom <= innerHeight + 0.5 && p.right <= innerWidth + 0.5; })()`), name + ": the whole panel is in the window under it");
    await ev(`(window.__at = new Set(), window.__watch = setInterval(() => { const r = document.querySelector("#plate .bezel").getBoundingClientRect(); if (!document.querySelector("#plate").classList.contains("open") && document.querySelector("#along").offsetHeight) __at.add([r.x, r.y, r.width].map(Math.round).join()); }, 15), 1)`);
    await lit("PLAY"); await pic(1);
    await click('[data-key="PLAY"]');
    await at(2); await lit("LAYER 2", "LAYER 9"); await pic(2);
    await click('[data-key="LAYER 2"]'); await lit("LAYER 9");
    await click('[data-key="PLAY"]'); await lit("PLAY");
    ok(/^First, press .*Play\.$/.test(await said()), name + ": stopped, it says to play first: " + await said());
    await click('[data-key="PLAY"]'); await lit("LAYER 9");
    await click('[data-key="LAYER 9"]');
    await at(3); await lit("FILL");
    await click('[data-key="FILL"]'); await sleep(200);
    await lit("FILL"); await pic(3);   // (a tap is not a bar)
    await click('[data-key="FILL"]', 1500);
    await at(4); await lit("RIGHT"); await pic(4);
    await click('[data-key="RIGHT"]');
    await at(5); await lit("LAYER 3"); await pic(5);
    await click('[data-key="LAYER 3"]');
    if (phone) { await lit("allKeys"); await click("#allKeys"); }
    await lit("WORLD"); await pic("5b");
    await click('[data-key="WORLD"]');
    await at(6); await lit("B3"); await pic(6);
    if (phone) await click("#allKeys");
    await click('[data-key="HOME"]'); await lit(phone ? "allKeys" : "WORLD");
    if (phone) await click("#allKeys");
    await click('[data-key="WORLD"]'); await lit("B3");
    await drag('[data-key="B3"]', -150);
    await until(`document.querySelector("#alongSkip").textContent === "Done"`, 20000, "the lesson's end");
    await lit(); await pic("end");
    if (!phone) for (const k of await ev(`Object.keys(plateKeys)`)) { const [x, y] = await centre(`[data-key="${k}"]`); await call("Input.dispatchMouseEvent", { type: "mouseMoved", x, y }); await sleep(20); }   // (every tip under the panel, the long ones too)
    ok(await ev(`(clearInterval(__watch), __at.size)`) === 1, name + ": the panel stands still under every step's words: " + await ev(`[...__at].join(" | ")`));
    await click("#alongSkip");
    ok(!await ev(open), name + ": Done closes it");
    await openLesson("play-it", phone);
    await at(1); ok(await ev(open), name + ": the list has it again");
    await click("#alongSkip");
    ok(!await ev(open) && await ev(`localStorage.getItem("folly-lesson-play-it") === "1"`), name + ": Skip closes it, and it stays closed");
    ok(problems.length === 0, name + ": the console is clean: " + problems.join(" | "));
  }
}

async function openLesson(name, phone) {
  if (phone) { await click("#more"); await click("#menuLessons"); } else await click("#lessonsOpen");
  await click(`#lessonList [data-lesson="${name}"]`);
}
// Every lesson from start to end, by a hand that does only what is lit: its song comes, each step can be met, and none waits for what the panel can't do
async function everyLesson() {
  const must = async (...a) => { if (!await until(...a)) throw new Error(a[2] + "; the strip says: " + await text("#along")); };
  const quick = await call("Page.addScriptToEvaluateOnNewDocument", { source: `{ const get = fetch; window.fetch = async (u, ...o) => { const r = await get(u, ...o); if (!/lessons\.json/.test(u)) return r; return new Response((await r.text()).replace(/(}\\],"bars":)\\d+/g, "$10")); }; }` });   // (nobody listens here; a step that is only a wait keeps its bars)
  await viewport(1280, 720); await goto("online.html"); await frames();
  const lessons = await ev(`(async () => (await fetch("lessons.json")).json())()`);
  const hand = (type, sel, button = "left", dy = 0) => centre(sel).then(([x, y]) => call("Input.dispatchMouseEvent", { type, x, y: y + dy, button, buttons: type === "mouseReleased" ? 0 : button === "right" ? 2 : 1, clickCount: 1 }));
  for (const l of lessons) {
    const name = "lesson " + l.name;
    console.log("  " + name);
    await openLesson(l.name, false);
    await must(`document.querySelector("#alongAt").textContent.startsWith("1 of")`, 15000, name + ": its song to come");
    for (const [i, step] of l.steps.entries()) {
      await must(`document.querySelector("#alongAt").textContent.startsWith("${i + 1} of")`, 30000, `${name}: step ${i + 1}`);
      let pinned = null;
      for (const goal of step.do) {
        const sel = `[data-key="${"knob" in goal ? await ev(`document.querySelectorAll("#plate .enc")[${goal.knob}].dataset.key`) : "lane" in goal ? "LAYER " + goal.lane : await ev(`Object.keys(plateKeys).find((n) => plateKeys[n].k === ${goal.key})`)}"]`;
        if (goal.with && !(await ev(`!!document.querySelector("#plate .pinned")`))) {
          pinned = `[data-key="${await ev(`Object.keys(plateKeys).find((n) => plateKeys[n].k === ${goal.with})`)}"]`;
          await must(`document.querySelector(${JSON.stringify(pinned)}).classList.contains("wanted")`, 3000, `${name}: step ${i + 1}: the key to hold is lit`);
          await hand("mousePressed", pinned, "right"); await hand("mouseReleased", pinned, "right");
        }
        await must(`document.querySelector(${JSON.stringify(sel)}).classList.contains("wanted")`, 5000, `${name}: step ${i + 1}: ${sel} is lit`);
        if ("knob" in goal) {
          await sleep(350);   // a hand rests before the next knob: without 300 ms (feel::kSpentMs) it is still the last lane's turn, and is dropped
          const up = "at" in goal ? null : !("to" in goal) || goal.to > goal.from;
          for (let n = 0; n < 60 && (n === 0 || await ev(`document.querySelector(${JSON.stringify(sel)}).classList.contains("wanted") && document.querySelector("#alongAt").textContent.startsWith("${i + 1} of")`)); ++n) {
            const way = up ?? (await ev(`window.__knobs[${goal.knob}]`)) < goal.at;
            await wheel(sel, way ? -40 : 40, "to" in goal ? 4 : 1); await sleep(80);
          }
        } else if (goal.hold || !step.do.includes(goal) || (l.name === "play-a-card" && i === 0)) {
          const pin = !goal.hold;
          await hand("mousePressed", sel, pin ? "right" : "left"); if (!pin) await sleep(1500); await hand("mouseReleased", sel, pin ? "right" : "left");
        } else await click(sel);
      }
      if (pinned) await click(pinned);
    }
    await must(`document.querySelector("#alongSkip").textContent === "Done"`, 40000, name + ": its end");
    for (const key of await ev(`[...document.querySelectorAll("#plate .pinned")].map((e) => e.dataset.key)`)) await click(`[data-key="${key}"]`);
    ok(await ev(`!!document.querySelector('#lessonList [data-lesson="${l.name}"].seen')`), name + ": the list has it ticked");
  }
  await call("Page.removeScriptToEvaluateOnNewDocument", { identifier: quick.identifier });
  ok(problems.length === 0, "every lesson: the console is clean: " + problems.join(" | "));
}

// What the player makes is there when the page is opened again, goes into a copy and comes out of one
async function keptPage() {
  await viewport(1400, 950);
  await goto("online.html");
  await frames();
  const bpm = () => ev(`window.__st[${BPM}]`), says = () => text("#keptState");
  const turnTo = async (dy) => { const was = await bpm(); await wheel('[data-key="T1"]', dy, 3); await until(`window.__st[${BPM}] !== ${was}`, 3000, "the tempo to change"); await sleep(1500); return bpm(); };   // (a rest: then it is kept)
  await until(`/stay in this browser/.test(document.querySelector("#keptState").textContent)`, 3000, "the page to say where the songs are");
  const first = await turnTo(-40);
  await goto("online.html", true);
  await frames();
  ok(await bpm() === first, "kept: the song is there when the page is opened again: " + await bpm() + ", left at " + first);
  // a copy, taken now, and opened after the song has changed
  await ev(`window.__copy = null; { const make = URL.createObjectURL; URL.createObjectURL = (b) => { b.arrayBuffer().then((x) => (window.__copy = Array.from(new Uint8Array(x)))); return make(b); }; } 1`);
  await click("#more"); await click("#copyOut");
  await until("window.__copy", 5000, "a copy to be handed over");
  const copy = await ev("window.__copy");
  ok(String.fromCharCode(...copy.slice(0, 12)) === "FOLLY COPY 1", "kept: the copy says what it is");
  const second = await turnTo(40);
  ok(second !== first, "kept: the song has changed since the copy");
  const openFile = (bytes) => ev(`(() => { const d = new DataTransfer(); d.items.add(new File([new Uint8Array(${JSON.stringify(bytes)})], "My Folly.folly")); const f = document.querySelector("#copyFile"); f.files = d.files; f.dispatchEvent(new Event("change")); })()`);
  await openFile(copy.slice(0, -5));
  await until(`/cut short/.test(document.querySelector("#toast").textContent)`, 3000, "a damaged copy to be refused");
  ok(await bpm() === second, "kept: and nothing has changed");
  dialogs.length = 0;
  await ev("window.__leaving = 1");
  await openFile(copy);
  await until("!window.__leaving && document.readyState === 'complete'", 8000, "the page to start again on the copy");
  ok(dialogs.length === 1 && /replaces/.test(dialogs[0].message), "kept: it asks before it replaces the songs here");
  await frames();
  ok(await bpm() === first, "kept: the copy's song is the one that plays: " + await bpm());
  // a second page on the same browser plays, and says it keeps nothing
  await ev(`(() => { const f = document.createElement("iframe"); f.id = "twin"; f.src = "online.html"; document.body.append(f); })()`);
  await until(`/another tab/.test(document.querySelector("#twin").contentDocument?.querySelector("#keptState")?.textContent)`, 20000, "a second page to say it keeps nothing");
  ok(/stay in this browser/.test(await says()), "kept: the first page still does");
  ok(problems.length === 0, "kept: the console is clean: " + problems.join(" | "));
}

// Online Folly before the engine is up, and where it never will be. The page's Worker is wrapped before the page's own script runs.
async function arrival() {
  const visit = async (source, fn) => {
    const { identifier } = await call("Page.addScriptToEvaluateOnNewDocument", { source });
    try { await goto("online.html"); await fn(); } finally { await call("Page.removeScriptToEvaluateOnNewDocument", { identifier }); }
  };
  const note = () => text("#screenNote"), state = () => text("#audioState");
  const enter = () => key("Enter", "Enter", 13);
  // the engine is held back: PLAY pressed meanwhile is kept, and played when it is up
  await visit(`{ const W = Worker; window.Worker = class extends W { postMessage(m, ...t) { if (m.cmd === "init") window.__go = () => super.postMessage(m, ...t); else super.postMessage(m, ...t); } }; }`, async () => {
    ok(await note() === "Loading" && await state() === "loading", "arrival: the page says it is loading: " + await note() + ", " + await state());
    await key(" ", "Space", 32);
    ok(await count("#plate .kept") === 1, "arrival: a PLAY pressed early is kept, and its key shows it");
    await until("Nemesis.started", 6000, "the audio to start before the engine");
    await sleep(1200);   // (the underrun count is read once a second)
    ok(await state() === "loading", "arrival: no sound is claimed while it loads: " + await state());
    await ev("__go(); 1");
    await frames();
    await until(`window.__st[${PLAYING}] === 1`, 3000, "the early PLAY to play");
    ok(await note() === "" && await count("#plate .kept") === 0 && /^audio on/.test(await state()), "arrival: the note is gone and the sound is on: " + await state());
    // the keyboard alone: Tab reaches a key, and Enter presses that key, not the panel's OK
    await ev(`document.querySelector('[data-key="STOP"]').focus()`); await enter();
    await until(`window.__st[${PLAYING}] === 0`, 3000, "Enter on the focused STOP key to stop");
  });
  await visit(`{ const W = Worker; window.Worker = class extends W { constructor() { super("no-such-file.js"); } }; }`, async () => {
    await until(`/did not load/.test(document.querySelector("#screenNote").textContent)`, 5000, "a failed load to be said on the screen");
    ok(await state() === "did not load", "arrival: the strip says so too: " + await state());
  });
  await visit("delete window.AudioWorkletNode", async () => {
    ok(/This browser lacks/.test(await text("#noEngine")) && await note() === "", "arrival: a browser that cannot run it is told so");
  });
}

// STEPS and NOTES from a computer keyboard: an arrow stays on the lane, S and W open the two pages, L goes home
async function stepKeys() {
  const key = async (k, code, vk) => { for (const type of ["keyDown", "keyUp"]) await call("Input.dispatchKeyEvent", { type, key: k, code, windowsVirtualKeyCode: vk }); };
  await click('[data-key="HOME"]');
  await click('[data-key="LAYER 3"]');
  await click('[data-key="STEPS"]');
  await until(`window.__st[${WS.mode}] === 1`, 3000, "STEPS to open");
  const lane = await ev(`window.__st[${WS.lane}]`);
  await key("ArrowRight", "ArrowRight", 39);
  await sleep(200);
  ok(await ev(`window.__st[${WS.lane}]`) === lane && await ev(`window.__st[${WS.mode}]`) === 1, "STEPS: an arrow goes along the steps, not to another lane or page");
  await key("w", "KeyW", 87);
  const named = (n) => until(`document.querySelector("#pageName").textContent === "${n}"`, 2000, "the page's name to be " + n);   // (what a phone shows between the arrows)
  await until(`window.__st[${WS.mode}] === 13`, 3000, "W to open NOTES");   // (Mode::Notes: a mode's number is append-only)
  await named("Notes");
  await key("s", "KeyS", 83);
  await until(`window.__st[${WS.mode}] === 1`, 3000, "S to open STEPS again");
  await named("Steps");
  await key("l", "KeyL", 76);
  await until(`window.__st[${WS.mode}] === 0`, 3000, "L to leave");
  ok(problems.length === 0, "STEPS's keys: the console is clean: " + problems.join(" | "));
}

// EXPORT in the browser: the panel's own keys, and what comes out of them
async function exportPanel() {
  await viewport(1400, 950);
  await goto("online.html");
  await frames();
  await ev("Nemesis.startAudio()");
  await until("Nemesis.started", 6000, "the audio to start");
  await click(plateSel("PROJECTS")); await sleep(150);
  await wheel(plateSel("B1"), -40, 100); await sleep(200);   // (well past the list's length: it stops at the last row)
  await until(`window.__st[${WS.projSub}] === 2`, 3000, "PROJECTS' last row, EXPORT");
  const made = async (name, n, press = true) => {
    const was = await ev(`Nemesis.exports.length`);
    if (press) await click(plateSel("OK"));
    await until(`Nemesis.exports.length >= ${was + n}`, 60000, name);
    return (await ev(`JSON.parse(JSON.stringify(Nemesis.exports))`)).slice(was);
  };
  const wav = await made("a song to a WAV", 1);
  ok(wav[0].name === "Song 1.wav" && wav[0].size > 500000, "export: a WAV comes to the browser: " + JSON.stringify(wav));
  await wheel(plateSel("B3"), -30); await sleep(200);
  ok(await ev(`window.__st[${WS.exportKind}]`) === 1, "export: B3 goes to STEMS");
  const stems = await made("stems", 3);
  ok(stems.length >= 3 && stems.every((f) => /^Song 1 lane \d\d /.test(f.name) && f.name.endsWith(".wav") && f.size > 44), "export: a stem for each lane: " + stems.map((f) => f.name).join(", "));
  await wheel(plateSel("B3"), -30); await sleep(200);
  const midi = await made("a MIDI file", 1);
  ok(midi[0].name === "Song 1.mid" && midi[0].size > 100, "export: and a MIDI file: " + JSON.stringify(midi));
  ok(problems.length === 0, "export: the console is clean: " + problems.join(" | "));
}

// The keys as they sit on the plate, row by row, the left block and then the right, are the bits on the port expanders in order (PanelState.h); the left block's last bit is the KNOBS key, drawn apart. Every other test goes by key name, so a print on the wrong key passes them. Both sides here are code: where a key is on the real plate comes from the board.
async function panelWiring() {
  const read = (f) => fs.readFileSync(new URL("../../firmware/src/" + f, import.meta.url), "utf8");
  const names = read("app/PanelState.h").match(/enum class Key\b[^{]*\{([^}]*)\}/)[1].replace(/\/\/.*/g, "").split(",").map((k) => k.trim()).filter(Boolean);
  const table = (n) => read("app/PanelState.h").match(new RegExp(n + "\\[kKeysABlock\\] = \\{([^}]*)\\}"))[1].split(",").map((k) => k.trim().replace("Key::", ""));
  const wired = [...table("kLeftKeys").slice(0, 15), ...table("kRightKeys")];
  const plate = await ev(`[...KEYS].sort((a, b) => (a[1] > 1000) - (b[1] > 1000) || a[2] - b[2] || a[1] - b[1]).map((k) => ({ key: k[0], at: k[1] + "," + k[2], face: k[3], name: k[4] }))`);
  ok(wired.length === 31 && plate.length === 31, "panel: all 31 keys are compared");
  ok(new Set(plate.map((k) => k.at)).size === 31, "panel: no two keys in one place");
  wired.forEach((k, i) => ok(names[plate[i].key] === k, `panel: ${plate[i].name} is where the board has ${k}: the panel has ${names[plate[i].key]}`));
  const faces = await ev(`Object.fromEntries(["rec", "plus", "ringS", "minus"].map((g) => [g, glyph(g)]))`);
  for (const [face, key, name] of [["rec", "Add", "ADD"], ["plus", "Up", "UP"], ["ringS", "Clear", "CLEAR"], ["minus", "Down", "DOWN"]]) {
    const k = plate.find((p) => names[p.key] === key);
    ok(k.name === name && k.face === faces[face], `panel: ${key} prints ${face} and is called ${name}: it prints ${Object.keys(faces).find((f) => faces[f] === k.face)} and is called ${k.name}`);
  }
  const keyboard = await ev(`["+", "-", ".", "Backspace"].map((k) => KEYMAP[k]).join()`);
  ok(keyboard === "UP,DOWN,ADD,CLEAR", "panel: the computer keyboard's + and - are the printed ones: " + keyboard);
}

// ---- the install page
async function installPage() {
  await goto("install.html");
  const t = await ev("document.body.innerText");
  for (const w of ["tried on one device", "no warranty", "Windows", "macOS", "backup", "Going back to the original firmware"]) ok(t.toLowerCase().includes(w.toLowerCase()), "install: mentions " + w);
  ok(t.indexOf("no warranty") < t.toLowerCase().indexOf("installing on windows"), "install: the disclaimer comes before the steps");
  const version = fs.readFileSync(path.join(root, "docs", "VERSION.txt"), "utf8").trim(), repo = "https://github.com/dralgorhythm/folly";
  ok(await ev(`document.querySelector("#download").href`) === `${repo}/releases/download/v${version}/folly-${version}-install.zip`, "install: the download is this version's release");
  ok(await ev(`document.querySelector("#source").href`) === `${repo}/tree/v${version}`, "install: the source is this version's");
  await common("install");
}

// the manual: the menu marks it, every link inside it lands somewhere, every image and the PDF are there
async function manualPage() {
  await goto("manual.html");
  ok(await ev(`document.querySelector('#bar nav a[aria-current="page"]')?.getAttribute("href")`) === "manual.html", "manual: the menu marks it as the current page");
  ok(await text("h1") === "Manual", "manual: it has its title");
  const lost = await ev(`[...document.querySelectorAll('a[href^="#"]')].filter((a) => !document.getElementById(a.getAttribute("href").slice(1))).map((a) => a.getAttribute("href"))`);
  ok(await ev(`document.querySelectorAll('a[href^="#"]').length`) >= 32, "manual: the contents and the cross references are links");
  ok(lost.length === 0, "manual: every link in the page has a target: " + lost.join(" "));
  const ids = await ev(`[...document.querySelectorAll("[id]")].map((e) => e.id)`);
  ok(new Set(ids).size === ids.length, "manual: no id is used twice");
  const broken = await ev(`Promise.all([...document.querySelectorAll("img")].map((i) => { i.loading = "eager"; return i.decode().then(() => null, () => i.getAttribute("src")); })).then((r) => r.filter(Boolean).concat([...document.querySelectorAll("img")].filter((i) => !i.naturalWidth).map((i) => i.getAttribute("src"))))`);
  ok(await ev(`document.images.length`) > 20, "manual: it has its screens");
  ok(broken.length === 0, "manual: every image loads: " + broken.join(" "));
  ok(await ev(`[...document.querySelectorAll("svg image")].length`) >= 1 && await ev(`fetch(document.querySelector("svg image").href.baseVal, { method: "HEAD" }).then((r) => r.ok)`), "manual: the panel drawing has its screen");
  if (noDownloads) console.log("not checked: the manual's PDF (NEMESIS_NO_DOWNLOADS)");
  else ok(await ev(`fetch(document.querySelector("#pdf").href, { method: "HEAD" }).then((r) => r.status === 200)`), "manual: the PDF is there");
  const t = await ev("document.body.innerText");
  for (const w of ["no warranty", "Windows", "macOS", "Bare Bones", "tried on one drumboy pro"]) ok(t.toLowerCase().includes(w.toLowerCase()), "manual: mentions " + w);
  ok(await ev(`(() => { const a = document.querySelector('#install a[href="install.html"]'); return !!a && a.offsetParent !== null && !!(document.querySelector("#disclaimer").compareDocumentPosition(a) & 4); })()`), "manual: the way to the install page, after the disclaimer");
  ok(await ev(`[...document.querySelectorAll(".only-paper")].every((e) => e.offsetParent === null)`), "manual: what is only in the PDF is not on the page");
  await wide("manual, wide");
  await shot("manual_top");
  await ev(`document.documentElement.style.scrollBehavior = "auto"; document.querySelector("#step").scrollIntoView(); 1`);
  await sleep(300);
  await shot("manual_chapter");
  await until(`document.querySelector('#side a.c[aria-current]')?.hash === "#step"`, 3000, "the contents to mark the chapter on screen");
  const find = async (word) => ev(`(() => { const b = document.querySelector("#side input"); b.value = ${JSON.stringify(word)}; b.dispatchEvent(new Event("input")); return [...document.querySelectorAll(".side-found a")].map((a) => document.getElementById(a.hash.slice(1)) ? a.innerText : "DEAD " + a.hash); })()`);
  for (const w of ["LFO", "sidechain", "p-lock", "pattern", "solo", "swing", "SD card"]) { const r = await find(w); ok(r.length > 0 && !r.some((x) => x.startsWith("DEAD")), `manual: Find knows ${w}: ${r.join(" / ")}`); }
  await find("");
  await viewport(390, 844, true);
  await sleep(200);
  await wide("manual, phone");
  await click("#sidebar-bar button");
  await until(`document.querySelector("#side").matches(":popover-open")`, 3000, "the manual's contents to open on a phone");
  await ev(`document.querySelector("#side").hidePopover()`);
  await shot("manual_phone");
  await viewport(1400, 950);
  await common("manual");
}

// the credits: who made what this is built on, and the way to the full texts
async function creditsPage() {
  await goto("credits.html");
  ok(await ev(`document.querySelector('#bar nav a[aria-current="page"]')?.getAttribute("href")`) === "credits.html", "credits: the menu marks it as the current page");
  const t = await ev("document.body.innerText");
  for (const w of ["Ulf Sandfrost", "modified version of Nemesis", "Randomwaves", "Emilie Gillet", "GNU General Public License", "no warranty"]) ok(t.includes(w), "credits: mentions " + w);
  ok(await ev(`fetch(document.querySelector('a[href="LICENSES.txt"]').href, { method: "HEAD" }).then((r) => r.ok)`), "credits: the licence texts are there");
  await wide("credits, wide");
  await viewport(390, 844, true);
  await sleep(200);
  await wide("credits, phone");
  await viewport(1400, 950);
  await common("credits");
}

const count = (sel) => ev(`document.querySelectorAll(${JSON.stringify(sel)}).length`);
const plateSel = (n) => `[data-key="${n}"]`;
async function key(name, code, vk) {
  await call("Input.dispatchKeyEvent", { type: "rawKeyDown", key: name, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  await call("Input.dispatchKeyEvent", { type: "keyUp", key: name, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
  await sleep(40);
}

// drives this tab from now on
let tabId;
async function attach(id) {
  goto.was = null;   // (the script it runs first belongs to the tab before)
  tabId = id;
  ws = new WebSocket(`ws://127.0.0.1:${port}/devtools/page/${id}`);
  await new Promise((r, no) => { ws.onopen = r; setTimeout(() => no(new Error("Chrome did not open its tab in 10 s")), 10000); });
  ws.onmessage = (m) => {
    const d = JSON.parse(m.data);
    if (d.id && pending.has(d.id)) { const p = pending.get(d.id); pending.delete(d.id); d.error ? p.rej(new Error(JSON.stringify(d.error))) : p.res(d.result); }
    else if (d.method === "Page.javascriptDialogOpening") { dialogs.push(d.params); call("Page.handleJavaScriptDialog", { accept: leavePage }); }
    else if (d.method === "Inspector.targetCrashed") { crashed = true; for (const p of pending.values()) p.rej(new Error("Chrome's tab crashed")); pending.clear(); }
    else if (d.method === "Runtime.exceptionThrown") problems.push(d.params.exceptionDetails.exception?.description || d.params.exceptionDetails.text);
    else if (d.method === "Runtime.consoleAPICalled" && d.params.type === "error") problems.push(d.params.args.map((a) => a.value ?? a.description ?? "").join(" "));
    else if (d.method === "Log.entryAdded" && d.params.entry.level === "error") problems.push(d.params.entry.text + " " + (d.params.entry.url || ""));
  };
  for (const dom of ["Runtime", "Log", "Page", "DOM"]) await call(dom + ".enable");
}
// a tab nobody has touched, in place of this one: Chrome loses the touches it is told to make in a tab where two fingers were down before its last page change (#1688)
async function freshTab() {
  const old = tabId, { targetId } = await call("Target.createTarget", { url: "about:blank" });
  await attach(targetId);
  await call("Target.closeTarget", { targetId: old });
}

// A cold Chrome on a CI runner can take well over 10 s to answer. One that has stood still at its start takes the connection and never answers: hence a
// limit on each question.
async function firstTab() {
  const t0 = Date.now();
  while (Date.now() - t0 < 30000 && chrome.exitCode === null) {
    try {
      const tab = (await (await fetch(`http://127.0.0.1:${port}/json`, { signal: AbortSignal.timeout(5000) })).json()).find((t) => t.type === "page");
      if (tab) return attach(tab.id);
    } catch {}
    await sleep(200);
  }
  throw new Error(chrome.exitCode !== null ? `Chrome exited (${chrome.exitCode}) before its debug port opened` : `Chrome's debug port ${port} did not answer in 30 s`);
}

(async () => {
  start();
  try { await firstTab(); } catch (e) { console.log(e.message + ": a fresh start"); chrome.kill("SIGKILL"); start(); await firstTab(); }
  for (const [name, fn] of [["start", startPage], ["online", onlinePage], ["lesson", lessonPage], ["lessons", everyLesson], ["kept", keptPage], ["hands", () => hands({ root, call, ev, ok, goto, viewport, freshTab })], ["export", exportPanel], ["install", installPage], ["manual", manualPage], ["credits", creditsPage]]) {
    if (only ? !only.includes(name) : but?.includes(name)) continue;
    if (crashed) { crashed = false; await freshTab(); }
    console.log("page: " + name);   // the last one named is where a run stood still
    try { await fn(); } catch (e) { ok(false, name + " page stopped: " + e.message); }
  }
  console.log(checks + " checks, " + fails + " failed");
  await closeChrome(chrome, tmp);
  process.exit(fails ? 1 : 0);
})().catch(async (e) => { console.error("driver error", e); await closeChrome(chrome, tmp); process.exit(1); });
