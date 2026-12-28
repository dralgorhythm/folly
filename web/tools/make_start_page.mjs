// Makes the site's start page, web/www/index.html, from web/guide: page.html (the page), words.mjs (what it says), draw.mjs (its drawings). The page is not in
// git: web/serve.py and tools/make_site_zip.sh make it. Node 22+, no packages.
//
//   node web/tools/make_start_page.mjs              write the page
//   node web/tools/make_start_page.mjs --check      write nothing; fail on a World, engine, effect, card, key or knob the firmware no longer has (tools/check_all.sh)
//   node web/tools/make_start_page.mjs --release    write it, and fail on what may wait until a release: words, a drawing or a film still missing
//
// What there is comes from the firmware: web/manual/facts.json, content/deck/cards.json and web/film. Something new is on the page by itself, with its line from
// web/manual/words.txt. The films and sounds are the ones in web/www/film (web/tools/film.py makes them); without them the page shows the screens as pictures.
import fs from "node:fs";
import path from "node:path";
import D from "../guide/draw.mjs";
import { flow } from "../guide/flow.mjs";
import * as words from "../guide/words.mjs";

const ROOT = path.join(import.meta.dirname, "..", ".."), WWW = path.join(ROOT, "web/www");
const read = (f) => fs.readFileSync(path.join(ROOT, f), "utf8");
const there = (f) => fs.existsSync(path.join(WWW, f));
const [checking, release] = ["--check", "--release"].map((a) => process.argv.includes(a));
const facts = JSON.parse(read("web/manual/facts.json")), cards = JSON.parse(read("content/deck/cards.json")).cards;
const wrong = [], later = [];
const esc = (t) => String(t).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/"/g, "&quot;");
const slug = (t) => t.toLowerCase().replace(/[^a-z0-9]+/g, "-");

// the line web/manual/words.txt has for a name, until the page has its own
const manual = {};
{
  let section = "";
  for (const line of read("web/manual/words.txt").split("\n")) {
    if (line.startsWith("[")) section = line.replace(/[[\]]/g, "").trim();
    else if (line.includes(": ") && !line.startsWith("#")) manual[`${section}/${line.slice(0, line.indexOf(": "))}`] = line.slice(line.indexOf(": ") + 2).replace(/\{\{\w+:([^{}]*\/)?([^{}]*)\}\}|`/g, "$2");
  }
}
// a list of the firmware's beside the words for it: what is gone is wrong, what is new can wait
function known(what, names, mine) {
  for (const n of Object.keys(mine)) if (!names.includes(n)) wrong.push(`web/guide/words.mjs has words for the ${what} ${n}, and the firmware has none`);
  for (const n of names) if (!mine[n]) later.push(`the ${what} ${n} has no words of its own in web/guide/words.mjs`);
}
const drawn = (id, what, empty) => {
  if (D[id]) return D[id]();
  later.push(`${what} has no drawing ${id} in web/guide/draw.mjs`);
  return empty ? D[empty]() : "";
};

// ---- keys, as the panel prints them (web/www/panel.js)
const js = read("web/www/panel.js"), glyphs = Object.fromEntries([...js.matchAll(/^ {2}(\w+): '(<.*>)',$/gm)].map((m) => [m[1], m[2]]));
glyphs.grid = `<g fill="currentColor" stroke="none">${[26, 50, 74].flatMap((y) => [26, 50, 74].map((x) => `<circle cx="${x}" cy="${y}" r="5"/>`)).join("")}</g>`;
const face = (name) => {
  const k = facts.keys.find((q) => q.name === name);
  if (!k || (k.panel.length > 1 && !glyphs[k.panel])) { wrong.push(`no key is called ${name}`); return ""; }
  return k.panel.length > 1 ? `<g class="gl">${glyphs[k.panel]}</g>` : `<text x="50" y="70" text-anchor="middle" font-size="58">${k.panel}</text>`;
};
const chip = (name) => /^LANE \d+$/.test(name) ? `<span class="chip"><b>${name.slice(5)}</b></span>`
  : `<span class="chip" role="img" aria-label="${esc(facts.keys.find((k) => k.name === name)?.words ?? name)}"><svg viewBox="0 0 100 100">${face(name)}</svg></span>`;
const caps = D.caps();
const keys = (mine, isLeft) => {
  const names = facts.keys.filter((k) => k.left === isLeft).map((k) => k.name);
  known("key", names, mine);
  if (!isLeft && Object.keys(mine).join() !== names.join()) wrong.push(`the keys right of the screen sit in the order ${names.join(", ")}`);
  return Object.entries(mine).map(([n, [name, says, colour]], i) => `<div class="cap" style="--c:${colour}"><svg viewBox="0 0 56 56" aria-hidden="true"><rect class="w" x="5" y="5" width="47" height="47" rx="9"/>${caps[i % caps.length]}<g transform="translate(9 9) scale(.38)">${face(n)}</g></svg><b>${name}</b><span>${says}</span></div>`).join("");
};

// ---- films
const arrow = '<svg viewBox="0 0 10 10" aria-hidden="true"><path d="M1.4.6 9 5.2 1.7 9.6z"/></svg>';
const film = (name, label, says, still, beside = "") => {
  if (there(`film/${name}.mp4`)) return `<button class="pic" aria-pressed="false" aria-label="${esc(label)}"><video preload="none" playsinline data-poster="film/${name}.avif" data-src="film/${name}.mp4"></video><span class="btn">${arrow}${says}</span>${beside}</button>`;
  later.push(`no web/www/film/${name}.mp4: python3 web/tools/film.py ${name}`);
  return still && there(still) ? `<div class="pic"><img src="${still}" alt="" width="960" height="540" loading="lazy">${beside}</div>` : "";
};
const clock = (s) => `${Math.floor(s / 60)}:${String(Math.floor(s % 60)).padStart(2, "0")}`;

// ---- the Worlds, with the Starter that plays each
const starters = cards.filter((c) => c.suit === "starter");
const place = (w, at = Object.keys(words.worlds).indexOf(w.name)) => at < 0 ? facts.worlds.length : at;   // in the order of words.mjs, a new one last
const plays = facts.worlds.filter((w) => w.knobs.every(Boolean)).sort((a, b) => place(a) - place(b));   // (not Transport: it has readings only)
known("World", plays.map((w) => w.name), words.worlds);
const starterOf = (name) => read(`web/film/world-${slug(name)}.film`).match(/^starter (.+)$/m)?.[1];
const world = (w) => {
  const id = slug(w.name), [paper, ink, idea, text, good] = words.worlds[w.name] ?? ["#dfeae3", "#1d2a3a", "", manual[`worlds/${w.name}`] ?? "", ""];
  const sketch = drawn(id, `the World ${w.name}`), told = fs.existsSync(path.join(ROOT, `web/film/world-${id}.film`));
  if (sketch) for (const k of sketch.matchAll(/<tspan class="k">([^<]+)</g)) if (!w.knobs.includes(k[1])) wrong.push(`the drawing of ${w.name} names a knob ${k[1]}; its knobs are ${w.knobs.join(", ")}`);
  if (sketch) for (const k of w.knobs) if (k && !sketch.includes(`>${k}<`)) wrong.push(`the drawing of ${w.name} does not name its knob ${k}`);
  const song = told && starters.find((s) => s.name.toUpperCase() === starterOf(w.name))?.name;
  const goes = good ? `For ${good}${song ? `, as in ${song}` : ""}.` : "";
  return `<article class="leaf" id="${id}" style="--g:${paper};--t:${ink}"><div class="in"><div class="draw"><h3>${w.name}</h3>${idea ? `<p class="idea">${idea}</p>` : ""}${sketch}</div><div class="tell"><p>${esc(text)}</p>${film(`world-${id}`, `Play ${w.name}. ${goes}`, "Hear it", `manual/screens/world_${id}.png`, goes && `<span class="note">${goes}</span>`)}</div></div></article>`;
};

// ---- engines, echoes, rooms
const engines = [...facts.engines, "SAMPLER"], models = (e) => facts.models[e].map((m) => m[0]);
known("engine", engines, words.engines); known("echo", models("DELAY"), words.echoes); known("room", models("REVERB"), words.rooms); known("lane effect", facts.laneEffects, words.laneEffects);
const HOW = "https://github.com/dralgorhythm/folly/blob/main/docs/CHANGING.md";   // how to add one of anything
const next = `<a class="tile next" href="${HOW}">${D["e-next"]()}<b>next</b><span>add one</span></a>`;
const engine = (n) => {
  const inside = `${drawn(`e-${slug(n)}`, `the engine ${n}`, "e-next")}<b>${n}</b><span>${esc(words.engines[n] ?? manual[`engines/${n}`] ?? "")}</span>`, sound = `film/sound-${slug(n)}.mp3`;
  if (there(sound)) return `<button class="tile" data-a="${sound}" aria-label="Hear ${n}">${inside}</button>`;
  later.push(`no web/www/${sound}: python3 web/tools/film.py sound-${slug(n)}`);
  return `<div class="tile">${inside}</div>`;
};
const effects = (p, list, mine, section) => list.map((n) => `<div class="tile">${drawn(`${p}-${slug(n)}`, `the effect ${n}`, "e-next")}<b>${n}</b><span>${esc(mine[n] ?? manual[`${section}/${n}`] ?? "")}</span></div>`).join("");

// ---- the eight knobs of a page as they sit, four above its screen and four below: the names are the firmware's (docs/CONTROLS.md)
const moving = (name, still) => {   // a film that runs without its sound while it is in sight (web/www/guide.js)
  if (there(`film/${name}.mp4`)) return `<video class="moves" preload="none" muted loop playsinline aria-hidden="true" data-poster="film/${name}.avif" data-src="film/${name}.mp4" data-quiet="film/${name}-quiet.mp4"></video>`;
  later.push(`no web/www/film/${name}.mp4: python3 web/tools/film.py ${name}`);
  return `<img src="${still}" alt="" width="960" height="540" loading="lazy">`;
};
const eight = (name) => {
  const row = read("docs/CONTROLS.md").split("\n").map((l) => l.split("|").map((c) => c.trim())).find((c) => c[2] === name || `${c[1]}/${c[2]}` === name), screen = words.knobs[name];
  const names = row ? [row[4], row[5]].flatMap((r) => r.split(" \u00b7 ").map((k) => k.replace(/ \d+$/, ""))) : [];
  if (names.length !== 8) { wrong.push(`docs/CONTROLS.md has no page ${name} with eight knobs`); return ""; }
  const four = (list) => `<ul>${list.map((k) => `<li>${drawn(`k-${slug(k)}`, `the knob ${k}`, "e-next")}<b>${k}</b></li>`).join("")}</ul>`;
  return `<div class="eight">${four(names.slice(0, 4))}${screen ? moving(`page-${slug(name)}`, `manual/screens/${screen}.png`) : ""}${four(names.slice(4))}${screen && there(`film/page-${slug(name)}.mp4`) ? `<button class="btn hear" aria-pressed="false" aria-label="Hear ${name}">${arrow}Hear it</button>` : ""}</div>`;
};

// ---- cards, Starters, lessons
for (const n of Object.keys(words.cards)) if (!cards.some((c) => c.name === n)) wrong.push(`no card is called ${n}`);
const hand = () => Object.entries(words.cards).map(([n, [id, says]]) => `<div class="card">${D[`c-${id}`]()}<b>${n}</b><span>${says}</span></div>`).join("");
const song = ([name, why]) => {
  const id = `song-${slug(name)}`;
  if (!starters.some((s) => s.name === name)) wrong.push(`no Starter is called ${name}`);
  else if (!fs.existsSync(path.join(ROOT, `web/film/${id}.film`))) wrong.push(`the Starter ${name} is on the page, and there is no web/film/${id}.film`);
  return `<article id="${id}" class="les song">${film(id, `Hear ${name}`, "Hear it", "manual/screens/play_demo.png")}<div><h3>${name}</h3><p>${why}</p></div></article>`;
};
const films = fs.readdirSync(path.join(ROOT, "web/film")).filter((f) => f.endsWith(".film")).map((f) => f.slice(0, -5)).filter((f) => !/^(world|sound|page|song)-/.test(f));
known("lesson", films, words.lessons);
const steps = (t) => esc(t).replace(/\{(.+?)\}([.,:;]?)/g, (_, k, stop) => stop ? `<span class="keep">${chip(k)}${stop}</span>` : chip(k));   // a stop stays on its key's line
const chapters = new Set([...read("web/manual/manual.md").matchAll(/^## (\S+) \|/gm)].map((m) => m[1]));
for (const [n, [, , c]] of Object.entries(words.lessons)) if (c && !chapters.has(c)) wrong.push(`the lesson ${n} points at a chapter ${c}, and the manual has none`);
const lesson = (n) => {
  const script = read(`web/film/${n}.film`), [title, says, chapter] = words.lessons[n] ?? [script.match(/^title (.+)$/m)[1], ""];
  const shot = there(`film/${n}.json`) && there(`film/${n}.mp4`) ? JSON.parse(fs.readFileSync(path.join(WWW, `film/${n}.json`), "utf8")) : null;
  const list = shot ? shot.steps : [...script.matchAll(/^say (.+)$/gm)].map((m) => [0, m[1].replace(/[[\]]/g, "")]), pic = film(n, `Watch: ${title}`, shot ? clock(shot.seconds) : "");
  return `<article id="${n}" class="les${shot ? "" : " open"}">${pic}<div><h3>${title}</h3><p>${says}</p></div><ol>${list.map(([t, s]) => `<li data-t="${t}">${steps(s)}</li>`).join("")}</ol>${chapter ? `<p class="far"><a href="manual.html#${chapter}">In the manual</a></p>` : ""}</article>`;
};

const count = { worlds: plays.length, engines: engines.length, effects: facts.laneEffects.length + models("DELAY").length + models("REVERB").length, starters: starters.length, cards: cards.length - starters.length };
// what the board is built with, for the numbers
const built = (file, line, what) => +(read(file).match(line)?.[1] ?? wrong.push(`no ${what} in ${file}`));
Object.assign(count, {
  block: built("firmware/src/Global.h", /^#define I2S_BLOCK_SIZE +(\d+)/m, "block"), rate: built("firmware/src/Global.h", /^#define AUDIO_SAMPLE_RATE +(\d+)/m, "sample rate"),
  mhz: built("firmware/CMakeLists.txt", /DBOY_CPU_520 "Run the core at (\d+) MHz.*" ON\)/, "clock"),
});
Object.assign(count, { khz: count.rate / 1000, ms: (count.block * 1000 / count.rate).toFixed(2) });
const make = {
  d: (a) => D[a]().replace(/\{\{face:([A-Z ]+)\}\}/g, (_, k) => face(k)),   // (no keys in the page itself: it says what a thing is, not where to press)
  n: (a) => (count[a] ?? facts.numbers[a])?.toLocaleString("en") ?? wrong.push(`page.html asks for a number ${a}`),
  worlds: () => plays.map(world).join("\n"),
  engines: () => engines.map(engine).join("") + next,
  eight, how: () => HOW,
  laneEffects: () => effects("l", facts.laneEffects, words.laneEffects, "FX") + next,
  echoes: () => effects("f", models("DELAY"), words.echoes, "DELAY"),
  rooms: () => effects("r", models("REVERB"), words.rooms, "REVERB") + next,
  cards: hand, flow,
  songs: () => Object.entries(words.songs).map(song).join("\n"),
  left: () => keys(words.left, true), right: () => keys(words.right, false),
  lessons: () => [...new Set([...Object.keys(words.lessons), ...films])].filter((n) => films.includes(n)).map(lesson).join("\n"),
};
let page = read("web/guide/page.html").replace(/\{\{(\w+)(?::([^}]+))?\}\}/g, (all, k, a) => (make[k] ? make[k](a) : (wrong.push(`page.html: nothing makes ${all}`), "")));

// while this version is not out (tools/make_site_zip.sh), the page offers no download
if (process.argv.includes("--before-release")) {
  const swap = (from, to) => { if (page.split(from).length !== 2) wrong.push(`page.html no longer says once: ${from}`); page = page.replace(from, to); };
  swap(">Download and install<", ">How to install<");
  swap("This is the first release, tried on one device", `Folly ${read("docs/VERSION.txt").trim()} is not out yet. It will be the first release, tried on one device`);
}
if (!checking && !wrong.length) fs.writeFileSync(path.join(WWW, "index.html"), page);
for (const w of new Set(wrong)) console.log(`FAILED: start page: ${w}`);
const missing = [...new Set(later)].filter((w) => !checking || !w.startsWith("no web/www/"));   // (a checkout has no films, and needs none)
for (const w of missing) console.log(`${release ? "FAILED" : "before a release"}: start page: ${w}`);
if (!wrong.length) console.log(`start page: ${["worlds", "engines", "effects", "starters", "cards"].map((k) => `${count[k]} ${k}`).join(", ")}, ${films.length} lessons${missing.length ? "" : ", ok"}`);
process.exit(wrong.length || (release && missing.length) ? 1 : 0);
