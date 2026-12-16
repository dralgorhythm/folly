// The panel's pages: Online Nemesis, the tutorial, and the preset bench with the panel on a tab. The sound is made in engine-worker.js; this file builds the parts of the page's script and joins them.
//   app-engine.js   the engine worker and its ring          app-audio.js    the audio graph          app-export.js   EXPORT's files to the computer
//   app-player.js   the bench's note patterns and piano     app-library.js  the preset list         app-verdicts.js the listening verdicts
//   app-panel.js    the meter, the screen and the plate     app-lessons.js  the tutorial's fresh engine                app-bench.js    the bench's controls
// Each part owns its state and is told what it needs; nothing is shared but what is passed. (A module script: it runs when the page is parsed, after the classic scripts before it.)
import { $, BENCH, toast } from "./app-dom.js";
import { createEngine } from "./app-engine.js";
import { createAudio } from "./app-audio.js";
import { createExporter } from "./app-export.js";
import { createPlayer } from "./app-player.js";
import { createLibrary } from "./app-library.js";
import { createVerdicts } from "./app-verdicts.js";
import { createPanel } from "./app-panel.js";
import { createLessons } from "./app-lessons.js";
import { createBench, pianoLights } from "./app-bench.js";

const setMaster = () => engine.send({ cmd: "master", v: +$("#master").value });
const leanVoice = () => engine.send({ cmd: "engine", lean: 1 });   // a Drumboy as it boots: the lean voice and no preset forced onto part A

// ---- the parts
const exporter = createExporter({ zip: (files) => PresetSysex.zip(files) });
const engine = createEngine({
  handlers: {
    export: (m) => exporter.save(m.files),
    ready: onReady,
    loaded: (m) => bench.onLoaded(m),
    stats: (m) => panel.stats(m),
    bootImage: (m) => panel.bootImage(m),
    frame: (m) => panel.frame(m),
    error: (m) => { console.error(m.msg); toast("engine error: " + m.msg.split("\n")[0], 6000); },
  },
});
const audio = createAudio({
  engine,
  onStart(ctx) {
    $("#audioState").textContent = "audio on · " + ctx.sampleRate + " Hz";
    document.querySelector(".dot").classList.add("live");
    $("#start").style.display = "none";
    setMaster();
  },
  onUnderruns: (n) => { $("#audioState").textContent = "audio on · underruns " + n; },
});
const panel = createPanel({ engine, startAudio: () => audio.start(), onState: (s) => { if (window.Learn) Learn.onState(s); } });
const player = createPlayer({ engine, audio, toast, target: { category: () => library.current()?.cat, id: () => library.selId }, lights: pianoLights });
const lessons = createLessons({ engine, audio, player });
const library = createLibrary({ choose: (id, play) => bench.selectId(id, play), verdicts: { verdictOf: (id) => verdicts.verdictOf(id), markHtml: (id) => verdicts.markHtml(id) } });
const verdicts = createVerdicts({ library, context: () => ({ engine: player.settings.engine, mode: player.settings.mode, register: player.settings.reg }), choose: (id, play) => bench.selectId(id, play), toast });
const bench = createBench({ engine, player, library, verdicts, lessons, setMaster });

// the engine says it is up, with its presets
function onReady(m) {
  library.setList(m.list);
  if (BENCH) library.buildList();
  const lesson = lessons.takeReady();
  if (lesson) {   // a lesson's fresh Drumboy, as the hardware boots: the lean voice and no preset forced onto part A. The Presets tab puts its own back (bench's refreshPresets)
    library.ensureSelection();
    setMaster(); leanVoice();
    lesson();
    return;
  }
  if (!BENCH) { setMaster(); leanVoice(); if (window.Learn) Learn.open(); return; }
  bench.onReady(m);
}

// ---- the page
function noEngineNote() {   // no shared memory: nothing can run, and the visitor should hear why, not meet a dead panel
  if ($("#noEngine")) return;
  const m = document.createElement("div");
  m.id = "noEngine";
  m.className = "wide-note";
  m.style.display = "block";
  m.textContent = isSecureContext ? "Nemesis cannot run on this server: it does not send the two headers the sound engine needs. The start page and the preset librarian still work."
    : "Nemesis needs an https address to run. The start page and the preset librarian still work.";
  document.querySelector("main").before(m);
}
function wire() {
  panel.buildKeys();
  $("#start").onclick = () => audio.start();
  $("#master").oninput = (e) => engine.send({ cmd: "master", v: +e.target.value });
  setInterval(panel.tick, 80);
  if (BENCH) bench.wire();
}

// What learn.js (the tutorial) and web/test use of the page's script.
window.Nemesis = {
  startAudio: () => audio.start(),
  freshDrumboy() { const fresh = lessons.fresh(); $("#audioState").textContent = "audio on"; return fresh; },
  get ready() { return engine.ready; },
  get started() { return audio.started; },
  get worker() { return engine.worker; },
  get exports() { return exporter.done; },
  get selected() { return library.sel; },
};

wire();
if (!engine.start()) noEngineNote();
