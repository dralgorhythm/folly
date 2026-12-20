// The preset bench's page: the controls, the piano and the computer keyboard, and choosing a preset (load it, then play it). The parts it joins are the ones it is given.
import { $, $$, toast } from "./app-dom.js";

const PIANO = { a: 0, w: 1, s: 2, e: 3, d: 4, f: 5, t: 6, g: 7, y: 8, h: 9, u: 10, j: 11, k: 12, o: 13, l: 14 };   // the tracker's keys on the keyboard (panel.js) are these too

// The piano on the page; its pointer events go to `press` and `release`. Returns what the player lights it with.
function buildKeyboard({ press, release }) {
  const el = $("#kbd"); el.innerHTML = "";
  const whites = [0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24], blacks = { 1: 0, 3: 1, 6: 3, 8: 4, 10: 5, 13: 7, 15: 8, 18: 10, 20: 11, 22: 12 };
  const w = 100 / whites.length;
  whites.forEach((n, i) => { const k = document.createElement("div"); k.className = "k"; k.dataset.n = n; k.style.left = i * w + "%"; k.style.width = w + "%"; el.appendChild(k); });
  for (const [n, pos] of Object.entries(blacks)) { const k = document.createElement("div"); k.className = "k black"; k.dataset.n = n; k.style.left = (pos + 0.68) * w + "%"; k.style.width = w * 0.62 + "%"; el.appendChild(k); }
  const down = (e) => { const k = e.target.closest(".k"); if (!k) return; e.preventDefault(); press(+k.dataset.n); k.setPointerCapture?.(e.pointerId); };
  const up = (e) => { const k = e.target.closest(".k"); if (k) release(+k.dataset.n); };
  el.addEventListener("pointerdown", down); el.addEventListener("pointerup", up); el.addEventListener("pointercancel", up);
}
// what the player lights: the piano's keys on the page
export const pianoLights = {
  on: (n) => $(`.k[data-n="${n}"]`)?.classList.add("down"),
  off: (n) => $(`.k[data-n="${n}"]`)?.classList.remove("down"),
  clear: () => $$(".k.down").forEach((k) => k.classList.remove("down")),
};

// engine: {send, restart, fxHalf, ready}   player: createPlayer's   library, verdicts, lessons: the parts of the same names   setMaster(): sends the master slider's volume to the engine
export function createBench({ engine, player, library, verdicts, lessons, setMaster }) {
  const { settings } = player;
  let seq = 0, autoPending = false, playAt = 0, swap = false;   // seq: the load the engine's "loaded" must answer; swap: the effects' rate was just changed (the toast says so)

  function selectId(id, play) { const i = library.indexOf(id); if (i >= 0) select(i, play); }
  function select(idx, doPlay) {
    const p = library.at(idx);
    if (!p) return;
    verdicts.flush();
    if (document.activeElement === $("#vText")) $("#vText").blur();
    library.show(idx);
    verdicts.show();
    $("#dLoad").textContent = "loading…";
    seq++;
    player.cancel();       // an A/B pattern still running must not carry on into the new preset
    player.stopAll(true);  // release every note of the old pattern (its note-offs are cancelled with the timers)
    engine.send({ cmd: "load", id: p.id, seq });
    autoPending = !!(doPlay && $("#autoplay").checked); playAt = performance.now() + 120;   // play once the preset has loaded (the delay lets arrow-key repeats pass)
  }
  // the engine says the preset is loaded
  function onLoaded(m) {
    if (m.seq !== seq) return;
    $("#dLoad").textContent = m.ok ? (m.banks.length ? "wavetable bank " + m.banks.join(", ") + " ready" : "") : "could not load";
    if (!autoPending) return;
    autoPending = false;
    const sq = m.seq;
    setTimeout(() => { if (sq === seq) player.play(); }, Math.max(0, playAt - performance.now()));
  }
  // a new engine is up and its list is in the library
  function onReady(m) {
    if (settings.delay) engine.send({ cmd: "fxModel", slot: 0, model: settings.delay });   // a new worker starts on DIGITAL and HALL
    if (settings.reverb) engine.send({ cmd: "fxModel", slot: 1, model: settings.reverb });
    if (library.sel < 0) select(0, false); else { select(library.sel, false); setMaster(); }
    toast(swap ? "effects: " + (engine.fxHalf ? "half rate" : "full rate") : m.list.length + " presets loaded");
    swap = false;
  }
  // the Presets tab after a lesson: its engine and preset again, as the page shows them
  function refreshPresets() {
    if (!lessons.takeRestore()) return;
    engine.send({ cmd: "key", k: 0, down: true }); engine.send({ cmd: "key", k: 0, down: false });   // (STOP: a pattern a lesson left running has no stop button here)
    engine.send({ cmd: "engine", lean: settings.engine === "lean" ? 1 : 0 });
    if (library.sel >= 0) select(library.sel, false);
  }
  // the reverb and delay at half the sample rate (the CPU the board saves) or as they are: the engine worker is replaced by one that loads the other module
  function setFxHalf(on) {
    if (!!on === engine.fxHalf) return;
    swap = true;
    $$("#fxSeg button").forEach((x) => x.classList.toggle("on", (x.dataset.f === "half") === !!on));
    player.stopAll(false);
    engine.restart({ fxHalf: on });
  }
  function setModel(slot, model) {
    settings[slot ? "reverb" : "delay"] = model;
    $$((slot ? "#reverbSeg" : "#delaySeg") + " button").forEach((x) => x.classList.toggle("on", +x.dataset.m === model));
    engine.send({ cmd: "fxModel", slot, model });
  }
  function setEngine(e) {
    settings.engine = e;
    $$("#engineSeg button").forEach((x) => x.classList.toggle("on", x.dataset.e === e));
    $("#engineHelp").textContent = { full: "The full engine: the reference the lean voice is compared with.", lean: "The lean voice: the same knobs, a fraction of the CPU. Grades in the list say how close it is to the full engine.", ab: "Plays the pattern twice: A = full engine, then B = lean voice." }[e];
  }
  const setReg = (r) => { settings.reg = r; $("#reg").value = r; $("#regV").textContent = r || "auto"; };
  function onKey(e) {
    if (e.target.matches("textarea, select")) return;
    if (e.target.matches("input[type=search]")) { if (e.key === "Escape" || e.key === "ArrowDown") e.target.blur(); else return; }
    if (e.metaKey || e.ctrlKey || e.altKey) return;
    if ($("#tab-panel").classList.contains("on")) return;
    if (e.key === "ArrowDown" || e.key === "ArrowUp") {
      e.preventDefault();
      const id = library.step(e.key === "ArrowDown" ? 1 : -1);
      if (id !== undefined) selectId(id, true);
    } else if (e.key === " ") { e.preventDefault(); if (!e.repeat) player.play(); }
    else if (e.key === "Escape") { player.cancel(); player.stopAll(); }
    else if (e.key === "1" || e.key === "2" || e.key === "3") { e.preventDefault(); if (!e.repeat) { setEngine({ 1: "full", 2: "lean", 3: "ab" }[e.key]); player.play(); } }   // pick the engine and play it at once
    else if (e.key.toLowerCase() === "x") { if (!e.repeat) setFxHalf(!engine.fxHalf); }
    else if (e.key === "Tab") { e.preventDefault(); setEngine({ full: "lean", lean: "ab", ab: "full" }[settings.engine]); }
    else if (e.key === "[") setReg(Math.max(-24, settings.reg - 12));
    else if (e.key === "]") setReg(Math.min(24, settings.reg + 12));
    else if (e.key.toLowerCase() === "v") $("#vOk").click();
    else if (e.key.toLowerCase() === "r") { e.preventDefault(); if (!e.repeat) { const p = library.current(); if (p && !verdicts.isRejected(p.id)) $("#vNo").click(); else $("#vText").focus(); } }
    else if (e.key === "/") { e.preventDefault(); $("#search").focus(); }
    else if (!e.repeat && PIANO[e.key.toLowerCase()] !== undefined) player.pressNote(PIANO[e.key.toLowerCase()]);
  }
  const onKeyUp = (e) => { const n = PIANO[e.key.toLowerCase()]; if (n !== undefined) player.releaseNote(n); };

  // the page's controls (the verdicts' are wired by verdicts.wire)
  function wire() {
    library.buildCats(); buildKeyboard({ press: player.pressNote, release: player.releaseNote }); verdicts.wire(); verdicts.load();
    $("#search").oninput = library.buildList; $("#onlyA").onchange = library.buildList;
    $("#play").onclick = player.play; $("#stop").onclick = () => { player.cancel(); player.stopAll(); };
    $("#vel").oninput = (e) => (settings.vel = +e.target.value);
    $("#reg").oninput = (e) => { settings.reg = +e.target.value; $("#regV").textContent = settings.reg ? (settings.reg > 0 ? "+" : "") + settings.reg : "auto"; };
    $$("#engineSeg button").forEach((b) => (b.onclick = () => setEngine(b.dataset.e)));
    $$("#fxSeg button").forEach((b) => (b.onclick = () => setFxHalf(b.dataset.f === "half")));
    $$("#delaySeg button").forEach((b) => (b.onclick = () => setModel(0, +b.dataset.m)));
    $$("#reverbSeg button").forEach((b) => (b.onclick = () => setModel(1, +b.dataset.m)));
    $$("#modeSeg button").forEach((b) => (b.onclick = () => { settings.mode = b.dataset.m; $$("#modeSeg button").forEach((x) => x.classList.toggle("on", x === b)); }));
    $$(".tab").forEach((t) => (t.onclick = () => { $$(".tab").forEach((x) => x.classList.toggle("on", x === t)); $$(".pane").forEach((p) => p.classList.toggle("on", p.id === "tab-" + t.dataset.tab));
      if (t.dataset.tab === "presets") refreshPresets();
      t.blur();   // the keyboard is the panel's again: a focused tab would swallow Space and Enter
    }));
    window.addEventListener("keydown", onKey); window.addEventListener("keyup", onKeyUp);
    window.addEventListener("blur", player.releaseAll);
    document.addEventListener("visibilitychange", () => { if (document.hidden) player.releaseAll(); });
    fetch("data/info.json").then((r) => r.json()).then((j) => { library.setInfo(j); if (engine.ready) library.buildList(); }).catch(() => {});
  }
  return { wire, select, selectId, onLoaded, onReady };
}
