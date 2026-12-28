// Lessons to play along with, on the panel itself: a strip of the guide's paper has the step's words, and what to press or turn is lit until it has been.
// The steps are web/film's scripts played once (written to lessons.json by web/tools/film.py --lessons), so a lesson fails its test when the instrument
// changes under it. A lesson loads the song it starts from by the same keys a hand would press (its `setup`); after that it presses nothing itself.
import { $, $$, esc } from "./app-dom.js";

const FIRST = "play-it";        // the one a first visit opens
const LIST = "lessons";         // online.html#lessons: the list, open
const STOP = 0, PLAY = 1, HOME = 27, SHIFT = 30;   // (app::Key)
const HELD_BARS = 0.5;          // a key to be held for a bar has been held by now
const FAR_ENOUGH = 0.6;         // of the way the film turns a knob: by here it is heard
const LATE_MS = 3000;           // a song that has not come by now: the firmware is recording or exporting, and says so
const MOUSE = matchMedia("(pointer:fine)").matches ? " With a mouse, right-click a key to hold it." : "";

const mark = (name) => "folly-lesson-" + name;
const seen = (name) => { try { return !!localStorage.getItem(mark(name)); } catch { return false; } };   // (a browser that keeps nothing shows the first each time)
const see = (name) => { try { localStorage.setItem(mark(name), "1"); } catch {} };
const keyEl = (k) => Object.values(plateKeys).find((key) => key.k === k).el;
const partOf = (goal) => ("knob" in goal ? $$("#plate .enc")[goal.knob] : "lane" in goal ? plateKeys["LAYER " + goal.lane].el : keyEl(goal.key));
const songName = (name) => (name === "NEW SONG" ? "an empty song" : "the song " + name);

// {key 13} is the key's cap and its name, {lane 2} the lane's number. BACK and ON are their arrows alone: the manual's names for them are not on a cap
function told(words) {
  return esc(words).replace(/\{(key|lane) (\d+)\}([.,]?)/g, (_, kind, n, stop) => {
    if (kind === "lane") return `<b>lane ${n}</b>${stop}`;
    const [, , , face, name] = KEYS.find((row) => row[0] === +n) ?? [31, , , glyph("power"), "KNOBS"];   // (the one key panel.js draws apart)
    return `<b class="press"><i class="cap">${face}</i>${name === "LEFT" || name === "RIGHT" ? "" : " " + label(name)}${stop}</b>`;
  });
}
// (one pointer can't hold a key and use another: SHIFT waits for the next key by itself, the rest are held by the right button, panel.js)
const wordsOf = (step) => told(step.say) + (step.do.some((goal) => goal.with && goal.with !== SHIFT) ? MOUSE : "");

// send(m): to the engine   startAudio(): from a click
export function createLesson({ send, startAudio }) {
  const box = $("#along");
  let lessons = null, lesson = null, at = -1, left = [], next = 0, down = 0, shown = "", lit = [], now = null, song = null;
  let byItself = false;          // opened by the page: it makes way for another song
  let run = 0, tick = () => {};  // setting up: a newer lesson or Skip ends it; tick: a frame has come
  let turned = null;             // the goal whose knob a hand has been on: before that its place may be another lane's
  const held = new Set();

  const say = (html) => { if (html !== shown) { shown = html; $("#alongSays").innerHTML = html; } };
  const intro = () => `<b>${esc(lesson.title)}.</b> It starts from ${esc(songName(lesson.song))}. <button data-lesson="${lesson.name}">Start</button>`;
  function ending() {
    const after = lessons[lessons.indexOf(lesson) + 1];
    return after ? `That's it. Keep playing, or go on: <button data-lesson="${after.name}">${esc(after.title)}</button>` : "That's the last lesson. The song is yours now.";
  }
  function light(els) {
    // (a key the folded phone keeps under "All keys" can't be seen: that button is the way to it)
    const all = els.map((el) => (el.offsetWidth ? el : $("#allKeys")));
    if (all.length === lit.length && all.every((el, i) => el === lit[i])) return;
    for (const el of lit) el.classList.remove("wanted");
    for (const el of all) el.classList.add("wanted");
    lit = all;
  }
  function step(i) {
    at = i; next = 0; down = 0;
    const last = i === lesson.steps.length;
    left = last ? [] : [...lesson.steps[i].do];
    box.classList.remove("done");
    $("#alongAt").textContent = last ? "" : `${i + 1} of ${lesson.steps.length}`;
    $("#alongSkip").textContent = last ? "Done" : "Skip";
    if (last) { see(lesson.name); list(); }
    say(last ? ending() : wordsOf(lesson.steps[i]));
  }
  function close() {
    run += 1;
    at = -1;
    light([]);
    box.hidden = true;
    document.body.classList.remove("along");
  }
  // The strip is as tall as its longest words from the start, at this width and this reader's size of letters: the panel under it never moves
  function room() {
    if (!lesson || box.hidden) return;
    const p = $("#alongSays"), was = p.innerHTML;
    box.style.minHeight = "";
    let tall = 0;
    for (const words of [intro(), ...lesson.steps.map(wordsOf), ending()]) { p.innerHTML = words; tall = Math.max(tall, box.offsetHeight); }
    p.innerHTML = was;
    box.style.minHeight = tall + "px";
  }
  // The strip's room, before its words are here: a slow phone draws the panel first, and it would be pushed down when they came (play.css has the height)
  function reserve() { box.hidden = false; document.body.classList.add("along"); }
  function open(one) {
    lesson = one;
    box.setAttribute("aria-label", lesson.title + ", to play along with");
    run += 1; at = -1;
    light([]);
    box.classList.remove("done");
    $("#alongAt").textContent = "";
    $("#alongSkip").textContent = "Skip";
    reserve();
    room();
  }
  const offer = (one) => { open(one); byItself = false; say(intro()); };

  const frames = async (n) => { while (n--) await new Promise((r) => (tick = r)); };
  // From a click: the lesson's own song, stopped, then as the script leaves it
  async function start(one) {
    open(one);
    byItself = false;
    const mine = run;
    say(`Getting ${esc(songName(one.song))} ready.`);
    startAudio();
    keyEl(PLAY).classList.remove("first");   // (panel.js: nobody has played yet)
    for (const [what, a, b] of [["key", STOP], ["key", HOME], ...one.setup]) {
      if (what === "key" || what === "lane") for (const d of [true, false]) send(what === "key" ? { cmd: "key", k: a, down: d } : { cmd: "layer", i: a, down: d });
      else if (what === "knob") send({ cmd: "knob", enc: a, to: b });
      await frames(2);   // (one may have been on its way)
      const since = performance.now();
      while (what === "song" && song !== a && mine === run) {
        if (performance.now() - since > LATE_MS) say("The song hasn't come yet. The screen says why.");
        await frames(1);
      }
      if (mine !== run) return;
    }
    step(0);
  }

  const barMs = () => 240000 / now.bpm;
  const did = (what) => { left = left.filter((goal) => !what(goal)); };
  // the goals of this moment: one, or several lanes in any order
  const wanted = () => left.filter((goal, i) => i === 0 || ("lane" in goal && "lane" in left[0] && goal.with === left[0].with));
  const ready = (goal) => !goal.with || held.has(goal.with);
  const meet = (what) => { const open = wanted(); did((goal) => open.includes(goal) && ready(goal) && what(goal)); };
  // what has to be pressed before the step's own key does what the step says: the music runs, the page is open. -1: nothing, but the page is not the one
  function first() {
    if (!now.playing && left[0]?.key !== PLAY) return PLAY;
    const on = left[0]?.on;
    return on && on[0] !== now.mode ? on[1] ?? -1 : -2;
  }
  // a knob's place, where the goal has one to come to
  const come = (goal, place) => ("at" in goal ? Math.abs(place - goal.at) < 0.002 : (place - goal.from) / (goal.to - goal.from) >= FAR_ENOUGH);

  function look(knobs) {
    if (at < 0 || at === lesson.steps.length) return light([]);
    did((goal) => (goal.key === PLAY && now.playing) || ("knob" in goal && ("at" in goal || "to" in goal) && goal === turned && goal.on[0] === now.mode && come(goal, knobs[goal.knob])));
    if (!left.length) {
      box.classList.add("done");
      light([]);
      next ||= performance.now() + lesson.steps[at].bars * barMs();
      if (performance.now() >= next) step(at + 1);
      return;
    }
    const key = first();
    say(key >= 0 ? told(`First, press {key ${key}}.`) : wordsOf(lesson.steps[at]));
    light(key >= 0 ? [keyEl(key)] : ready(left[0]) ? wanted().map(partOf) : [keyEl(left[0].with)]);
  }

  function list() {
    $("#lessonList").innerHTML = lessons.map((l) => `<li><button data-lesson="${l.name}"${seen(l.name) ? ' class="seen"' : ""}><b>${esc(l.title)}</b> <span>${esc(l.about)}</span></button></li>`).join("");
  }
  const named = (name) => lessons.find((l) => l.name === name);

  return {
    async wire() {
      $("#alongSkip").onclick = () => { if (lesson?.name === FIRST || !lesson) see(FIRST); close(); };
      $("#menuLessons").onclick = () => { $("#menu").hidePopover(); choose(); };
      document.addEventListener("click", (e) => {
        const button = e.target.closest("[data-lesson]");
        if (!button) return;
        for (const pop of $$(":popover-open")) pop.hidePopover();
        start(named(button.dataset.lesson));
      });
      const linked = () => location.hash.slice(1), choose = () => $("#lessons").showPopover();
      const link = linked();
      if (link !== LIST && (link || !seen(FIRST))) reserve();
      try { lessons = await (await fetch("lessons.json")).json(); } catch (e) { close(); throw e; }
      list();
      addEventListener("resize", room);
      document.fonts?.ready.then(room);
      addEventListener("hashchange", () => { if (linked() === LIST) choose(); else if (named(linked())) offer(named(linked())); });
      if (link === LIST) return choose();
      if (box.hidden) return;   // (skipped meanwhile, or there is no engine to play it on)
      if (named(link)) return offer(named(link));
      lesson = named(FIRST);
      if (seen(FIRST) || (song !== null && song !== lesson.song)) return close();
      open(lesson);
      byItself = true;
      step(0);
    },
    // what the panel sends the firmware
    sent(m) {
      if (m.cmd === "key") { if (m.down) held.add(m.k); else held.delete(m.k); }
      if (at < 0 || !now || first() !== -2) return;
      const is = (goal) => (m.cmd === "key" ? goal.key === m.k && m.k !== PLAY : m.cmd === "layer" && goal.lane === m.i + 1);
      if (left[0]?.knob === m.enc) turned = left[0];
      if (m.cmd === "turn" || m.cmd === "knob") meet((goal) => goal.knob === m.enc && !("at" in goal) && !("to" in goal));
      else if (m.down) { down = performance.now(); meet((goal) => is(goal) && !goal.hold); }
      else meet((goal) => is(goal) && goal.hold && performance.now() - down >= HELD_BARS * barMs());
    },
    // what the firmware shows
    frame(m) {
      now = readState(m.state);
      if (song !== m.song) { song = m.song; if (at === 0 && byItself && song !== lesson.song) close(); }
      if (lesson) look(m.knobs);
      tick();
    },
    close: () => { if (!box.hidden) close(); },
  };
}
