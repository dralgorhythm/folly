// Online Folly's page: builds the parts of its script and joins them. The sound is made in engine-worker.js.
//   app-engine.js   the engine worker and its port          app-audio.js    the audio graph
//   app-panel.js    the meter, the screen and the plate     app-lesson.js   the lessons to play along with
//   app-keep.js     the songs kept in this browser          app-export.js   EXPORT's files to the computer
// Each part owns its state and is told what it needs. (A module script: it runs once the page is parsed, after the classic scripts.)
import { $, toast } from "./app-dom.js";
import { createEngine } from "./app-engine.js";
import { createAudio } from "./app-audio.js";
import { createExporter } from "./app-export.js";
import { createKeeper } from "./app-keep.js";
import { createPanel } from "./app-panel.js";
import { createLesson } from "./app-lesson.js";

let audioOn = "audio off";   // what the strip says of the sound once the engine is up

let songShown = null;
function showSong(name) {   // the song's name as a title: the firmware's letters are all capitals
  if (name === songShown) return;
  songShown = name;
  $("#song").textContent = !name || name === "PROJECT" ? "New song" : name.toLowerCase().replace(/(^|\s)\S/g, (c) => c.toUpperCase());   // (PROJECT: what the firmware calls one with no name)
}

// ---- the parts
const exporter = createExporter();
const keeper = createKeeper({ send: (m) => engine.send(m), toast });
const lesson = createLesson({ send: (m) => engine.send(m), startAudio: () => audio.start() });
const engine = createEngine({
  handlers: {
    kept: keeper.state,
    copy: keeper.copy,
    copied: keeper.copied,
    export: (m) => exporter.save(m.files),
    ready: onReady,
    frame: (m) => {
      panel.frame(m);
      const master = $("#master");   // (the level is the song's: the slider follows it, and a hand on the slider sets it)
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
  },
  onUnderruns: (n) => { $("#audioState").textContent = "audio on · underruns " + n; },
  onFail: (e) => toast("The sound did not start: " + e.message + ". Press again.", 6000),
});
const panel = createPanel({ engine, startAudio: () => audio.start(), sent: lesson.sent });

function onReady() {
  $("#audioState").textContent = audioOn;
  panel.ready();
}

// ---- the page
function noEngineNote() {   // nothing can run here, and the visitor should hear why, not meet a dead panel
  if ($("#noEngine")) return;
  const m = document.createElement("div");
  m.id = "noEngine";
  m.className = "wide-note";
  m.textContent = isSecureContext ? "This browser lacks what Folly's sound engine needs. A current Chrome, Edge, Firefox or Safari runs it."
    : "Folly needs an https address to run. The start page still works.";
  document.querySelector("main").before(m);
}
function wire() {
  panel.buildKeys();
  $("#audioState").textContent = "loading";
  plateNote("Loading");
  $("#master").oninput = (e) => engine.send({ cmd: "master", v: +e.target.value });
  keeper.wire();
  lesson.wire();
  setInterval(() => { if (engine.ready) engine.requestFrame(); }, 33);   // (the board's pace: Ui::pictureEveryMs)
}

// What web/test uses of the page's script.
window.Nemesis = {
  startAudio: () => audio.start(),
  get ready() { return engine.ready; },
  get started() { return audio.started; },
  get worker() { return engine.worker; },
  get exports() { return exporter.done; },
};

wire();
if (!engine.start()) { noEngineNote(); lesson.close(); panel.failed(""); $("#audioState").textContent = "no sound here"; }
