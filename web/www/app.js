// The panel's pages: Online Folly and the preset bench with the panel on a tab. The sound is made in engine-worker.js; this file builds the parts of the page's script and joins them.
//   app-engine.js   the engine worker and its port          app-audio.js    the audio graph          app-export.js   EXPORT's files to the computer
//   app-keep.js     the songs kept in this browser
//   app-player.js   the bench's note patterns and piano     app-library.js  the preset list         app-verdicts.js the listening verdicts
//   app-panel.js    the meter, the screen and the plate     app-bench.js    the bench's controls          app-lesson.js   the lesson to play along with
// Each part owns its state and is told what it needs; nothing is shared but what is passed. (A module script: it runs when the page is parsed, after the classic scripts before it.)
import { $, BENCH, toast } from "./app-dom.js";
import { createEngine } from "./app-engine.js";
import { createAudio } from "./app-audio.js";
import { createExporter } from "./app-export.js";
import { createKeeper } from "./app-keep.js";
import { createPlayer } from "./app-player.js";
import { createLibrary } from "./app-library.js";
import { createVerdicts } from "./app-verdicts.js";
import { createPanel } from "./app-panel.js";
import { createLesson } from "./app-lesson.js";
import { createBench, pianoLights } from "./app-bench.js";

let audioOn = "audio off";   // what the strip says of the sound once the engine is up
const setMaster = () => engine.send({ cmd: "master", v: +$("#master").value });

let songShown = null;
function showSong(name) {   // the song's name as a title: the firmware's letters are all capitals
  if (name === songShown) return;
  songShown = name;
  $("#song").textContent = !name || name === "PROJECT" ? "New song" : name.toLowerCase().replace(/(^|\s)\S/g, (c) => c.toUpperCase());   // (PROJECT: what the firmware calls one with no name)
}

// ---- the parts
const exporter = createExporter();
const keeper = createKeeper({ send: (m) => engine.send(m), toast });
const lesson = createLesson({ toast });
const engine = createEngine({
  keep: keeper.here,
  handlers: {
    kept: keeper.state,
    copy: keeper.copy,
    copied: keeper.copied,
    export: (m) => exporter.save(m.files),
    ready: onReady,
    loaded: (m) => bench.onLoaded(m),
    stats: (m) => panel.stats(m),
    frame: (m) => {
      panel.frame(m);
      const master = $("#master");   // (the level is the song's: the slider follows it, and a hand on the slider sets it)
      if (BENCH) return;
      if (!master.matches(":active")) master.value = readState(m.state).master;
      showSong(m.song);
      lesson.frame(m);
    },
    loading: (m) => panel.loading(m),
    error: (m) => { console.error(m.msg); if (!engine.ready) { lesson.close(); panel.failed("Folly did not load. Reload the page to try again, or use a current Chrome, Edge, Firefox or Safari."); $("#audioState").textContent = "did not load"; return; } toast("engine error: " + m.msg.split("\n")[0], 6000); },
  },
});
const audio = createAudio({
  engine,
  onStart(ctx) {
    audioOn = "audio on · " + ctx.sampleRate + " Hz";
    if (engine.ready) $("#audioState").textContent = audioOn;
    document.querySelector(".dot").classList.add("live");
    if (BENCH) { $("#start").style.display = "none"; setMaster(); }
  },
  onUnderruns: (n) => { $("#audioState").textContent = "audio on · underruns " + n; },
  onFail: (e) => toast("The sound did not start: " + e.message + ". Press again.", 6000),
});
const panel = createPanel({ engine, startAudio: () => audio.start(), sent: lesson.sent });
const player = createPlayer({ engine, audio, target: { category: () => library.current()?.cat, id: () => library.selId }, lights: pianoLights });
const library = createLibrary({ choose: (id, play) => bench.selectId(id, play), verdicts: { verdictOf: (id) => verdicts.verdictOf(id), markHtml: (id) => verdicts.markHtml(id) } });
const verdicts = createVerdicts({ library, context: () => ({ mode: player.settings.mode, register: player.settings.reg }), choose: (id, play) => bench.selectId(id, play), toast });
const bench = createBench({ engine, player, library, verdicts, setMaster });

// the engine says it is up, with its presets
function onReady(m) {
  library.setList(m.list);
  $("#audioState").textContent = audioOn;
  panel.ready();
  if (BENCH) library.buildList();
  if (!BENCH) return;
  bench.onReady(m);
}

// ---- the page
function noEngineNote() {   // nothing can run here, and the visitor should hear why, not meet a dead panel
  if ($("#noEngine")) return;
  const m = document.createElement("div");
  m.id = "noEngine";
  m.className = "wide-note";
  m.style.display = "block";
  m.textContent = isSecureContext ? "This browser lacks what Folly's sound engine needs. A current Chrome, Edge, Firefox or Safari runs it."
    : "Folly needs an https address to run. The start page still works.";
  document.querySelector("main").before(m);
}
function wire() {
  panel.buildKeys();
  $("#audioState").textContent = "loading";
  plateNote("Loading");
  if ($("#start")) $("#start").onclick = () => audio.start();   // (Online Folly has no such button: its first key starts the sound)
  $("#master").oninput = (e) => engine.send({ cmd: "master", v: +e.target.value });
  keeper.wire();
  lesson.wire();
  setInterval(panel.tick, 80);
  if (BENCH) bench.wire();
}

// What web/test uses of the page's script.
window.Nemesis = {
  startAudio: () => audio.start(),
  get ready() { return engine.ready; },
  get started() { return audio.started; },
  get worker() { return engine.worker; },
  get exports() { return exporter.done; },
  get selected() { return library.sel; },
};

wire();
if (!engine.start()) { noEngineNote(); lesson.close(); panel.failed(""); $("#audioState").textContent = "no sound here"; if (BENCH) $("#start").style.display = "none"; }
